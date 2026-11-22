/*
 * AP3216C 学习示例：环境光 ALS、红外 IR、接近检测 PS。
 *
 * 阅读顺序建议：先看 main() 的步骤，再回来读 read_reg()/write_mode()。
 * 执行流程：解析参数 → 打开 I2C → 保存模式 → 开启测量 → 循环读取
 *           → 将寄存器里的字节组合成整数 → 输出 JSON → 恢复模式并退出。
 *
 * 通信路径：本程序 → /dev/i2c-0 → Linux i2c-dev/控制器驱动
 *           → 板上 I2C 总线 → 地址为 0x1e 的 AP3216C。
 * /dev/i2c-0 表示总线，不是 AP3216C 专用设备节点。
 * 本程序负责芯片寄存器协议，内核负责实际驱动 I2C 控制器收发信号。
 *
 * 在学习工程根目录运行：
 *   ./scripts/sensor-demos.sh run als --count 5 --interval-ms 500
 *   ./scripts/sensor-demos.sh run proximity --count 0
 * count=0 表示持续采集，Ctrl+C 请求退出；默认读取 5 次，间隔 500 ms。
 * 输出为原始计数，不能直接解释为 lux（照度）或 cm（距离）。
 */

/* 在系统头文件之前声明所需的 POSIX 接口版本，供头文件开放相关声明。 */
#define _POSIX_C_SOURCE 200809L
/* 本目录公共代码：stdio/errno/string/unistd 等头文件，以及
 * options() 参数解析、pause_ms() 等待、stopped 退出标志。
 * 注意：它不仅是函数声明，也直接定义了这些公共辅助函数。
 */
#include "common.h"
#include <fcntl.h>       /* open()，以及 O_RDWR、O_CLOEXEC。 */
#include <stdint.h>      /* uint8_t：恰好 8 位的无符号整数，即一个字节。 */
#include <sys/file.h>    /* flock() 文件锁。 */
#include <sys/ioctl.h>   /* ioctl()：向驱动发送控制请求。 */
#include <linux/i2c.h>   /* struct i2c_msg、I2C_M_RD 等总线消息定义。 */
#include <linux/i2c-dev.h> /* I2C_RDWR、I2C_FUNCS、I2C_SLAVE 等请求编号。 */
/*
 * 读取一个寄存器，成功返回 0，失败返回 -1，并通过 errno 说明原因。
 * fd：已打开的总线文件描述符；reg：要读的寄存器编号。
 * value：接收结果的地址。uint8_t * 表示“指向一个字节的指针”。
 * 例如 read_reg(fd, 0x0a, &b[0]) 会把读到的字节写进 b[0]。
 * static 限制函数名只在当前 .c 文件中使用。
 *
 * 每个通道的数据分散在低/高两个寄存器。本例先读低字节，
 * 让芯片锁存对应高字节，然后再读高字节，避免这两个字节跨次更新。
 */
static int read_reg(int fd, uint8_t reg, uint8_t *value) {
    /* 两条消息组成一次组合传输：
     * ① 写一个字节：告诉芯片“我要读哪个寄存器”。
     * ② 再读一个字节：接收这个寄存器的内容。
     * 典型总线过程：START → 地址+写 → reg → repeated START
     *              → 地址+读 → 一个数据字节 → STOP。
     * .成员名=值 是 C 的指定成员初始化；未指定的成员自动为 0。
     */
    struct i2c_msg msgs[2] = {
        /* flags 默认 0，表示写；&reg 取得局部变量 reg 的地址。
         * addr 是 7 位设备地址；它和寄存器编号 reg 是两回事。
         */
        {.addr=0x1e, .len=1, .buf=&reg},
        /* I2C_M_RD 表示读；value 已经是地址，不需要再写 &value。 */
        {.addr=0x1e, .flags=I2C_M_RD, .len=1, .buf=value}
    };
    /* msgs 数组在这里作为首元素地址传入；nmsgs 是消息条数。
     * 内核根据 data 找到两条消息和它们的收发缓冲区。
     */
    struct i2c_rdwr_ioctl_data data = {.msgs=msgs, .nmsgs=2};
    /* rc 保存 ioctl 的返回值，不是新的文件描述符。 */
    int rc;
    /* do...while 至少执行一次；如果调用被信号打断（EINTR），重试。
     * && 表示两个条件都成立。其它错误不在这里无限重试。
     * I2C_RDWR 成功时返回完成的消息条数，此处必须是 2。
     */
    do { rc = ioctl(fd, I2C_RDWR, &data); } while (rc < 0 && errno == EINTR);
    if (rc == 2) return 0; /* 两条消息都完成，对调用者报告成功。 */
    /* 非负但不足两条也是失败，主动设置 EIO（输入/输出错误）。
     * 如果 rc 为负，保留驱动设置的 errno，供 perror() 输出。
     */
    if (rc >= 0) errno = EIO;
    return -1;
}
/* 写系统配置寄存器 0x00；成功返回 0，失败返回 -1。
 * 与 read_reg() 不同，这里用普通 write()，设备地址来自 main()
 * 中的 I2C_SLAVE 设置；write() 不会自动知道我们要操作哪个寄存器。
 */
static int write_mode(int fd, uint8_t mode) {
    /* 一次发送两个字节：[寄存器编号 0x00, 要写入的模式值]。
     * sizeof(bytes) 为 2；ssize_t 能表示字节数，也能表示失败的 -1。
     */
    uint8_t bytes[2] = {0, mode}; ssize_t n;
    /* 只有“被信号打断”才重试；写入完成前 bytes 的内存一直有效。 */
    do { n = write(fd, bytes, sizeof(bytes)); } while (n < 0 && errno == EINTR);
    if (n == 2) return 0; /* 两个字节全部发送成功。 */
    if (n >= 0) errno = EIO; /* 短写也视为失败。 */
    return -1;
}
/* 程序入口。argc 是命令行参数数量，argv 是参数字符串数组。
 * main 最终返回 0 表示成功；本例用 1 表示运行失败，2 表示参数错误。
 */
int main(int argc, char **argv) {
    /* 第一步：解析参数。
     * count 是采集次数，interval 是间隔毫秒；由 options() 写入默认值。
     * sensor 指向通道名称字符串，初始 all 表示显示全部三个通道。
     * const char * 表示不能通过该指针修改字符串里的字符。
     */
    long count, interval; const char *sensor = "all";
    /* & 把变量地址传给 options，让它能修改 main 里的变量。
     * options 还注册停止信号处理，并把标准输出设为按行刷新。
     * Ctrl+C 时信号处理函数把 common.h 的 stopped 置为 1。
     */
    options(argc, argv, &count, &interval, &sensor);
    /* strcmp(a,b) 在两个字符串相等时返回 0；!0 为 1。
     * || 是“或者”，因此 all 或 als 都会让 als 为真。
     * 三个变量控制输出哪些字段，本程序仍会开启并读取全部通道。
     */
    int als = !strcmp(sensor,"all") || !strcmp(sensor,"als");
    int ir = !strcmp(sensor,"all") || !strcmp(sensor,"ir");
    int ps = !strcmp(sensor,"all") || !strcmp(sensor,"proximity");
    /* 三种通道都没选中，说明名称不合法；stderr 是错误输出流。 */
    if (!als && !ir && !ps) { fprintf(stderr,"sensor: all/als/ir/proximity\n"); return 2; }
    /* 第二步：打开第 0 条 I2C 总线。
     * O_RDWR 允许读和写；| 是按位或，用于组合选项。
     * O_CLOEXEC 让该描述符在 exec 执行新程序时自动关闭。
     * open 成功返回非负 fd；失败返回 -1。它此时还没选择芯片地址。
     */
    int fd = open("/dev/i2c-0", O_RDWR | O_CLOEXEC);
    if (fd < 0) { perror("/dev/i2c-0"); return 1; }
    /* 先假定失败，只有正常走完循环才把 result 改为 0。
     * old_mode 保存原配置；saved 标记是否需要在退出时尝试恢复。
     */
    int result = 1, saved = 0; uint8_t old_mode = 0;
    /* 第三步：尝试取得协作锁。LOCK_EX=独占，LOCK_NB=不等待。
     * 只有同样遵守 flock 的进程才互斥；这不会锁住所有硬件访问，
     * 也不能阻止不使用该锁的程序/内核驱动操作芯片。
     * goto done 跳到统一清理处，避免错误分支忘记关闭 fd。
     */
    if (flock(fd, LOCK_EX | LOCK_NB) < 0) { perror("I2C busy (stop other collectors)"); goto done; }
    /* 第四步：查询总线适配器能力。驱动将能力位写入 funcs。
     * I2C_FUNC_I2C 这个位为 1，才支持本例需要的原生 I2C 组合传输。
     * || 有短路行为：查询失败时，不会再读取未初始化的 funcs。
     */
    unsigned long funcs;
    if (ioctl(fd, I2C_FUNCS, &funcs) < 0 || !(funcs & I2C_FUNC_I2C)) {
        fprintf(stderr,"Adapter must support I2C combined transactions\n"); goto done;
    }
    /* 第五步：给普通 read/write 设置目标设备地址 0x1e，
     * 然后读寄存器 0x00 保存旧模式。read_reg 的 I2C_RDWR 消息
     * 还会独立携带地址，不能认为所有 ioctl 都使用 I2C_SLAVE 的地址。
     * 任一步失败，都不继续开启测量。perror 会打印 errno 的文字说明。
     */
    if (ioctl(fd, I2C_SLAVE, 0x1e) < 0 || read_reg(fd, 0, &old_mode) < 0) {
        perror("AP3216C setup"); goto done;
    }
    /* &7（即 &0x07）只取最低三个模式位。
     * 本例接受 0..3 的掉电/连续测量模式；遇到复位或单次模式则退出，
     * 避免贸然打断正在进行的操作。
     */
    if ((old_mode & 7) > 3) { fprintf(stderr,"Chip is in reset/one-shot mode; try later\n"); goto done; }
    saved = 1; /* 从现在起，即使后面失败，也尝试写回原配置。 */
    /* 第六步：开启 ALS 和 PS/IR 连续测量。
     * 0xf8 的二进制是 11111000：&0xf8 清除低三位，保留高五位。
     * 再 |3（00000011）把低三位设成模式 3。
     * 不执行芯片复位，也不改动其它校准/阈值寄存器。
     */
    if (write_mode(fd, (old_mode & 0xf8) | 3) < 0) { perror("enable AP3216C"); goto done; }
    fprintf(stderr,"AP3216C /dev/i2c-0 @0x1e; raw counts, NOT lux or cm. Ctrl+C stops.\n");
    pause_ms(200); /* 给芯片留出开始转换的时间；单位为毫秒。 */
    /* 第七步：循环采样。n 从 0 开始，输出时用 n+1。
     * !stopped：尚未收到退出请求；!count：count 为 0，即不限次数。
     * ++n 是每轮结束后加 1。stopped 在每轮开始检查，不会强行中断
     * 已经执行中的 I2C 操作；pause_ms 遇到停止请求会提前结束等待。
     */
    for (long n = 0; !stopped && (!count || n < count); ++n) {
        /* 连读 0x0a..0x0f，数组保存六个原始字节：
         * b[0] 0x0a IR低位/状态     b[1] 0x0b IR高位
         * b[2] 0x0c ALS低8位        b[3] 0x0d ALS高8位
         * b[4] 0x0e PS低位/状态     b[5] 0x0f PS高位/状态
         * 此处不是一次读取 6 字节，而是调用 6 次 read_reg()。
         * 全部成功才使用数组，失败时不会拿未读取的内容计算。
         */
        uint8_t b[6];
        /* &b[i] 是第 i 个元素的地址，供 read_reg 写入结果。
         * (uint8_t) 是显式类型转换；0x0a+i 是本次寄存器编号。
         */
        for (int i = 0; i < 6; ++i) if (read_reg(fd, (uint8_t)(0x0a+i), &b[i]) < 0) {
            perror("read AP3216C"); goto done;
        }
        /* 第八步：检查有效性标志。
         * &0x80 提取 bit7；!(...) 把“无效位为 0”转成真（1）。
         * PS 还要检查两个 PS 字节的 bit6，并要求 IR 有效。
         * valid=false 不表示传感值是 0，而表示本次值不应使用。
         */
        int ir_valid = !(b[0] & 0x80);
        int ps_valid = ir_valid && !(b[4] & 0x40) && !(b[5] & 0x40);
        /* 第九步：分段输出一行 JSON；\" 在 C 字符串里代表双引号。
         * %ld 输出 long，%u 输出 unsigned，%s 输出字符串。
         * 例如：{"sample":1,"als_raw":148,...}。
         */
        printf("{\"sample\":%ld", n+1);
        /* ALS = 高字节左移 8 位，再与低字节按位或，组合为 16 位数。
         * 例如高字节 0x01、低字节 0x02，结果是 0x0102 = 258。
         * (unsigned) 先转成无符号整数，再做位运算。
         */
        if (als) printf(",\"als_raw\":%u", ((unsigned)b[3]<<8)|b[2]);
        /* IR 是 10 位数据：b[1] 提供高 8 位，b[0]&3 提供低 2 位。
         * <<2 把高 8 位移到正确位置；| 把两部分拼起来。
         * 条件 ? A : B 在条件为真时选 A，否则选 B。
         * JSON 中 true/false/null 是字面量，因此不加双引号。
         */
        if (ir) {
            printf(",\"ir_valid\":%s,\"ir_raw\":", ir_valid ? "true":"false");
            if (ir_valid) printf("%u", ((unsigned)b[1]<<2)|(b[0]&3)); else printf("null");
        }
        /* PS 是 10 位数据：b[5]&0x3f 提取高 6 位，左移 4 位；
         * b[4]&15（即 &0x0f）提取低 4 位，二者按位或组合。
         * 掩码会剔除状态位，避免误当成测量值。
         */
        if (ps) {
            printf(",\"proximity_valid\":%s,\"proximity_raw\":", ps_valid ? "true":"false");
            if (ps_valid) printf("%u", ((unsigned)(b[5]&0x3f)<<4)|(b[4]&15)); else printf("null");
            /* bit7 是芯片按配置阈值产生的物体判断标志。
             * 本例原样输出这个位；PS 无效时，不能单凭它下判断。
             */
            printf(",\"object_flag\":%s", (b[5]&0x80) ? "true":"false");
        }
        puts("}"); /* 闭合 JSON，并自动追加换行，完成一个样本。 */
        /* 持续模式或后面还有样本才等待；最后一轮不额外等待。
         * 这是两轮之间的等待时间，总周期还包括读取和打印耗时。
         * 缩短 interval 不保证芯片来得及产生新数据。
         */
        if (!count || n+1 < count) pause_ms(interval);
    }
    result = 0; /* 按次数结束，或收到停止请求后退出循环，视为正常结束。 */
/* 第十步：统一清理。正常执行也会顺序来到此处。
 * done 是标签，不是函数；前面的 goto done 会跳到这里。
 * saved=1 才恢复，防止尚未读到旧模式就把默认的 0 写回芯片。
 * 恢复/关闭失败会将最终结果置为 1；close 也会释放持有的文件锁。
 * 这是正常控制流的清理；断电或 SIGKILL 等强制终止无法保证恢复。
 */
done:
    if (saved && write_mode(fd, old_mode) < 0) { perror("restore AP3216C mode"); result = 1; }
    if (close(fd) < 0) { perror("close I2C"); result = 1; }
    return result;
}
