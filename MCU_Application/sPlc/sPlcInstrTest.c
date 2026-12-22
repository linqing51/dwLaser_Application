// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
// sPlcInstrTest.c - sPLC 指令功能测试(CLI 命令 splc_test)
// 职责: 逐条驱动 sPlcFun.c 里的指令实现并校验寄存器结果, 覆盖位/定时器/传送/
//       算术/32位/数组/模拟量换算/除法取模/比较/条件选择/移位/字逻辑/计数器/块搬移/间接寻址/Q12定标共 17 组(move/bit/incdec/arith16/arith32/array/conv/divmod/cmp/sel/shift/wtlogic/cnt/bmov/ind/q12/timer);
//       存储类与 IO 类指令会破坏掉电保持数据或改写输入输出镜像, 只登记为 SKIP 并说明原因。
//
// 安全边界(重要):
//   1. 全部测试只用 TMP 区的 IT_BASE(TMP+16) 起 16 个字作为暂存区,
//      TMP+0..15 是 TNTUC/TNTLC 内部临时寄存器, 不占用;
//   2. 位指令用 IT_BASE+15 这一字的 16 个位当线圈, 与产品线圈区(Y/SPCOIL)完全隔离,
//      不会误动激光/TEC/风扇;
//   3. 定时器指令必须写真实的 T/TD/ENA 区域, 故单独成组并要求 CONFIRM,
//      且只操作编号 63(每类最后一个), 测试前保存、测试后原样恢复;
//   4. 计数器指令只操作最后一组槽位(CONFIG_CNT_COUNT-1), 测前存原值、测后恢复;
//      计数器区不进 EPROM, 掉电即清零;
//   5. 不触碰 Flash/EPROM: NV*/FD* 全部 SKIP。
#include "cliPort.h"
#include "cli_console.h"
#include "sPlcInstrTest.h"
#include "sPlc.h"
#include "FreeRTOS.h"
#include "task.h"
#include "FreeRTOS_CLI.h"
#include "term.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>

// 测试暂存区: TMP+16 起 32 个字(TMP+0..15 供 TNTUC/TNTLC 内部使用, 不可占用)
#define IT_BASE             (TMP_START + 16)
#define IT_W(n)   ((uint16_t)(IT_BASE + (n)))
// 位指令线圈地址: 暂存区最后一个字的 16 个位
#define IT_COILW            IT_W(31)
#define IT_B(n)   ((uint16_t)(IT_COILW * 16 + (n)))
// 定时器测试编号: 每类最后一个(63), 产品扫描不使用
#define IT_TIMER_IDX        63U

static uint16_t s_itPass;
static uint16_t s_itFail;
static uint16_t s_itSkip;

#define IT_CHECK(cond) do{ \
  if(cond){ \
    s_itPass++; \
  } \
  else{ \
    s_itFail++; \
    term_printf("  FAIL  %s  (line %d)\r\n", #cond, __LINE__); \
  } \
}while(0)

static void prv_set32(uint16_t w, int32_t v){
  NVRAM0[w] = (int16_t)((uint32_t)v & 0xFFFFU);
  NVRAM0[(uint16_t)(w + 1U)] = (int16_t)(((uint32_t)v >> 16) & 0xFFFFU);
}

static int32_t prv_get32(uint16_t w){
  return (int32_t)(((uint32_t)(uint16_t)NVRAM0[w]) |
                   (((uint32_t)(uint16_t)NVRAM0[(uint16_t)(w + 1U)]) << 16));
}

static void prv_clearScratch(void){
  uint16_t i;

  for(i = IT_BASE; i <= IT_W(31); i++){
    NVRAM0[i] = 0;
    NVRAM1[i] = 0;
  }
}

// ---------------------------------------------------------------------------
// 组1: 传送/清零 CLR CLRD MOV MOVD
// ---------------------------------------------------------------------------
static void prv_testMove(void){
  prv_clearScratch();
  NVRAM0[IT_W(0)] = 0x1234;
  CLR(IT_W(0));
  IT_CHECK(NVRAM0[IT_W(0)] == 0);

  prv_set32(IT_W(0), 0x12345678);
  CLRD(IT_W(0));
  IT_CHECK((NVRAM0[IT_W(0)] == 0) && (NVRAM0[IT_W(1)] == 0));

  NVRAM0[IT_W(2)] = -1234;
  NVRAM0[IT_W(3)] = 0;
  MOV(IT_W(3), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(3)] == -1234);

  prv_set32(IT_W(4), -123456789);
  prv_set32(IT_W(6), 0);
  MOVD(IT_W(6), IT_W(4));
  IT_CHECK(prv_get32(IT_W(6)) == -123456789);
}

// ---------------------------------------------------------------------------
// 组2: 位指令 OUT SSET RRES FLIP LD LDB LDP LDN ORG
// ---------------------------------------------------------------------------
static void prv_testBit(void){
  prv_clearScratch();
  ORG(0U);// 无内部状态, 只验证可安全调用

  SSET(IT_B(0));
  IT_CHECK((NVRAM0[IT_COILW] & 0x0001U) != 0U);
  IT_CHECK(LD(IT_B(0)) == 1U);
  IT_CHECK(LDB(IT_B(0)) == 0U);

  RRES(IT_B(0));
  IT_CHECK((NVRAM0[IT_COILW] & 0x0001U) == 0U);
  IT_CHECK(LDB(IT_B(0)) == 1U);

  FLIP(IT_B(0));
  IT_CHECK(LD(IT_B(0)) == 1U);
  FLIP(IT_B(0));
  IT_CHECK(LD(IT_B(0)) == 0U);

  OUT(IT_B(5));
  IT_CHECK(LD(IT_B(5)) == 1U);
  RRES(IT_B(5));

  // 边沿指令依赖 NVRAM1 镜像: 成对写入后再判定, 期间关调度避免扫描镜像刷新
  taskENTER_CRITICAL();
  NVRAM0[IT_COILW] = 0x0080U;// bit7 = 1
  NVRAM1[IT_COILW] = 0x0000U;// 上次 = 0
  IT_CHECK(LDP(IT_B(7)) == 1U);// 上升沿
  IT_CHECK(LDN(IT_B(7)) == 0U);
  NVRAM1[IT_COILW] = 0x0080U;// 上次 = 1, 本次 = 1
  IT_CHECK(LDP(IT_B(7)) == 0U);
  NVRAM1[IT_COILW] = 0x0080U;
  NVRAM0[IT_COILW] = 0x0000U;// 本次 = 0
  IT_CHECK(LDN(IT_B(7)) == 1U);// 下降沿
  IT_CHECK(LDP(IT_B(7)) == 0U);
  taskEXIT_CRITICAL();
}

// ---------------------------------------------------------------------------
// 组3: 自增减 ADD1 ADDS1 DEC1 DECS1 ADL1 ADLS1 DEL1 DELS1
// ---------------------------------------------------------------------------
static void prv_testIncDec(void){
  prv_clearScratch();
  NVRAM0[IT_W(0)] = 100;
  ADD1(IT_W(0));
  IT_CHECK(NVRAM0[IT_W(0)] == 101);
  DEC1(IT_W(0));
  IT_CHECK(NVRAM0[IT_W(0)] == 100);

  NVRAM0[IT_W(0)] = SHRT_MAX;
  ADDS1(IT_W(0));
  IT_CHECK(NVRAM0[IT_W(0)] == SHRT_MAX);
  NVRAM0[IT_W(0)] = SHRT_MIN;
  DECS1(IT_W(0));
  IT_CHECK(NVRAM0[IT_W(0)] == SHRT_MIN);

  prv_set32(IT_W(2), 100000);
  ADL1(IT_W(2));
  IT_CHECK(prv_get32(IT_W(2)) == 100001);
  DEL1(IT_W(2));
  IT_CHECK(prv_get32(IT_W(2)) == 100000);

  prv_set32(IT_W(2), LONG_MAX);
  ADLS1(IT_W(2));
  IT_CHECK(prv_get32(IT_W(2)) == LONG_MAX);
  prv_set32(IT_W(2), LONG_MIN);
  DELS1(IT_W(2));
  IT_CHECK(prv_get32(IT_W(2)) == LONG_MIN);
}

// ---------------------------------------------------------------------------
// 组4: 16位算术 ADD16 ADDS16 SUB16 SUBS16 MULT16 MULTS16 ABS16 LIMS16 SWAP
// ---------------------------------------------------------------------------
static void prv_testArith16(void){
  prv_clearScratch();
  NVRAM0[IT_W(0)] = 1000;
  NVRAM0[IT_W(1)] = 2345;
  ADD16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 3345);
  SUB16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == -1345);

  NVRAM0[IT_W(0)] = 30000;
  NVRAM0[IT_W(1)] = 30000;
  ADDS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == SHRT_MAX);
  NVRAM0[IT_W(0)] = -30000;
  NVRAM0[IT_W(1)] = 10000;
  SUBS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == SHRT_MIN);

  NVRAM0[IT_W(0)] = 100;
  NVRAM0[IT_W(1)] = 300;
  MULT16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == (int16_t)(30000));
  NVRAM0[IT_W(0)] = 300;
  NVRAM0[IT_W(1)] = 300;
  MULTS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == SHRT_MAX);
  NVRAM0[IT_W(0)] = -300;
  NVRAM0[IT_W(1)] = 300;
  MULTS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == SHRT_MIN);
  MULT16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == (uint16_t)(-90000 & 0xFFFF));

  NVRAM0[IT_W(0)] = -1234;
  ABS16(IT_W(1), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(1)] == 1234);
  NVRAM0[IT_W(0)] = SHRT_MIN;
  ABS16(IT_W(1), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(1)] == SHRT_MAX);

  // LIMS16(src, min, max): 越上限压到 max, 越下限压到 min
  NVRAM0[IT_W(1)] = -500;
  NVRAM0[IT_W(2)] = 500;
  NVRAM0[IT_W(0)] = 900;
  LIMS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(0)] == 500);
  NVRAM0[IT_W(0)] = -900;
  LIMS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(0)] == -500);
  NVRAM0[IT_W(0)] = 123;
  LIMS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(0)] == 123);

  // SWAP: 交换高低字节(0x12,0x34 -> 0x3412)
  NVRAM0[IT_W(0)] = 0x1234;
  SWAP(IT_W(1), IT_W(0));
  IT_CHECK((uint16_t)NVRAM0[IT_W(1)] == 0x3412U);
  NVRAM0[IT_W(0)] = 0x00AB;
  SWAP(IT_W(1), IT_W(0));
  IT_CHECK((uint16_t)NVRAM0[IT_W(1)] == 0xAB00U);
  NVRAM0[IT_W(0)] = 0xABCD;
  SWAP(IT_W(1), IT_W(0));
  IT_CHECK((uint16_t)NVRAM0[IT_W(1)] == 0xCDABU);
}

// ---------------------------------------------------------------------------
// 组5: 32位算术 ADD32 ADDS32 ADDS32D SUB32 MULT32 ABS32
// ---------------------------------------------------------------------------
static void prv_testArith32(void){
  prv_clearScratch();
  prv_set32(IT_W(0), 100000);
  prv_set32(IT_W(2), 23456);
  ADD32(IT_W(0), IT_W(2), IT_W(4));
  IT_CHECK(prv_get32(IT_W(4)) == 123456);
  SUB32(IT_W(0), IT_W(2), IT_W(4));
  IT_CHECK(prv_get32(IT_W(4)) == 76544);

  prv_set32(IT_W(0), LONG_MAX - 10);
  prv_set32(IT_W(2), 100);
  ADDS32(IT_W(0), IT_W(2), IT_W(4));
  {
    int32_t g = prv_get32(IT_W(4));
    if(g != LONG_MAX){
      s_itFail++;
      term_printf("  FAIL  ADDS32 sat+  got %ld, expect %ld\r\n", (long)g, (long)LONG_MAX);
    }
    else{
      s_itPass++;
    }
  }
  prv_set32(IT_W(0), LONG_MIN + 10);
  prv_set32(IT_W(2), -100);
  ADDS32(IT_W(0), IT_W(2), IT_W(4));
  {
    int32_t g = prv_get32(IT_W(4));
    if(g != LONG_MIN){
      s_itFail++;
      term_printf("  FAIL  ADDS32 sat-  got %ld, expect %ld\r\n", (long)g, (long)LONG_MIN);
    }
    else{
      s_itPass++;
    }
  }

  // ADDS32D: D(32) = Sa(32) + Sb(16)
  prv_set32(IT_W(0), 100000);
  NVRAM0[IT_W(2)] = -5000;
  ADDS32D(IT_W(0), IT_W(2), IT_W(4));
  IT_CHECK(prv_get32(IT_W(4)) == 95000);

  // MULT32: 1000 * -1000 = -1000000
  prv_set32(IT_W(0), 1000);
  prv_set32(IT_W(2), -1000);
  MULT32(IT_W(0), IT_W(2), IT_W(4));
  IT_CHECK(prv_get32(IT_W(4)) == -1000000);

  prv_set32(IT_W(0), -123456);
  ABS32(IT_W(2), IT_W(0));
  IT_CHECK(prv_get32(IT_W(2)) == 123456);
}

// ---------------------------------------------------------------------------
// 组6: 数组指令 SUM16 UMAX16 UMIN16 SMAX16 SMIN16 BCPY
// ---------------------------------------------------------------------------
static void prv_testArray(void){
  uint16_t i;

  // 数组元素放 IT_W(0..3), 元素个数放 IT_W(5), 结果放 IT_W(6)/IT_W(8)
  NVRAM0[IT_W(0)] = 100;
  NVRAM0[IT_W(1)] = -250;
  NVRAM0[IT_W(2)] = 900;
  NVRAM0[IT_W(3)] = 40;
  NVRAM0[IT_W(5)] = 4;// 元素数
  SUM16(IT_W(0), IT_W(5), IT_W(6));
  IT_CHECK(prv_get32(IT_W(6)) == 790);
  UMAX16(IT_W(0), IT_W(5), IT_W(8));
  IT_CHECK((uint16_t)NVRAM0[IT_W(8)] == (uint16_t)900);
  UMIN16(IT_W(0), IT_W(5), IT_W(8));
  IT_CHECK((uint16_t)NVRAM0[IT_W(8)] == (uint16_t)40);// 无符号比较下 40 最小(负数被当大数)
  SMAX16(IT_W(0), IT_W(5), IT_W(8));
  IT_CHECK(NVRAM0[IT_W(8)] == 900);
  SMIN16(IT_W(0), IT_W(5), IT_W(8));
  IT_CHECK(NVRAM0[IT_W(8)] == -250);

  // 空数组(元素数 0)时数组指令不得写入结果
  NVRAM0[IT_W(5)] = 0;
  NVRAM0[IT_W(8)] = 0x5555;
  SMAX16(IT_W(0), IT_W(5), IT_W(8));
  IT_CHECK(NVRAM0[IT_W(8)] == 0x5555);

  // BCPY: 普通复制
  for(i = 0; i < 3U; i++){
    NVRAM0[IT_W(10 + i)] = (int16_t)(100 + i);
  }
  NVRAM0[IT_W(13)] = 0;
  NVRAM0[IT_W(14)] = 0;
  NVRAM0[IT_W(15)] = 0;
  BCPY(IT_W(13), IT_W(10), 3U);
  IT_CHECK((NVRAM0[IT_W(13)] == 100) && (NVRAM0[IT_W(14)] == 101) && (NVRAM0[IT_W(15)] == 102));

  // BCPY 重叠(memmove 语义): 目标在后必须从后往前拷, 否则得到 100/100/100
  BCPY(IT_W(11), IT_W(10), 3U);
  IT_CHECK((NVRAM0[IT_W(11)] == 100) && (NVRAM0[IT_W(12)] == 101) && (NVRAM0[IT_W(13)] == 102));

  // BCPY 同址: 直接返回, 不改数据
  BCPY(IT_W(10), IT_W(10), 3U);
  IT_CHECK((NVRAM0[IT_W(10)] == 100) && (NVRAM0[IT_W(11)] == 100));
}

// ---------------------------------------------------------------------------
// 组7: 模拟量换算 TNTUC TNTLC TENV
// ---------------------------------------------------------------------------
static void prv_testConv(void){
  prv_clearScratch();

  // 上拉 NTC: 码值 2000(约半量程) 应给出合理温度(-100..100℃)
  NVRAM0[IT_W(0)] = 2000;
  NVRAM0[IT_W(1)] = 0;
  TNTUC(IT_W(1), IT_W(0), 10000.0f, 3950.0f);
  IT_CHECK((NVRAM0[IT_W(1)] > -1000) && (NVRAM0[IT_W(1)] < 1000));

  // 下拉 NTC: 同一码值的换算结果必须落在同一有效区间, 且与上拉不同(分压方向相反)
  NVRAM0[IT_W(2)] = 2000;
  NVRAM0[IT_W(3)] = 0;
  TNTLC(IT_W(3), IT_W(2), 10000.0f, 3950.0f);
  IT_CHECK((NVRAM0[IT_W(3)] > -1000) && (NVRAM0[IT_W(3)] < 1000));
  IT_CHECK(NVRAM0[IT_W(3)] != NVRAM0[IT_W(1)]);

  // MCU 内部温度: 换算结果必须落在指令内部钳位区间 -25..100℃, 且随码值单调增
  NVRAM0[IT_W(4)] = 1200;
  NVRAM0[IT_W(5)] = 0;
  TENV(IT_W(5), IT_W(4));
  IT_CHECK((NVRAM0[IT_W(5)] >= -250) && (NVRAM0[IT_W(5)] <= 1000));
  NVRAM0[IT_W(4)] = 1400;
  NVRAM0[IT_W(6)] = 0;
  TENV(IT_W(6), IT_W(4));
  IT_CHECK((NVRAM0[IT_W(6)] >= -250) && (NVRAM0[IT_W(6)] <= 1000));
  IT_CHECK(NVRAM0[IT_W(6)] >= NVRAM0[IT_W(5)]);
  // 满量程码值必须被钳到上限 100.0℃
  NVRAM0[IT_W(4)] = 4000;
  NVRAM0[IT_W(6)] = 0;
  TENV(IT_W(6), IT_W(4));
  IT_CHECK(NVRAM0[IT_W(6)] == 1000);
}

// ---------------------------------------------------------------------------
// 组8: 定时器指令 T10MS T100MS(需 CONFIRM: 会写真实 T/TD/ENA 区, 测试后恢复)
// ---------------------------------------------------------------------------
static void prv_testTimer(void){
  uint16_t wRes10 = (uint16_t)(T_10MS_START + (IT_TIMER_IDX / 16U));
  uint16_t wTd10 = (uint16_t)(TD_10MS_START + IT_TIMER_IDX);
  uint16_t wEna10 = (uint16_t)(T_10MS_ENA_START + (IT_TIMER_IDX / 16U));
  uint16_t wRes100 = (uint16_t)(T_100MS_START + (IT_TIMER_IDX / 16U));
  uint16_t wTd100 = (uint16_t)(TD_100MS_START + IT_TIMER_IDX);
  uint16_t wEna100 = (uint16_t)(T_100MS_ENA_START + (IT_TIMER_IDX / 16U));
  uint16_t mask = (uint16_t)(1U << (IT_TIMER_IDX % 16U));
  uint16_t s0[6], s1[6];
  uint16_t w[6];
  uint8_t k;

  w[0] = wRes10; w[1] = wTd10; w[2] = wEna10;
  w[3] = wRes100; w[4] = wTd100; w[5] = wEna100;
  for(k = 0; k < 6U; k++){
    s0[k] = (uint16_t)NVRAM0[w[k]];
    s1[k] = (uint16_t)NVRAM1[w[k]];
  }

  // 与 1ms 定时器 ISR 竞争: 保存/写入/判定/恢复全程关调度, 否则 TD 自增会打断断言或覆盖恢复值
  taskENTER_CRITICAL();
  // 10ms: 未到设定值 -> 结果位 0, 使能位 1
  NVRAM0[wRes10] &= (int16_t)~mask;
  NVRAM0[wTd10] = 4;
  T10MS((uint8_t)IT_TIMER_IDX, 1U, 5U);
  IT_CHECK((NVRAM0[wRes10] & (int16_t)mask) == 0);
  IT_CHECK((NVRAM0[wEna10] & (int16_t)mask) != 0);
  // 到设定值 -> 结果位 1
  NVRAM0[wTd10] = 5;
  T10MS((uint8_t)IT_TIMER_IDX, 1U, 5U);
  IT_CHECK((NVRAM0[wRes10] & (int16_t)mask) != 0);
  // 复位 -> 结果位 0, 计时器清零, 使能位 0
  T10MS((uint8_t)IT_TIMER_IDX, 0U, 5U);
  IT_CHECK((NVRAM0[wRes10] & (int16_t)mask) == 0);
  IT_CHECK(NVRAM0[wTd10] == 0);
  IT_CHECK((NVRAM0[wEna10] & (int16_t)mask) == 0);

  // 100ms: 同构校验
  NVRAM0[wRes100] &= (int16_t)~mask;
  NVRAM0[wTd100] = 3;
  T100MS((uint8_t)IT_TIMER_IDX, 1U, 6U);
  IT_CHECK((NVRAM0[wRes100] & (int16_t)mask) == 0);
  NVRAM0[wTd100] = 6;
  T100MS((uint8_t)IT_TIMER_IDX, 1U, 6U);
  IT_CHECK((NVRAM0[wRes100] & (int16_t)mask) != 0);
  T100MS((uint8_t)IT_TIMER_IDX, 0U, 6U);
  IT_CHECK((NVRAM0[wRes100] & (int16_t)mask) == 0);
  IT_CHECK(NVRAM0[wTd100] == 0);

  for(k = 0; k < 6U; k++){
    NVRAM0[w[k]] = (int16_t)s0[k];
    NVRAM1[w[k]] = (int16_t)s1[k];
  }
  taskEXIT_CRITICAL();
}

// ---------------------------------------------------------------------------
// 组9: 除法/取模 DIV16 DIVS16 DIV32 DIVS32 MOD16 MODS16(含除零与溢出)
// ---------------------------------------------------------------------------
static void prv_testDivMod(void){
  uint16_t err0;

  prv_clearScratch();
#if defined(SPREG_MATH_ERR)
  err0 = (uint16_t)NVRAM0[SPREG_MATH_ERR];
#else
  err0 = 0;
#endif

  NVRAM0[IT_W(0)] = 1000;
  NVRAM0[IT_W(1)] = 7;
  DIV16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 142);
  NVRAM0[IT_W(0)] = -1;// 无符号视角即 65535
  NVRAM0[IT_W(1)] = 2;
  DIV16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 32767U);

  // 除零: 结果置 0, SPREG_MATH_ERR 递增
  NVRAM0[IT_W(1)] = 0;
  NVRAM0[IT_W(2)] = 0x5555;
  DIV16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);

  NVRAM0[IT_W(0)] = -1000;// 有符号向零截断
  NVRAM0[IT_W(1)] = 7;
  DIVS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == -142);
  NVRAM0[IT_W(0)] = SHRT_MIN;
  NVRAM0[IT_W(1)] = -1;
  DIVS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == SHRT_MAX);// 饱和到最大值

  prv_set32(IT_W(4), 100000);
  prv_set32(IT_W(6), 3);
  DIV32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(prv_get32(IT_W(8)) == 33333);

  prv_set32(IT_W(4), -100000);
  prv_set32(IT_W(6), 7);
  DIVS32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(prv_get32(IT_W(8)) == -14285);

  prv_set32(IT_W(4), LONG_MIN);
  prv_set32(IT_W(6), -1);
  DIVS32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(prv_get32(IT_W(8)) == LONG_MAX);

  NVRAM0[IT_W(0)] = 1000;
  NVRAM0[IT_W(1)] = 7;
  MOD16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 6);
  NVRAM0[IT_W(0)] = -1;// 65535 % 10 = 5
  NVRAM0[IT_W(1)] = 10;
  MOD16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 5U);
  NVRAM0[IT_W(0)] = -1000;// 负数取余: 结果符号随被除数
  NVRAM0[IT_W(1)] = 7;
  MODS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == -6);
  NVRAM0[IT_W(0)] = 1000;
  NVRAM0[IT_W(1)] = -7;
  MODS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 6);

  // 其余除零/溢出分支(质量门要求覆盖: 结果 + SPREG_MATH_ERR 计数)
  NVRAM0[IT_W(0)] = 100;
  NVRAM0[IT_W(1)] = 0;
  NVRAM0[IT_W(2)] = 0x5555;
  DIVS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);// 有符号除零: 结果 0
  MOD16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);// 无符号取模除零: 结果 0
  MODS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);// 有符号取模除零: 结果 0
  NVRAM0[IT_W(0)] = SHRT_MIN;
  NVRAM0[IT_W(1)] = -1;
  MODS16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);// SHRT_MIN % -1: 结果 0, 但同样计入错误数
  prv_set32(IT_W(4), 100000);
  prv_set32(IT_W(6), 0);
  prv_set32(IT_W(8), 0x5A5A5A5A);
  DIV32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(prv_get32(IT_W(8)) == 0);// 32 位无符号除零: 结果 0
  prv_set32(IT_W(4), -100000);
  DIVS32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(prv_get32(IT_W(8)) == 0);// 32 位有符号除零: 结果 0

#if defined(SPREG_MATH_ERR)
  // 本轮共 9 次错误: DIV16 除零 / DIVS16 溢出 / DIVS32 溢出 / DIVS16 除零 /
  // MOD16 除零 / MODS16 除零 / MODS16 溢出 / DIV32 除零 / DIVS32 除零
  IT_CHECK((uint16_t)((uint16_t)NVRAM0[SPREG_MATH_ERR] - err0) == 9U);
#else
  (void)err0;
#endif
}

// ---------------------------------------------------------------------------
// 组10: 比较 CMP16 CMPU16 CMP32
// ---------------------------------------------------------------------------
static void prv_testCmp(void){
  prv_clearScratch();
  NVRAM0[IT_W(0)] = 5;
  NVRAM0[IT_W(1)] = 7;
  CMP16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == -1);
  CMP16(IT_W(1), IT_W(0), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 1);
  CMP16(IT_W(0), IT_W(0), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);

  NVRAM0[IT_W(2)] = 0;
  NVRAM0[IT_W(0)] = -1;// 无符号视角即 65535, 大于 5
  NVRAM0[IT_W(1)] = 5;
  CMPU16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 1);

  prv_set32(IT_W(4), -100000);
  prv_set32(IT_W(6), 100);
  CMP32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(NVRAM0[IT_W(8)] == -1);
  prv_set32(IT_W(4), 100);
  prv_set32(IT_W(6), 100);
  CMP32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(NVRAM0[IT_W(8)] == 0);
  prv_set32(IT_W(4), 100);
  prv_set32(IT_W(6), -100000);
  CMP32(IT_W(4), IT_W(6), IT_W(8));
  IT_CHECK(NVRAM0[IT_W(8)] == 1);
}

// ---------------------------------------------------------------------------
// 组11: 条件选择 SEL16
// ---------------------------------------------------------------------------
static void prv_testSel(void){
  prv_clearScratch();
  NVRAM0[IT_W(1)] = 111;
  NVRAM0[IT_W(2)] = 222;

  NVRAM0[IT_W(0)] = 1;
  SEL16(IT_W(0), IT_W(1), IT_W(2), IT_W(3));
  IT_CHECK(NVRAM0[IT_W(3)] == 111);
  NVRAM0[IT_W(0)] = 0;
  SEL16(IT_W(0), IT_W(1), IT_W(2), IT_W(3));
  IT_CHECK(NVRAM0[IT_W(3)] == 222);
  NVRAM0[IT_W(0)] = -5;// 非零即真
  SEL16(IT_W(0), IT_W(1), IT_W(2), IT_W(3));
  IT_CHECK(NVRAM0[IT_W(3)] == 111);

  // 原地选择: D 与 St 同址
  NVRAM0[IT_W(0)] = 1;
  SEL16(IT_W(0), IT_W(1), IT_W(2), IT_W(1));
  IT_CHECK(NVRAM0[IT_W(1)] == 111);
}

// ---------------------------------------------------------------------------
// 组12: 移位 SHL16 SHR16 SAR16 ROL16 ROR16
// ---------------------------------------------------------------------------
static void prv_testShift(void){
  prv_clearScratch();
  NVRAM0[IT_W(1)] = 4;

  NVRAM0[IT_W(0)] = 0x1234;
  SHL16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x2340U);

  NVRAM0[IT_W(1)] = 1;
  NVRAM0[IT_W(0)] = -32768;// 0x8000
  SHR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x4000U);
  SAR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0xC000U);// 符号位参与

  NVRAM0[IT_W(1)] = 0;
  NVRAM0[IT_W(0)] = -1;
  SAR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0xFFFFU);// 移位 0 原样

  NVRAM0[IT_W(1)] = 1;
  ROL16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0xFFFFU);// 全 1 循环仍全 1
  NVRAM0[IT_W(0)] = -32767;// 0x8001
  ROL16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x0003U);
  ROR16(IT_W(2), IT_W(1), IT_W(2));// 原地循环
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x8001U);
  NVRAM0[IT_W(0)] = 0x0003;
  ROR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x8001U);

  // 移位数超范围: 钳到 15(不做取模)
  NVRAM0[IT_W(1)] = 20;
  NVRAM0[IT_W(0)] = 2;
  SHR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(2)] == 0);
  NVRAM0[IT_W(0)] = 1;
  SHL16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x8000U);

  // 负数移位量: 钳到 0
  NVRAM0[IT_W(1)] = -5;
  NVRAM0[IT_W(0)] = 0x1234;
  SHL16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x1234U);
}

// ---------------------------------------------------------------------------
// 组13: 字级位逻辑 WAND16 WOR16 WXOR16 WNOT16
// ---------------------------------------------------------------------------
static void prv_testWordLogic(void){
  prv_clearScratch();
  NVRAM0[IT_W(0)] = 0x0F0F;
  NVRAM0[IT_W(1)] = 0x00FF;

  WAND16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x000FU);
  WOR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x0FFFU);
  WXOR16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x0FF0U);
  WNOT16(IT_W(0), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0xF0F0U);

  // 状态字拆装: 置位 bit3 再判回
  NVRAM0[IT_W(0)] = 0;
  NVRAM0[IT_W(1)] = 0x0008;
  WOR16(IT_W(0), IT_W(1), IT_W(0));
  IT_CHECK((uint16_t)NVRAM0[IT_W(0)] == 0x0008U);
  NVRAM0[IT_W(1)] = 0x0008;
  WAND16(IT_W(0), IT_W(1), IT_W(2));
  IT_CHECK((uint16_t)NVRAM0[IT_W(2)] == 0x0008U);
}

// ---------------------------------------------------------------------------
// 组14: 计数器 CNT16(用最后一组槽位, 测前存原值测后恢复)
// ---------------------------------------------------------------------------
static void prv_testCnt(void){
#if defined(CNT_CUR)
  uint8_t idx = (uint8_t)(CONFIG_CNT_COUNT - 1U);
  uint16_t c0, p0, d0;
  uint16_t mask = (uint16_t)(1U << (idx % 16U));

  prv_clearScratch();
  c0 = (uint16_t)NVRAM0[CNT_CUR(idx)];
  p0 = (uint16_t)NVRAM0[CNT_PRE(idx)];
  d0 = (uint16_t)NVRAM0[CNT_DONE_W];

  taskENTER_CRITICAL();
  NVRAM0[IT_COILW] = 0;
  NVRAM1[IT_COILW] = 0;

  // 复位: start=0 -> 计数值与完成位清零, 预置值副本写入
  NVRAM0[CNT_CUR(idx)] = 99;
  NVRAM0[CNT_DONE_W] = (int16_t)mask;
  CNT16(idx, 0U, 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 0);
  IT_CHECK((NVRAM0[CNT_DONE_W] & (int16_t)mask) == 0);
  IT_CHECK(NVRAM0[CNT_PRE(idx)] == 3);

  // 本次与上次都为 1: 无上升沿, 不计数
  NVRAM0[IT_COILW] = 0x0001;
  NVRAM1[IT_COILW] = 0x0001;
  CNT16(idx, IT_B(0), 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 0);

  // 上升沿 1 次
  NVRAM1[IT_COILW] = 0x0000;
  CNT16(idx, IT_B(0), 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 1);
  IT_CHECK((NVRAM0[CNT_DONE_W] & (int16_t)mask) == 0);

  // 第 2 次上升沿
  NVRAM0[IT_COILW] = 0x0000;
  NVRAM1[IT_COILW] = 0x0000;
  CNT16(idx, IT_B(0), 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 1);
  NVRAM0[IT_COILW] = 0x0001;
  CNT16(idx, IT_B(0), 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 2);

  // 第 3 次上升沿: 到预置值, 完成位置位
  NVRAM0[IT_COILW] = 0x0000;
  CNT16(idx, IT_B(0), 3U);
  NVRAM0[IT_COILW] = 0x0001;
  CNT16(idx, IT_B(0), 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 3);
  IT_CHECK((NVRAM0[CNT_DONE_W] & (int16_t)mask) != 0);

  // 到值后继续给沿: 计数值钳在预置值, 不再增长
  NVRAM0[IT_COILW] = 0x0000;
  CNT16(idx, IT_B(0), 3U);
  NVRAM0[IT_COILW] = 0x0001;
  CNT16(idx, IT_B(0), 3U);
  IT_CHECK(NVRAM0[CNT_CUR(idx)] == 3);

  NVRAM0[CNT_CUR(idx)] = (int16_t)c0;
  NVRAM0[CNT_PRE(idx)] = (int16_t)p0;
  NVRAM0[CNT_DONE_W] = (int16_t)d0;
  NVRAM1[IT_COILW] = 0;
  taskEXIT_CRITICAL();
#else
  s_itSkip++;
  term_printf("  SKIP  cnt      : board table has no CNT area\r\n");
#endif
}

// ---------------------------------------------------------------------------
// 组15: 块搬移/填充 BMOV FMOV
// ---------------------------------------------------------------------------
static void prv_testBlockMove(void){
  prv_clearScratch();
  NVRAM0[IT_W(0)] = 10;
  NVRAM0[IT_W(1)] = 20;
  NVRAM0[IT_W(2)] = 30;

  // 正向搬移 3 个字
  BMOV(IT_W(4), IT_W(0), 3U);
  IT_CHECK((NVRAM0[IT_W(4)] == 10) && (NVRAM0[IT_W(5)] == 20) && (NVRAM0[IT_W(6)] == 30));

  // 长度 0: 不动数据
  NVRAM0[IT_W(8)] = 0x5555;
  BMOV(IT_W(8), IT_W(0), 0U);
  IT_CHECK(NVRAM0[IT_W(8)] == 0x5555);

  // 同址搬移: 原样不变
  BMOV(IT_W(0), IT_W(0), 3U);
  IT_CHECK(NVRAM0[IT_W(0)] == 10);

  // 填充: 用 IT_W(10) 的值填 4 个字
  NVRAM0[IT_W(10)] = 777;
  FMOV(IT_W(12), IT_W(10), 4U);
  IT_CHECK((NVRAM0[IT_W(12)] == 777) && (NVRAM0[IT_W(13)] == 777) &&
           (NVRAM0[IT_W(14)] == 777) && (NVRAM0[IT_W(15)] == 777));

  // 填充长度 0: 不动数据
  NVRAM0[IT_W(16)] = 0x1234;
  FMOV(IT_W(16), IT_W(10), 0U);
  IT_CHECK(NVRAM0[IT_W(16)] == 0x1234);
}

// ---------------------------------------------------------------------------
// 组16: 间接寻址 LDIND STIND LDIDX STIDX(含越界跳过与计数)
// ---------------------------------------------------------------------------
static void prv_testIndirect(void){
  uint16_t e0;

  prv_clearScratch();
#if defined(SPREG_ADDR_ERR)
  e0 = (uint16_t)NVRAM0[SPREG_ADDR_ERR];
#else
  e0 = 0;
#endif

  // 指针间接读: IT_W(0) 存 IT_W(2) 的绝对字地址
  NVRAM0[IT_W(2)] = 1234;
  NVRAM0[IT_W(0)] = (int16_t)IT_W(2);
  LDIND(IT_W(3), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(3)] == 1234);

  // 指针间接写
  NVRAM0[IT_W(4)] = 5678;
  STIND(IT_W(0), IT_W(4));
  IT_CHECK(NVRAM0[IT_W(2)] == 5678);

  // 基址+索引读: base=IT_W(8), 索引寄存器 IT_W(6)
  NVRAM0[IT_W(8)] = 100;
  NVRAM0[IT_W(9)] = 200;
  NVRAM0[IT_W(10)] = 300;
  NVRAM0[IT_W(6)] = 1;
  LDIDX(IT_W(7), IT_W(8), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(7)] == 200);
  NVRAM0[IT_W(6)] = 2;
  LDIDX(IT_W(7), IT_W(8), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(7)] == 300);

  // 基址+索引写
  NVRAM0[IT_W(6)] = 1;
  NVRAM0[IT_W(5)] = -1;
  STIDX(IT_W(8), IT_W(6), IT_W(5));
  IT_CHECK(NVRAM0[IT_W(9)] == -1);

  // 越界: 指针等于 NVRAM 字数 -> 跳过且不改结果寄存器
  NVRAM0[IT_W(3)] = 4321;
  NVRAM0[IT_W(0)] = (int16_t)CONFIG_NVRAM_SIZE;
  LDIND(IT_W(3), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(3)] == 4321);

  // 负索引: 按越界处理
  NVRAM0[IT_W(3)] = 8765;
  NVRAM0[IT_W(6)] = -1;
  LDIDX(IT_W(3), IT_W(8), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(3)] == 8765);

#if defined(SPREG_ADDR_ERR)
  IT_CHECK((uint16_t)((uint16_t)NVRAM0[SPREG_ADDR_ERR] - e0) == 2U);
#else
  (void)e0;
#endif
}

// ---------------------------------------------------------------------------
// 组17: Q12 定点定标 TOQ12 FROMQ12 Q12MUL Q12DIV
// ---------------------------------------------------------------------------
static void prv_testQ12(void){
  uint16_t e0;

  prv_clearScratch();
#if defined(SPREG_MATH_ERR)
  e0 = (uint16_t)NVRAM0[SPREG_MATH_ERR];
#else
  e0 = 0;
#endif

  // 整数 -> Q12
  NVRAM0[IT_W(0)] = 2;
  TOQ12(IT_W(1), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(1)] == 8192);
  NVRAM0[IT_W(0)] = -1;
  TOQ12(IT_W(1), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(1)] == -4096);
  NVRAM0[IT_W(0)] = 8;// 8*4096 溢出, 饱和到 SHRT_MAX
  TOQ12(IT_W(1), IT_W(0));
  IT_CHECK(NVRAM0[IT_W(1)] == SHRT_MAX);

  // Q12 -> 整数(四舍五入, 半数远离0)
  NVRAM0[IT_W(2)] = 8192;
  FROMQ12(IT_W(3), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(3)] == 2);
  NVRAM0[IT_W(2)] = 2048;// 0.5 -> 1
  FROMQ12(IT_W(3), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(3)] == 1);
  NVRAM0[IT_W(2)] = -2048;// -0.5 -> -1
  FROMQ12(IT_W(3), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(3)] == -1);
  NVRAM0[IT_W(2)] = 2047;// 0.4998 -> 0
  FROMQ12(IT_W(3), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(3)] == 0);
  NVRAM0[IT_W(2)] = -2047;
  FROMQ12(IT_W(3), IT_W(2));
  IT_CHECK(NVRAM0[IT_W(3)] == 0);

  // Q12 × Q12
  NVRAM0[IT_W(4)] = 8192;// 2.0
  NVRAM0[IT_W(5)] = 2048;// 0.5
  Q12MUL(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == 4096);// 1.0
  NVRAM0[IT_W(4)] = 2048;// 0.5
  NVRAM0[IT_W(5)] = 2048;// 0.5
  Q12MUL(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == 1024);// 0.25
  NVRAM0[IT_W(4)] = -8192;// -2.0
  NVRAM0[IT_W(5)] = 2048;
  Q12MUL(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == -4096);

  // Q12 / Q12
  NVRAM0[IT_W(4)] = 8192;// 2.0
  NVRAM0[IT_W(5)] = 4096;// 1.0
  Q12DIV(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == 8192);
  NVRAM0[IT_W(4)] = 2048;// 0.5
  NVRAM0[IT_W(5)] = 12288;// 3.0, 商 0.1666 应进位到 683
  Q12DIV(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == 683);
  NVRAM0[IT_W(4)] = -2048;
  NVRAM0[IT_W(5)] = 12288;
  Q12DIV(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == -683);

  // 除零: 结果 0 且计一次运算错误
  NVRAM0[IT_W(5)] = 0;
  NVRAM0[IT_W(6)] = 0x5555;
  Q12DIV(IT_W(4), IT_W(5), IT_W(6));
  IT_CHECK(NVRAM0[IT_W(6)] == 0);
#if defined(SPREG_MATH_ERR)
  IT_CHECK((uint16_t)((uint16_t)NVRAM0[SPREG_MATH_ERR] - e0) == 1U);
#else
  (void)e0;
#endif
}

// ---------------------------------------------------------------------------
// 命令实现
// ---------------------------------------------------------------------------
typedef struct {
  const char *name;
  void (*fn)(void);
  uint8_t needConfirm;
} it_group_t;

static const it_group_t s_itGroups[] = {
  {"move",    prv_testMove,    0},
  {"bit",     prv_testBit,     0},
  {"incdec",  prv_testIncDec,  0},
  {"arith16", prv_testArith16, 0},
  {"arith32", prv_testArith32, 0},
  {"array",   prv_testArray,   0},
  {"conv",    prv_testConv,    0},
  {"divmod",  prv_testDivMod,  0},
  {"cmp",     prv_testCmp,     0},
  {"sel",     prv_testSel,     0},
  {"shift",   prv_testShift,   0},
  {"wtlogic", prv_testWordLogic, 0},
  {"cnt",     prv_testCnt,     0},
  {"bmov",    prv_testBlockMove, 0},
  {"ind",     prv_testIndirect, 0},
  {"q12",     prv_testQ12,      0},
  {"timer",   prv_testTimer,   1},
};

static void prv_printSkips(void){
  term_printf("  SKIP  NVSAVE/NVFSAVE/NVLOAD   : whole-array EPROM write/reload (~1.7KB), destroys config\r\n");
  term_printf("  SKIP  FDSAV/FDSAV_ONE/FDLAD*  : overwrites EPROM recipe slots\r\n");
  term_printf("  SKIP  REBOOT                  : immediate reset would abort this run\r\n");
  term_printf("  SKIP  IMDIO                   : refreshes IO and rewrites X input image (affects product logic)\r\n");
  term_printf("  SKIP  PRTM                    : prints from ISR context, output would interleave with results\r\n");
  s_itSkip += 5U;
}

static int prv_runGroup(const char *name, uint8_t confirm, uint8_t all){
  size_t i;
  size_t cnt = sizeof(s_itGroups) / sizeof(it_group_t);

  for(i = 0; i < cnt; i++){
    if((CliAbortCheck() != 0U) || (CliAbortRequested() != 0U)){//长循环必须自己轮询, 只读 flag 不会置位
      term_printf("# aborted by user\r\n");
      break;
    }
    if((all != 0U) || (name == NULL) || (strcmp(name, s_itGroups[i].name) == 0)){
      if((s_itGroups[i].needConfirm != 0U) && (confirm == 0U)){
        term_printf("  SKIP  %-8s : writes real timer slots, needs CONFIRM\r\n", s_itGroups[i].name);
        s_itSkip++;
        continue;
      }
      term_printf(" group %s\r\n", s_itGroups[i].name);
      s_itGroups[i].fn();
    }
  }
  return 0;
}

static BaseType_t prvSplcTestCommand(char *pcWriteBuffer, size_t xWriteBufferLen,
                                     const char *pcCommandString){
  const char *pcGroup = NULL;
  const char *pcConfirm = NULL;
  BaseType_t len1 = 0;
  BaseType_t len2 = 0;
  uint8_t confirm = 0;
  uint8_t runAll = 0;
  uint32_t t0;
  size_t i;
  uint8_t known = 0;

  (void)pcWriteBuffer;
  (void)xWriteBufferLen;

  pcGroup = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
  pcConfirm = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
  if((pcConfirm != NULL) && (len2 == 7) && (strncmp(pcConfirm, "CONFIRM", 7) == 0)){
    confirm = 1;
  }
  // 只有一个 CONFIRM 参数时: 视为"全部安全组 + 定时器组"
  if((pcGroup != NULL) && (len1 == 7) && (strncmp(pcGroup, "CONFIRM", 7) == 0)){
    confirm = 1;
    pcGroup = NULL;
  }
  if((pcGroup != NULL) && (len1 == 3) && (strncmp(pcGroup, "all", 3) == 0)){
    pcGroup = NULL;
    runAll = 1;
  }

  s_itPass = 0;
  s_itFail = 0;
  s_itSkip = 0;
  t0 = HAL_GetTick();
  term_printf("sPLC instruction test (scratch TMP %d..%d, coils %d..%d)\r\n",
              (int)IT_BASE, (int)IT_W(31), (int)IT_COILW * 16, (int)IT_COILW * 16 + 15);

  if((pcGroup != NULL) && (len1 > 0)){
    char name[12];
    size_t n = ((size_t)len1 < (sizeof(name) - 1U)) ? (size_t)len1 : (sizeof(name) - 1U);

    (void)memcpy(name, pcGroup, n);
    name[n] = 0;
    for(i = 0; i < sizeof(s_itGroups) / sizeof(it_group_t); i++){
      if(strcmp(name, s_itGroups[i].name) == 0){
        known = 1;
      }
    }
    if(known == 0U){
      term_printf("unknown group '%s'; groups: move bit incdec arith16 arith32 array conv divmod cmp sel shift wtlogic cnt bmov ind q12 timer all\r\n",
                  name);
      return pdFALSE;
    }
    prv_runGroup(name, confirm, 0);
  }
  else{
    (void)runAll;
    prv_runGroup(NULL, confirm, 1);
    prv_printSkips();
  }
  if(CliAbortRequested() != 0U){
    CliAbortClear();//提示已由 prv_runGroup 打印, 这里只复位标志
  }
  term_printf("result: %u pass, %u fail, %u skip  (%lu ms)\r\n",
              (unsigned)s_itPass, (unsigned)s_itFail, (unsigned)s_itSkip,
              (unsigned long)(HAL_GetTick() - t0));
  return pdFALSE;
}

static const CLI_Command_Definition_t s_cliTestCommands[] = {
  {
    "splc_test",
    "\r\nsplc_test [group|all] [CONFIRM]:\r\n"
    " Functional test of all sPLC instructions on a TMP-area scratch window.\r\n"
    " groups: move bit incdec arith16 arith32 array conv divmod cmp sel shift wtlogic cnt bmov ind q12 timer all\r\n"
    " no arg = all safe groups; timer writes real timer slots and needs CONFIRM;\r\n"
    " NV*/FD*/REBOOT/IMDIO/PRTM are listed as SKIP (destructive or IO side effects)\r\n",
    prvSplcTestCommand,
    -1
  }
};

void sPlcInstrTestRegisterCommands(void){
  size_t cnt = sizeof(s_cliTestCommands) / sizeof(CLI_Command_Definition_t);
  size_t i;

  for(i = 0; i < cnt; i++){
    CliRegisterCommand(&s_cliTestCommands[i]);
  }
}
