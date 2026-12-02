# Portable embedded-kcall generator for BG-20's pinned Media Engine builds.
# Uses only CMake; the pspdev Docker image does not ship Python 3.
# The original Python generator in the pinned dependencies is preserved.
cmake_minimum_required(VERSION 3.10)
if(NOT DEFINED INPUT OR NOT EXISTS "${INPUT}" OR NOT DEFINED OUTPUT)
    message(FATAL_ERROR "BG-20 embed: INPUT PRX or OUTPUT C path missing")
endif()

file(READ "${INPUT}" bytes HEX)
string(LENGTH "${bytes}" hex_length)
math(EXPR byte_length "${hex_length} / 2")
if(byte_length LESS 1)
    message(FATAL_ERROR "BG-20 embed: kernel PRX is empty")
endif()
# Rewrite pairs of hex digits to byte constants with an independent
# conversion. No xxd/sed/Python executables are needed in the container.
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1, " values "${bytes}")
file(WRITE "${OUTPUT}"
    "unsigned char embedded_kcall[] = {\n${values}\n};\n"
    "unsigned int embedded_kcall_len = ${byte_length};\n")
