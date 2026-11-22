#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static volatile sig_atomic_t running = 1;

static void stop_receiving(int signal_number)
{
    (void)signal_number;
    running = 0;
}

static int parse_counter(const char *text, unsigned long *value)
{
    char *end;
    errno = 0;
    *value = strtoul(text, &end, 10);
    return !errno && *end == '\0' && *value <= UINT32_MAX;
}

static int parse_measurement(const char *text, double low, double high, double *value)
{
    char *end;
    errno = 0;
    *value = strtod(text, &end);
    return !errno && *end == '\0' && isfinite(*value) && low <= *value && *value <= high;
}

/* Fixed wire format emitted by our ESP32 sketch, not a general JSON parser. */
static void show_sample(const char *line)
{
    char seq_text[11], uptime_text[11], temperature_text[32], humidity_text[32];
    unsigned long sequence, uptime;
    double temperature, humidity;
    int end = 0;
    int fields = sscanf(line,
        "{\"type\":\"dht11\",\"seq\":%10[0-9],\"uptime_ms\":%10[0-9],\"ok\":true,"
        "\"temperature_c\":%31[-+0-9.eE],\"humidity_pct\":%31[-+0-9.eE]}%n",
        seq_text, uptime_text, temperature_text, humidity_text, &end);
    if (fields == 4 && end > 0 && line[end] == '\0' &&
        parse_counter(seq_text, &sequence) && parse_counter(uptime_text, &uptime) &&
        parse_measurement(temperature_text, -40, 80, &temperature) &&
        parse_measurement(humidity_text, 0, 100, &humidity)) {
        printf("seq=%lu uptime_ms=%lu temperature=%.1f C humidity=%.1f %%\n",
               sequence, uptime, temperature, humidity);
        return;
    }
    end = 0;
    fields = sscanf(line,
        "{\"type\":\"dht11\",\"seq\":%10[0-9],\"uptime_ms\":%10[0-9],"
        "\"ok\":false,\"error\":\"DHT_READ_FAILED\"}%n", seq_text, uptime_text, &end);
    if (fields == 2 && end > 0 && line[end] == '\0' &&
        parse_counter(seq_text, &sequence) && parse_counter(uptime_text, &uptime)) {
        printf("seq=%lu uptime_ms=%lu sensor_error=DHT_READ_FAILED\n", sequence, uptime);
        return;
    }
    fprintf(stderr, "Ignored invalid frame\n");
}

int main(int argc, char **argv)
{
    if (argc > 2) {
        fprintf(stderr, "Usage: %s [/dev/ttyACM0]\n", argv[0]);
        return 1;
    }
    const char *port = argc == 2 ? argv[1] : "/dev/ttyACM0";
    int fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd == -1) { perror("open"); return 1; }
    struct termios saved, settings;
    if (flock(fd, LOCK_EX | LOCK_NB) == -1 || tcgetattr(fd, &saved) == -1) {
        perror("lock/get serial settings"); close(fd); return 1;
    }
    settings = saved;
    cfmakeraw(&settings);
    settings.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS | HUPCL);
    settings.c_cflag |= CS8 | CREAD | CLOCAL;
    cfsetispeed(&settings, B115200);
    cfsetospeed(&settings, B115200);
    settings.c_cc[VMIN] = settings.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &settings) == -1) {
        perror("set serial settings"); close(fd); return 1;
    }
    int result = 1;
    int control = TIOCM_DTR | TIOCM_RTS;
    if (ioctl(fd, TIOCMBIC, &control) == -1 && errno != ENOTTY) {
        perror("clear DTR/RTS"); goto cleanup;
    }
    if (tcflush(fd, TCIFLUSH) == -1) { perror("flush"); goto cleanup; }
    struct sigaction action = {0};
    action.sa_handler = stop_receiving;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) == -1 || sigaction(SIGTERM, &action, NULL) == -1) {
        perror("signal"); goto cleanup;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    fprintf(stderr, "Listening on %s at 115200; Ctrl+C to stop\n", port);
    char line[513], chunk[256];
    size_t used = 0;
    int dropping = 0;
    struct pollfd serial = { .fd = fd, .events = POLLIN };
    result = 0;
    while (running) {
        int ready = poll(&serial, 1, 500);
        if (ready == -1 && errno == EINTR) continue;
        if (ready == -1) { perror("poll"); result = 1; break; }
        if (ready == 0) continue;
        if (serial.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "Serial disconnected\n"); result = 1; break;
        }
        ssize_t count = read(fd, chunk, sizeof(chunk));
        if (count == -1 && (errno == EINTR || errno == EAGAIN)) continue;
        if (count <= 0) { fprintf(stderr, "Serial read failed/disconnected\n"); result = 1; break; }
        for (ssize_t i = 0; i < count; ++i) {
            char ch = chunk[i];
            if (ch == '\n') {
                if (!dropping) {
                    if (used > 0 && line[used - 1] == '\r') --used;
                    line[used] = '\0';
                    if (used > 0) show_sample(line);
                }
                used = 0;
                dropping = 0;
            } else if (!dropping) {
                if (ch == '\0' || used == sizeof(line) - 1) {
                    fprintf(stderr, "Dropped oversized/binary frame\n");
                    used = 0;
                    dropping = 1;
                } else {
                    line[used++] = ch;
                }
            }
        }
    }
cleanup:
    if (tcsetattr(fd, TCSANOW, &saved) == -1) perror("restore serial settings");
    close(fd);
    return result;
}
