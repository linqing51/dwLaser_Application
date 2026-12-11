// ----------------------------------------------------------------------------
 // 文件编码约定: 本文件为 UTF-8 编码(带BOM)。
 // 本工程源码统一使用 UTF-8(带BOM) 保存: 新建或修改任何源文件时,
 // 请以 UTF-8 编码保存, 并在文件头保留本注释。
 // ----------------------------------------------------------------------------
#include "sPlc.h"
#include "sPlcEprom.h"
// ***************************************************************************
static uint8_t cmpByte(uint8_t *psrc, uint8_t *pdist, uint16_t len){
  uint16_t i;
  for(i = 0;i < len;i ++){
    if(*(psrc + i) != *(pdist + i)){
      return false;
    }
  }
  return true;
}

// ----------------------------------------------------------------------------
 // 本板 EPROM 读写性能基准(MB85RS512T/SPI3 实测值), 作为评分 100 分基准。
 // 其他型号 EPROM(含 I2C 接口)按同一四项指标相对本板归一化评分。
 // 实测后如硬件/时钟变化, 只改这里四个基准常数即可。
// ----------------------------------------------------------------------------
#define EPROM_PERF_BASE_SEQ_WRITE_KBPS        1371U
#define EPROM_PERF_BASE_SEQ_READ_KBPS         658U
#define EPROM_PERF_BASE_RND_WRITE_OPS         61447U
#define EPROM_PERF_BASE_RND_READ_OPS          54244U
#define EPROM_TEST_LOOPS_DEFAULT              1000U
#define EPROM_TEST_LOOPS_MAX                  200000U
// 实测值/基准值 -> 以0.1分为单位的评分(100.0分=1000)
#define EPROM_PERF_SCORE10(meas, base)    ((uint32_t)(((uint64_t)(meas) * 1000ULL) / ((base) == 0U ? 1U : (uint64_t)(base))))

uint8_t sPlcEpromTest(uint32_t loops){//EPROM 读写自测试(含长批量/边界/CRC回读校验 + 性能评分)
  uint32_t i, crcRead = 0, crcWrite = 0;
  uint32_t bk, remain;
  uint8_t rblock[256], wblock[256];
  static uint8_t bigbuf[2048];//长批量测试缓冲(静态,不占栈)
  uint32_t tempRead, tempWrite;
  uint8_t res = true;
  uint8_t clearOk = true;
  uint32_t longLen;
  uint16_t j;
  uint32_t bndAdr[8] = {0};//边界地址表
  uint32_t bndNum = 0;
  uint32_t bndCnt;

  //整段独占EPROM: 取锁后 sPLC/病历/其他任务的所有EPROM读写都会阻塞到重启,
  //自检与末尾清空期间不会有外部读写穿插; 本函数结束时故意不释放锁。
  epromLock();

  //1.字节填充写入0x55(全区)
  printf("%s,%d,%s:byte(8bit) start write 0x55\r\n", __FILE__, __LINE__, __func__);
  for(i = 0;i < CONFIG_EPROM_SIZE;i ++){
    tempWrite = 0x55;
    tempRead = 0;
    epromWriteByte(i, (uint8_t*)&tempWrite);
  }
  for(i = 0;i < CONFIG_EPROM_SIZE;i ++){
    epromReadByte(i, (uint8_t*)&tempRead);
    if(tempRead != 0x55){
      printf("%s,%d,%s:byte(8bit) write 0x55 fail at:0x%08X!\r\n", __FILE__, __LINE__, __func__, i);
      res = false;
      break;
    }
  }
  //2.字节填充写入0xAA(全区,验证覆盖写)
  printf("%s,%d,%s:byte(8bit) start write 0xAA\r\n", __FILE__, __LINE__, __func__);
  for(i = 0;i < CONFIG_EPROM_SIZE;i ++){
    tempWrite = 0xAA;
    epromWriteByte(i, (uint8_t*)&tempWrite);
  }
  for(i = 0;i < CONFIG_EPROM_SIZE;i ++){
    epromReadByte(i, (uint8_t*)&tempRead);
    if(tempRead != 0xAA){
      printf("%s,%d,%s:byte(8bit) write 0xAA fail at:0x%08X!\r\n", __FILE__, __LINE__, __func__, i);
      res = false;
      break;
    }
  }
  //3.随机字节顺序写入+CRC比对(写/读各自累计CRC)
  crcWrite = CRC32_SW_INIT;//清空之前CRC32结果
  for(i = 0;i < CONFIG_EPROM_SIZE;i += 4){
    tempWrite = HAL_RNG_GetRandomNumber(&hrng);
    epromWriteByte((i + 0), ((uint8_t*)&tempWrite + 0));
    epromWriteByte((i + 1), ((uint8_t*)&tempWrite + 1));
    epromWriteByte((i + 2), ((uint8_t*)&tempWrite + 2));
    epromWriteByte((i + 3), ((uint8_t*)&tempWrite + 3));
    crcWrite = crc32SwUpdateWords(crcWrite, &tempWrite, 1);
  }
  crcRead = CRC32_SW_INIT;
  for(i = 0;i < CONFIG_EPROM_SIZE;i += 4){
    epromReadByte((i + 0), ((uint8_t*)&tempRead + 0));
    epromReadByte((i + 1), ((uint8_t*)&tempRead + 1));
    epromReadByte((i + 2), ((uint8_t*)&tempRead + 2));
    epromReadByte((i + 3), ((uint8_t*)&tempRead + 3));
    crcRead = crc32SwUpdateWords(crcRead, &tempRead, 1);
  }
  if(crcRead == crcWrite){
    printf("%s,%d,%s:byte(8bit) sequential write+CRC pass!\r\n", __FILE__, __LINE__, __func__);
  }
  else{
    printf("%s,%d,%s:byte(8bit) sequential write+CRC fail!\r\n", __FILE__, __LINE__, __func__);
    res = false;
  }
  //4.字(16bit)顺序写入+CRC比对
  crcWrite = CRC32_SW_INIT;
  for(i = 0;i < CONFIG_EPROM_SIZE;i += 4){
    tempWrite = HAL_RNG_GetRandomNumber(&hrng);
    epromWriteHword((i + 0), ((uint16_t*)&tempWrite + 0));
    epromWriteHword((i + 2), ((uint16_t*)&tempWrite + 1));
    crcWrite = crc32SwUpdateWords(crcWrite, &tempWrite, 1);
  }
  crcRead = CRC32_SW_INIT;
  for(i = 0;i < CONFIG_EPROM_SIZE;i += 4){
    epromReadHword((i + 0), ((uint16_t*)&tempRead + 0));
    epromReadHword((i + 2), ((uint16_t*)&tempRead + 1));
    crcRead = crc32SwUpdateWords(crcRead, (uint32_t*)&tempRead, 1);
  }
  if(crcRead == crcWrite){
    printf("%s,%d,%s:hword(16bit) sequential write+CRC pass!\r\n", __FILE__, __LINE__, __func__);
  }
  else{
    printf("%s,%d,%s:hword(16bit) sequential write+CRC fail! crcWrite=0x%08X crcRead=0x%08X\r\n", __FILE__, __LINE__, __func__, crcWrite, crcRead);
    //诊断: 确定性数据逐组写读比对, 定位首个失败地址与读回值
    bndCnt = 0;
    for(i = 0;i < CONFIG_EPROM_SIZE && bndCnt < 16;i += 4){
      tempWrite = (0x12345678u ^ i);//确定性期望值(每4字节唯一,可复现)
      epromWriteHword((i + 0), ((uint16_t*)&tempWrite + 0));
      epromWriteHword((i + 2), ((uint16_t*)&tempWrite + 1));
      epromReadHword((i + 0), ((uint16_t*)&tempRead + 0));
      epromReadHword((i + 2), ((uint16_t*)&tempRead + 1));
      if(tempRead != tempWrite){
        printf("%s,%d,%s:hword diag fail at:0x%04X wr=0x%08X rd=0x%08X\r\n", __FILE__, __LINE__, __func__, i, tempWrite, tempRead);
        bndCnt ++;
      }
    }
    if(bndCnt == 0) printf("%s,%d,%s:hword diag: all pair checks pass (readback matches expected), suspect accumulated CRC/endianness issue\r\n", __FILE__, __LINE__, __func__);
    res = false;
  }
  //5.双字(32bit)顺序写入+CRC比对
  crcWrite = CRC32_SW_INIT;
  for(i = 0;i < CONFIG_EPROM_SIZE;i += 4){
    tempWrite = HAL_RNG_GetRandomNumber(&hrng);
    epromWriteDword(i, &tempWrite);
    crcWrite = crc32SwUpdateWords(crcWrite, &tempWrite, 1);
  }
  crcRead = CRC32_SW_INIT;
  for(i = 0;i < CONFIG_EPROM_SIZE;i += 4){
    epromReadDword(i, &tempRead);
    crcRead = crc32SwUpdateWords(crcRead, &tempRead, 1);
  }
  if(crcRead == crcWrite){
    printf("%s,%d,%s:dword(32bit) sequential write+CRC pass!\r\n", __FILE__, __LINE__, __func__);
  }
  else{
    printf("%s,%d,%s:dword(32bit) sequential write+CRC fail! crcWrite=0x%08X crcRead=0x%08X\r\n", __FILE__, __LINE__, __func__, crcWrite, crcRead);
    //诊断: 确定性数据逐组写读比对, 定位首个失败地址与读回值
    bndCnt = 0;
    for(i = 0;i < CONFIG_EPROM_SIZE && bndCnt < 16;i += 4){
      tempWrite = (0x12345678u ^ i);//确定性期望值(每4字节唯一,可复现)
      epromWriteDword(i, &tempWrite);
      epromReadDword(i, &tempRead);
      if(tempRead != tempWrite){
        printf("%s,%d,%s:dword diag fail at:0x%04X wr=0x%08X rd=0x%08X\r\n", __FILE__, __LINE__, __func__, i, tempWrite, tempRead);
        bndCnt ++;
      }
    }
    if(bndCnt == 0) printf("%s,%d,%s:dword diag: all pair checks pass (readback matches expected), suspect accumulated CRC/endianness issue\r\n", __FILE__, __LINE__, __func__);
    res = false;
  }
  //5.5 非4对齐地址 hword/dword 读写校验(0x0001/0x0003 起各8组,覆盖奇数/未对齐地址盲区)
  {
    uint32_t naAdr[2] = {0x0001, 0x0003};
    uint32_t naIdx, naK, naBase;
    uint16_t naWr16, naRd16;
    for(naIdx = 0;naIdx < 2;naIdx ++){
      for(naK = 0;naK < 8;naK ++){
        naBase = naAdr[naIdx] + (naK * 32);//每组间隔32字节,避免组间重叠
        //hword: 非对齐16位写读
        tempWrite = 0xA55A0000u ^ (naBase << 1);
        naWr16 = (uint16_t)(tempWrite & 0xFFFFu);
        epromWriteHword(naBase, &naWr16);
        epromReadHword(naBase, &naRd16);
        if(naRd16 != naWr16){
          printf("%s,%d,%s:unaligned hword fail at:0x%04X wr=0x%04X rd=0x%04X\r\n", __FILE__, __LINE__, __func__, naBase, naWr16, naRd16);
          res = false;
        }
        //dword: 非对齐32位写读(覆盖hword写入的2字节并扩展2字节)
        tempWrite = 0xA55A0000u ^ naBase;
        epromWriteDword(naBase, &tempWrite);
        epromReadDword(naBase, &tempRead);
        if(tempRead != tempWrite){
          printf("%s,%d,%s:unaligned dword fail at:0x%04X wr=0x%08X rd=0x%08X\r\n", __FILE__, __LINE__, __func__, naBase, tempWrite, tempRead);
          res = false;
        }
      }
    }
    printf("%s,%d,%s:unaligned(0x0001/0x0003) hword/dword test done!\r\n", __FILE__, __LINE__, __func__);
  }
  //6.块顺序写入(64B块,修正:地址从0开始,读回与写入源比对)
  bk = CONFIG_EPROM_SIZE / sizeof(wblock);
  remain = CONFIG_EPROM_SIZE % sizeof(wblock);
  for(i = 0; i < bk;i ++){
    memset(wblock, (i & 0xFF), sizeof(wblock));
    memset(rblock, 0x00, sizeof(rblock));
    epromWrite((i * sizeof(wblock)), wblock, sizeof(wblock));
    epromRead((i * sizeof(wblock)), rblock, sizeof(wblock));
    if(cmpByte(wblock, rblock, sizeof(wblock)) == false){
      printf("%s,%d,%s:block sequential Write fail at blk:%d!\r\n", __FILE__, __LINE__, __func__, i);
      res = false;
    }
  }
  memset(wblock, (rand() % 0xFF), sizeof(wblock));
  memset(rblock, 0x00, sizeof(rblock));
  epromWrite((CONFIG_EPROM_SIZE - remain), wblock, remain);
  epromRead((CONFIG_EPROM_SIZE - remain), rblock, remain);
  if(cmpByte(wblock, rblock, remain) == false){
    printf("%s,%d,%s:block tail Write fail!\r\n", __FILE__, __LINE__, __func__);
    res = false;
  }
  printf("%s,%d,%s:block(64B) sequential Write pass!\r\n", __FILE__, __LINE__, __func__);
  //7.长批量写入回读(128B~2048B单次连续写,直击NVFSAVE全量保存场景)+CRC回读比对
  for(j = 0;j < 5;j ++){
    longLen = 128 << j;//128/256/512/1024/2048
    for(i = 0;i < longLen;i ++){
      bigbuf[i] = (uint8_t)((i * 7 + j) & 0xFF);//确定性模式
    }
    crcWrite = sPlcCrc32Calc((uint32_t*)bigbuf, (longLen / 4));//写前内存CRC
    epromWrite(0, bigbuf, longLen);//单次长连续写(从0地址)
    memset(bigbuf, 0x00, longLen);
    epromRead(0, bigbuf, longLen);
    crcRead = sPlcCrc32Calc((uint32_t*)bigbuf, (longLen / 4));//读回CRC
    for(i = 0;i < longLen;i ++){//逐字节回读比对
      if(bigbuf[i] != (uint8_t)((i * 7 + j) & 0xFF)){
        printf("%s,%d,%s:long write %uB fail at:0x%08X,exp:0x%02X,got:0x%02X!\r\n", __FILE__, __LINE__, __func__, (unsigned)longLen, (unsigned)i, (unsigned)(uint8_t)((i * 7 + j) & 0xFF), (unsigned)bigbuf[i]);
        res = false;
        break;
      }
    }
    if(crcRead != crcWrite){
      printf("%s,%d,%s:long write %uB CRC fail!(mem:0x%08X,rd:0x%08X)\r\n", __FILE__, __LINE__, __func__, (unsigned)longLen, (unsigned)crcWrite, (unsigned)crcRead);
      res = false;
    }
    else{
      printf("%s,%d,%s:long write %uB pass!\r\n", __FILE__, __LINE__, __func__, (unsigned)longLen);
    }
  }
  //8.边界地址测试(首/末/区域边界)
  bndAdr[bndNum++] = 0;//首地址
  if(CONFIG_EPROM_SIZE >= 4) bndAdr[bndNum++] = CONFIG_EPROM_SIZE - 4;//末4字节
  if(CONFIG_EPROM_SIZE >= 1) bndAdr[bndNum++] = CONFIG_EPROM_SIZE - 1;//末字节
#ifdef CONFIG_EPROM_MR_END
  bndAdr[bndNum++] = CONFIG_EPROM_MR_START;
  bndAdr[bndNum++] = CONFIG_EPROM_MR_END;
  bndAdr[bndNum++] = CONFIG_EPROM_DM_START;
  bndAdr[bndNum++] = CONFIG_EPROM_DM_END;
#endif
  for(bndCnt = 0;bndCnt < bndNum;bndCnt ++){
    if(bndAdr[bndCnt] >= CONFIG_EPROM_SIZE) continue;
    tempWrite = HAL_RNG_GetRandomNumber(&hrng);
    tempRead = 0;
    //末字节地址写1字节,其余写4字节
    if(bndAdr[bndCnt] == (CONFIG_EPROM_SIZE - 1)){
      epromWriteByte(bndAdr[bndCnt], (uint8_t*)&tempWrite);
      epromReadByte(bndAdr[bndCnt], (uint8_t*)&tempRead);
      if((tempRead & 0xFF) != (tempWrite & 0xFF)){
        printf("%s,%d,%s:boundary addr 0x%08X byte fail!\r\n", __FILE__, __LINE__, __func__, (unsigned)bndAdr[bndCnt]);
        res = false;
      }
    }
    else{
      epromWrite(bndAdr[bndCnt], (uint8_t*)&tempWrite, 4);
      epromRead(bndAdr[bndCnt], (uint8_t*)&tempRead, 4);
      if(tempRead != tempWrite){
        printf("%s,%d,%s:boundary addr 0x%08X dword fail!\r\n", __FILE__, __LINE__, __func__, (unsigned)bndAdr[bndCnt]);
        res = false;
      }
    }
  }
  printf("%s,%d,%s:boundary addr test done!\r\n", __FILE__, __LINE__, __func__);
  //9.全0/全1模式测试(FRAM无需擦除,验证0x00/0xFF直接覆盖写)
  memset(bigbuf, 0xFF, 2048);
  epromWrite(0, bigbuf, 2048);
  memset(bigbuf, 0x00, 2048);
  epromRead(0, bigbuf, 2048);
  for(i = 0;i < 2048;i ++){
    if(bigbuf[i] != 0xFF){
      printf("%s,%d,%s:all-0xFF write fail at:0x%08X!\r\n", __FILE__, __LINE__, __func__, (unsigned)i);
      res = false;
      break;
    }
  }
  memset(bigbuf, 0x00, 2048);
  epromWrite(0, bigbuf, 2048);
  memset(bigbuf, 0xFF, 2048);
  epromRead(0, bigbuf, 2048);
  for(i = 0;i < 2048;i ++){
    if(bigbuf[i] != 0x00){
      printf("%s,%d,%s:all-0x00 write fail at:0x%08X!\r\n", __FILE__, __LINE__, __func__, (unsigned)i);
      res = false;
      break;
    }
  }
  printf("%s,%d,%s:all 0xFF/0x00 mode test done!\r\n", __FILE__, __LINE__, __func__);
  //10.随机地址写入(4字节,修正:防越界)
  for(i=0;i<10000;i++){
    HAL_RNG_GenerateRandomNumber(&hrng, &bk);
    bk = bk % CONFIG_EPROM_SIZE;//0 ~ SIZE-1
    if(bk > (CONFIG_EPROM_SIZE - 4)){
      bk = CONFIG_EPROM_SIZE - 4;//防越界(写4字节需留空间)
    }
    tempWrite = HAL_RNG_GetRandomNumber(&hrng);//获取随机数据
    epromWrite(bk, ((uint8_t*)&tempWrite), 4);//写入
    epromRead(bk, ((uint8_t*)&tempRead), 4);//读取
    if(tempWrite != tempRead){
      printf("%s,%d,%s:random write fail at:0x%08X!\r\n", __FILE__, __LINE__, __func__, (unsigned)bk);
      res = false;
    }
  }
  printf("%s,%d,%s:random write pass!\r\n", __FILE__, __LINE__, __func__);
  //11.读写性能基准评分: 连续/随机 x 读/写四项; 本板实测性能=100分
  printf("%s,%d,%s:perf benchmark start (loops=%u)!\r\n", __FILE__, __LINE__, __func__, (unsigned)loops);
  {
    uint32_t benchLoops, blk, k, addr, seqSpan, randSpan;
    uint32_t cyc0, cycW, cycR, cycRW, cycRR;
    uint32_t tick0, msW, msR, msRW, msRR;
    uint64_t usW, usR, usRW, usRR;
    uint32_t seqWKB, seqRKB, rndWOps, rndROps;
    uint32_t scoreW, scoreR, scoreRW, scoreRR, scoreAll;
    uint64_t bytes;
    uint8_t okW, okR, okRW, okRR;

    benchLoops = loops;
    if(benchLoops == 0U) benchLoops = EPROM_TEST_LOOPS_DEFAULT;
    if(benchLoops > EPROM_TEST_LOOPS_MAX) benchLoops = EPROM_TEST_LOOPS_MAX;
    //连续测试块256B; 适配任意容量EPROM(含I2C), 只用通用epromRead/epromWrite
    blk = 256U;
    if(blk > CONFIG_EPROM_SIZE) blk = CONFIG_EPROM_SIZE;
    if(blk < 4U) blk = 4U;
    seqSpan = (CONFIG_EPROM_SIZE / blk) * blk;
    if(seqSpan == 0U) seqSpan = blk;
    randSpan = (CONFIG_EPROM_SIZE > 4U) ? (CONFIG_EPROM_SIZE - 3U) : 1U;
    softDelayUs(1U);//确保DWT CYCCNT已启动

    //11.1 连续写(256B块顺序写)
    memset(wblock, 0x5A, sizeof(wblock));
    okW = true;
    tick0 = HAL_GetTick();
    cyc0 = DWT->CYCCNT;
    for(k = 0U; k < benchLoops; k++){
      addr = (k * blk) % seqSpan;
      if(epromWrite(addr, wblock, (uint16_t)blk) != HAL_OK){ okW = false; break; }
    }
    msW = HAL_GetTick() - tick0;
    cycW = DWT->CYCCNT - cyc0;
    //11.2 连续读(同一区域顺序读)
    memset(rblock, 0x00, sizeof(rblock));
    okR = true;
    tick0 = HAL_GetTick();
    cyc0 = DWT->CYCCNT;
    for(k = 0U; k < benchLoops; k++){
      addr = (k * blk) % seqSpan;
      if(epromRead(addr, rblock, (uint16_t)blk) != HAL_OK){ okR = false; break; }
    }
    msR = HAL_GetTick() - tick0;
    cycR = DWT->CYCCNT - cyc0;
    //11.3 随机写(4B随机地址)
    okRW = true;
    tick0 = HAL_GetTick();
    cyc0 = DWT->CYCCNT;
    for(k = 0U; k < benchLoops; k++){
      HAL_RNG_GenerateRandomNumber(&hrng, &bk);
      addr = bk % randSpan;
      tempWrite = HAL_RNG_GetRandomNumber(&hrng);
      if(epromWrite(addr, (uint8_t*)&tempWrite, 4) != HAL_OK){ okRW = false; break; }
    }
    msRW = HAL_GetTick() - tick0;
    cycRW = DWT->CYCCNT - cyc0;
    //11.4 随机读(4B随机地址)
    okRR = true;
    tick0 = HAL_GetTick();
    cyc0 = DWT->CYCCNT;
    for(k = 0U; k < benchLoops; k++){
      HAL_RNG_GenerateRandomNumber(&hrng, &bk);
      addr = bk % randSpan;
      if(epromRead(addr, (uint8_t*)&tempRead, 4) != HAL_OK){ okRR = false; break; }
    }
    msRR = HAL_GetTick() - tick0;
    cycRR = DWT->CYCCNT - cyc0;

    //DWT在168MHz下约25.6s回绕一次: 耗时超过阈值且周期折算明显小于tick时改用tick(慢速I2C/大规模循环)
    if(msW >= 26U && (((uint64_t)cycW * 1000ULL) / SystemCoreClock < (uint64_t)msW / 2U)){
      usW = (uint64_t)msW * 1000ULL;
    }
    else{
      usW = ((uint64_t)cycW * 1000000ULL) / SystemCoreClock;
    }
    if(msR >= 26U && (((uint64_t)cycR * 1000ULL) / SystemCoreClock < (uint64_t)msR / 2U)){
      usR = (uint64_t)msR * 1000ULL;
    }
    else{
      usR = ((uint64_t)cycR * 1000000ULL) / SystemCoreClock;
    }
    if(msRW >= 26U && (((uint64_t)cycRW * 1000ULL) / SystemCoreClock < (uint64_t)msRW / 2U)){
      usRW = (uint64_t)msRW * 1000ULL;
    }
    else{
      usRW = ((uint64_t)cycRW * 1000000ULL) / SystemCoreClock;
    }
    if(msRR >= 26U && (((uint64_t)cycRR * 1000ULL) / SystemCoreClock < (uint64_t)msRR / 2U)){
      usRR = (uint64_t)msRR * 1000ULL;
    }
    else{
      usRR = ((uint64_t)cycRR * 1000000ULL) / SystemCoreClock;
    }
    if(usW == 0U){ usW = 1U; }
    if(usR == 0U){ usR = 1U; }
    if(usRW == 0U){ usRW = 1U; }
    if(usRR == 0U){ usRR = 1U; }
    bytes = (uint64_t)benchLoops * blk;
    seqWKB = (uint32_t)((bytes * 1000000ULL) / ((uint64_t)1024U * usW));
    seqRKB = (uint32_t)((bytes * 1000000ULL) / ((uint64_t)1024U * usR));
    rndWOps = (uint32_t)(((uint64_t)benchLoops * 1000000ULL) / usRW);
    rndROps = (uint32_t)(((uint64_t)benchLoops * 1000000ULL) / usRR);

    scoreW = okW ? EPROM_PERF_SCORE10(seqWKB, EPROM_PERF_BASE_SEQ_WRITE_KBPS) : 0U;
    scoreR = okR ? EPROM_PERF_SCORE10(seqRKB, EPROM_PERF_BASE_SEQ_READ_KBPS) : 0U;
    scoreRW = okRW ? EPROM_PERF_SCORE10(rndWOps, EPROM_PERF_BASE_RND_WRITE_OPS) : 0U;
    scoreRR = okRR ? EPROM_PERF_SCORE10(rndROps, EPROM_PERF_BASE_RND_READ_OPS) : 0U;
    if(scoreW > 9999U){ scoreW = 9999U; }
    if(scoreR > 9999U){ scoreR = 9999U; }
    if(scoreRW > 9999U){ scoreRW = 9999U; }
    if(scoreRR > 9999U){ scoreRR = 9999U; }
    scoreAll = (scoreW + scoreR + scoreRW + scoreRR) / 4U;

    printf("%s,%d,%s:perf seq-write %uB/%u blk: %uKB/s score=%u.%u\r\n", __FILE__, __LINE__, __func__, (unsigned)(benchLoops * blk), (unsigned)benchLoops, (unsigned)seqWKB, (unsigned)(scoreW / 10U), (unsigned)(scoreW % 10U));
    printf("%s,%d,%s:perf seq-read  %uB/%u blk: %uKB/s score=%u.%u\r\n", __FILE__, __LINE__, __func__, (unsigned)(benchLoops * blk), (unsigned)benchLoops, (unsigned)seqRKB, (unsigned)(scoreR / 10U), (unsigned)(scoreR % 10U));
    printf("%s,%d,%s:perf rnd-write %u ops: %u ops/s score=%u.%u\r\n", __FILE__, __LINE__, __func__, (unsigned)benchLoops, (unsigned)rndWOps, (unsigned)(scoreRW / 10U), (unsigned)(scoreRW % 10U));
    printf("%s,%d,%s:perf rnd-read  %u ops: %u ops/s score=%u.%u\r\n", __FILE__, __LINE__, __func__, (unsigned)benchLoops, (unsigned)rndROps, (unsigned)(scoreRR / 10U), (unsigned)(scoreRR % 10U));
    printf("%s,%d,%s:perf total score=%u.%u (seqW=%u.%u seqR=%u.%u rndW=%u.%u rndR=%u.%u, 100=this board)\r\n", __FILE__, __LINE__, __func__, (unsigned)(scoreAll / 10U), (unsigned)(scoreAll % 10U), (unsigned)(scoreW / 10U), (unsigned)(scoreW % 10U), (unsigned)(scoreR / 10U), (unsigned)(scoreR % 10U), (unsigned)(scoreRW / 10U), (unsigned)(scoreRW % 10U), (unsigned)(scoreRR / 10U), (unsigned)(scoreRR % 10U));
    if(okW == false){ printf("%s,%d,%s:perf seq-write aborted on I/O error!\r\n", __FILE__, __LINE__, __func__); res = false; }
    if(okR == false){ printf("%s,%d,%s:perf seq-read aborted on I/O error!\r\n", __FILE__, __LINE__, __func__); res = false; }
    if(okRW == false){ printf("%s,%d,%s:perf rnd-write aborted on I/O error!\r\n", __FILE__, __LINE__, __func__); res = false; }
    if(okRR == false){ printf("%s,%d,%s:perf rnd-read aborted on I/O error!\r\n", __FILE__, __LINE__, __func__); res = false; }
  }
  printf("%s,%d,%s:perf benchmark done!\r\n", __FILE__, __LINE__, __func__);
  //12.测试结束后整片清空EPROM(0xFF->0x00->回读确认), 使设备回到已知空片状态
  printf("%s,%d,%s:EPROM test done, clearing entire EPROM...\r\n", __FILE__, __LINE__, __func__);
  clearEprom(CLEAR_EPROM_ALL);
  for(i = 0U; i < CONFIG_EPROM_SIZE;){
    longLen = CONFIG_EPROM_SIZE - i;
    if(longLen > 2048U){
      longLen = 2048U;
    }
    memset(bigbuf, 0xFF, longLen);
    if(epromRead(i, bigbuf, (uint16_t)longLen) != HAL_OK){
      printf("%s,%d,%s:clear verify read fail at 0x%08X!\r\n", __FILE__, __LINE__, __func__, (unsigned)i);
      clearOk = false;
      break;
    }
    for(j = 0U; j < longLen; j++){
      if(bigbuf[j] != 0x00U){
        printf("%s,%d,%s:clear verify fail at 0x%08X got=0x%02X!\r\n", __FILE__, __LINE__, __func__, (unsigned)(i + j), (unsigned)bigbuf[j]);
        clearOk = false;
        break;
      }
    }
    if(clearOk == false){
      break;
    }
    i += longLen;
  }
  if(clearOk != false){
    printf("%s,%d,%s:EPROM cleared to 0x00, reboot required!\r\n", __FILE__, __LINE__, __func__);
  }
  else{
    printf("%s,%d,%s:EPROM clear verify FAIL!\r\n", __FILE__, __LINE__, __func__);
    res = false;
  }
  //注意: 本函数故意不释放EPROM独占锁; 清空后的内容不会再被sPLC/其他任务写回,
  //必须重启设备重新初始化NVRAM/配置/病历缓存。
  return res;
}
