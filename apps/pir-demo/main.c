#define _POSIX_C_SOURCE 200809L
/* HW-416-B / HC-SR501：5V供电，OUT接扩展板GPIO0 = Linux GPIO115。
 * 默认不改GPIO；--read申请为输入，绝不向传感器OUT输出电平。
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stopped;
static void stop_demo(int sig) { (void)sig; stopped = 1; }

static int write_text(const char *path, const char *text) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) { perror(path); return -1; }
    size_t len = strlen(text);
    ssize_t n = write(fd, text, len);
    int saved = n < 0 ? errno : EIO;
    int rc = close(fd);
    if (n != (ssize_t)len) { errno = saved; perror(path); return -1; }
    if (rc < 0) { perror(path); return -1; }
    return 0;
}

static int duration(const char *s, long *seconds) {
    char *end;
    errno = 0;
    long n = strtol(s, &end, 10);
    if (errno || end == s || *end || n < 1 || n > 600) return -1;
    *seconds = n;
    return 0;
}

static double elapsed(const struct timespec *start) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) < 0) { perror("clock_gettime"); return -1; }
    return now.tv_sec - start->tv_sec + (now.tv_nsec - start->tv_nsec) / 1e9;
}

int main(int argc, char **argv) {
    long seconds = 180;
    int read_sensor = (argc == 2 || argc == 3) && !strcmp(argv[1], "--read");
    if (argc == 2 && !strcmp(argv[1], "--self-test")) {
        long n;
        if (duration("180", &n) || n != 180 || duration("600", &n) ||
            !duration("0", &n) || !duration("601", &n) ||
            !duration("", &n) || !duration("2x", &n)) return 1;
        puts("Self-test OK (no GPIO access)."); return 0;
    }
    if ((read_sensor && argc == 3 && duration(argv[2], &seconds)) ||
        (!read_sensor && !(argc == 1 || (argc == 2 && !strcmp(argv[1], "--check"))))) {
        fprintf(stderr, "Usage: %s [--check | --self-test | --read [seconds:1..600]]\n", argv[0]);
        return 2;
    }
    if (access("/sys/class/gpio/export", F_OK) < 0) {
        perror("GPIO sysfs unavailable"); return 1;
    }
    if (access("/sys/class/gpio/gpio115", F_OK) == 0) {
        fprintf(stderr, "GPIO115 already exported; stop its owner first.\n"); return 1;
    }
    if (!read_sensor) {
        puts("Check only: sysfs exists, GPIO115 not exported; no GPIO changes.");
        puts("This does not verify wiring, pinmux or kernel ownership."); return 0;
    }

    struct sigaction action = {0};
    action.sa_handler = stop_demo;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) || sigaction(SIGTERM, &action, NULL) ||
        sigaction(SIGHUP, &action, NULL) || sigaction(SIGPIPE, &action, NULL)) {
        perror("sigaction"); return 1;
    }
    setvbuf(stdout, NULL, _IOLBF, 0);
    /* export成功才拥有GPIO；失败时不能释放别人的GPIO。 */
    if (write_text("/sys/class/gpio/export", "115")) return 1;
    int result = 1, fd = -1;
    if (write_text("/sys/class/gpio/gpio115/direction", "in")) goto done;
    fd = open("/sys/class/gpio/gpio115/value", O_RDONLY | O_CLOEXEC);
    if (fd < 0) { perror("open GPIO115 value"); goto done; }
    struct timespec start;
    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) { perror("clock_gettime"); goto done; }
    puts("GPIO115 INPUT. First 60 seconds: warm-up; readings do not count as evidence.");
    puts("Then walk across the lens, leave the area, and wait for the hold time to expire.");
    puts("HIGH means motion-triggered output, not proof of continuous human presence.");
    int previous = -1, last_second = -1, last_stable = -1;
    unsigned high = 0, low = 0, rises = 0, falls = 0;
    while (!stopped) {
        double t = elapsed(&start);
        if (t < 0) goto done;
        if (t >= seconds) break;
        char value;
        if (lseek(fd, 0, SEEK_SET) < 0 || read(fd, &value, 1) != 1) {
            perror("read GPIO115"); goto done;
        }
        if (value != '0' && value != '1') { fprintf(stderr, "Invalid GPIO value\n"); goto done; }
        int state = value - '0';
        if (t >= 60) {
            if (state) ++high; else ++low;
            if (last_stable == 0 && state == 1) ++rises;
            if (last_stable == 1 && state == 0) ++falls;
            last_stable = state;
        }
        if ((int)t != last_second || state != previous) {
            printf("t=%6.1fs [%s] OUT=%d %s\n", t,
                   t < 60 ? "WARMUP" : "TEST", state,
                   state ? "HIGH: triggered / hold" : "LOW: idle");
            previous = state; last_second = (int)t;
        }
        struct timespec wait = {0, 100000000};
        while (!stopped && nanosleep(&wait, &wait) < 0) {
            if (errno != EINTR) { perror("nanosleep"); goto done; }
        }
    }
    printf("After warm-up: LOW samples=%u HIGH samples=%u rising=%u falling=%u\n",
           low, high, rises, falls);
    puts(rises && falls ? "Both transitions observed. Match them to your movements to confirm operation."
                        : "Motion response not yet confirmed; allow more time and check wiring/settings.");
    result = 0; /* 成功采样不等于证明传感器对人的动作响应正确。 */
done:
    if (fd >= 0 && close(fd) < 0) { perror("close GPIO"); result = 1; }
    if (write_text("/sys/class/gpio/unexport", "115")) result = 1;
    return result;
}
