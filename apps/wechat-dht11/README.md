# 微信小程序第一版：通过HTTP显示DHT11真实数据

这一步先运行电脑上的微信开发者工具模拟器。ESP32固件、Linux的C后台和Qt界面不改动。
项目使用原生小程序JS/WXML/WXSS，没有运行时npm依赖。

## 1. 数据到底经过哪里

```text
DHT11 → ESP32 → USB串口 → Linux C后台
                              ↓ 本机HTTP 127.0.0.1:8088/data
                         ADB端口转发
                              ↓ Mac的127.0.0.1:18088/data
                     微信开发者工具中的小程序
                              ↓
                      温度、湿度、状态、采样序号
```

板子现在只有回环地址，没有局域网IP，所以本轮使用已经连接的ADB链路。
小程序模拟器中的请求由电脑发出，Mac的127.0.0.1不是Linux板的127.0.0.1，
通过ADB转发才把两个端口接起来。手机里的127.0.0.1则是手机自己，不能直接复用。

## 2. 在Mac终端检查HTTP

```sh
cd /Users/yang/Veo-FE/embedded-dev/linux-software
adb devices
adb -s 100ask_IMX6ULL shell '/root/dht11-receiver/service.sh status'
adb -s 100ask_IMX6ULL shell 'curl -sS http://127.0.0.1:8088/data'
```

如果后台没有运行，执行：

```sh
adb -s 100ask_IMX6ULL shell '/root/dht11-receiver/service.sh start'
```

后台返回JSON，state为ok时应包含真实温湿度。例如：

```json
{"state":"ok","temperature_c":24.5,"humidity_pct":52.3,"seq":1875,"sample_age_s":1.7,"good":96,"bad":0}
```

这是联调时的一次真实返回，不是程序固定输出。ESP32通常每两秒产生新采样。

## 3. 将板子端口接到Mac

以下命令也在Mac执行：

```sh
adb -s 100ask_IMX6ULL forward tcp:18088 tcp:8088
curl -sS http://127.0.0.1:18088/data
```

第一条表示把Mac的18088端口转发到指定Linux板的8088端口。
第二条是在Mac本机验证转发是否成功，得到的字段应与板端接口一致。
`adb forward --list`可查看映射。重连ADB或重启后可能需要重新建立映射。
本轮没有把板端服务改成0.0.0.0，没有向局域网或互联网开放接口。

## 4. 打开小程序工程

在Mac执行：

```sh
/Applications/wechatwebdevtools.app/Contents/MacOS/cli open \
  --project /Users/yang/Veo-FE/embedded-dev/linux-software/apps/wechat-dht11 --lang zh
```

也可以在微信开发者工具中导入本目录，作为小程序工程打开，使用游客模式。
点击“编译”，或者按Command+B。若出现项目来源提示，这是本次本地编写的工程。

项目的`setting.urlCheck=false`仅用于当前模拟器的本地HTTP联调，不代表正式版可以随意请求HTTP地址。
基础库固定为本机已有的3.10.1，避免默认选择的3.17.6下载失败。
工具可能提示游客模式部分账号API不可用；本项目只用网络请求，不依赖登录、支付等账号API。

一条命令完成“检查ADB、建立/复用转发、检查HTTP、打开工程”：

```sh
bash scripts/wechat-dht11.sh
```

如果18088被其他映射占用，脚本会失败，不覆盖其他映射。

## 5. 代码按什么顺序看

| 文件 | 负责什么 |
| --- | --- |
| `config.js` | HTTP地址、请求间隔、超时时间 |
| `services/device.js` | 发HTTP请求、检查返回数据、转换显示状态 |
| `pages/index/index.js` | 页面显示时开始刷新，离开时停止；调用setData |
| `pages/index/index.wxml` | 页面结构，绑定温度、湿度、状态等字段 |
| `pages/index/index.wxss` | 当前页面样式 |
| `app.json / app.wxss` | 页面注册、导航栏和全局样式 |
| `project.config.json` | 微信开发者工具的工程配置 |

不需要在小程序里读串口；串口始终由Linux C后台独占读取。
Qt与小程序是两个独立HTTP客户端，都向同一个后台取最新数据。

## 6. 最核心的一条HTTP请求

`config.js`中：

```js
apiBaseUrl: "http://127.0.0.1:18088"
```

这是模拟器能访问的Mac地址，路径/data由服务模块加上。

`services/device.js`中的核心调用：

```js
wx.request({
  url: config.apiBaseUrl + "/data",
  method: "GET",
  timeout: config.requestTimeoutMs,
  dataType: "json",
  success(response) { /* 检查HTTP状态、数据格式，再交给页面 */ },
  fail() { /* 通知页面连接失败 */ },
  complete() { /* 无论成败，都结束本次请求状态 */ }
});
```

- `wx.request`是微信提供的网络接口。
- `url`指定找哪个服务、请求哪个路径。
- `GET`表示读取数据；不会触发DHT11重新测量。
- `timeout`为3000毫秒，网络不通时不一直等待。
- `dataType=json`让工具将响应JSON转换成对象。
- `success`只表示拿到网络响应，还要检查statusCode是否200、数据是否符合接口。
- `fail`处理连接、超时等失败。
- `complete`清理“正在请求”的标记，方便下一次刷新。

## 7. 页面拿到数据后怎样显示

页面中的成功回调保存本次返回：

```js
this._reading = reading;
this._receivedAt = Date.now();
this.updateAge();
```

`updateAge()`将后台提供的采样年龄加上客户端经过的时间，
再通过`this.setData(...)`更新页面字段。

WXML使用字段绑定：

```xml
<view class="metric-value">{{temperatureText}}</view>
```

所以链路是：HTTP响应 → reading对象 → 显示字段 → setData → 屏幕数字。
CSS只负责样式，不负责网络和数据解析。

## 8. 为什么需要生命周期处理

- `onShow`：页面显示时，立即请求一次，然后每秒刷新。
- 请求未结束时不重复发起，避免请求堆积。
- `onHide/onUnload`：清除定时器、取消请求，后台页面不再轮询。
- 每次重新显示都有新的generation编号，旧请求晚到时不能覆盖新页面。
- 正常数据超过6秒后隐藏数字；服务错误、传感器失败、串口离线也隐藏数字。
- 手动刷新和下拉刷新使用同一个refresh函数，不另建第二条数据路径。

本页不保存历史记录。有效采样和失败次数来自C后台，后台重启后计数会清零。

## 9. 如何判断真的接通了

1. Mac的curl能拿到state=ok的JSON。
2. 模拟器显示实际温湿度，采样序号持续增加。
3. Qt仍能显示同一设备的数据，说明两个客户端共享同一后台。
4. 服务错误时页面隐藏旧值，而不是显示假数据或固定温度。

## 10. 测试与下一阶段

在Mac终端执行：

```sh
node tests/wechat-dht11-test.js
```

测试覆盖数据校验、超时隐藏、错误状态、不重叠请求、页面退出和晚到响应。
这些是隔离的模拟输入测试，不能代替开发者工具中的真实联调。

2026-11-22已在微信开发者工具模拟器实际显示24.9℃、52.5%RH，
采样序号2095、有效316次、失败0次。这些值来自板上C后台，不是模拟输入。
运行时数据保存在`build/wechat-dht11/runtime.json`，模拟器截图在`build/wechat-dht11/simulator.png`。
基础库下载失败后，切换到本机已有的3.10.1，并重新打开、编译工程恢复。

可选的真实模拟器集成检查，官方自动化工具只安装在build目录，不进入小程序：

```sh
npm install --prefix build/wechat-tools miniprogram-automator@0.13.0 --no-audit --no-fund
node tests/wechat-dht11-live.js
```

它检查模拟器当前页面和两张数值卡片，等待三个递增采样序号，
保存`live-validation.json`和截图，测试后保持模拟器打开。不会mock微信网络接口。

手机阶段需要给Linux板建立可访问的网络通路，并使用本项目自己的AppID。
正式发布还需要按微信当前规则配置HTTPS服务和合法域名；不能将模拟器关闭域名检查的设置当成上线方案。
本轮不上传、不发布，也不复用电脑中其他项目的AppID。

官方资料：

- https://developers.weixin.qq.com/miniprogram/dev/api/network/request/wx.request.html
- https://developers.weixin.qq.com/miniprogram/dev/framework/ability/network.html
- https://developers.weixin.qq.com/miniprogram/dev/devtools/cli.html
