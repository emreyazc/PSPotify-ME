# Only builds the standalone GAME plugin. No EBOOT changes.
TARGET = pspotify_bg
OBJS = pspotify_bg.o bg_pcm_source.o bg_stream_ring.o bg_stream_bridge.o bg_net_probe.o bg_user_loader.o bg_audio.o bg_overlay.o bg_input.o bg_pause.o systemctrl_stubs.o
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
PSP_FW_VERSION = 500

USE_KERNEL_LIBS = 1
USE_KERNEL_LIBC = 1
CFLAGS = -Os -G0 -Wall -Wextra -std=c99 -fno-builtin-printf -fno-pic
LDFLAGS = -nostartfiles
LIBS = -lpspaudio -lpspctrl_driver -lpspkernel -lc

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
