# 从一条温湿度数据读懂整个项目

先按数据走过的顺序学习，每次只看一个环节。
本目录的精简ESP32例子可以配合现有Linux采集程序和Qt界面。
2026-11-22已实际编译、烧录学习版，并验证连续4条真实温湿度采样。
逐条操作命令见[编译和烧录实操](FLASHING.md)。单独执行compile不会自动烧录。
学习版不处理PING/PONG；需要双向命令时使用apps/esp32-link中的运行版源码。

## 先找到三个程序

| 程序 | 在哪里运行 | 做什么 |
| --- | --- | --- |
| `apps/esp32-link/esp32_link/esp32_link.ino` | ESP32 | 读取DHT11，发送文本 |
| `apps/dht11-dashboard/collector.py` | Linux主板 | 从串口接收文本，解析、保存最新数据 |
| `apps/dht11-dashboard/main.qml` | Linux主板的Qt运行环境 | 取到数据，显示成数字和状态 |

物理通道与程序中的变量不是一回事：

```text
DHT11
  → DATA线，接ESP32 IO10
ESP32程序：得到两个float变量
  → Serial0.printf：把变量变成JSON文本和字节
板载USB转串口芯片
  → USB数据线
Linux的 /dev/ttyACM0
  → collector.py：读取字节、拼成一行、解析JSON
Python中保存的最新数据
  → Linux本机HTTP，127.0.0.1:8088/data
Qt中的 reading 对象
  → Text 的 text 属性
屏幕上的温湿度数字
```

ESP32和Linux不共享变量。Python里的temperature_c来自接收到的文本，
不是直接访问ESP32里的temperature变量。

## 第一课：ESP32从哪里开始运行

先打开 `01_esp32/01_esp32.ino`。它保留运行版的数据格式，可配合现有主板程序。
Arduino框架会先调用一次 `setup()`，然后反复调用 `loop()`。
不是Linux调用这些函数；ESP32上电后自己运行已经烧录的程序。

先只理解这四行：

```cpp
DHT sensor(10, DHT11);
Serial0.begin(115200);
sensor.begin();
float humidity = sensor.readHumidity(true);
```

1. `DHT.h`提供DHT通信库，库负责引脚电平、时序和校验。
2. `sensor(10, DHT11)`告诉库：型号是DHT11，DATA接IO10。
3. `Serial0.begin(115200)`准备UART0，数据由板载转串口芯片送往USB。
4. `sensor.begin()`准备传感器接口；读取函数随后得到数值。

`readHumidity(true)`执行一次新读取，随后`readTemperature()`取得同一帧的温度。
如果读取失败，返回NaN；`isnan()`用来判断这种失败，不把失败当成0°C。

学习版的`delay(2000)`方便先理解循环。运行版使用`millis()`判断2秒是否到达，
在等待采样的时间里仍能处理PING等串口命令。

编译学习版（只生成文件，不烧录）：

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=disabled,CDCOnBoot=default --output-dir build/dht11-learning examples/dht11-learning/01_esp32
```

## 第二课：数值怎样变成发出去的一条消息

假设读取结果是27.4和43.3，发送的文本可能是：

```json
{"type":"dht11","seq":1,"uptime_ms":2040,"ok":true,"temperature_c":27.4,"humidity_pct":43.3}
```

- `type`：说明这是DHT11数据。
- `seq`：第几次采样，便于确认数据在更新。
- `uptime_ms`：ESP32启动后经过的毫秒数。
- `ok`：这次采样是否成功。
- 后两个字段：温度和相对湿度。

`printf()`把格式字符串和变量组合起来：`%.1f`输出一位小数，`%lu`输出unsigned long。
C++字符串里的`\"`表示一个双引号，发出去时只是`"`。
末尾的`\n`发送换行，约定“一行是一条消息”。

USB/串口传输并不保证一次read就是一条完整消息：一条消息可能拆成几次读取，
几条消息也可能一起到达，所以Linux程序要先拼接、再按换行分开。

## 第三课：Linux怎样得到这条消息

打开 `apps/dht11-dashboard/collector.py`，先按这些位置阅读：

1. `main()`：建立共享数据对象、启动串口采集线程、本机HTTP服务。
2. `collect()`中的`os.open(...)`：打开主板的串口设备文件。
3. `termios`那一段：配置115200、8位数据和原始字节读取。
4. `os.read(fd, 512)`：从串口拿到一段字节。
5. `pending += chunk`及按`\n`分割：拼出完整消息。
6. `readings.ingest(line)`：解析并保存这条消息。

把复杂代码先缩成下面这个阅读顺序；这段是流程摘要，不是可单独运行的程序：

```python
chunk = os.read(fd, 512)       # 收到一部分字节
pending += chunk              # 先收集起来
line, pending = pending.split(b"\n", 1)  # 得到完整一行
frame = json.loads(line)      # JSON文本变成Python字典
temperature = frame["temperature_c"]
```

实际代码会先检查有没有换行、是否是成功采样、数值是否有效，
也会处理断线、过长消息、错误USB口。这些保护不改变上述数据流。

`Readings.snapshot()`提供可显示状态：正常时给出数值；失败、断线或超过6秒没上报时，
给出相应状态，温湿度返回None，转换成JSON后就是null。

## 第四课：Qt怎样把字典里的数据变成屏幕数字

Python和Qt界面是Linux上的两个程序。这里用本机HTTP传递最新结果，
不是ESP32使用HTTP，也不是到互联网上请求数据。

Python的`Handler.do_GET()`收到`/data`请求后：

```python
body = json.dumps(readings.snapshot()).encode()
self.wfile.write(body)
```

Qt的`main.qml`中，按这个顺序阅读：

1. `property var reading`：界面保存最近一次取到的数据。
2. `refresh()`：请求本机`/data`。
3. `reading = JSON.parse(xhr.responseText)`：响应文本变成界面对象。
4. 温湿度卡片中`Text`的`text:`：从reading取出数字。
5. `Timer`：每1秒调用一次refresh。

屏幕温度显示的核心可以理解为：

```qml
Text {
    text: Number(root.reading.temperature_c).toFixed(1)
}
```

QML属性绑定会在reading变化后重新计算text，不需要手动画每一个数字。
当前运行版还判断state；只有state为ok才显示数值，其他状态显示“—”。
ESP32每2秒测一次、界面每1秒取一次，界面取数据更频繁不代表传感器测得更快。

## 最后再看启动脚本

`apps/dht11-dashboard/run.sh`在Linux上启动collector.py和qmlscene main.qml，
并处理退出时的清理。它不把ESP32源码实时送过去执行；副板固件已经提前烧录。

学习顺序：先读懂ESP32的setup和loop，再看发送文本，然后读Linux的接收解析，
最后看QML的数据绑定。线程、锁、USB识别、自动重连留到主线理解后再逐项展开。
