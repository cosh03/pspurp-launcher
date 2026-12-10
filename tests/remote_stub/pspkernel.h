/* host stubs for tests/test_remote.c (pspurp_remote.c's link gate); the test defines the functions */
#pragma once
#include <stdint.h>
typedef int SceUID; typedef unsigned SceSize; typedef unsigned SceMode; typedef int64_t SceOff;
typedef struct { unsigned st_mode; unsigned st_attr; SceOff st_size; } SceIoStat;
#define PSP_O_RDONLY 1
#define PSP_O_WRONLY 2
#define PSP_O_CREAT 0x200
#define PSP_O_TRUNC 0x400
#define PSP_THREAD_ATTR_USER 0x80000000
typedef int (*SceKernelThreadEntry)(SceSize args, void *argp);
SceUID sceKernelCreateThread(const char *n, SceKernelThreadEntry e, int prio, int stack, unsigned attr, void *opt);
int sceKernelStartThread(SceUID th, SceSize args, void *argp);
int sceKernelDelayThread(unsigned us);
uint64_t sceKernelGetSystemTimeWide(void);
SceUID sceIoOpen(const char *p, int f, SceMode m); int sceIoClose(SceUID fd); int sceIoRead(SceUID fd, void *b, unsigned n);
int sceIoWrite(SceUID fd, const void *b, unsigned n); int sceIoGetstat(const char *p, SceIoStat *s);
