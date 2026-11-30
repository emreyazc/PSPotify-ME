cmake_minimum_required(VERSION 3.10)
set(CMAKE_TOOLCHAIN_FILE "$ENV{PSPDEV}/psp/share/pspdev.cmake"
    CACHE PATH "PSPDEV toolchain")
project(pspotify_bg19_dependencies C)
set(CMAKE_C_STANDARD 99)

# Use the exact BearSSL and stb revisions already pinned by scripts/build.py.
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../..")
set(BEARSSL_DIR "${ROOT}/.deps/bearssl")
set(STB_DIR "${ROOT}/.deps/stb")
if(NOT EXISTS "${BEARSSL_DIR}/inc/bearssl.h")
    message(FATAL_ERROR "Pinned BearSSL source missing: run fetch_sources() from scripts/build.py")
endif()
if(NOT EXISTS "${STB_DIR}/stb_vorbis.c")
    message(FATAL_ERROR "Pinned stb source missing: fetch_sources() required")
endif()

file(GLOB_RECURSE BEARSSL_SOURCES "${BEARSSL_DIR}/src/*.c")
add_library(bg19_bearssl STATIC ${BEARSSL_SOURCES})
target_include_directories(bg19_bearssl SYSTEM PUBLIC "${BEARSSL_DIR}/inc")
target_include_directories(bg19_bearssl PRIVATE "${BEARSSL_DIR}/src")
target_compile_definitions(bg19_bearssl PRIVATE
    BR_USE_URANDOM=0 BR_USE_GETENTROPY=0 BR_USE_WIN32_RAND=0
    BR_RDRAND=0 BR_USE_UNIX_TIME=0 BR_USE_WIN32_TIME=0)
target_compile_options(bg19_bearssl PRIVATE -Os -G0 -fno-pic -fno-lto)
set_target_properties(bg19_bearssl PROPERTIES OUTPUT_NAME bg19_bearssl)

add_library(bg19_stb STATIC "${ROOT}/spotify/stb_vorbis_impl.c")
target_include_directories(bg19_stb SYSTEM PUBLIC "${STB_DIR}")
target_compile_options(bg19_stb PRIVATE -O2 -G0 -fno-pic -fno-lto -w)
set_target_properties(bg19_stb PROPERTIES OUTPUT_NAME bg19_stb)
