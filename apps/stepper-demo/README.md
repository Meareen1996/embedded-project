# 28BYJ-48 5V 步进电机入门

适用：100ask I.MX6ULL Pro＋配套扩展板＋配套四路驱动模块。
照片能看到电机已接到驱动板的五针白色插座；J4接口标识被遮挡，
当前还不能确认J4的物理针序和扩展板插接位置。不要根据照片左右方向数针。

## 接线核对

断电后，按驱动模块原理图/丝印确认下面的信号对应关系。
这张表是信号映射，不是J4从左到右的顺序。

| 驱动板信号 | 配套扩展板信号 | SoC信号 | 当前系统GPIO号 |
|---|---|---|---|
| A / IN1 | GPIO0 | GPIO4_IO19 | 115 |
| B / IN2 | GPIO1 | GPIO4_IO20 | 116 |
| C / IN3 | GPIO2 | GPIO4_IO21 | 117 |
| D / IN4 | GPIO3 | GPIO4_IO22 | 118 |
| 电机驱动电源 | 核对接口实际供电 | 电机标称5V | 不接GPIO |
| GND | 开发板GND | 共地 | — |

使用厂家配套接口前，确认其供电满足此5V模块要求；电机不能直接由GPIO供电。
如果另用5V电源，驱动地与主板地需要相连，不要未经核对把两路电源正极并接。
GPIO0接口此前用于DHT11，接马达前需移开冲突的连接并停止相关程序。
必须核对四根引脚均复用为GPIO，程序不会修改pinmux寄存器。

## 编译和运行

在项目根目录执行：

```sh
./scripts/vscode-imx6ull.sh run "$PWD/apps/stepper-demo/main.c"
```

这会复用现有工具链，部署到 `/root/embedded-project/current-program`，
只运行默认检查，不改变GPIO。这个路径由各实验共用，其他实验会覆盖它。

确认接线、供电、GPIO复用后，再手动运行：

```sh
# 先正转64个四相周期，8ms/相，约2秒后停止并释放线圈
adb -s 100ask_IMX6ULL shell -t '/root/embedded-project/current-program --run forward 64 8'
# 反方向
adb -s 100ask_IMX6ULL shell -t '/root/embedded-project/current-program --run reverse 64 8'
```

这里的64是四相周期数，不是角度。厂家库以512个四相周期作为近似一圈；
实际减速比有差异，需要精确角度时自行标定。forward/reverse只是两个相序方向，
从不同端看轴或线序变化会改变视觉上的顺/逆时针。Linux用户态时序有抖动。
延时参数越大，转速越慢；范围4..50ms。周期数范围1..512。

按Ctrl+C会释放线圈；不要使用kill -9，无法执行清理时应断开电机电源。
程序只接管它成功导出的GPIO，已有sysfs导出或内核占用会报错。
默认检查不证明接线正确、引脚已复用或GPIO没有被内核占用。

## 代码怎么读

`phases`数组保存四种输出状态。循环依次把状态写入四路GPIO：
`1100 → 0110 → 0011 → 1001`。驱动板根据这些电平切换线圈，带动轴旋转。
这里没有通信报文协议，也不需要先设计句柄；先掌握这个最小控制过程。

## 验证与资料

`--self-test` 不访问GPIO，用于检查相序基本约束和数值解析。
硬件转动需在接线确认后实测，不能用编译通过代替。

2026-11-18：ARM32交叉编译通过；ADB设备 `100ask_IMX6ULL` 上
自检和默认检查均返回0，无效周期数0返回2；未导出GPIO或进行转动测试。
已部署独立副本 `/root/stepper-demo/stepper`，不覆盖其他实验的current-program。
接线确认后可对这个独立副本使用相同的 `--run forward 64 8` 参数。
本程序面向Linux，Mac本机编译受GPIO及文件锁相关接口的可见性限制；
使用上述ARM交叉编译脚本。

- [厂家Motor实现](https://github.com/100askTeam/arduino-imx6ull/blob/master/libraries/Motor/src/motor.cpp)
- [厂家GPIO映射](https://github.com/100askTeam/arduino-imx6ull/blob/master/libraries/LED/src/gpio.h)
- [厂家示例](https://github.com/100askTeam/arduino-imx6ull/blob/master/libraries/Motor/examples/stepperMotor/stepperMotor.ino)
