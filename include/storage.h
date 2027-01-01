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
