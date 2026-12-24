// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "dcHmiApp.h"
// ***************************************************************************
// 服务/诊断模式"安全屏蔽"会话守护(GB 9706.1-2020 14.7/14.8 / GB 9706.222-2022 201.13.1.101):
// 诊断页可逐项屏蔽脚踏/温度/急停/联锁/RFID/光纤/湿度/风扇/流量检查, 这类屏蔽只允许
// 存在于"当次服务会话"内。原实现只在开机时清零, 一旦调试完忘记关闭就会带着屏蔽
// 进入临床(等于把联锁整条摘掉, 且操作者无感知)。这里加两道兜底:
//   a) 非工程模式下只要发现屏蔽就立即全清(屏蔽不允许跨越会话边界);
//   b) 工程模式下"限时屏蔽项"持续超过 CONFIG_SERVICE_DISABLE_TIMEOUT_MIN 分钟自动清并记录。
// 限时口径(所有者 2026-12-24 定案): 急停屏蔽/安全联锁屏蔽/光纤探测屏蔽这三项**不设时限**,
//   它们是维修/校准期间需要长时间维持的工程态, 30 分钟自动解屏蔽会让工程师误判"屏蔽失效"
//   而反复操作; 其余六项(脚踏/温度/RFID/湿度/自动风扇/流量)仍按会话超时自动解除。
// 另有一道硬拦截: 进入 READY 前由 dcHmiApp 断言"无任何屏蔽"(九项全算), 有屏蔽直接拒绝 E62,
//   因此"不限时"不等于"可带屏蔽治疗"。
static void prvServiceDisableClearAll(const char *why){
  RRES(R_DISABLE_FOOTSWITCH_CHECK);
  RRES(R_DISABLE_TEMPERATURE_CHECK);
  RRES(R_DISABLE_ESTOP_CHECK);
  RRES(R_DISABLE_INTERLOCK_CHECK);
  RRES(R_DISABLE_RFID_CHECK);
  RRES(R_DISABLE_FIBER_PROBE_CHECK);
  RRES(R_DISABLE_HUMIDITY_CHECK);
  RRES(R_DISABLE_AUTO_FAN);
  RRES(R_DISABLE_FLOW_CHECK);
  printf("%s,%d,%s:safety check disable cleared(%s)\n", __FILE__, __LINE__, __func__, why);
}

uint8_t statusSafeCheckDisabledCount(void){
  uint8_t cnt = 0U;

  cnt += (uint8_t)LD(R_DISABLE_FOOTSWITCH_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_TEMPERATURE_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_ESTOP_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_INTERLOCK_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_RFID_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_FIBER_PROBE_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_HUMIDITY_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_AUTO_FAN);
  cnt += (uint8_t)LD(R_DISABLE_FLOW_CHECK);
  return cnt;
}

//限时屏蔽项计数: 不含急停/安全联锁/光纤探测三项(所有者 2026-12-24 定案, 见文件头口径说明)
static uint8_t prvServiceDisableTimedCount(void){
  uint8_t cnt = 0U;

  cnt += (uint8_t)LD(R_DISABLE_FOOTSWITCH_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_TEMPERATURE_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_RFID_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_HUMIDITY_CHECK);
  cnt += (uint8_t)LD(R_DISABLE_AUTO_FAN);
  cnt += (uint8_t)LD(R_DISABLE_FLOW_CHECK);
  return cnt;
}

//会话超时只解除"限时屏蔽项"; 急停/安全联锁/光纤探测三项的屏蔽在工程模式下无限期保持
static void prvServiceDisableClearTimed(const char *why){
  RRES(R_DISABLE_FOOTSWITCH_CHECK);
  RRES(R_DISABLE_TEMPERATURE_CHECK);
  RRES(R_DISABLE_RFID_CHECK);
  RRES(R_DISABLE_HUMIDITY_CHECK);
  RRES(R_DISABLE_AUTO_FAN);
  RRES(R_DISABLE_FLOW_CHECK);
  printf("%s,%d,%s:timed safety check disable cleared(%s, estop/interlock/fiber kept)\n", __FILE__, __LINE__, __func__, why);
}

static void prvServiceDisableGuard(void){
  static uint32_t s_disableStartMs = 0U;
  static uint8_t s_disableTiming = 0U;
  const uint32_t timeoutMs = (uint32_t)CONFIG_SERVICE_DISABLE_TIMEOUT_MIN * 60000U;

  if(statusSafeCheckDisabledCount() == 0U){
    s_disableTiming = 0U;
    return;
  }
  if(!LD(R_ENGINEER_MODE)){//不是工程模式: 屏蔽视为遗留, 立刻全清(含不限时三项)
    prvServiceDisableClearAll("not engineer mode");
    s_disableTiming = 0U;
    return;
  }
  //只对"限时屏蔽项"计时: 急停/安全联锁/光纤探测三项屏蔽在工程模式下不限时(2026-12-24 定案)
  if(prvServiceDisableTimedCount() == 0U){
    s_disableTiming = 0U;
    return;
  }
  //计时口径: 按真实时长累计(HAL_GetTick 无符号差值, 抗回绕), 不再数 SPCOIL_PS1MINS 的脉冲。
  //该线圈每 60 s FLIP 一次而 LDP 取上升沿, 实际 120 s 才一拍: 原实现 30 分钟配置要 62 分钟才清(审计 MS-01)
  if(s_disableTiming == 0U){
    s_disableStartMs = HAL_GetTick();
    s_disableTiming = 1U;
    return;
  }
  if((HAL_GetTick() - s_disableStartMs) >= timeoutMs){//会话超时, 自动解除限时屏蔽项
    prvServiceDisableClearTimed("service session timeout");
    s_disableTiming = 0U;
  }
}
// 脚踏源"插入后再武装"(DEF-SW-010, 2026-12-15): 某源从不在位变在位(有线脚踏插回/适配器重枚举)时,
// 若踏板仍被踩着, 该源不得参与 press 合成, 必须先看到一次"松开"才武装, 否则插回瞬间会被当成一次
// 新的踩下, 在 READY 等待触发步立刻复燃激光(安全规范禁止中断后自动恢复出光)
static bool prvFswArm(bool plug, bool press, bool armed){
  if(!plug){//不在位: 解除武装, 且"在位期间是否松开过"清零, 必须重新经历 在位+松开
    return false;
  }
  if(!press){//在位且当前未见踩下: 记为已松开, 允许后续踩下
    return true;
  }
  return armed;//在位且已踩下: 保持原武装状态(未武装则拒绝本次按压)
}

static bool s_fswWiredArmed = false;//有线脚踏源武装状态
static bool s_fswWfswArmed = false;//无线脚踏源武装状态
static bool s_fswEmuArmed = false;//工程模式仿真脚踏源武装状态

// "在用脚踏源被拔出"故障(2026-12-15 所有者定案, DEF-SW-010): 任一路从"见过在位"变为不在位即置位,
// 即使还有其它源在位也不得放宽(AI_RULES 10.4); 该位并入 R_FAULT, 使状态机退出 READY 回待机并报警
static bool s_fswWiredSeen = false;//有线脚踏曾经在位
static bool s_fswWfswSeen = false;//无线适配器曾在线
static bool s_fswSrcLost = false;//当前存在"在用源被拔出"

bool statusFootswitchSrcLost(void){
  return s_fswSrcLost;
}

// ***************************************************************************
void statusLoop(void){//温度轮询轮询
  bool flag;
  bool fswPlug;//脚踏在位合成(AI_RULES 10.4 三源并存)
  bool fswPress;//脚踏踩下合成(AI_RULES 10.4 三源并存)
#if CONFIG_SPLC_USING_HDC1080
  int16_t temp, humi;
  if(LDP(SPCOIL_PS1000MS)){//PS1000MS 是 FLIP 位, LDP 上升沿实际 2 秒一次(见 AI_RULES 21.1)
    hdc1080_read(&temp, &humi);
    NVRAM0[EM_HDC1080_TEMP] = temp;
    NVRAM0[EM_HDC1080_HUMIDITY] = humi;
  }
#endif
  //核心温度检测
  if(NVRAM0[EM_LASER_A_DIODE_TEMP] > CONFIG_LASER_A_DIODE_TEMP_HIGH){//激光器过热
    SSET(R_LASER_A_DIODE_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_DIODE_TEMP] < (CONFIG_LASER_A_DIODE_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_A_DIODE_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_DIODE_TEMP] < CONFIG_LASER_A_DIODE_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_A_DIODE_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_A_DIODE_TEMP] > CONFIG_LASER_A_DIODE_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_A_DIODE_TEMP_LOW);
  }
  if(LDP(R_LASER_A_DIODE_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER A DIODE TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_A_DIODE_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER A DIODE TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //核心温度检测
  if(NVRAM0[EM_LASER_B_DIODE_TEMP] > CONFIG_LASER_B_DIODE_TEMP_HIGH){//激光器过热
    SSET(R_LASER_B_DIODE_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_DIODE_TEMP] < (CONFIG_LASER_B_DIODE_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_B_DIODE_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_DIODE_TEMP] < CONFIG_LASER_B_DIODE_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_B_DIODE_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_B_DIODE_TEMP] > CONFIG_LASER_B_DIODE_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_B_DIODE_TEMP_LOW);
  }
  if(LDP(R_LASER_B_DIODE_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER B DIODE TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_B_DIODE_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER B DIODE TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //耦合温度检测
  if(NVRAM0[EM_LASER_A_COUPLER_TEMP] > CONFIG_LASER_A_COUPLER_TEMP_HIGH){//激光器过热
    SSET(R_LASER_A_COUPLER_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_COUPLER_TEMP] < (CONFIG_LASER_A_COUPLER_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_A_COUPLER_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_COUPLER_TEMP] < CONFIG_LASER_A_COUPLER_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_A_COUPLER_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_A_COUPLER_TEMP] > CONFIG_LASER_A_COUPLER_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_A_COUPLER_TEMP_LOW);
  }
  if(LDP(R_LASER_A_COUPLER_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER A COUPLER TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_A_COUPLER_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER A COUPLER TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //耦合器温度检测
  if(NVRAM0[EM_LASER_B_COUPLER_TEMP] > CONFIG_LASER_B_COUPLER_TEMP_HIGH){//激光器过热
    SSET(R_LASER_B_COUPLER_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_COUPLER_TEMP] < (CONFIG_LASER_B_COUPLER_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_B_COUPLER_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_COUPLER_TEMP] < CONFIG_LASER_B_COUPLER_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_B_COUPLER_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_B_COUPLER_TEMP] > CONFIG_LASER_B_COUPLER_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_B_COUPLER_TEMP_LOW);
  }
  if(LDP(R_LASER_B_COUPLER_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER B COUPLER TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_B_COUPLER_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER B COUPLER TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //晶体温度检测
  if(NVRAM0[EM_LASER_A_CRYST0_TEMP] > CONFIG_LASER_A_CRYST0_TEMP_HIGH){//激光器过热
    SSET(R_LASER_A_CRYST0_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_CRYST0_TEMP] < (CONFIG_LASER_A_CRYST0_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_A_CRYST0_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_CRYST0_TEMP] < CONFIG_LASER_A_CRYST0_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_A_CRYST0_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_A_CRYST0_TEMP] > CONFIG_LASER_A_CRYST0_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_A_CRYST0_TEMP_LOW);
  }
  if(LDP(R_LASER_A_CRYST0_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER A CRYST0 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_A_CRYST0_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER A CRYST0 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //晶体温度检测
  if(NVRAM0[EM_LASER_A_CRYST1_TEMP] > CONFIG_LASER_A_CRYST1_TEMP_HIGH){//激光器过热
    SSET(R_LASER_A_CRYST1_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_CRYST1_TEMP] < (CONFIG_LASER_A_CRYST1_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_A_CRYST1_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_A_CRYST1_TEMP] < CONFIG_LASER_A_CRYST1_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_A_CRYST1_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_A_CRYST1_TEMP] > CONFIG_LASER_A_CRYST1_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_A_CRYST1_TEMP_LOW);
  }
  if(LDP(R_LASER_A_CRYST1_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER A CRYST1 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_A_CRYST1_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER A CRYST1 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //晶体温度检测
  if(NVRAM0[EM_LASER_B_CRYST0_TEMP] > CONFIG_LASER_B_CRYST0_TEMP_HIGH){//激光器过热
    SSET(R_LASER_B_CRYST0_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_CRYST0_TEMP] < (CONFIG_LASER_B_CRYST0_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_B_CRYST0_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_CRYST0_TEMP] < CONFIG_LASER_B_CRYST0_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_B_CRYST0_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_B_CRYST0_TEMP] > CONFIG_LASER_B_CRYST0_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_B_CRYST0_TEMP_LOW);
  }
  if(LDP(R_LASER_B_CRYST0_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER B CRYST0 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_B_CRYST0_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER B CRYST0 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //晶体温度检测
  if(NVRAM0[EM_LASER_B_CRYST1_TEMP] > CONFIG_LASER_B_CRYST1_TEMP_HIGH){//激光器过热
    SSET(R_LASER_B_CRYST1_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_CRYST1_TEMP] < (CONFIG_LASER_B_CRYST1_TEMP_HIGH - 50)){//激光器恢复正常温度
    RRES(R_LASER_B_CRYST1_TEMP_HIGH);
  }
  if(NVRAM0[EM_LASER_B_CRYST1_TEMP] < CONFIG_LASER_B_CRYST1_TEMP_LOW){//激光器低温保护
    SSET(R_LASER_B_CRYST1_TEMP_LOW);
  }
  if(NVRAM0[EM_LASER_B_CRYST1_TEMP] > CONFIG_LASER_B_CRYST1_TEMP_LOW + 50){//激光器恢复正常温度
    RRES(R_LASER_B_CRYST1_TEMP_LOW);
  }
  if(LDP(R_LASER_B_CRYST1_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:LASER B CRYST1 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_LASER_B_CRYST1_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:LASER B CRYST1 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //散热器温度检测
  if(NVRAM0[EM_HT0_TEMP] > CONFIG_HT0_TEMP_HIGH){
    SSET(R_HT0_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT0_TEMP] < (CONFIG_HT0_TEMP_HIGH - 50)){
    RRES(R_HT0_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT1_TEMP] > CONFIG_HT1_TEMP_HIGH){
    SSET(R_HT1_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT1_TEMP] < (CONFIG_HT1_TEMP_HIGH - 50)){
    RRES(R_HT1_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT2_TEMP] > CONFIG_HT2_TEMP_HIGH){
    SSET(R_HT2_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT2_TEMP] < (CONFIG_HT2_TEMP_HIGH - 50)){
    RRES(R_HT2_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT3_TEMP] > CONFIG_HT3_TEMP_HIGH){
    SSET(R_HT3_TEMP_HIGH);
  }
  if(NVRAM0[EM_HT2_TEMP] < (CONFIG_HT3_TEMP_HIGH - 50)){
    RRES(R_HT3_TEMP_HIGH);
  }
  if(LDP(R_HT0_TEMP_HIGH) || LDN(R_HT0_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:HT0 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_HT1_TEMP_HIGH) || LDN(R_HT1_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:HT1 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_HT2_TEMP_HIGH) || LDN(R_HT2_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:HT2 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_HT3_TEMP_HIGH) || LDN(R_HT3_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:HT3 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  //水温检测
  if(NVRAM0[EM_HWATER_TEMP] > CONFIG_HWATER_TEMP_HIGH){
    SSET(R_HWATER_TEMP_HIGH);
  }
  if(NVRAM0[EM_HWATER_TEMP] < (CONFIG_HWATER_TEMP_HIGH - 50)){
    RRES(R_HWATER_TEMP_HIGH);
  }
  if(NVRAM0[EM_HWATER_TEMP] < CONFIG_HWATER_TEMP_LOW){
    SSET(R_HWATER_TEMP_LOW);
  }
  if(NVRAM0[EM_HWATER_TEMP] > (CONFIG_HWATER_TEMP_LOW + 50)){
    RRES(R_HWATER_TEMP_LOW);
  }
  if(NVRAM0[EM_CWATER_TEMP] > CONFIG_CWATER_TEMP_HIGH){
    SSET(R_CWATER_TEMP_HIGH);
  }
  if(NVRAM0[EM_CWATER_TEMP] < (CONFIG_CWATER_TEMP_HIGH - 50)){
    RRES(R_CWATER_TEMP_HIGH);
  }
  if(NVRAM0[EM_CWATER_TEMP] < CONFIG_CWATER_TEMP_LOW){
    SSET(R_CWATER_TEMP_LOW);
  }
  if(NVRAM0[EM_CWATER_TEMP] > (CONFIG_CWATER_TEMP_LOW + 50)){
    RRES(R_CWATER_TEMP_LOW);
  }
  if(LDP(R_HWATER_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:HWATER TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_HWATER_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:HWATER TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_CWATER_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:CWATER TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_CWATER_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:CWATER TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //环境温度检测
  if(NVRAM0[EM_AMBIENT0_TEMP] > CONFIG_AMBIENT0_TEMP_HIGH){
    SSET(R_AMBIENT0_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT0_TEMP] < (CONFIG_AMBIENT0_TEMP_HIGH - 50)){
    RRES(R_AMBIENT0_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT0_TEMP] < CONFIG_AMBIENT0_TEMP_LOW){
    SSET(R_AMBIENT0_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT0_TEMP] > (CONFIG_AMBIENT0_TEMP_LOW + 50)){
    RRES(R_AMBIENT0_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT1_TEMP] > CONFIG_AMBIENT1_TEMP_HIGH){
    SSET(R_AMBIENT1_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT1_TEMP] < (CONFIG_AMBIENT1_TEMP_HIGH - 50)){
    RRES(R_AMBIENT1_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT1_TEMP] < CONFIG_AMBIENT1_TEMP_LOW){
    SSET(R_AMBIENT1_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT1_TEMP] > (CONFIG_AMBIENT1_TEMP_LOW + 50)){
    RRES(R_AMBIENT1_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT2_TEMP] > CONFIG_AMBIENT2_TEMP_HIGH){
    SSET(R_AMBIENT2_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT2_TEMP] < (CONFIG_AMBIENT2_TEMP_HIGH - 50)){
    RRES(R_AMBIENT2_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT2_TEMP] < CONFIG_AMBIENT2_TEMP_LOW){
    SSET(R_AMBIENT2_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT2_TEMP] > (CONFIG_AMBIENT2_TEMP_LOW + 50)){
    RRES(R_AMBIENT2_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT3_TEMP] > CONFIG_AMBIENT3_TEMP_HIGH){
    SSET(R_AMBIENT3_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT3_TEMP] < (CONFIG_AMBIENT3_TEMP_HIGH - 50)){
    RRES(R_AMBIENT3_TEMP_HIGH);
  }
  if(NVRAM0[EM_AMBIENT3_TEMP] < CONFIG_AMBIENT3_TEMP_LOW){
    SSET(R_AMBIENT3_TEMP_LOW);
  }
  if(NVRAM0[EM_AMBIENT3_TEMP] > (CONFIG_AMBIENT3_TEMP_LOW + 50)){
    RRES(R_AMBIENT3_TEMP_LOW);
  }
  if(LDP(R_AMBIENT0_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:AMBIENT0 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT0_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:AMBIENT0 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT1_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:AMBIENT0 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT1_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:AMBIENT0 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT2_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:AMBIENT2 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT2_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:AMBIENT2 TEMP LOW\n",__FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT3_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:AMBIENT3 TEMP HIGH\n",__FILE__, __LINE__, __func__);
  }
  if(LDP(R_AMBIENT3_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:AMBIENT3 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //HDC1080 湿度检测
  if(NVRAM0[EM_HDC1080_HUMIDITY] > CONFIG_HDC1080_HUMIDITY_HIGH){
    SSET(R_HDC1080_HUMIDITY_HIGH);
  }
  if(NVRAM0[EM_HDC1080_HUMIDITY] > (CONFIG_HDC1080_HUMIDITY_HIGH - 50)){
    RRES(R_HDC1080_HUMIDITY_HIGH);
  }
  if(NVRAM0[EM_HDC1080_HUMIDITY] < CONFIG_HDC1080_HUMIDITY_LOW){
    SSET(R_HDC1080_HUMIDITY_LOW);
  }
  if(NVRAM0[EM_HDC1080_HUMIDITY] > (CONFIG_HDC1080_HUMIDITY_LOW + 50)){
    RRES(R_HDC1080_HUMIDITY_LOW);
  }
  if(LDP(R_HDC1080_HUMIDITY_HIGH)){
    //printf("%s,%d,%s:STATUS:HDC1080_HUMIDITY HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_HDC1080_HUMIDITY_LOW)){
    //printf("%s,%d,%s:STATUS:HDC1080_HUMIDITY LOW\n", __FILE__, __LINE__, __func__);
  }
  //HDC1080 温度检测
  if(NVRAM0[EM_HDC1080_TEMP] > CONFIG_HDC1080_TEMP_HIGH){
    SSET(R_HDC1080_TEMP_HIGH);
  }
  if(NVRAM0[EM_HDC1080_TEMP] > (CONFIG_HDC1080_TEMP_HIGH - 50)){
    RRES(R_HDC1080_TEMP_HIGH);
  }
  if(NVRAM0[EM_HDC1080_TEMP] < CONFIG_HDC1080_TEMP_LOW){
    SSET(R_HDC1080_TEMP_LOW);
  }
  if(NVRAM0[EM_HDC1080_TEMP] > (CONFIG_HDC1080_TEMP_LOW + 50)){
    RRES(R_HDC1080_TEMP_LOW);
  }
  if(LDP(R_HDC1080_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:HDC1080 TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_HDC1080_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:HDC1080 TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //DHT11 湿度检测
  if(NVRAM0[EM_DHT11_HUMIDITY] > CONFIG_DHT11_HUMIDITY_HIGH){
    SSET(R_DHT11_HUMIDITY_HIGH);
  }
  if(NVRAM0[EM_DHT11_HUMIDITY] > (CONFIG_DHT11_HUMIDITY_HIGH - 50)){
    RRES(R_DHT11_HUMIDITY_HIGH);
  }
  if(NVRAM0[EM_DHT11_HUMIDITY] < CONFIG_DHT11_HUMIDITY_LOW){
    SSET(R_DHT11_HUMIDITY_LOW);
  }
  if(NVRAM0[EM_DHT11_HUMIDITY] > (CONFIG_DHT11_HUMIDITY_LOW + 50)){
    RRES(R_DHT11_HUMIDITY_LOW);
  }
  if(LDP(R_DHT11_HUMIDITY_HIGH)){
    //printf("%s,%d,%s:STATUS:DHT11 HUMIDITY HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_DHT11_HUMIDITY_LOW)){
    //printf("%s,%d,%s:STATUS:DHT11 HUMIDITY LOW\n", __FILE__, __LINE__, __func__);
  }
  //DHT11 温度检测
  if(NVRAM0[EM_DHT11_TEMP] > CONFIG_DHT11_TEMP_HIGH){
    SSET(R_DHT11_TEMP_HIGH);
  }
  if(NVRAM0[EM_DHT11_TEMP] > (CONFIG_DHT11_TEMP_HIGH - 50)){
    RRES(R_DHT11_TEMP_HIGH);
  }
  if(NVRAM0[EM_DHT11_TEMP] < CONFIG_DHT11_TEMP_LOW){
    SSET(R_DHT11_TEMP_LOW);
  }
  if(NVRAM0[EM_DHT11_TEMP] > (CONFIG_DHT11_TEMP_LOW + 50)){
    RRES(R_DHT11_TEMP_LOW);
  }
  if(LDP(R_DHT11_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:DHT11_TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_DHT11_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:DHT11_TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //处理器温度检测
  if(NVRAM0[EM_MCU_TEMP] > CONFIG_MCU_TEMP_HIGH){
    SSET(R_MCU_TEMP_HIGH);
  }
  if(NVRAM0[EM_MCU_TEMP] < (CONFIG_MCU_TEMP_HIGH - 50)){
    RRES(R_MCU_TEMP_HIGH);
  }
  if(NVRAM0[EM_MCU_TEMP] < CONFIG_MCU_TEMP_LOW){
    SSET(R_MCU_TEMP_LOW);
  }
  if(NVRAM0[EM_MCU_TEMP] > (CONFIG_MCU_TEMP_LOW + 50)){
    RRES(R_MCU_TEMP_LOW);
  }
  if(LDP(R_MCU_TEMP_HIGH)){
    //printf("%s,%d,%s:STATUS:MCU TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_MCU_TEMP_LOW)){
    //printf("%s,%d,%s:STATUS:MCU TEMP LOW\n", __FILE__, __LINE__, __func__);
  }
  //主电池温度
  if(NVRAM0[EM_MBAT_TEMP] > CONFIG_MBAT_TEMP_HIGH){
    SSET(R_MBAT_TEMP_HIGH);
  }
  if(NVRAM0[EM_MBAT_TEMP] < (CONFIG_MBAT_TEMP_HIGH - 50)){
    RRES(R_MBAT_TEMP_HIGH);
  }
  if(NVRAM0[EM_MBAT_TEMP] < CONFIG_MBAT_TEMP_LOW){
    SSET(R_MBAT_TEMP_LOW);
  }
  if(NVRAM0[EM_MBAT_TEMP] > (CONFIG_MBAT_TEMP_LOW + 50)){
    RRES(R_MBAT_TEMP_LOW);
  }
  if(LDP(R_MBAT_TEMP_HIGH)){
    printf("%s,%d,%s:STATUS:MBAT TEMP HIGH\n", __FILE__, __LINE__, __func__);
  }
  if(LDP(R_MBAT_TEMP_LOW)){
    printf("%s,%d,%s:STATUS:MBAT TEMP LOW\n", __FILE__, __LINE__, __func__);
  }

  flag = 0;
  flag |= LD(R_LASER_A_DIODE_TEMP_HIGH);
  flag |= LD(R_LASER_A_DIODE_TEMP_LOW);
  flag |= LD(R_LASER_B_DIODE_TEMP_HIGH);
  flag |= LD(R_LASER_B_DIODE_TEMP_LOW);

  flag |= LD(R_LASER_A_COUPLER_TEMP_HIGH);
  flag |= LD(R_LASER_A_COUPLER_TEMP_LOW);
  flag |= LD(R_LASER_B_COUPLER_TEMP_HIGH);
  flag |= LD(R_LASER_B_COUPLER_TEMP_LOW);

  flag |= LD(R_LASER_A_CRYST0_TEMP_HIGH);
  flag |= LD(R_LASER_A_CRYST0_TEMP_LOW);
  flag |= LD(R_LASER_A_CRYST1_TEMP_HIGH);
  flag |= LD(R_LASER_A_CRYST1_TEMP_LOW);

  flag |= LD(R_LASER_B_CRYST0_TEMP_HIGH);
  flag |= LD(R_LASER_B_CRYST0_TEMP_LOW);
  flag |= LD(R_LASER_B_CRYST1_TEMP_HIGH);
  flag |= LD(R_LASER_B_CRYST1_TEMP_LOW);
  flag |= LD(R_HT0_TEMP_HIGH);
  flag |= LD(R_HT1_TEMP_HIGH);
  flag |= LD(R_HT2_TEMP_HIGH);
  flag |= LD(R_HT3_TEMP_HIGH);

  flag |= LD(R_HWATER_TEMP_HIGH);
  flag |= LD(R_HWATER_TEMP_LOW);
  flag |= LD(R_CWATER_TEMP_HIGH);
  flag |= LD(R_CWATER_TEMP_LOW);
  flag |= LD(R_AMBIENT0_TEMP_HIGH);
  flag |= LD(R_AMBIENT0_TEMP_LOW);
  flag |= LD(R_AMBIENT1_TEMP_HIGH);
  flag |= LD(R_AMBIENT1_TEMP_LOW);
  flag |= LD(R_AMBIENT2_TEMP_HIGH);
  flag |= LD(R_AMBIENT2_TEMP_LOW);
  flag |= LD(R_AMBIENT3_TEMP_HIGH);
  flag |= LD(R_AMBIENT3_TEMP_LOW);
  flag |= LD(R_HDC1080_TEMP_HIGH);
  flag |= LD(R_HDC1080_TEMP_LOW);

  flag |= LD(R_DHT11_TEMP_HIGH);
  flag |= LD(R_DHT11_TEMP_LOW);

  flag |= LD(R_MCU_TEMP_HIGH);
  flag |= LD(R_MCU_TEMP_LOW);
  flag |= LD(R_MBAT_TEMP_HIGH);
  flag |= LD(R_MBAT_TEMP_LOW);

  if(LD(R_DISABLE_TEMPERATURE_CHECK)){//屏蔽温度报警
    RRES(R_TEMP_FAULT);
  }
  else{
    if(flag){
      SSET(R_TEMP_FAULT);
    }
    else{
      RRES(R_TEMP_FAULT);
    }
  }

  flag = 0;
  flag |= LD(R_HDC1080_HUMIDITY_HIGH);
  flag |= LD(R_HDC1080_HUMIDITY_LOW);
  flag |= LD(R_DHT11_HUMIDITY_HIGH);
  flag |= LD(R_DHT11_HUMIDITY_LOW);
  if(LD(R_DISABLE_INTERLOCK_CHECK)){
    RRES(R_HUMIDITY_FALUT);
  }
  else{
    if(flag){
      SSET(R_HUMIDITY_FALUT);
    }
    else{
      RRES(R_HUMIDITY_FALUT);
    }
  }

  flag = 0;
  flag |= LD(R_HWATER_FLOW_LOW);
  flag |= LD(R_CWATER_FLOW_LOW);
  if(LD(R_DISABLE_FLOW_CHECK)){
        RRES(R_FLOW_FAULT);
  }
  else{
    if(flag){
      SSET(R_FLOW_FAULT);
    }
    else{
      RRES(R_FLOW_FAULT);
    }
  }

  //脚踏检测(AI_RULES 10.4): 工程模式仿真脚踏与"被选中的物理源"(有线/无线, 由 MR_FOOTSWITCH_WIRELESS 选择)并存, 任一踩下即出光, 全松才停光
  //DEF-SW-010: 每个源先过"插入后再武装", 插回时仍被踩住不采信为踩下, 必须先松开再踩
  fswPlug = false;
  fswPress = false;
  s_fswEmuArmed = prvFswArm(LD(R_ENGINEER_MODE), LD(R_EMULATOR_FSW_PRESS), s_fswEmuArmed);
  if(LD(R_ENGINEER_MODE)){//工程模式: 仿真脚踏可用, 但不再替代物理/无线脚踏
    fswPlug = true;
    if(s_fswEmuArmed && LD(R_EMULATOR_FSW_PRESS)){
      fswPress = true;
    }
  }
  if(LD(R_DISABLE_FOOTSWITCH_CHECK)){//屏蔽脚踏插入探测: 屏幕激光发射按键控制出光
    fswPlug = true;
    if(LD(R_HMI_FOOTSWITCH_PRESS)){
      fswPress = true;
    }
  }
  else{
    if(LD(MR_FOOTSWITCH_WIRELESS)){//无线脚踏模式: 只有无线源参与合成, 同场踩有线踏板无动作
      s_fswWfswArmed = prvFswArm(LD(SPCOIL_WFSWITCH_PLUG), LD(SPCOIL_WFSWITCH_NO), s_fswWfswArmed);
      if(LD(SPCOIL_WFSWITCH_PLUG)){//无线适配器在线
        fswPlug = true;
        if(s_fswWfswArmed && LD(SPCOIL_WFSWITCH_NO)){
          fswPress = true;
        }
      }
    }
    else{//有线脚踏模式: 只有有线源参与合成, 有线脚踏在位时才采信, 未接时NO悬空不采信
      s_fswWiredArmed = prvFswArm(LD(X_FOOTSWITCH_NC), LD(X_FOOTSWITCH_NO), s_fswWiredArmed);
      if(LD(X_FOOTSWITCH_NC)){
        fswPlug = true;
        if(s_fswWiredArmed && LD(X_FOOTSWITCH_NO)){
          fswPress = true;
        }
      }
    }
  }
  //在用源被拔出: 有线插头(站台踏板插座)或无线适配器, 任一路掉线按故障处理, 不因另一路在位而放宽
  if(LD(X_FOOTSWITCH_NC)){
    s_fswWiredSeen = true;
  }
  if(LD(SPCOIL_WFSWITCH_PLUG)){
    s_fswWfswSeen = true;
  }
  if(LD(R_DISABLE_FOOTSWITCH_CHECK)){//屏幕按键出光(脚踏检测被屏蔽)时不报脚踏拔出
    s_fswSrcLost = false;
  }
  else if(s_fswWiredSeen && (!LD(X_FOOTSWITCH_NC))){
    s_fswSrcLost = true;
  }
  else if(s_fswWfswSeen && (!LD(SPCOIL_WFSWITCH_PLUG))){
    s_fswSrcLost = true;
  }
  else{
    s_fswSrcLost = false;
  }
  if(fswPlug){
    SSET(R_FOOTSWITCH_PLUG);
  }
  else{
    RRES(R_FOOTSWITCH_PLUG);
  }
  if(fswPress){
    SSET(R_FOOTSWITCH_PRESS);
  }
  else{
    RRES(R_FOOTSWITCH_PRESS);
  }

  //无线脚踏模式: 适配器不在线(USB未枚举)按故障处理, 待机页显示 ERR_WIRELESS_ADAPTER_INVALID 并报警
  if(LD(MR_FOOTSWITCH_WIRELESS) && (!LD(SPCOIL_WFSWITCH_PLUG))){
    SSET(R_WIRELESS_ADAPTER_FAULT);
  }
  else{
    RRES(R_WIRELESS_ADAPTER_FAULT);
  }

  //屏蔽光纤探测器
  if(LD(R_DISABLE_FIBER_PROBE_CHECK)){
    SSET(R_FIBER_PROBE);
  }
  else{
    if(LD(X_FIBER_PROBE)){
      SSET(R_FIBER_PROBE);
    }
    else{
      RRES(R_FIBER_PROBE);
    }
  }

  if(LD(R_DISABLE_RFID_CHECK)){//屏蔽光纤RFID探测
    SSET(R_RFID_PASS);
  }

  if(LD(R_DISABLE_ESTOP_CHECK)){//屏蔽紧急停止开关
    SSET(R_ESTOP);
  }
  else{
    if(LDB(X_ESTOP_NC)){

      SSET(R_ESTOP);
    }
    else{
      RRES(R_ESTOP);
    }
  }

  //屏蔽安全联锁
  if(LD(R_DISABLE_INTERLOCK_CHECK)){
    SSET(R_INTERLOCK);
  }
  else{
    if(deviceConfig.normalOpenInterLock == 1){//常开连锁
      if(LD(X_INTERLOCK_NC)){
        SSET(R_INTERLOCK);
      }
      else{
        RRES(R_INTERLOCK);
      }
    }
    else{//常闭连锁
      if(LD(X_INTERLOCK_NC)){
        RRES(R_INTERLOCK);
      }
      else{
        SSET(R_INTERLOCK);
      }
    }
  }
  prvServiceDisableGuard();//服务会话屏蔽的兜底复位(必须在故障聚合之前)
  flag = 0;
  flag |= LD(R_TEMP_FAULT);
  flag |= LD(R_HUMIDITY_FALUT);
  flag |= LD(R_FLOW_FAULT);
  flag |= LDB(R_FOOTSWITCH_PLUG);
  flag |= s_fswSrcLost;//在用脚踏源被拔出(有线插头/无线适配器): 与脚踏拔出同级, 退出 READY 并报警
  flag |= LD(R_WIRELESS_ADAPTER_FAULT);
  flag |= LDB(R_FIBER_PROBE);
  //flag |= LDB(R_RFID_PASS);
  flag |= LD(R_ESTOP);
  flag |= LD(R_INTERLOCK);
  if(flag){
    SSET(R_FAULT);
  }
  else{
    RRES(R_FAULT);
  }

#ifndef LYPE_2V0_20260703_M450
  if(LD(R_FAULT)){
    RRES(Y_GREEN_LED);//关闭绿灯
    RRES(Y_BLUE_LED);//关闭黄灯
    SSET(Y_RED_LED);//打开红灯
  }
  else if(LD(R_LASER_FALG_EMITING)){
    //出光中: 绿灯 500ms 闪烁(与"待机就绪=绿灯常亮"明确区分), 提示当前为辐射危险状态
    //依据: GB 9706.1-2020 7.1.2 / GB 9706.222-2022 201.7.1(状态指示应可从安全距离辨识)
    if(LD(SPCOIL_PS500MS)){
      SSET(Y_GREEN_LED);//打开绿灯
    }
    else{
      RRES(Y_GREEN_LED);//关闭绿灯
    }
    SSET(Y_BLUE_LED);//第二色指示"正在出光"(颜色与待机常亮互斥; 该灯未贴装时仍有绿灯闪烁可辨)
    RRES(Y_RED_LED);//关闭红灯
  }
  else{
    SSET(Y_GREEN_LED);//打开绿灯
    RRES(Y_BLUE_LED);//关闭黄灯
    RRES(Y_RED_LED);//关闭红灯
  }
#else
  if(LD(R_FAULT)){
    SSET(Y_RED_LED);//打开红灯
  }
  else{
    RRES(Y_RED_LED);
  }
  if(LaserFlag_Emiting){
    SSET(Y_YELLOW_LED);
  }
  else{
    RRES(Y_YELLOW_LED);
  }
#endif
}






