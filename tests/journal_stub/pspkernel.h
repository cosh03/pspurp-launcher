/* host stubs for tests/test_journal.c: sceIo* on a POSIX folder */
#pragma once
#include <stdint.h>
typedef int SceUID; typedef uint64_t u64; typedef int64_t SceOff; typedef unsigned SceMode;
typedef struct { unsigned st_mode; unsigned st_attr; SceOff st_size; } SceIoStat;
#define PSP_O_RDONLY 1
#define PSP_O_WRONLY 2
#define PSP_O_RDWR 3
#define PSP_O_CREAT 0x200
#define PSP_O_TRUNC 0x400
#define PSP_O_APPEND 0x100
#define PSP_SEEK_SET 0
#define PSP_SEEK_END 2
SceUID sceIoOpen(const char *p, int f, SceMode m); int sceIoClose(SceUID fd); int sceIoRead(SceUID fd, void *b, unsigned n);
int sceIoWrite(SceUID fd, const void *b, unsigned n); SceOff sceIoLseek(SceUID fd, SceOff o, int w);
int sceIoGetstat(const char *p, SceIoStat *s); int sceIoRemove(const char *p); int sceIoRename(const char *a, const char *b);
int sceIoMkdir(const char *p, SceMode m); int sceIoSync(const char *d, unsigned u); int sceRtcGetCurrentTick(u64 *t);
