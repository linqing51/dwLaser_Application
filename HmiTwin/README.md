# dwLaser HMI Twin

浏览器版大彩串口屏模拟器，用来在没有实屏或需要 AI 自动操作时替代 `DC10600M101`（1024×600）。
它直接解析 `vTFT_HMI` 的 `.tftprj/.tft` 工程，通过 COM1 与目标板固件交换大彩协议帧。

## 快速开始

1. 双击 `start.bat`（首次会自动编译）。
2. 浏览器打开 `http://localhost:8777/`。
3. 在“串口 / 目标板”里选择 `COM1`、`115200`，点“连接”。
4. 物理屏必须从 COM1 拔掉，避免和模拟器抢总线。

也可以手动运行：

```powershell
cd D:\GitHub\dwLaser_Application\HmiTwin
.\HmiTwin.exe
```

## 它能做什么

- 完整加载 `.tftprj` 中的 40 个页面、905 个控件，Canvas 逐页绘制背景图、按钮、文本、数值、进度条、图片和动画当前帧。
- 点击页面上的按钮时，按大彩协议向目标板发送 `B1 11` 按钮帧（含按下/弹起）。
- 接收并执行目标板的切页、页面通知、文本/数值、显隐、使能、颜色、动画帧、冻结、RTC 读取等命令。
- 透明弹窗页会叠在底页上，页面尺寸按工程原始尺寸绘制。
- 保存 `.tft/.tftprj` 后自动重载模型，浏览器会跟着刷新，不需要重启桥。
- 提供 HTTP API 和 `window.hmiTwin`，便于 AI/脚本直接驱动整台 HMI。

## 页面与控件的本地行为

- 时间输入页：年/月/日/时/分五个选择键互斥锁存；数字键、Clear、Delete 在本地同步更新文本框，同时仍向目标板发送按钮帧；进入页面默认锁存“年”。
- 密码框按 `password=1` 显示为 `*`。
- 性别 Male/Female 两个置位按钮在本地互斥，同时把按钮帧发给目标板。
- 按钮样式按工程定义处理：`0` 瞬变、`1` 翻转、`2` 置位不自动弹起。

## HTTP API（摘要）

| 接口 | 说明 |
| --- | --- |
| `GET /api/health` | 进程、串口、页面、错误状态 |
| `GET /api/model` | 全部页面和控件模型 |
| `GET /api/state` | 当前页及控件状态 |
| `POST /api/connect?port=COM1&baud=115200` | 打开串口 |
| `POST /api/disconnect` | 关闭串口 |
| `POST /api/handshake` | 发送 `EE 55` 握手 |
| `POST /api/reload` | 重新解析 HMI 工程 |
| `POST /api/click?name=...` | 按控件名点击 |
| `POST /api/click?page=7&control=1` | 按页/控件 ID 点击 |
| `POST /api/press`、`/api/release` | 只按下/只弹起 |
| `POST /api/inject?type=drop&count=N` | 注入丢帧故障 |
| `POST /api/inject?type=delay&ms=N` | 注入发送延迟 |
| `POST /api/inject?type=freeze&value=1` | 冻结页面通知 |
| `POST /api/inject?type=disconnect` / `reconnect` | 断开/重连串口 |
| `POST /api/inject?type=frame&hex=...` | 注入一帧模拟板端数据 |

`/api/action?action=setPage` 的页码要放在 JSON 请求体里，例如：

```powershell
Invoke-RestMethod -Method Post -ContentType application/json -Body '{"page":6}' `
  'http://localhost:8777/api/action?action=setPage'
```

## 浏览器控制对象

页面加载后可直接在控制台或自动化脚本里使用：

```js
hmiTwin.setPage(6)
hmiTwin.clickByName('GDDC_PAGE_TIME_INPUT_KEY_SEL_YEAR')
hmiTwin.clickByName('GDDC_PAGE_TIME_INPUT_KEY_NUM_2')
hmiTwin.assertText('GDDC_PAGE_TIME_INPUT_TEXT_YEAR', '2026')
hmiTwin.screenshot()   // data:image/png;base64
```

## 测试

```powershell
powershell -ExecutionPolicy Bypass -File .\tests\smoke.ps1
```

脚本会校验模型页数/控件数、时间页锁存与按键输入、密码页帧发送、页面跟随和帧注入。
`tests\golden-pages.json` 是从当前工程导出的页面基线，HMI 改版后可用 `tests\refresh-golden.ps1` 重新生成。

## 结构

```text
HmiTwin\
  Program.cs          串口桥 + HTTP 服务 + 模型解析 + 协议处理
  web\index.html      浏览器界面
  web\app.js          Canvas 渲染与交互
  web\style.css       界面样式
  tests\smoke.ps1     回归脚本
  logs\hmitwin.log    运行日志
```

## 已知边界

- 动画只显示目标板下发的当前帧，不在浏览器里自行播放整段动画。
- 800×600 的页面按左上角绘制，右侧保留黑色，不自动缩放；真实屏页面尺寸由 HMI 工程决定。
- 浏览器渲染使用工程背景图和字体高度近似，像素级字体与实屏可能仍有细微差异。
- 模拟器占用 COM1 时，物理屏不能同时接在同一路总线。
