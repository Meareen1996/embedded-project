#define _POSIX_C_SOURCE 200809L
/* 100ask I.MX6ULL Pro：28BYJ-48 5V 步进电机，配套四路驱动板。
 * 默认只检查，不操作GPIO；核对接线和引脚复用后再用 --run。
 * 厂家 Motor 库：GPIO0..3 = Linux GPIO115..118。
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>

static const int pins[] = {115, 116, 117, 118};
/* 每行分别是 A/B/C/D 四路电平；四行构成一个双相全步周期。
 * 正向：1100 -> 0110 -> 0011 -> 1001；反向按相反顺序走。
 */
static const char phases[4][4] = {
    {'1', '1', '0', '0'}, {'0', '1', '1', '0'},
    {'0', '0', '1', '1'}, {'1', '0', '0', '1'}
};
static volatile sig_atomic_t stopped;
static void stop_motor(int sig) { (void)sig; stopped = 1; }

static int write_text(const char *path, const char *value) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) { perror(path); return -1; }
    size_t size = strlen(value);
    ssize_t n = write(fd, value, size);
    int error = n < 0 ? errno : EIO;
    if (close(fd) < 0 && n == (ssize_t)size) { perror(path); return -1; }
    if (n != (ssize_t)size) { errno = error; perror(path); return -1; }
    return 0;
}

static int number(const char *text, long min, long max, long *out) {
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || end == text || *end || value < min || value > max) return -1;
    *out = value;
    return 0;
}

static int phase_index(int step, int reverse) {
    return reverse ? (4 - step % 4) % 4 : step % 4;
}

int main(int argc, char **argv) {
    /* 自检只检查相序和参数解析，不访问开发板。 */
    if (argc == 2 && !strcmp(argv[1], "--self-test")) {
        long n;
        for (int i = 0; i < 8; ++i) {
            int f = phase_index(i, 0), r = phase_index(i, 1);
            if (f != i % 4 || (r + f) % 4 != 0) return 1;
            int active = 0;
            for (int j = 0; j < 4; ++j) active += phases[f][j] == '1';
            if (active != 2) return 1;
        }
        if (number("64", 1, 512, &n) || n != 64 ||
            !number("0", 1, 512, &n) || !number("64x", 1, 512, &n)) return 1;
        puts("Self-test OK (no GPIO access).");
        return 0;
    }

    int run = argc == 5 && !strcmp(argv[1], "--run");
    long cycles = 0, delay_ms = 0;
    int reverse = run && !strcmp(argv[2], "reverse");
    if (run) {
        if ((!reverse && strcmp(argv[2], "forward")) ||
            number(argv[3], 1, 512, &cycles) ||
            number(argv[4], 4, 50, &delay_ms)) run = 0;
    }
    if (!run && !(argc == 1 || (argc == 2 && !strcmp(argv[1], "--check")))) {
        fprintf(stderr, "Usage: %s [--check | --self-test | --run forward|reverse cycles(1..512) delay_ms(4..50)]\n", argv[0]);
        return 2;
    }

    if (access("/sys/class/gpio/export", F_OK) < 0) {
        perror("GPIO sysfs unavailable"); return 1;
    }
    puts("Expected A/B/C/D: GPIO115/116/117/118 (GPIO4_IO19..22).");
    /* 已导出的GPIO不接管，以免修改其他程序正在使用的输出。 */
    char path[128], text[32];
    for (int i = 0; i < 4; ++i) {
        snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d", pins[i]);
        if (access(path, F_OK) == 0) {
            fprintf(stderr, "GPIO%d already exported; refusing to take ownership.\n", pins[i]);
            return 1;
        }
    }
    if (!run) {
        puts("Check only: no GPIO changes. Wiring, pinmux and kernel ownership are NOT verified.");
        return 0;
    }

    signal(SIGINT, stop_motor); signal(SIGTERM, stop_motor);
    signal(SIGHUP, stop_motor); signal(SIGPIPE, stop_motor);
    /* 协作锁只保护使用本程序的进程；内核GPIO申请会再检查占用。 */
    int lock = open("/tmp/stepper-demo.lock", O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0) { perror("lock"); return 1; }
    if (flock(lock, LOCK_EX | LOCK_NB) < 0) { perror("motor busy"); close(lock); return 1; }
    int owned[4] = {0}, values[4] = {-1, -1, -1, -1};
    int result = 1;
    for (int i = 0; i < 4 && !stopped; ++i) {
        snprintf(text, sizeof(text), "%d", pins[i]);
        if (write_text("/sys/class/gpio/export", text)) goto done;
        owned[i] = 1;
        snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", pins[i]);
        /* low：配置输出时同时设为低电平，避免先输出高电平。 */
        if (write_text(path, "low")) goto done;
        snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/value", pins[i]);
        values[i] = open(path, O_WRONLY | O_CLOEXEC);
        if (values[i] < 0) { perror(path); goto done; }
    }

    printf("%s: %ld cycles, %ld ms/phase. Ctrl+C stops and releases coils.\n",
           reverse ? "reverse" : "forward", cycles, delay_ms);
    fflush(stdout);
    for (int step = 0; step < cycles * 4 && !stopped; ++step) {
        int phase = phase_index(step, reverse);
        for (int i = 0; i < 4; ++i) {
            if (lseek(values[i], 0, SEEK_SET) < 0 || write(values[i], &phases[phase][i], 1) != 1) {
                perror("write phase"); goto done;
            }
        }
        struct timespec left = {0, delay_ms * 1000000};
        while (!stopped && nanosleep(&left, &left) < 0) {
            if (errno != EINTR) { perror("nanosleep"); goto done; }
        }
    }
    result = 0;
done:
    /* 正常退出、错误退出、Ctrl+C都尝试断开四路线圈，再释放GPIO。
     * SIGKILL/掉电无法执行清理；不要用 kill -9 停止电机。
     */
    for (int i = 0; i < 4; ++i) {
        if (owned[i]) {
            snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", pins[i]);
            if (write_text(path, "low")) result = 1;
        }
        if (values[i] >= 0 && close(values[i]) < 0) { perror("close GPIO"); result = 1; }
        if (owned[i]) {
            snprintf(text, sizeof(text), "%d", pins[i]);
            if (write_text("/sys/class/gpio/unexport", text)) result = 1;
        }
    }
    close(lock);
    return result;
}
