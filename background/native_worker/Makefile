# BG-19 native Spotify USER PRX. Opt-in; do not overwrite proven BG-18.
# Shared GAME PRX (ring version 2) stays identical to BG-18.
# Build pinned deps first with: cmake -S deps -B deps/build && cmake --build deps/build -j4
TARGET = pspotify_bg_net
VPATH = .:../net_worker:..:../../spotify
OBJS = net_worker.o stream_live_udp.o bg_stream_ring.o bg_pcm_source.o \
       native_runner.o native_player.o native_memory.o native_exit.o \
       shannon.o sha1.o dh.o handshake.o config.o login.o audiokey.o \
       http.o log.o tls.o webapi.o audiodecrypt.o session.o
BUILD_PRX = 1
PRX_EXPORTS = ../net_worker/exports.exp
PSP_FW_VERSION = 500

CFLAGS = -Os -G0 -Wall -Wextra -std=c99 -DPSPOTIFY_BG_NATIVE \
         -I../../.deps/bearssl/inc -I../../.deps/stb -I../../spotify
LDFLAGS = -nostartfiles
# Do not explicitly repeat PSP firmware stub libraries: PSPSDK
# build.mak appends display/ctrl/net/apctl, and psp-gcc's lib spec
# appends utility/rtc/inet/resolver/pspsdk/user. Linking those
# explicitly before the C runtime split .sceStub.text/.sceNid tables
# (psp-fixup-imports: "stubs out of order"), producing unsafe PRXs.
# Place source/real runtime libraries first; only extra PSP imports here.
LIBS = -Ldeps/build -lbg19_bearssl -lbg19_stb \
       -lm -lc -lcglue \
       -lpspwlan -lpsppower

PSPSDK := $(shell psp-config --pspsdk-path)
include $(PSPSDK)/lib/build.mak
