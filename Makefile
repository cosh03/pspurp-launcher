# PSPURP launcher (pspdev: export PSPDEV, PATH=$PSPDEV/bin:$PATH; then make)
TARGET = pspurp
OBJS = src/main.o src/syncsum.o src/sfx.o src/sfx_synth.o src/gfx.o src/library.o src/json.o src/covers.o src/launch.o src/device_info.o src/device_psp.o src/usb.o src/devlink.o src/wifilink.o src/pspurp_remote.o src/pspurp_flip.o src/pspurp_controls.o src/pspurp_ctl_edit.o src/pspurp_journal.o src/cardio.o src/rtc_time.o \
       third_party/lodepng/lodepng.o

INCDIR = third_party/lodepng
OPT ?= -O2 -g
CFLAGS = $(OPT) -G0 -Wall -Wno-unused -std=gnu99 -MMD -MP \
         -DLODEPNG_NO_COMPILE_ENCODER -DLODEPNG_NO_COMPILE_DISK -DLODEPNG_NO_COMPILE_ANCILLARY_CHUNKS \
         -DLODEPNG_NO_COMPILE_CPP $(EXTRA_CFLAGS)
ASFLAGS = $(CFLAGS)

# Import-table fix (same as our EasyRPG / FAKE-08 / Bitsy ports): pull these ThreadMan/Utils stubs
# in the FIRST link pass so each library's stubs stay contiguous for psp-fixup-imports.
# tools/check-imports.py verifies the result after every build.
LDFLAGS = -Wl,-u,sceKernelCreateLwMutex,-u,sceKernelDeleteLwMutex,-u,sceKernelLockLwMutex,-u,sceKernelUnlockLwMutex \
          -Wl,-u,sceKernelTryLockLwMutex,-u,sceKernelReferLwMutexStatusByID \
          -Wl,-u,sceKernelReferSemaStatus,-u,sceKernelReferThreadStatus,-u,sceKernelDeleteThread,-u,sceKernelExitThread \
          -Wl,-u,sceKernelDeleteMsgPipe,-u,sceKernelSendMsgPipe,-u,sceKernelTrySendMsgPipe \
          -Wl,-u,sceKernelReceiveMsgPipe,-u,sceKernelTryReceiveMsgPipe,-u,sceKernelReferMsgPipeStatus \
          -Wl,-u,sceKernelUtilsMt19937Init,-u,sceKernelUtilsMt19937UInt,-u,sceKernelLibcGettimeofday,-u,sceKernelLibcTime
# card-write guard (src/cardio.c): every Memory Stick write call of the launcher, newlib's included
LDFLAGS += -Wl,--wrap=sceIoOpen,--wrap=sceIoClose,--wrap=sceIoWrite,--wrap=sceIoRemove,--wrap=sceIoRename,--wrap=sceIoMkdir,--wrap=sceIoRmdir
LIBS = -lpspusb -lpspusbstor -lpspgu -lpspaudio -lpspctrl -lpsppower -lpsprtc -lpsputility -lm

EXTRA_TARGETS = EBOOT.PBP
PSP_EBOOT_TITLE = PSPURP
PSP_EBOOT_ICON = assets/ICON0.PNG
PSP_EBOOT_PIC1 = assets/PIC1.PNG
PSP_FW_VERSION = 500
# MEMSIZE=1: the extended memory of 64 MB models for the launcher and, should the CFW keep the first
# EBOOT's memory layout across chain-loads (PPSSPP does), for the players it starts. A PSP-1000 ignores it.
PSP_LARGE_MEMORY = 1
BUILD_PRX = 0

PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak

-include $(OBJS:.o=.d)
