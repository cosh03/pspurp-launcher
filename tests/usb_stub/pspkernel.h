/* just enough of the PSP headers for tests/test_usb.c (src/usb.c on a made-up USB bus) */
#pragma once
#include <stdint.h>
typedef uint32_t u32;
typedef int SceUID;
#define PSP_EVENT_WAITOR 1
#define PSP_EVENT_WAITCLEAR 32
#define IOASSIGN_RDWR 0
#define PSP_USBBUS_DRIVERNAME "USBBusDriver"
#define PSP_USBSTOR_DRIVERNAME "USBStor_Driver"
int sceKernelDelayThread(int us);
int sceKernelCreateEventFlag(const char *n, int a, int b, void *o);
int sceKernelDeleteEventFlag(int e);
int sceKernelPollEventFlag(int e, u32 bits, int mode, u32 *out);
int sceIoSync(const char *d, int f);
int sceIoUnassign(const char *d);
int sceIoAssign(const char *a, const char *b, const char *c, int m, void *u, int n);
int sceUsbStart(const char *n, int s, void *a);
int sceUsbStop(const char *n, int s, void *a);
int sceUsbActivate(int pid);
int sceUsbDeactivate(int pid);
int sceUsbGetState(void);
int sceUsbstorBootSetCapacity(u32 n);
int sceUsbstorBootRegisterNotify(int e);
