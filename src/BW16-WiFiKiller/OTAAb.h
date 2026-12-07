
// ============================================================
//  OTAAb.h —— A/B 双分区固件升级模块 (v1.2)
//  槽1 @ 0x006000 · 槽2 @ 0x106000 · 启动器优先槽2(签名有效时)
//  安全机制(参考 BW16-MAX 验证方案):
//   · 槽头 8 字节签名 "81958711" = 可启动标记
//   · 上传 = 逐 4KB 扇区 擦除→写入→回读校验, 全部通过才提交签名
//   · 切槽 = 只把当前槽签名编程为 0 (NOR 1→0, 不擦除, 运行中安全)
//   · 任何掉电只会留下"无签名"槽, 不会出现半新半旧镜像
// ============================================================
#ifndef OTA_AB_H
#define OTA_AB_H

#include "rtl8721d_ota.h"   // OTA1/OTA2 地址常量
#include "rtl8721d_flash.h" // FLASH_Erase / FLASH_WriteStream 等
#include "rtl8721d_cache.h" // DCache_Invalidate

#define AB_SLOT1_ADDR   0x006000UL
#define AB_SLOT2_ADDR   0x0106000UL
#define AB_SECTOR       4096UL
// 槽2 可用空间 = flash 2MB 尾部(0x200000) - 0x106000, 留 16KB 余量
#define AB_MAX_IMG 0xF6000UL   // 1,007,616 字节 (约984KB, 槽2容量1,024,000B 预留16KB)

static const uint8_t AB_SIG[8] = {'8','1','9','5','8','7','1','1'};

static inline uint32_t abSlotAddr(int slot) { return (slot == 2) ? AB_SLOT2_ADDR : AB_SLOT1_ADDR; }

// 槽头签名是否有效
static bool abSlotValid(int slot) {
  uint32_t a = abSlotAddr(slot);
  uint32_t w0 = HAL_READ32(SPI_FLASH_BASE, a);
  uint32_t w1 = HAL_READ32(SPI_FLASH_BASE, a + 4);
  return (w0 == 0x35393138UL) && (w1 == 0x31313738UL);
}

// 当前运行槽: 启动器优先槽2 —— 槽2签名有效即在槽2, 否则在槽1
static int abRunningSlot() { return abSlotValid(2) ? 2 : 1; }

// ===== 流式写入器(网页上传期间逐扇区 擦除+写入+回读校验) =====
struct AbWriter {
  bool     active;
  int      slot;
  uint32_t slotBase;
  uint32_t total;       // 镜像总长
  uint32_t received;    // 已接收字节
  uint32_t sectorIdx;   // 当前扇区号
  uint32_t secBufPos;   // 扇区内偏移
  uint8_t  secBuf[AB_SECTOR];
  uint32_t crc;
  bool     failed;
  String   err;

  void reset() { active = false; failed = false; err = ""; }

  bool begin(int slot_, uint32_t total_) {
    if (total_ == 0 || total_ > AB_MAX_IMG) {
      err = String("镜像大小无效(需 1..") + (unsigned long)AB_MAX_IMG + " 字节)";
      return false;
    }
    slot = slot_; slotBase = abSlotAddr(slot); total = total_;
    received = 0; sectorIdx = 0; secBufPos = 0; crc = 0; failed = false;
    active = true;
    Serial.print("[OTA] 开始写入槽"); Serial.print(slot);
    Serial.print(" @0x"); Serial.print(slotBase, HEX);
    Serial.print(" 长度 "); Serial.println((unsigned long)total);
    return true;
  }

  void sectorFlush() {
    // 扇区0: 跳过前8字节签名区, 签名待全部校验通过后再提交
    uint32_t wrOff = 0, wrLen = AB_SECTOR;
    if (sectorIdx == 0) { wrOff = 8; wrLen = AB_SECTOR - 8; }
    uint32_t flashOff = slotBase + sectorIdx * AB_SECTOR;
    FLASH_Write_Lock();
    FLASH_Erase(EraseSector, flashOff);
    DCache_Invalidate(SPI_FLASH_BASE + flashOff, AB_SECTOR);
    FLASH_Write_Unlock();
    // 回读校验擦除结果(应为 0xFF)
    for (uint32_t i = 0; i < AB_SECTOR; i += 64) {
      if (HAL_READ32(SPI_FLASH_BASE, flashOff + i) != 0xFFFFFFFFUL) {
        failed = true; err = String("扇区 ") + (unsigned long)sectorIdx + " 擦除失败";
        return;
      }
    }
    FLASH_Write_Lock();
    int rc = FLASH_WriteStream(flashOff + wrOff, wrLen, secBuf + wrOff);
    DCache_Invalidate(SPI_FLASH_BASE + flashOff + wrOff, wrLen);
    FLASH_Write_Unlock();
    if (rc != 1) { failed = true; err = String("扇区 ") + (unsigned long)sectorIdx + " 写入失败"; return; }
    // 逐字回读比对
    const uint32_t *src = (const uint32_t *)(secBuf + wrOff);
    for (uint32_t i = 0; i < wrLen; i += 4) {
      uint32_t expect, actual;
      memcpy(&expect, src + (i >> 2), 4);
      actual = HAL_READ32(SPI_FLASH_BASE, flashOff + wrOff + i);
      if (expect != actual) {
        failed = true;
        err = String("扇区 ") + (unsigned long)sectorIdx + " 回读不一致 @+" + (unsigned long)i;
        return;
      }
    }
    sectorIdx++;
  }

  // 返回 false = 出错/完成异常
  bool feed(const uint8_t *data, uint32_t len) {
    if (!active || failed) return false;
    while (len > 0) {
      uint32_t space = AB_SECTOR - secBufPos;
      uint32_t take = (len < space) ? len : space;
      memcpy(secBuf + secBufPos, data, take);
      for (uint32_t i = 0; i < take; i++) {
        crc = (crc << 8) ^ 0x04C11DB7UL ^ ((uint8_t)(crc >> 24) ^ data[i]); // 简化CRC(仅作报告用)
      }
      secBufPos += take; data += take; len -= take; received += take;
      if (secBufPos == AB_SECTOR) {
        sectorFlush();
        if (failed) return false;
        secBufPos = 0;
      }
      if (received >= total) break;
    }
    if (received >= total) {
      if (secBufPos > 0) {
        // 补零到扇区尾
        memset(secBuf + secBufPos, 0xFF, AB_SECTOR - secBufPos);
        sectorFlush();
        if (failed) return false;
        secBufPos = 0;
      }
      return true; // 完成
    }
    return true; // 继续接收
  }

  // 提交签名(全部数据校验通过后调用)
  bool commit() {
    if (failed) return false;
    uint8_t sig[8];
    memcpy(sig, secBuf, 8); // 上传镜像自带的头8字节
    if (memcmp(sig, AB_SIG, 8) != 0) { failed = true; err = "镜像头签名不是标准81958711,已拒绝提交"; return false; }
    FLASH_Write_Lock();
    FLASH_TxData12BXIP(slotBase, 8, sig);
    DCache_Invalidate(SPI_FLASH_BASE + slotBase, 8);
    FLASH_Write_Unlock();
    // 回读确认
    for (int i = 0; i < 8; i++) {
      uint8_t b = (HAL_READ32(SPI_FLASH_BASE, slotBase + i) & 0xFF);
      if (b != sig[i]) { failed = true; err = "签名写入回读不一致"; return false; }
    }
    active = false;
    Serial.println("[OTA] 镜像已提交(签名有效)");
    return true;
  }
};

static AbWriter g_abWriter;

// ===== 槽操作 =====
// 杀掉某槽签名(编程为0, 不擦除): 使启动器不再选择该槽
static bool abKillSig(int slot) {
  uint32_t a = abSlotAddr(slot);
  uint8_t zeros[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  FLASH_Write_Lock();
  FLASH_TxData12BXIP(a, 8, zeros);
  DCache_Invalidate(SPI_FLASH_BASE + a, 8);
  FLASH_Write_Unlock();
  bool ok = !abSlotValid(slot);
  Serial.print("[OTA] 槽"); Serial.print(slot); Serial.println(ok ? " 签名已清除" : " 签名清除失败!");
  return ok;
}

// 安全重启
static void abReboot() {
  Serial.println("[OTA] 设备即将重启...");
  Serial.flush();
  delay(300);
  // 直接 NVIC 系统复位: ROM 引导每次复位都会重新检查两个槽的签名,
  // 无需调用 ota_platform_reset(它会把 rtl8721d_ota.o 整个拖进镜像)
  NVIC_SystemReset();
  delay(2000);
}

// OTA 状态 JSON 片段
static String abStatusJson() {
  int run = abRunningSlot();
  String json = "{";
  json += "\"run_slot\":" + String(run);
  json += ",\"slot1\":" + String(abSlotValid(1) ? "true" : "false");
  json += ",\"slot2\":" + String(abSlotValid(2) ? "true" : "false");
  json += ",\"max_img\":" + String((unsigned long)AB_MAX_IMG);
  json += ",\"slot1_addr\":\"0x6000\",\"slot2_addr\":\"0x106000\"";
  json += "}";
  return json;
}

#endif // OTA_AB_H
