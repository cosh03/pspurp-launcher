# initprobe.prx (kernel PRX for PSPLink: restart the launcher). make; copy to psplink-host/
TARGET = initprobe
OBJS = main.o
BUILD_PRX = 1
USE_KERNEL_LIBS = 1
USE_KERNEL_LIBC = 1
PSP_FW_VERSION = 660
CFLAGS = -Os -G0 -Wall
LIBS = -lpspsystemctrl_kernel -lpspusb_driver
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak
