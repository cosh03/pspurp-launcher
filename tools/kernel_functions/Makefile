# PSPURP kernel_functions.prx (drop-in for RetroArch's, picks the ef0 apitype on a PSP Go). make -> kernel_functions.prx
TARGET = kernel_functions
OBJS = main.o
PSP_FW_VERSION = 150
CFLAGS = -O2 -G0 -Wall
ASFLAGS = $(CFLAGS)
BUILD_PRX = 1
PRX_EXPORTS = $(TARGET).exp
USE_KERNEL_LIBC = 1
USE_KERNEL_LIBS = 1
LDFLAGS = -nostartfiles
LIBS = -lpspsystemctrl_kernel -lpspsdk
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
