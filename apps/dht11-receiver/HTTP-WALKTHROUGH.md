# 从串口数据到本地HTTP：C后台逐部分导读

## 先看运行关系

```text
ESP32 → USB串口 → Linux串口驱动
                         ↓ read()
                serial.c 收字节、按换行组帧
                         ↓ sample_ingest()
                sample.c 校验、更新最新采样
                         ↑ sample_json()
Qt → GET /data → http.c 返回HTTP响应和JSON
```

四个`.c`文件编译成一个`collector`程序，不是四个进程。
Qt是另一个进程。Qt仍访问`http://127.0.0.1:8088/data`，界面不需要改变消息字段。
原来的Python采集程序不与C后台同时运行，避免争用串口和8088端口。

## 1. 为什么按这样拆分

| 文件 | 单一职责 | 对应你熟悉的前端概念 |
| --- | --- | --- |
| `main.c` | 创建模块、安装退出处理、运行事件循环 | 应用启动入口 |
| `serial.c / serial.h` | 配置串口、读字节、组帧、断线后每秒重试 | 外部数据源适配器 |
| `sample.c / sample.h` | 校验消息、保存最新数据、判断超时、生成数据快照 | 状态管理与数据模型 |
| `http.c / http.h` | 接收GET请求、返回JSON和HTTP状态码 | 接口层 |
| `service.sh` | 在Linux板手动启动、停止、查询后台进程 | 进程运行管理 |
| `scripts/build-dht11-http.sh` | 编译依赖库及两种架构的程序 | 构建工具 |

`.h`声明“其他模块可以调用什么”，`.c`实现“具体怎么做”。
HTTP模块不直接打开串口，串口模块不接触HTTP请求，Qt不直接操作后台内存。
sample是两个模块共同使用的数据边界，因此HTTP请求频率不决定传感器采样频率。

工业项目的关键不是文件多，而是硬件、状态、接口、生命周期的边界清楚。
这个项目不需要先建立插件系统、通用驱动框架或为每个函数创建抽象接口。

## 2. 最新数据放在哪里：sample.h

```c
struct sample_store {
    int connected, wrong_port, present, ok;
    uint32_t sequence, uptime_ms;
    double temperature, humidity, received_at;
    unsigned long long good, bad;
};
```

- `struct sample_store`定义一份数据的布局，类似包含多个字段的对象。
- `connected`表示串口是否连接；`wrong_port`表示是否误插另一个USB-C口。
- `present`表示本次连接是否已经收到有效消息；`ok`表示最近一次采样是否成功。
- `sequence / uptime_ms`来自ESP32，用于去重和观察采样更新。
- `temperature / humidity`是最近采样值，失败时不会作为有效值返回。
- `received_at`记录Linux收到消息的单调计时时间，用于判断超过6秒未更新。
- `good / bad`统计已接受消息中的成功/读取失败次数，不统计乱码。

只保留一条采样，后来的覆盖前面的。没有数据库，也没有自动保存全部历史数据。
`collector.log`中的打印日志用于调试，不等同于设计好的历史数据库。

头文件的三个函数就是这个模块的接口：

```c
void sample_set_link(struct sample_store *store, int connected, int wrong_port);
int sample_ingest(struct sample_store *store, const char *line);
int sample_json(const struct sample_store *store, char *output, size_t capacity);
```

第一行更新连接状态，断开时清除“有最新消息”的标志。
第二行接收一整行ESP32消息，校验、去重，成功时更新store。
第三行读取当前状态，生成JSON文本，返回字节数；缓冲区不足时返回-1。
`*store`是结构体指针，允许函数访问同一份数据；`const`表示这个函数只读。

## 3. 程序从main.c开始

参数是串口路径和HTTP端口，默认`/dev/ttyACM0`、`8088`。端口会检查是否在1～65535。

```c
struct sample_store latest = {0};
struct event_base *base = event_base_new();
```

第一行真正创建一份最新数据，所有字段初始化为0。
第二行创建Libevent的事件循环，理解为等待“串口可读、HTTP请求、重连计时、退出信号”的调度器。

```c
struct evhttp *server = http_start(base, &latest, (unsigned short)port);
```

创建HTTP服务，绑定本机端口，并传入同一份latest的地址。
端口已被占用时启动失败，避免在错误服务上继续运行。

```c
serial_start(&serial, base, &latest, device);
```

启动串口模块；它也持有latest的地址。串口暂时不存在时HTTP仍可启动并报告offline，串口模块每秒尝试重连。

```c
event_base_dispatch(base);
```

进入事件循环。之前的代码完成初始化，这一行开始持续处理事件。
串口有数据就调用接收回调，有HTTP请求就调用应答回调。
这类似前端事件循环，不是两个线程：回调依次执行，所以共享latest暂时不需要互斥锁。
回调里不能加入长时间sleep、耗时计算或同步数据库写入，否则会拖慢其他事件。

退出信号回调调用`event_base_loopbreak()`，dispatch返回后依次释放串口、HTTP服务、信号事件和base。
程序忽略SIGPIPE，避免HTTP客户端提前断开时把后台意外终止。

## 4. 串口怎么持续接收：serial.c

`try_connect()`复用了上一课的open、flock、termios、115200、DTR/RTS配置。
新增的核心是注册可读事件：

```c
reader->input = event_new(reader->base, fd, EV_READ | EV_PERSIST, receive_bytes, reader);
event_add(reader->input, NULL);
```

- `fd`就是打开的串口编号。
- `EV_READ`表示关注可读事件；`EV_PERSIST`表示处理后继续监听。
- `receive_bytes`是有事件时调用的函数，而不是在这里立即调用。
- 最后的reader会原样传入回调，方便找到组帧缓冲区和数据状态。
- `event_add`把监听加入事件循环。

接收回调的第一项实质工作：

```c
ssize_t count = read(fd, chunk, sizeof(chunk));
```

读取最多256字节，然后逐个字符检查。遇到换行就补`\0`，得到一条完整的C字符串：

```c
sample_ingest(reader->store, reader->line);
```

这时只把消息交给数据模块，不直接发送HTTP。没有Qt请求也会照常更新数据。
半条消息保留在reader里等下次read，多条消息则逐条处理。
超过512字节或含NUL的消息会一直丢弃到换行；接受LF或CRLF。

read返回断开/错误时，释放可读事件、恢复配置、关闭串口、清除最新采样可用状态。
另一个1秒周期事件调用try_connect，重新连接后从waiting开始等待新消息。
通过sysfs检查误插的原生USB通道303a:1001时返回wrong_port，不把相同tty名字当作通道正确。

## 5. 收到消息后保存什么：sample.c

解析部分沿用前一课的固定格式扫描。它要求与当前ESP32固件的字段顺序和空格布局一致，
不支持任意重排字段的JSON；协议扩展时应换用通用JSON解析库。
计数器、小数范围、有限数和尾部内容均检查；相同序号与运行时间的重复帧不更新接收时间。

核心保存代码：

```c
store->sequence = sequence;
store->uptime_ms = uptime;
store->ok = ok;
store->temperature = temperature;
store->humidity = humidity;
store->received_at = monotonic_seconds();
store->present = 1;
```

每一行都是把新消息中的一个字段，写进这份长期存在的结构体。
`store->字段`可以读作“store所指向对象的这个字段”。
`received_at`取本机单调时间，不受修改系统日期的影响。
`present = 1`标记当前连接已经有一条通过格式校验的采样，是否读取成功由ok决定。

生成JSON时先根据优先级决定状态：

```text
wrong_port → offline → waiting → stale（超过6秒）→ ok或sensor_error
```

只有ok状态返回温湿度数字，其他状态返回null。这样不会在断线、失败时继续显示上一次温度。
`snprintf`把状态和数值写成JSON，检查输出长度，避免缓冲区溢出。

## 6. HTTP服务如何建立：http.c的http_start

```c
struct evhttp *server = evhttp_new(base);
```

在事件循环上创建HTTP服务对象。库负责TCP连接、HTTP报文解析和异步发送。

```c
evhttp_set_timeout(server, 3);
evhttp_set_max_headers_size(server, 4096);
evhttp_set_max_body_size(server, 1024);
```

依次设置连接读写超时、请求头大小上限和请求体大小上限，避免无限等待或无界缓冲。

```c
evhttp_set_allowed_methods(server, EVHTTP_REQ_GET);
```

当前只提供读取接口，允许GET，其他方法由库拒绝。

```c
evhttp_set_gencb(server, answer_request, store);
```

有请求时调用answer_request，并把store传给它。注意传的是数据对象地址，不是复制全部历史数据。

```c
evhttp_bind_socket(server, "127.0.0.1", port);
```

监听Linux板自己的回环地址和端口，不对其他设备开放。这一步在库内部完成socket、bind、listen。
默认地址是`http://127.0.0.1:8088`；/data是稍后检查的请求路径。

## 7. Qt请求到来后：http.c的answer_request

```c
const struct sample_store *store = argument;
```

取回初始化时传入的最新数据地址，只读取，不触发新测量。

```c
if (strcmp(evhttp_request_get_uri(request), "/data") != 0) {
    evhttp_send_error(request, HTTP_NOTFOUND, "Not Found");
    return;
}
```

取出路径，使用strcmp比较；路径不等于/data就返回404。当前接口不支持查询参数或/history。

```c
char json[512];
int length = sample_json(store, json, sizeof(json));
struct evbuffer *body = evbuffer_new();
```

第一行准备JSON字符数组；第二行将当前快照写进去；第三行创建库管理的HTTP响应内容缓冲区。
生成失败或内存分配失败会返回500。

```c
evhttp_add_header(headers, "Content-Type", "application/json; charset=utf-8");
evhttp_add_header(headers, "Cache-Control", "no-store");
evhttp_add_header(headers, "Connection", "close");
evbuffer_add(body, json, (size_t)length);
```

依次说明响应是JSON、不要缓存、完成后关闭连接，最后把JSON复制进响应缓冲区。
源码会检查每项操作的返回值；库负责HTTP报文长度和发送细节。

```c
evhttp_send_reply(request, HTTP_OK, "OK", body);
evbuffer_free(body);
```

第一行提交200响应和内容，库负责异步发送；第二行释放我们创建的临时缓冲区，
send_reply已将内容加入连接的输出缓冲区。

返回示例仅表示数据格式，具体数值取决于实时采样：

```json
{"state":"ok","temperature_c":24.8,"humidity_pct":49.4,"seq":187,"sample_age_s":0.3,"good":5,"bad":0}
```

## 8. 编译、部署、观察

在Mac终端输入：

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
limactl shell --workdir /Users/yang/Veo-FE/embedded-dev/linux-software embedded-dev bash scripts/build-dht11-http.sh
```

脚本在Ubuntu虚拟机中编译固定版本Libevent 2.1.13，并校验下载包SHA256。
生成Ubuntu测试用collector-host和板子运行的ARM32静态链接collector。
Libevent源码、许可证和构建日志保留在build/libevent，不混入业务源码。
静态glibc链接会对库中DNS解析入口给出链接器提示；当前接口只绑定数值回环地址，需以实际板端验证为准。

首次切换前停止旧演示和Python采集，再部署：

```sh
adb -s 100ask_IMX6ULL shell 'if [ -f /root/dht11-dashboard/run.pid ]; then kill -TERM "$(cat /root/dht11-dashboard/run.pid)"; fi; mkdir -p /root/dht11-receiver'
adb -s 100ask_IMX6ULL push build/dht11-receiver/collector /root/dht11-receiver/collector
adb -s 100ask_IMX6ULL push apps/dht11-receiver/service.sh /root/dht11-receiver/service.sh
adb -s 100ask_IMX6ULL shell 'chmod +x /root/dht11-receiver/collector /root/dht11-receiver/service.sh; /root/dht11-receiver/service.sh start'
adb -s 100ask_IMX6ULL shell 'curl -i http://127.0.0.1:8088/data'
```

adb命令在Mac输入，引号内的命令在Linux主板执行；curl的127.0.0.1指Linux板自己。
更新后台程序前，先执行service.sh stop，确认已停止，再覆盖collector文件。

更新界面启动脚本并启动：

```sh
adb -s 100ask_IMX6ULL push apps/dht11-dashboard/run.sh /root/dht11-dashboard/run.sh
adb -s 100ask_IMX6ULL shell 'start-stop-daemon -S -b -m -p /root/dht11-dashboard/launcher.pid -x /bin/sh -- /root/dht11-dashboard/run.sh'
```

新版run.sh默认启动或复用C后台，不再启动Python采集。原QML每秒请求/data的代码保持不变。
关闭界面不会停止C后台。手动停止后台：

```sh
adb -s 100ask_IMX6ULL shell '/root/dht11-receiver/service.sh stop'
```

Python旧版仍保留，回退前先停止C后台和现有界面，再以DHT11_BACKEND=python启动run.sh。
这轮没有设置系统开机自启；service.sh仅管理手动启动的进程。

## 9. 如何积累嵌入式架构经验

用一个具体故障推动一次设计，而不是先背一套目录结构：

| 实验 | 看什么 | 对架构的影响 |
| --- | --- | --- |
| 关闭、重新打开界面 | 后台是否继续采集、计数是否继续增长 | 后台与界面独立生命周期 |
| 暂停ESP32上报 | 超过6秒后是否隐藏旧温度 | 数据新鲜度属于状态模块 |
| 串口断开、重新出现 | HTTP仍能回答状态，串口能否恢复 | 连接状态与请求处理分离 |
| 多个客户端同时查询 | 是否影响采样 | 短回调、非阻塞网络处理 |
| 传感器读取失败 | 是否误显示0℃或旧值 | 明确错误帧和状态定义 |

本次用一进程一事件循环。以后增加数据库时，SQLite读写放进持久化模块，避免耗时同步写入卡住事件循环；
增加电机控制时，再增加命令/状态模块，并让MCU负责限位和运行超时等保护。
实际产品还需要按目标环境做进程守护、供电/掉电策略和长期运行验证。
当前模块边界可作为产品演进基础，不代表已经完成工业可靠性认证。

## 10. 测试与资料

```sh
limactl shell --workdir /Users/yang/Veo-FE/embedded-dev/linux-software embedded-dev python3 tests/dht11-http-test.py
```

该测试运行真实C后台，通过伪终端和HTTP验证：分段/合并/CRLF、非法和重复数据、超长/NUL恢复、
错误状态、超过6秒、断线重连、并发请求、慢请求不阻塞串口、退出恢复串口配置。
实板验证与截图记录位于build/dht11-receiver。

2026-11-22实际验证结果：

- `http-live.json`记录连续4次正常HTTP查询，seq1794～1797递增，温湿度来自真实DHT11。
- `lifecycle.json`记录界面关闭、重开时后台进程保持26793，成功计数26→28→29。
- `screen.png`截图显示24.5℃、53.3%RH，seq1814，有效35次、失败0次。
- 上述故障测试使用伪终端模拟；实板验证没有要求用户拔插传感器。

Libevent HTTP官方说明：https://libevent.org/libevent-book/Ref10_http_server.html
Libevent版本与下载：https://libevent.org/
