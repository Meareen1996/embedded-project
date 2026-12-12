# Linux上的C语言DHT11接收程序

新增版本：`main.c + serial.c + sample.c + http.c`组成带本地HTTP服务的C后台，
逐部分讲解、编译、部署与工业项目的组织思路见[HTTP版本导读](HTTP-WALKTHROUGH.md)。
下面保留第一课单文件`receiver.c`的原始讲解；它仍可单独编译运行，不与新版本一起链接。

源码：`receiver.c`。程序在Linux主板上运行，ESP32固件不改动。
本次重写的是串口接收部分：打开串口、读取、按换行组帧、解析并打印。
它是独立的终端程序，不提供原Python程序的HTTP服务，也不启动图形界面。

2026-11-22已在100ask i.MX6ULL板验证，连续接收seq187～191五条真实采样，间隔约2025毫秒。
温度24.7～24.8℃、相对湿度49.4～50.1%，只是本次实测值。
日志：`build/dht11-receiver/live.log`。测试后已恢复原来的演示。

## 编译和运行

在Mac终端、项目根目录执行，复用现有embedded-dev Ubuntu虚拟机交叉编译器：

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
mkdir -p build/dht11-receiver
limactl shell --workdir /Users/yang/Veo-FE/embedded-dev/linux-software embedded-dev \
  arm-linux-gnueabihf-gcc -std=c11 -Wall -Wextra -Werror -g -static \
  -mcpu=cortex-a7 -mfpu=neon-vfpv4 -mfloat-abi=hard \
  apps/dht11-receiver/receiver.c -o build/dht11-receiver/receiver
```

编译器在Ubuntu虚拟机中执行，生成ARM32 Linux程序。不能用Mac的普通编译器生成的程序直接在板上运行。
`-static`静态链接，减少目标板库版本依赖；`-o`指定输出文件。

现有演示运行时，先停止它以释放串口：

```sh
adb -s 100ask_IMX6ULL shell 'if [ -f /root/dht11-dashboard/run.pid ]; then kill -TERM "$(cat /root/dht11-dashboard/run.pid)"; fi'
adb -s 100ask_IMX6ULL shell 'mkdir -p /root/dht11-receiver'
adb -s 100ask_IMX6ULL push build/dht11-receiver/receiver /root/dht11-receiver/receiver
adb -s 100ask_IMX6ULL shell 'chmod +x /root/dht11-receiver/receiver'
adb -s 100ask_IMX6ULL shell -t '/root/dht11-receiver/receiver /dev/ttyACM0'
```

最后一条持续接收，Ctrl+C结束。所有命令在Mac输入，adb shell引号内的命令在Linux主板执行。
也可以用`timeout 10 /root/dht11-receiver/receiver /dev/ttyACM0`观察10秒，timeout结束状态124属于正常限时退出。
不要同时运行其他串口读取程序；文件锁只能协调同样使用flock的程序。
保持USB转串口接口（1a86:55d3），此学习版不自动判断另一个USB-C接口，也不自动重连；断开后报错退出。

需要恢复原演示时执行：

```sh
adb -s 100ask_IMX6ULL shell 'start-stop-daemon -S -b -m -p /root/dht11-dashboard/launcher.pid -x /bin/sh -- /root/dht11-dashboard/run.sh'
```

## 先理解整体

```text
main()
  → open打开串口
  → termios配置115200、8N1
  → poll等待
  → read读取一批字节
  → 遇到换行，得到完整的一行
  → show_sample解析并打印
  → 继续等待下一批数据
```

源文件中函数写在main前面，是为了让编译器先知道定义，运行入口仍然是main。

## 逐行读main：第71～149行

| 行 | 代码含义 |
| --- | --- |
| 71 | `main`是程序入口；argc是参数数量，argv保存参数字符串。 |
| 73 | 参数最多是“程序名”和一个“串口路径”。 |
| 74 | 参数过多时，向stderr打印用法。 |
| 75 | 返回1，表示运行失败。 |
| 77 | 如果用户传了串口路径就用argv[1]，否则用/dev/ttyACM0；`条件 ? A : B`是条件表达式。 |
| 78 | open打开串口。O_RDWR允许读写，O_NOCTTY不作为控制终端，O_NONBLOCK使用非阻塞方式。fd是系统返回的整数操作编号。 |
| 79 | fd为-1说明打开失败；perror打印原因，然后结束。 |
| 80 | 定义两个串口配置结构体：saved存原配置，settings存新配置。 |
| 81 | flock尝试加协作独占锁；tcgetattr读取原配置。任一个失败就执行下一行。 |
| 82 | 打印错误、关闭串口、返回失败。 |
| 84 | 复制原配置，在副本上修改。 |
| 85 | cfmakeraw关闭回显、行编辑、换行转换等终端处理，使用原始字节模式。 |
| 86 | 清除旧的数据位、校验、双停止位、硬件流控及关闭时挂断标志。`&= ~标志`表示清除对应位。 |
| 87 | 设置8位数据、允许接收、忽略调制解调器控制信号。`\|=`表示设置对应位；组合后为8N1且无硬件流控。 |
| 88 | 输入波特率设为115200。 |
| 89 | 输出波特率设为115200，与ESP32的Serial0.begin(115200)匹配。 |
| 90 | 不额外等待最低字节数或终端读取超时，稍后使用poll等待。 |
| 91 | tcsetattr把settings立即应用到串口，之前只是修改内存中的配置。 |
| 92 | 设置失败则打印错误并释放资源。 |
| 94 | 先假定退出结果为失败，初始化完成后才设为成功。 |
| 95 | 准备DTR和RTS这两个控制信号的标志。 |
| 96 | ioctl清除两条控制信号，避免持续触发本板自动下载电路。ENOTTY仅允许不支持此控制的伪终端用于测试。 |
| 97 | 其他控制错误则跳到cleanup清理。goto这里只用于统一退出清理。 |
| 99 | 清除已积压的输入字节，从后续新数据开始接收；失败则清理退出。 |
| 100 | 定义并清零信号处理配置。 |
| 101 | 指定收到信号后调用stop_receiving函数。 |
| 102 | 初始化处理信号期间额外屏蔽的信号集合。 |
| 103 | 安装Ctrl+C对应的SIGINT和终止请求SIGTERM的处理函数。 |
| 104 | 安装失败则打印原因并清理。 |
| 106 | 标准输出使用行缓冲，每次打印换行后及时输出，便于日志观察。 |
| 107 | 打印已经开始监听的提示。 |
| 108 | chunk保存一次read的最多256字节；line保存一条最多512字节的消息，额外一字节放字符串结束符。 |
| 109 | used记录line中已经保存多少字节，初始为0。 |
| 110 | dropping为1时，丢弃当前异常消息直到换行。 |
| 111 | pollfd告诉poll要监视fd的POLLIN，也就是输入可读事件。 |
| 112 | 初始化完成，先设置退出结果为成功。 |
| 113 | running为1就持续循环。 |
| 114 | 等待一个串口的事件，最多500毫秒。 |
| 115 | 等待被信号中断则回到循环开头，重新检查running。 |
| 116 | 其他等待错误：打印、设置失败、跳出循环。 |
| 117 | ready为0表示这500毫秒没有事件，继续等待。 |
| 118 | 检查错误、挂断或描述符无效事件。 |
| 119 | 检测到串口异常就报错退出，不继续显示旧数值。 |
| 121 | read读取最多sizeof(chunk)，即256字节；返回实际读取的字节数count。一次read不等于一条消息。 |
| 122 | 被信号打断或数据暂时不可用，继续循环。 |
| 123 | 其他读取失败或读到结束，报错退出。 |
| 124 | 从第0个字节开始，逐一处理刚收到的count个字节。 |
| 125 | 取出当前字节，放到ch。 |
| 126 | 如果ch是换行，说明当前一条消息到达末尾。 |
| 127 | 仅处理未被标记为丢弃的消息。 |
| 128 | 如果消息结尾是回车，去掉它；这样也接受CRLF换行。 |
| 129 | 在末尾补C字符串结束符\0。换行是消息边界，\0是本地字符串边界，二者不同。 |
| 130 | 非空消息交给show_sample解析、打印。 |
| 132 | 当前消息结束，已用长度归零。 |
| 133 | 清除丢弃标志，准备接收下一条消息。 |
| 134 | 如果不是换行且不在丢弃状态，就尝试保存字节。 |
| 135 | 消息里出现NUL字节，或已经装满512字节，则当前消息异常。 |
| 136 | 打印丢弃提示。 |
| 137 | 清空当前组帧长度。 |
| 138 | 后续字节一直丢弃，直到遇到换行才恢复。 |
| 140 | 把ch写进line[used]，再将used加1。下一次read时used仍然保留，因此能拼接半条消息。 |
| 145 | cleanup是统一清理位置；循环正常结束也会走到这里。 |
| 146 | 恢复原串口配置；设备拔掉后可能失败，此时打印原因。 |
| 147 | close关闭串口，同时释放持有的文件锁。 |
| 148 | 返回退出状态，0正常、1失败。 |

其余花括号只标记函数、循环和分支的起止范围，空行用于排版。

## 逐行读show_sample：第40～69行

学习版使用sscanf匹配ESP32当前固定格式，不引入额外JSON库。
它要求字段顺序、空格布局与当前固件一致，不是能处理任意JSON的解析器。
若以后更换为字段顺序可变、带嵌套结构的协议，应换用通用JSON库。

| 行 | 代码含义 |
| --- | --- |
| 40 | 注释说明固定协议限制。 |
| 41 | show_sample接收一条以\0结束的字符串；const表示函数不修改这串字符。 |
| 43 | 准备四个字符数组，先保存数字文本；长度包含额外的\0空间。 |
| 44 | 定义转换后的采样序号和ESP32运行毫秒数。 |
| 45 | 定义转换后的温度和湿度，小数用double保存。 |
| 46 | end记录成功匹配完格式时的位置，初始为0。 |
| 47 | sscanf从内存字符串中按格式提取字段，返回成功赋值的字段数量。 |
| 48 | 匹配type、seq、uptime_ms和ok:true；%10[0-9]最多提取10个数字字符，先不直接转换，避免整数溢出。 |
| 49 | 提取温湿度文本，每个最多31字符；最后%n记录匹配结束位置。相邻的C字符串字面量会在编译时拼接。 |
| 50 | 按顺序给出四个字符数组和end的地址。%n本身不计入sscanf返回的字段数量。 |
| 51 | 必须提取4个字段、走到完整格式末尾，并且消息后面没有额外垃圾。 |
| 52 | 将两个计数器文本转为有效无符号32位范围整数。 |
| 53 | 将温度文本转成数字并做范围检查。 |
| 54 | 将湿度文本转成数字并做范围检查。这里的范围是接收端校验范围，不是传感器精度保证范围。 |
| 55 | 打印采样；%lu输出unsigned long，%.1f保留一位小数，%%输出一个百分号。 |
| 56 | 按顺序填入格式中的四个值。 |
| 57 | 处理完成，返回调用处，继续接收。 |
| 59 | 成功帧没被接受，重新准备尝试匹配失败帧。 |
| 60～62 | 匹配固件发出的ok:false及固定DHT_READ_FAILED错误消息，提取序号和运行时间。 |
| 63 | 失败帧必须有两个计数字段、完整匹配且没有尾部垃圾。 |
| 64 | 同样检查两个计数器。 |
| 65 | 打印“传感器读取失败”，不给出伪造的0℃或旧测量值。 |
| 66 | 返回调用处。 |
| 68 | 两种格式都不合格，则打印忽略提示。 |

## 逐行读数字转换和退出函数：第16～38行

| 行 | 代码含义 |
| --- | --- |
| 16 | running是文件内的运行标志；sig_atomic_t适合在信号处理函数中赋值，volatile让主循环检查它的更新。 |
| 18 | 定义收到退出信号时调用的函数。 |
| 20 | 显式说明这里不使用传入的信号编号，避免编译警告。 |
| 21 | 将running设为0，主循环随后结束；不在信号处理函数里做复杂清理。 |
| 24 | parse_counter把text转成整数，通过value指向的变量传回结果，函数本身返回有效或无效。 |
| 26 | end用于接收转换停止的位置。 |
| 27 | 清除之前遗留的错误码。 |
| 28 | strtoul按十进制转换；*value把结果写回调用者传来的变量；&end让函数写回停止位置。 |
| 29 | 要求没有转换错误、完整消耗文本、结果不超过UINT32_MAX；文本由前面的扫描保证至少有一个数字。 |
| 32 | parse_measurement额外接收允许的最小值、最大值。 |
| 34 | 定义转换停止位置。 |
| 35 | 清除错误码。 |
| 36 | strtod把文本转换为double小数，写回调用者的变量。 |
| 37 | 要求没有转换错误、完整消耗文本、结果有限且在范围内。 |

## 逐行读头文件：第1～14行

| 行 | 用途 |
| --- | --- |
| 1 | 打开glibc默认扩展声明，使cfmakeraw、CRTSCTS等可用。 |
| 2 | errno及错误码。 |
| 3 | open和打开选项。 |
| 4 | isfinite检查有限数。 |
| 5 | poll及事件结构。 |
| 6 | 信号处理。 |
| 7 | UINT32_MAX等整数定义。 |
| 8 | printf、fprintf、perror、sscanf。 |
| 9 | strtoul、strtod。 |
| 10 | 字符串相关声明，目前没有额外调用其中的函数。 |
| 11 | flock文件锁。 |
| 12 | ioctl及串口控制请求。 |
| 13 | 串口配置结构和函数。 |
| 14 | read、close等系统接口。 |

## 可重复的串口测试

在Mac输入以下命令，实际测试在Ubuntu虚拟机中执行：

```sh
limactl shell --workdir /Users/yang/Veo-FE/embedded-dev/linux-software embedded-dev \
  gcc -std=c11 -Wall -Wextra -Werror -g apps/dht11-receiver/receiver.c \
  -o build/dht11-receiver/receiver-host
limactl shell --workdir /Users/yang/Veo-FE/embedded-dev/linux-software embedded-dev \
  python3 tests/dht11-receiver-test.py
```

测试用伪终端给实际C程序送入模拟消息，覆盖分段、合并、CRLF、失败帧、非法数值、
超长/二进制消息后的恢复、文件锁冲突、退出恢复配置及设备断开。
这些模拟测试与上述真实板端采样分别记录。
