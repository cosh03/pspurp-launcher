# pspurp_boot.prx (kernel PRX for PSPLink: restart the launcher). make; copy to psplink-host/
TARGET = pspurp_boot
OBJS = main.o
BUILD_PRX = 1
USE_KERNEL_LIBS = 1
USE_KERNEL_LIBC = 1
PSP_FW_VERSION = 660
CFLAGS = -Os -G0 -Wall -fno-builtin-printf
LIBS =
PSPSDK = $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build_prx.mak
