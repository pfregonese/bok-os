#include "storage.h"
#include "ff.h"
#include "sdcard.h"
#include "str.h"
#include <stddef.h>

static FATFS fs;
static FIL file; /* static: too big for a task stack, and there is only ever one user */
static bool mounted;
static bool failed; /* don't hammer a card that won't mount; retry when it's swapped */

StorageState storage_state(void) {
  if (!sd_is_present()) {
    mounted = false;
    failed = false;
    return StorageNoCard;
  }
  if (!mounted && !failed) {
    mounted = sd_init() == SD_OK && f_mount(&fs, "", 1) == FR_OK;
    failed = !mounted;
  }
  return mounted ? StorageReady : StorageUnreadable;
}

/* A disk-level error usually means the card was swapped between checks: drop the mount so
 * the next call starts again from scratch. */
static bool ok(FRESULT r) {
  if (r == FR_DISK_ERR || r == FR_NOT_READY || r == FR_INVALID_OBJECT) {
    mounted = false;
  }
  return r == FR_OK;
}

int storage_list(const char *path, StorageEntry *out, int max) {
  static DIR dir;
  static FILINFO info;
  if (storage_state() != StorageReady || !ok(f_opendir(&dir, path))) {
    return -1;
  }
  int n = 0;
  while (n < max && ok(f_readdir(&dir, &info)) && info.fname[0]) {
    if (info.fattrib & (AM_HID | AM_SYS) || info.fname[0] == '.') {
      continue;
    }
    StorageEntry *e = &out[n++];
    e->name[0] = '\0';
    str_add_n(e->name, info.fname, STORAGE_NAME_MAX);
    int len = 0;
    while (info.fname[len]) {
      len++;
    }
    e->truncated = len > STORAGE_NAME_MAX;
    e->is_dir = (info.fattrib & AM_DIR) != 0;
    e->size = info.fsize > 0xFFFFFFFFU ? 0xFFFFFFFFU : (uint32_t)info.fsize;
  }
  f_closedir(&dir);
  return n;
}

int storage_read(const char *path, uint32_t offset, void *buf, int len) {
  if (storage_state() != StorageReady || !ok(f_open(&file, path, FA_READ))) {
    return -1;
  }
  UINT got = 0;
  bool good = ok(f_lseek(&file, offset)) && ok(f_read(&file, buf, (UINT)len, &got));
  f_close(&file);
  return good ? (int)got : -1;
}

bool storage_write(const char *path, const void *buf, int len) {
  if (storage_state() != StorageReady ||
      !ok(f_open(&file, path, FA_CREATE_ALWAYS | FA_WRITE))) {
    return false;
  }
  UINT put = 0;
  bool good = ok(f_write(&file, buf, (UINT)len, &put)) && put == (UINT)len;
  return ok(f_close(&file)) && good;
}

bool storage_delete(const char *path) {
  return storage_state() == StorageReady && ok(f_unlink(path));
}

bool storage_mkdir(const char *path) {
  if (storage_state() != StorageReady) {
    return false;
  }
  FRESULT r = f_mkdir(path);
  return r == FR_EXIST || ok(r);
}

bool storage_rename(const char *from, const char *to) {
  return storage_state() == StorageReady && ok(f_rename(from, to));
}

bool storage_open(const char *path, bool writing) {
  return storage_state() == StorageReady &&
         ok(f_open(&file, path, writing ? FA_CREATE_ALWAYS | FA_WRITE : FA_READ));
}

int storage_next(void *buf, int len) {
  UINT got = 0;
  return ok(f_read(&file, buf, (UINT)len, &got)) ? (int)got : -1;
}

bool storage_append(const void *buf, int len) {
  UINT put = 0;
  return ok(f_write(&file, buf, (UINT)len, &put)) && put == (UINT)len;
}

bool storage_close(void) {
  return ok(f_close(&file));
}

bool storage_size(const char *path, uint32_t *size) {
  static FILINFO info;
  if (storage_state() != StorageReady || !ok(f_stat(path, &info)) || (info.fattrib & AM_DIR)) {
    return false;
  }
  *size = info.fsize > 0xFFFFFFFFU ? 0xFFFFFFFFU : (uint32_t)info.fsize;
  return true;
}
