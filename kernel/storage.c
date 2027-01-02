#include "storage.h"
#include "ff.h"
#include "log.h"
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
  if (r != FR_OK && r != FR_NO_FILE && r != FR_NO_PATH) {
    char s[32] = "card error ";
    str_add_int(s, (int)r); /* FRESULT in ff.h */
    log_line(s);
  }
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
  while (n < max) {
    if (!ok(f_readdir(&dir, &info))) {
      f_closedir(&dir);
      return -1; /* half a list would look like missing files */
    }
    if (!info.fname[0]) {
      break;
    }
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

/* Facts for the "card" command: reads only. */
void storage_describe(char *out) {
  static const char *const TYPE[] = {"?", "FAT12", "FAT16", "FAT32", "exFAT"};
  DWORD free = 0;
  FATFS *f = &fs;
  out[0] = '\0';
  if (storage_state() != StorageReady) {
    str_add(out, "not mounted\r\n");
    return;
  }
  FRESULT r = f_getfree("", &free, &f);
  str_add(out, TYPE[fs.fs_type <= 4 ? fs.fs_type : 0]);
  str_add(out, "\r\nsectors per cluster ");
  str_add_int(out, (int)fs.csize);
  str_add(out, "\r\nclusters ");
  str_add_int(out, (int)fs.n_fatent - 2);
  str_add(out, "\r\nfree clusters ");
  str_add_int(out, (int)free);
  str_add(out, "\r\nfree space result ");
  str_add_int(out, (int)r);
  static DIR dir;
  static FILINFO info;
  int n = 0;
  r = f_opendir(&dir, "");
  while (r == FR_OK && (r = f_readdir(&dir, &info)) == FR_OK && info.fname[0]) {
    n++;
  }
  str_add(out, "\r\ntop level entries ");
  str_add_int(out, n);
  str_add(out, ", result ");
  str_add_int(out, (int)r);
  str_add(out, ", stopped at ");
  str_add_int(out, (int)dir.dptr);
  uint8_t last;
  str_add(out, "\r\nretries ");
  str_add_int(out, sd_retries(&last));
  str_add(out, ", last refusal ");
  str_add_hex2(out, last);
  str_add(out, "\r\n");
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
