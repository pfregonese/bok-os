/*
 * Bok OS's FatFs configuration -- based on vendor/fatfs/source/ffconf_template.h,
 * trimmed to exactly what's needed right now. See that file for the full option
 * documentation; only the deviations from its defaults are commented here.
 */

#define FFCONF_DEF 80386 /* must match ff.h's expected revision, not a Bok OS choice */

#define FF_FS_READONLY 0
#define FF_FS_MINIMIZE 0
#define FF_USE_FIND 0
#define FF_USE_MKFS 0 /* not formatting cards yet -- mounting an existing FAT filesystem */
#define FF_USE_FASTSEEK 0
#define FF_USE_EXPAND 0
#define FF_USE_CHMOD 0
#define FF_USE_LABEL 0
#define FF_USE_FORWARD 0
#define FF_USE_STRFUNC 0
#define FF_PRINT_LLI 0
#define FF_PRINT_FLOAT 0
#define FF_STRF_ENCODE 0

#define FF_CODE_PAGE 437 /* US -- no need for DBCS code page complexity yet */

/* LFN (long file names) and exFAT both off for now: exFAT requires LFN, and enabling
 * either is a deliberate scope decision, not an oversight -- our own test files use
 * plain 8.3-compatible names, and reading a stock Flipper card's long filenames (if it
 * has any) is a documented gap, not something silently broken. */
#define FF_USE_LFN 0
#define FF_MAX_LFN 255
#define FF_LFN_UNICODE 0
#define FF_LFN_BUF 255
#define FF_SFN_BUF 12

#define FF_FS_RPATH 0
#define FF_PATH_DEPTH 10

#define FF_VOLUMES 1 /* one physical drive: the SD card */
#define FF_STR_VOLUME_ID 0
#define FF_VOLUME_STRS "SD"
#define FF_MULTI_PARTITION 0

#define FF_MIN_SS 512 /* matches SD_BLOCK_SIZE exactly -- fixed, not variable, sector size */
#define FF_MAX_SS 512

#define FF_LBA64 0 /* needs exFAT, which is off */
#define FF_MIN_GPT 0x10000000
#define FF_USE_TRIM 0

#define FF_FS_TINY 0
#define FF_FS_EXFAT 0 /* needs LFN, which is off -- see note above */

#define FF_FS_NORTC 1 /* no RTC yet -- every file gets this fixed timestamp instead */
#define FF_NORTC_MON 12
#define FF_NORTC_MDAY 30
#define FF_NORTC_YEAR 2026

#define FF_FS_CRTIME 0
#define FF_FS_NOFSINFO 0

/* Both 0: only main() touches the filesystem so far, before any scheduler task starts.
 * If a task ever accesses the filesystem concurrently with another, this needs
 * revisiting -- FF_FS_REENTRANT=1 with ff_mutex_* hooks wired to the real scheduler, not
 * left at the unsafe default. */
#define FF_FS_LOCK 0
#define FF_FS_REENTRANT 0
#define FF_FS_TIMEOUT 1000
