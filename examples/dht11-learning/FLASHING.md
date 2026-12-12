# ESP32学习版：编译、烧录实操

以下命令都在Mac终端输入。`adb ... shell '命令'`表示引号内的命令在Linux板执行。
本次使用现有接线：Mac通过ADB连接Linux板，Linux板USB HOST连接ESP32的USB转串口口。
DHT11的DATA接ESP32 IO10，3V3接3V3，GND接GND，NC留空。

## 1. 进入项目并检查连接

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
adb devices
```

`cd`进入项目目录；`adb devices`应列出`100ask_IMX6ULL device`。
这是Linux板的设备标识，ESP32由Linux板通过`/dev/ttyACM0`访问。

## 2. 在Mac编译

```sh
arduino-cli compile \
  --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=disabled,CDCOnBoot=default \
  --output-dir build/dht11-learning \
  examples/dht11-learning/01_esp32
```

`compile`编译；`--fqbn`选择ESP32-S3及板级配置；`--output-dir`指定输出目录；
最后一项指定源码目录。反斜线表示命令在下一行继续。
工具把用户代码、DHT库和ESP32 Arduino核心编译、链接成固件。
此步骤只生成文件，不烧录。本次编译显示程序使用303274字节，实际应用bin为303424字节，包含镜像头等内容。

## 3. 将应用固件复制到Linux板

```sh
adb -s 100ask_IMX6ULL shell 'mkdir -p /root/esp32-learning'
adb -s 100ask_IMX6ULL push build/dht11-learning/01_esp32.ino.bin /root/esp32-learning/app.bin
```

`-s`选择Linux板；`mkdir -p`在板上创建目录；`push`从Mac复制到Linux板。
复制文件不等于烧录，此时固件还没有写入ESP32。

## 4. 关闭正在占用串口的演示

仅在演示正在运行、存在run.pid时执行：

```sh
adb -s 100ask_IMX6ULL shell 'kill -TERM "$(cat /root/dht11-dashboard/run.pid)"'
```

`cat`读取启动脚本的进程号；`kill -TERM`请求退出。
该脚本会关闭界面和采集程序，让出串口，并恢复原厂界面。
烧录时不要同时启动采集程序或其他串口终端。

## 5. 备份当前程序区域

本次已经执行并保留以下备份。以后重新备份应更换文件名，避免覆盖这份记录。

```sh
adb -s 100ask_IMX6ULL shell \
  'PYTHONPATH=/root/esp32-link/tools python3 /root/esp32-link/tools/esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 460800 read_flash 0x0 0x100000 /root/esp32-learning/before-learning-20261122.bin'
adb -s 100ask_IMX6ULL pull /root/esp32-learning/before-learning-20261122.bin build/dht11-learning/before-learning-20261122.bin
```

`PYTHONPATH`告诉Python依赖库所在位置；`esptool.py`是已有烧录工具。
`--chip`选择芯片；`--port`选择串口；`--baud`指定工具的传输速率。
`read_flash 0x0 0x100000`从Flash地址0读取1MiB；`pull`把备份取回Mac。
这不是整颗16MiB Flash的备份，仅覆盖本实验修改所在的起始1MiB区域。
两端备份SHA256已核对一致：

```text
5f75120853f57ca29d5f1940e0d6b2eb1e6cb1330d82ca57a38234170d2ed0c8
```

## 6. 烧录应用

本板已有匹配的启动程序和分区表。本次编译产物与原来的bootloader、分区表二进制逐字节一致，
因此只更新0x10000开始的应用区域。此地址依据当前分区配置，不能直接用于其他布局的板子。

```sh
adb -s 100ask_IMX6ULL shell \
  'PYTHONPATH=/root/esp32-link/tools python3 /root/esp32-link/tools/esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 460800 write_flash 0x10000 /root/esp32-learning/app.bin'
```

`write_flash 地址 文件`将应用写入ESP32板上的Flash。
使用app.bin，不使用16MiB的merged镜像。
本次输出`Hash of data verified.`，表示写入校验通过；
`Hard resetting via RTS pin...`表示工具通过复位电路重启ESP32。
备份/烧录使用460800，应用日常串口通信使用115200，两者分别配置。

## 7. 查看10秒真实串口输出

```sh
adb -s 100ask_IMX6ULL shell \
  'cd /root/dht11-dashboard && timeout 10 python3 -u collector.py --serial /dev/ttyACM0'
```

借用现有采集程序观察数据，暂不展开其内部实现。`timeout 10`在10秒后结束程序，
`-u`让Python及时输出。时间到后timeout返回非零状态是正常的结束方式。
本次连续收到seq为4、5、6、7的有效消息，温度24.9℃，相对湿度49.0%，采样间隔约2秒。
这是本次实测值，不是固定输出。

## 8. 恢复演示

```sh
adb -s 100ask_IMX6ULL shell \
  'start-stop-daemon -S -b -m -p /root/dht11-dashboard/launcher.pid -x /bin/sh -- /root/dht11-dashboard/run.sh'
```

在Linux板后台启动现有演示；不重新烧录。学习版数据格式兼容现有采集和界面，
但不提供原运行版的PING/PONG命令。

本次本地证据：`build/dht11-learning/flash.log`、`serial-validation.log`和备份bin。
