# BG-14 user-mode prototype, not included in GAME plugin build.
TARGET = pspotify_bg_net
OBJS = net_worker.o stream_live_udp.o stream_ring_adapter.o pcm_source_adapter.o
BUILD_PRX = 1
PRX_EXPORTS = exports.exp
PSP_FW_VERSION = 500

CFLAGS = -Os -G0 -Wall -Wextra -std=c99
# Standalone PRX exports module_start/module_stop; do not link crt0_prx's entry point.
LDFLAGS = -nostartfiles
LIBS = -lpspnet_apctl -lpspnet_inet -lpspnet_resolver -lpspnet -lpspwlan -lpsputility -lpspuser

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
