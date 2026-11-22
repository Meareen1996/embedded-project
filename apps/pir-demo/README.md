# 人体红外模块 HW-416-B / HC-SR501 测试

接线：模块VCC接5V，GND接GND，OUT接扩展板GPIO0（GPIO4_IO19，Linux GPIO115）。
电机和DHT11均不能继续占用这一路。GPIO必须复用为GPIO模式。
程序只将GPIO配置为输入，读取数字电平；不需要I2C或串口协议。

## 编译与运行

Mac终端，在项目根目录执行：

```sh
./scripts/vscode-imx6ull.sh build "$PWD/apps/pir-demo/main.c"
adb -s 100ask_IMX6ULL shell 'mkdir -p /root/pir-demo'
adb -s 100ask_IMX6ULL push build/active/apps/pir-demo/main /root/pir-demo/pir
adb -s 100ask_IMX6ULL shell -t 'chmod +x /root/pir-demo/pir; /root/pir-demo/pir --read 180'
```

默认或 `--check` 只检查sysfs入口和已导出状态，不改变GPIO，不证明接线或复用正确。
`--read` 默认采样180秒，可指定1..600秒。前60秒标记为WARMUP，不计入结果。
每100ms采样，电平变化及每秒打印一次；Ctrl+C停止并释放程序申请的GPIO。
`--self-test` 不访问GPIO，检查采样时长参数的边界。

## 怎么判断工作正常

1. 镜头对准开阔区域，上电后至少等待60秒。预热期间的跳变不作为证据。
2. 在镜头前约1米处横向走过或移动手臂，查看TEST阶段是否从OUT=0变成OUT=1。
3. 离开感应区域，等模块保持时间结束，查看是否回到OUT=0。
4. 重复两次，确认变化与动作相对应。程序末尾统计预热后的上升沿、下降沿。

PIR检测红外变化，静坐不动可能检测不到；OUT=1也可能是此前触发后的保持。
延时旋钮设置较大时会持续高电平很久；先不调旋钮，必要时参考模块资料缩短保持时间。
一直低不能证明没人，一直高也不能证明一直有人。程序返回0仅表示采样和清理成功。
如果一直不变，先确认已过预热、镜头方向、供电、接触及延时设置。

资料：[厂家模块说明](https://docs.sunfounder.com/projects/umsk/en/latest/01_components_basic/12-component_pir_motion.html)
说明了约一分钟初始化及移动触发行为；
[100ask SR501库](https://github.com/100askTeam/arduino-imx6ull/blob/master/libraries/SR501/src/sr501.cpp)
默认将GPIO0设为输入。

2026-11-18验证：ARM32交叉编译通过；Ubuntu中以 `-Wall -Wextra -Werror`
编译并通过 `--self-test`，无效时长0、601、2x均返回2。
当时ADB列表为空，尚未部署或采样；实物响应需要对照人的动作确认。

随后恢复OTG连接，已部署到 `/root/pir-demo/pir`，板端自检、默认检查返回0。
GPIO115申请前空闲，CSI_VSYNC复用寄存器为0x5（GPIO模式）。
运行 `--read 180`：包括60秒预热在内始终读到高电平；预热后
LOW=0、HIGH=1197、rising=0、falling=0。采样期间direction=in，
GPIO4方向寄存器为0，输入寄存器对应位为高，排除本程序主动输出高电平。
程序正常返回0并释放GPIO115，但**尚未确认对人体动作的响应**。
后续需核对实物接线、模块保持时间与环境触发，不能把恒高当作测试通过。
