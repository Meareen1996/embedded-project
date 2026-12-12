# DHT11 → ESP32-S3 → USB串口 → Linux Qt

配套四针 DHT11：3V3、GND、DATA 分别接 ESP32-S3 的3V3、GND、IO10，NC留空。
首次上电前核对模块版本和插座方向；不要按蓝色裸元件的引脚顺序接模块插座。

## 程序分工

- **当前默认后台**：`../dht11-receiver/main.c`、`serial.c`、`sample.c`、`http.c`，
  编译为一个C程序`collector`。按串口接收、最新数据、HTTP接口拆分，
  通过Libevent事件循环同时处理采集和本地请求。完整导读见
  [C后台HTTP导读](../dht11-receiver/HTTP-WALKTHROUGH.md)。
- `../esp32-link/esp32_link/esp32_link.ino`：副板每2秒发起一次 DHT11 新测量，
  成功或失败都上报一行 JSON，同时保留 PING/PONG。使用 Adafruit DHT 1.4.6。
- `collector.py`：保留的Python旧后台，默认不再启动。它与C后台提供相同的数据字段，
  不能同时占用串口和8088端口。
- `main.qml`：真正的 Qt Quick 界面，由板上 Qt 5.12.8 的 `qmlscene` 运行，
  每秒读取本机采集结果。HTTP 只用于 Linux 板内部，不是 ESP32 的通信协议。
- `run.sh`：默认启动或复用独立的C采集服务，再启动界面；退出界面恢复原厂界面，
  C服务继续采集。`DHT11_BACKEND=python`可选择旧演示，需先停止C服务。

当前ESP32已经烧录`examples/dht11-learning/01_esp32/01_esp32.ino`学习版，
消息格式兼容，但不处理PING/PONG。下面保留运行版固件的构建命令作为参考。

成功帧带温度、湿度、序号、ESP32运行毫秒数；失败帧没有测量值。
界面在传感器失败、超过6秒没上报、串口断开时隐藏测量值，避免把旧值当成实时值。
USB转串口的 DTR/RTS 接自动下载电路，采集时清除这两条控制线。
软件还会检查USB设备身份：当前固件使用 `1a86:55d3` 的转串口通道；
如果误插到 `303a:1001` 的原生USB口，界面会明确提示“USB接口不匹配”，
而不是把串口设备名相同误认为应用通信正常。

## 构建与检查

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
arduino-cli lib install 'DHT sensor library@1.4.6'
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=disabled,CDCOnBoot=default --output-dir build/esp32-dht11 apps/esp32-link/esp32_link
c++ -std=c++11 -Wall -Wextra -Werror -I tests/stubs tests/esp32-link-parser.cpp -o /tmp/esp32-parser-test
/tmp/esp32-parser-test
python3 tests/dht11-dashboard-test.py
```

副板使用板载 USB 转串口接口和 UART0；换成原生USB接口需要对应修改程序。
原 PING 固件的构建产物保留在 `build/esp32-link`，首次覆盖区域的1MiB备份也在那里。
新固件构建产物在 `build/esp32-dht11`，不要用16MiB merged镜像覆盖整片。

## 部署与打开界面

C后台的构建、部署、服务生命周期命令见上述导读。先部署collector和service.sh，
再复制本目录界面和启动脚本到Linux板`/root/dht11-dashboard/`。
Qt界面仍使用原QML，不需要再交叉编译。

```sh
adb -s 100ask_IMX6ULL push apps/dht11-dashboard/main.qml /root/dht11-dashboard/main.qml
adb -s 100ask_IMX6ULL push apps/dht11-dashboard/run.sh /root/dht11-dashboard/run.sh
adb -s 100ask_IMX6ULL shell 'start-stop-daemon -S -b -m -p /root/dht11-dashboard/launcher.pid -x /bin/sh -- /root/dht11-dashboard/run.sh'
```

脚本暂时暂停原厂 `mxapp2`，避免其时钟覆盖 framebuffer；不会修改系统启动项。
点界面右上角 × 退出，会重启原厂界面以完整重绘 framebuffer；
仅恢复暂停的进程会留下温湿度界面的旧画面。

触摸输入使用 `/dev/input/event1`（goodix-ts）。启动脚本设置
`QT_QPA_FB_NO_LIBINPUT=1`、`QT_QPA_FB_TSLIB=1` 和
`TSLIB_TSDEVICE=/dev/input/event1`，沿用原厂界面的 tslib 输入方式。
本板默认 libinput 未打开触摸设备；直接使用 evdev 时，goodix 驱动声明的
800×480 范围又与实测 1024×600 坐标不符，导致点击位置偏移、× 无响应。

查看诊断：

```sh
adb -s 100ask_IMX6ULL shell 'cat /root/dht11-receiver/collector.log; cat /root/dht11-dashboard/qt.log'
```

关闭界面后C后台继续运行，独立停止命令：

```sh
adb -s 100ask_IMX6ULL shell '/root/dht11-receiver/service.sh stop'
```

## C后台实板验证（2026-11-22）

- C后台连续4次HTTP查询均为ok，seq1794～1797递增；期间没有Python采集进程。
- 关闭、重开Qt时C后台PID保持不变，采样继续，计数没有清零。
- 实板截图时温度24.5℃、相对湿度53.3%，seq1814，有效采样35次，失败0次。
- 伪终端/HTTP集成测试覆盖非法数据、重复帧、超时、传感器失败、断线重连、
  并发和慢客户端、退出清理。实板未人为拔插传感器，故障恢复由集成测试验证。
- 记录位于`build/dht11-receiver/http-live.json`、`lifecycle.json`、`screen.png`。

## 原Python演示实板验证（2026-11-22，历史记录）

- 已打通 DHT11 → ESP32-S3 IO10 → USB转串口 → Linux → Qt Quick 界面。
- 曾误插原生USB口，虽然也叫 ttyACM0，但固件输出在另一通道；换回
  `1a86:55d3` 转串口口后恢复通信。原 PING/PONG 对照重新通过。
- 未连接DHT11时，实板确认显示 `sensor_error` 且温湿度为空；没有使用模拟数据。
- 接回DHT11后，连续四个新序号84～87为有效测量，该检查窗口没有新增采样失败。
- 界面退出时恢复原厂界面，重新打开后真实采样继续；重启界面后的统计从0开始。
- 最终截图时，温度27.4°C、相对湿度43.3%RH，采样序号115；本次界面运行已接收
  7个有效采样，0次读取失败。该数值只是截图时的实测值，不是精度校准结果。
- 固件解析／2秒采样间隔／错误帧检查，以及主板非法包、重复包、过期数据、
  断线和错误USB口状态检查通过。

本地验证文件均位于 `build/dht11-dashboard/`：
`live-validation.json`、`final-state.json`、`lifecycle-check.json`、`screen.png`。
`sampling-before-ui-restart.log` 保留了未接传感器阶段和接回后的原始记录；
新界面的运行日志仍在板端本目录 `collector.log` 和 `qt.log`。

界面目前是手动启动，没有修改系统开机启动项。保持使用同一个已验证的USB-C口。
