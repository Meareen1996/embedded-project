# Linux 主板与 ESP32-S3 的第一条通信链路

接线：Linux 板 USB HOST → USB 数据线 → ESP32-S3 的 USB 转串口口。
本次设备是 USB `1a86:55d3`（USB Single Serial），Linux 使用 `/dev/ttyACM0`。
保留 Linux 板到 Mac 的 ADB 连接。首次验证时，副板只接这一根 USB 线。

这里的 USB Host 是 Linux，Device 是板载 USB 转串口芯片；
ESP32 程序使用 UART0 经这颗芯片收发。ESP32 是应用层的采集／执行副板，
不是运行 Linux 的另一块主板。固件目前已扩展为 DHT11 采样，
界面及采样说明见 `../dht11-dashboard/README.md`；本页保留最初串口验证记录。

## 两端程序

- `esp32_link/esp32_link.ino`：ESP32 固件，115200 波特率，使用 `Serial0`。
- `ping.py`：在 Linux 板运行的 Python 标准库测试，无需安装 pyserial。
- `../../tests/esp32-link-parser.cpp`：主机上测试固件的实际命令解析器。

协议以换行结尾：`PING` 回复 `PONG`，未知或超过15字节的命令回复 `ERR`。
测试还会检查拒绝超长命令后，下一条 PING 能否正常恢复。

## 编译

Mac 已安装 Arduino CLI 和 `esp32:esp32` 3.3.11：

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
arduino-cli compile --fqbn esp32:esp32:esp32s3:FlashSize=16M,PSRAM=disabled,CDCOnBoot=default --output-dir build/esp32-dht11 apps/esp32-link/esp32_link
c++ -std=c++11 -Wall -Wextra -Werror -I tests/stubs tests/esp32-link-parser.cpp -o /tmp/esp32-parser-test
/tmp/esp32-parser-test
```

本实验不用 PSRAM；CDCOnBoot 保持关闭，让当前 USB 转串口链路使用 UART0。
换接 ESP32 的原生 USB 口时需要另行调整固件配置，不能直接套用本实验。

## 在 Linux 板检查收发

固件已烧录后，在 Mac 执行：

```sh
adb -s 100ask_IMX6ULL shell 'mkdir -p /root/esp32-link'
adb -s 100ask_IMX6ULL push apps/esp32-link/ping.py /root/esp32-link/ping.py
adb -s 100ask_IMX6ULL shell 'python3 /root/esp32-link/ping.py /dev/ttyACM0'
```

预期看到三次 `PING -> PONG`，最后显示 `PASS`。
旧 adbd 不一定透传远端退出码，应检查程序输出中的 PASS／FAIL。
不要同时打开另一个串口终端或烧录程序。

## 首次烧录与备份

烧录工具独立放在板端 `/root/esp32-link/tools`，通过 ADB 在 Linux 板执行。
设备具有16MiB Flash。本次只修改起始1MiB内的启动与应用区域；
烧录前将这1MiB备份为 `build/esp32-link/before-pingpong-20261122-01.bin`，
板端也保留 `/root/esp32-link/before-pingpong-20261122-01.bin`。
这份是受影响区域的备份，不是整颗16MiB Flash镜像。

分段写入地址为：bootloader `0x0`、分区表 `0x8000`、boot_app0 `0xe000`、
应用 `0x10000`。不要使用16MiB merged镜像覆盖整片，否则上述局部备份不足以恢复。

本实验通过只代表 USB/UART 通信正常，不代表传感器、电机或网络已接通。

## 实板验证（2026-11-22）

- ESP32-S3 revision v0.2，读到16MiB Flash；安全状态标志为0。
- 起始1MiB备份已拉到 Mac，板端与本地 SHA256 一致，详情见备份旁的 `backup-manifest.json`。
- 四段固件写入均通过工具的 Flash 哈希校验。
- Linux `/dev/ttyACM0` 连续三次 `PING -> PONG` 通过。
- 未知命令、20字节超长命令均返回 `ERR`，随后 PING 正常恢复。
- 实板日志：`build/esp32-link/validation.log`；烧录日志：`build/esp32-link/flash.log`。
- ESP32 固件编译和主机侧解析器检查通过；当前只启用 UART0 消息收发。

随后固件已扩展为每2秒上报DHT11测量，保留PING/PONG。
真实温湿度与Qt显示的验证结果见 `../dht11-dashboard/README.md`。
