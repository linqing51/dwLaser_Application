# HMI 密码页按键通知加固说明

日期：2026-12-11

范围：G5 主力板 `targetBoard_G5_TRI_A1_20260915` 的 `MainApp/dcHmiNotifyButton.c`；涉及 `GDDC_PAGE_PASSCODE` 与 `GDDC_PAGE_NEW_PASSCODE` 两个密码页。

## 1. 背景

大彩 VisualTFT 工程可以配置按键控件的事件通知方式：只发按下、只发弹起，或按下与弹起都发。`vTFT_HMI/dwLaser.tftprj` 中 `DeviceControlNotify="3"`，具体中文语义以 VisualTFT 当前工程配置为准；固件不能假定屏幕一定只发其中一种。

`dcHmiApp.c` 的按钮通知入口把屏幕发来的状态位原样传给 `NotifyButton(screen_id, control_id, state)`，其中 `state=1` 表示按下，`state=0` 表示弹起。密码页原来的两个 `case` 没有检查 `state`，只要收到通知就执行一次按键动作。

## 2. 问题

在“按下与弹起都发”的配置下，一次点击会执行两次：

- 数字键一次写入两位，例如空密码点一次“1”变成 `11`；
- 退格键一次删除两位；
- ENTER 在密码错误时会重复走失败分支；
- 新密码页 SAVE 的弹起帧可能在切页后继续执行，造成 `EM_DC_PAGE` 与实际屏状态不一致。

模拟器 `HmiTwin` 的 `/api/click` 对瞬变按钮发送 press + release 两帧，因此该问题可稳定复现；原大彩屏的密码输入正常，说明屏端配置不一定与模拟器相同，但固件侧仍应兼容三种通知方式。

## 3. 加固实现

在 `dcHmiNotifyButton.c` 增加密码页专用边沿门 `passcodeButtonEdge()`，并为两个密码页各维护一个 16 位按下标记（控件 ID 1~15 各占一位）：

- `state != 0`：置位该控件标记，允许执行；
- `state == 0` 且该控件标记已置位：清除标记，本次弹起不执行；
- `state == 0` 且该控件标记未置位：允许执行，兼容“只发弹起”的配置。

`GDDC_PAGE_PASSCODE` 与 `GDDC_PAGE_NEW_PASSCODE` 的 `case` 入口都先调用该门，弹起帧被抑制时直接 `break`，不进入具体按键分支。这样：

- 屏只发按下：每次按下执行一次，行为与原来一致；
- 屏只发弹起：没有按下标记，弹起仍执行一次，不会失效；
- 屏两者都发：按下执行，随后弹起只清标记、不执行第二次。

互锁释放不受影响：`treatmentButtonLockAllowed()` 在 `NotifyButton()` 内、密码页 `case` 之前执行，`state=0` 仍会正常走 `treatmentBtnLockRelease()`；本次只过滤密码页的业务动作，不丢弃全局弹起事件。

其他页面未改动，避免影响待机页、时间页、患者列表等已有按键语义。

## 4. 代码位置

- 标记与边沿门：`MCU_Application/MainApp/dcHmiNotifyButton.c` 第 39~61 行；
- 密码页入口：同文件 `case GDDC_PAGE_PASSCODE` 第 97 行起；
- 新密码页入口：同文件 `case GDDC_PAGE_NEW_PASSCODE` 第 424 行起；
- CANCEL 显示刷新：同文件 `case GDDC_PAGE_PASSCODE_KEY_CANCEL` 第 325 行起。

未修改任何 `.tft`、图片或 `button_style`；本次加固不依赖屏幕工程配置。

## 5. 验证记录

### 5.1 编译

- `tools/build.ps1 -Mode Inc`：0 Error，0 Warning。
- `tools/deploy.ps1 -Mode Full`：完整 Rebuild 0 Error，2 个 Warning 均来自第三方 `Middlewares/ST/STM32_USB_Host_Library/Class/CDC/Src/usbh_cdc.c` 的既有格式串告警，非自编代码；烧录返回 `deploy: 烧录成功`。

### 5.2 目标板 + HmiTwin（COM1）实测

测试条件：加固固件已烧录并复位，HmiTwin 通过 COM1 连接目标板，当前页 `GDDC_PAGE_PASSCODE`。

1. 双帧点击数字键 1（`/api/click`，press+release）：只收到一帧文本更新 `B1 10 00 07 00 0F 31`，密码缓冲只增加一位；加固前同样操作会出现两位。
2. 仅弹起帧输入数字键 2（`/api/release`）：收到 `B1 10 00 07 00 0F 32`，说明“只发弹起”配置仍可正常输入，未被边沿门屏蔽。
3. 新密码页 `GDDC_PAGE_NEW_PASSCODE` 双帧点击数字键 1：只增加一位，未出现重复写入。

结论：加固后密码页在“按下 / 弹起 / 两者都发”三种通知方式下均只执行一次业务动作；仍需由所有者在真实大彩屏上按最终屏幕工程做一次触摸手感与页面流程确认。

### 5.3 CANCEL 后密码框残留旧字符修复

同一轮目标板测试发现：密码页输入至少一位后按 CANCEL，内部密码缓冲已清空，但密码文本框仍显示旧字符。根因是 `NotifyButton()` 的局部显示缓冲 `dispBuf` 未初始化，CANCEL 分支清空 `EM_DC_NEW_PASSCODE0/1` 和 `EM_DC_PASSCODE_INDEX` 后没有重写 `dispBuf[0..3]`，直接把栈上残留内容发给了屏幕。

修复：`GDDC_PAGE_PASSCODE_KEY_CANCEL` 分支在清空缓冲后增加 `dispBuf[0] = 0`，再调用 `SetTextValue()`。该修改只影响密码页 CANCEL 的显示刷新，不改变密码清除逻辑。

联机复测：

1. 点数字键 1：密码框显示 `1`，收到 `B1 10 00 07 00 0F 31`；
2. 点 CANCEL：密码框显示为空，收到不带文本载荷的 `B1 10 00 07 00 0F`；
3. 再点数字键 2：密码框显示 `2`，收到 `B1 10 00 07 00 0F 32`，确认下一次输入从空密码开始。

结论：软件级与目标板串口级验证通过；**最终显示效果与触摸操作仍待所有者在真实大彩屏上确认**。

### 5.4 Change Password 切页后旧页文本更新导致模拟器回退

现象：在 HmiTwin 输入管理员密码 `2580`，点击 Change Password，目标板已发出 `B1 00 00 08` 并给 page 8 通知，但随后又收到 `B1 10 00 07 00 0F`，HmiTwin 跟随该旧页更新回到 page 7，看起来没有进入新密码页。

根因：`GDDC_PAGE_PASSCODE_KEY_CHANGEPASSCODE` 两个匹配分支先 `SetScreen(GDDC_PAGE_NEW_PASSCODE)`，之后公共清理仍用 `SetTextValue(screen_id=7, ...)` 向旧页发空密码；`NEW_PASSCODE_KEY_SAVE` 有效分支同样先 `SetScreen(page7)` 再向 page8 发文本。物理屏可能忽略已切走页面的更新，但发送顺序不严谨，HmiTwin 会稳定复现。

修复：

1. `NotifyButton()` 增加局部 `switchPage` 标志；
2. 密码页 CHANGE 命中旧密码或管理员密码时只设置步骤/目标页并置位，先清空缓冲并向 page 7 发文本，最后再 `SetScreen(8)`；
3. 新密码页 SAVE 有效分支先保存、清空并向 page 8 发文本，最后再 `SetScreen(7)`；无效分支保持 page 8。

联机验证（目标板 + HmiTwin，COM1）：

1. page7 输入 `2580` -> Change：串口顺序 `B1 10 00 07 00 0F`、`B1 00 00 08`，HmiTwin 稳定 page 8；
2. page8 输入 `1234` -> SAVE：串口顺序 `B1 10 00 08 00 0F`、`B1 00 00 07`，HmiTwin 稳定 page 7；
3. 恢复测试前旧密码 `1144`，再用 `1144` Change -> page 8，BACK -> page 7，均稳定。

结论：软件级、目标板串口级与 HmiTwin 联机验证通过；真实大彩屏最终确认仍待所有者执行。

## 6. 边界

- 本说明覆盖密码页按键去重、CANCEL 显示刷新与 Change Password/SAVE 切页顺序，不改变屏幕工程的通知配置，也不改变其他页面按键语义。
- 若同一控件在极短时间内收到重复的弹起帧（非大彩正常触摸序列），当前门只保证“按下后的第一帧弹起”被抑制；重复弹起不属于正常触摸事件。
- CANCEL 显示修复已完成编译、烧录和 HmiTwin 联机验证，但真实大彩屏的最终显示与触摸确认仍由所有者执行。