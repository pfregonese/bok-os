#pragma once
#include <stdbool.h>
#include <stdint.h>

/* The SD card, with FatFs hidden behind it. Every call mounts on demand, copes with the card
 * being pulled or swapped, and fails cleanly. Only the GUI task may call it. */
#define STORAGE_NAME_MAX 80

typedef struct {
  char name[STORAGE_NAME_MAX + 1]; /* truncated for display if longer */
  bool is_dir;
  bool truncated; /* name didn't fit, so it can't be opened by this name */
  uint32_t size;
} StorageEntry;

typedef enum { StorageNoCard, StorageUnreadable, StorageReady } StorageState;

StorageState storage_state(void);
/* Returns how many entries were stored, or -1 on error. */
int storage_list(const char *path, StorageEntry *out, int max);
/* Returns bytes read, or -1. */
int storage_read(const char *path, uint32_t offset, void *buf, int len);
bool storage_write(const char *path, const void *buf, int len);
bool storage_delete(const char *path);
bool storage_mkdir(const char *path);
/* Fails if `to` already exists. Also moves between folders. */
bool storage_rename(const char *from, const char *to);

/* False if there is no such file, or it is a folder. */
bool storage_size(const char *path, uint32_t *size);
/* Facts about the card and its file system, as lines of text. out: at least 256 bytes. */
void storage_describe(char *out);

/* One file at a time, for anything too big to hold in memory. No other storage call may be
 * made between open and close. */
bool storage_open(const char *path, bool writing);
int storage_next(void *buf, int len); /* bytes read, 0 at the end, or -1 */
bool storage_append(const void *buf, int len);
bool storage_close(void);
