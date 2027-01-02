/*
 * FatFs's disk_* interface (vendor/fatfs/source/diskio.h), wired to kernel/sdcard.c.
 * One physical drive only (pdrv is always 0, the SD card -- FF_VOLUMES=1 in ffconf.h).
 * ff_gen_drv.c's multi-driver registration wrapper isn't used -- it exists to let
 * multiple physical drives share the diskio layer, which Bok OS doesn't need yet with
 * exactly one.
 */

#include "diskio.h"
#include "sdcard.h"
#include "log.h"
#include "str.h"
#include <stddef.h>

static DSTATUS status = STA_NOINIT;

static void complain(const char *what, SdStatus why, uint32_t sector) {
  char s[48] = "";
  str_add(s, what);
  str_add_int(s, (int)why); /* SdStatus in sdcard.h */
  str_add(s, " at sector ");
  str_add_int(s, (int)sector);
  log_line(s);
}

DSTATUS disk_initialize(BYTE pdrv) {
  if (pdrv != 0) {
    return STA_NOINIT;
  }
  if (!sd_is_present()) {
    status = STA_NOINIT | STA_NODISK;
    return status;
  }
  status = (sd_init() == SD_OK) ? 0 : STA_NOINIT;
  return status;
}

DSTATUS disk_status(BYTE pdrv) {
  if (pdrv != 0) {
    return STA_NOINIT;
  }
  return status;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
  if (pdrv != 0) {
    return RES_PARERR;
  }
  for (UINT i = 0; i < count; i++) {
    SdStatus r = sd_read_block((uint32_t)sector + i, buff + (size_t)i * SD_BLOCK_SIZE);
    if (r != SD_OK) {
      complain("read failed ", r, (uint32_t)sector + i);
      return RES_ERROR;
    }
  }
  return RES_OK;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
  if (pdrv != 0) {
    return RES_PARERR;
  }
  for (UINT i = 0; i < count; i++) {
    SdStatus r = sd_write_block((uint32_t)sector + i, buff + (size_t)i * SD_BLOCK_SIZE);
    if (r != SD_OK) {
      complain("write failed ", r, (uint32_t)sector + i);
      return RES_ERROR;
    }
  }
  return RES_OK;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
  if (pdrv != 0) {
    return RES_PARERR;
  }
  switch (cmd) {
  case CTRL_SYNC:
    /* sd_write_block() already blocks until the card reports done -- nothing pending
     * to flush. */
    return RES_OK;
  case GET_SECTOR_SIZE:
    *(WORD *)buff = SD_BLOCK_SIZE;
    return RES_OK;
  default:
    /* GET_SECTOR_COUNT/GET_BLOCK_SIZE would need CSD parsing (card capacity), not yet
     * implemented -- only needed for FF_USE_MKFS, which is off. CTRL_TRIM similarly
     * needs FF_USE_TRIM, also off. */
    return RES_PARERR;
  }
}
