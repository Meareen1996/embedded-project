#define _DEFAULT_SOURCE
#include "serial.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <unistd.h>

static int wrong_usb_port(const char *path)
{
    const char *name = strrchr(path, '/');
    char filename[512], vendor[16] = "", product[16] = "";
    snprintf(filename, sizeof(filename), "/sys/class/tty/%s/device/../idVendor", name ? name + 1 : path);
    FILE *file = fopen(filename, "r");
    if (!file) return 0;
    if (!fgets(vendor, sizeof(vendor), file)) vendor[0] = '\0';
    fclose(file);
    snprintf(filename, sizeof(filename), "/sys/class/tty/%s/device/../idProduct", name ? name + 1 : path);
    file = fopen(filename, "r");
    if (!file) return 0;
    if (!fgets(product, sizeof(product), file)) product[0] = '\0';
    fclose(file);
    return strncmp(vendor, "303a", 4) == 0 && strncmp(product, "1001", 4) == 0;
}

static void disconnect_serial(struct serial_reader *reader)
{
    if (reader->input) { event_free(reader->input); reader->input = NULL; }
    if (reader->fd >= 0) {
        if (tcsetattr(reader->fd, TCSANOW, &reader->saved) == -1) perror("restore serial settings");
        close(reader->fd);
        reader->fd = -1;
    }
    reader->used = 0;
    reader->dropping = 0;
    sample_set_link(reader->store, 0, 0);
}

static void receive_bytes(evutil_socket_t fd, short events, void *argument)
{
    (void)events;
    struct serial_reader *reader = argument;
    char chunk[256];
    ssize_t count = read(fd, chunk, sizeof(chunk));
    if (count < 0 && (errno == EINTR || errno == EAGAIN)) return;
    if (count <= 0) { fprintf(stderr, "Serial disconnected\n"); disconnect_serial(reader); return; }
    for (ssize_t i = 0; i < count; ++i) {
        char ch = chunk[i];
        if (ch == '\n') {
            if (!reader->dropping) {
                if (reader->used && reader->line[reader->used - 1] == '\r') --reader->used;
                reader->line[reader->used] = '\0';
                if (reader->used && !sample_ingest(reader->store, reader->line))
                    fprintf(stderr, "Ignored invalid/duplicate frame\n");
            }
            reader->used = 0;
            reader->dropping = 0;
        } else if (!reader->dropping) {
            if (ch == '\0' || reader->used == sizeof(reader->line) - 1) {
                fprintf(stderr, "Dropped oversized/binary frame\n");
                reader->used = 0;
                reader->dropping = 1;
            } else reader->line[reader->used++] = ch;
        }
    }
}

static void try_connect(evutil_socket_t unused_fd, short events, void *argument)
{
    (void)unused_fd;
    (void)events;
    struct serial_reader *reader = argument;
    if (reader->fd >= 0) return;
    if (wrong_usb_port(reader->path)) { sample_set_link(reader->store, 0, 1); return; }
    sample_set_link(reader->store, 0, 0);
    int fd = open(reader->path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) return;
    struct termios settings;
    if (flock(fd, LOCK_EX | LOCK_NB) == -1 || tcgetattr(fd, &reader->saved) == -1) {
        perror("lock/get serial settings"); close(fd); return;
    }
    reader->fd = fd;
    settings = reader->saved;
    cfmakeraw(&settings);
    settings.c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS | HUPCL);
    settings.c_cflag |= CS8 | CREAD | CLOCAL;
    cfsetispeed(&settings, B115200);
    cfsetospeed(&settings, B115200);
    settings.c_cc[VMIN] = settings.c_cc[VTIME] = 0;
    int control = TIOCM_DTR | TIOCM_RTS;
    if (tcsetattr(fd, TCSANOW, &settings) == -1 ||
        (ioctl(fd, TIOCMBIC, &control) == -1 && errno != ENOTTY) || tcflush(fd, TCIFLUSH) == -1) {
        perror("configure serial"); disconnect_serial(reader); return;
    }
    reader->input = event_new(reader->base, fd, EV_READ | EV_PERSIST, receive_bytes, reader);
    if (!reader->input || event_add(reader->input, NULL) == -1) {
        fprintf(stderr, "Cannot watch serial\n"); disconnect_serial(reader); return;
    }
    sample_set_link(reader->store, 1, 0);
    fprintf(stderr, "Serial connected: %s at 115200\n", reader->path);
}

int serial_start(struct serial_reader *reader, struct event_base *base,
                 struct sample_store *store, const char *path)
{
    *reader = (struct serial_reader){ .base = base, .store = store, .path = path, .fd = -1 };
    reader->retry = event_new(base, -1, EV_PERSIST, try_connect, reader);
    const struct timeval interval = { .tv_sec = 1 };
    if (!reader->retry || event_add(reader->retry, &interval) == -1) {
        if (reader->retry) event_free(reader->retry);
        reader->retry = NULL;
        return -1;
    }
    try_connect(-1, 0, reader);
    return 0;
}

void serial_stop(struct serial_reader *reader)
{
    if (reader->retry) { event_free(reader->retry); reader->retry = NULL; }
    disconnect_serial(reader);
}
