#!/bin/sh
# Run from the PSPDEV container. Install pinned ME dependencies inside the
# SAME container as the EBOOT compilation (docker run --rm is ephemeral).
# .deps/bg20-stage is created on the Windows host with a portable CMake
# kcall embed generator, so Docker does not need Python.
set -eu

cmake -S .deps/bg20-stage/custom-core -B .deps/bg20-stage/custom-core/build-bg20 \
    -G "Unix Makefiles" -DCMAKE_POLICY_VERSION_MINIMUM=3.10
cmake --build .deps/bg20-stage/custom-core/build-bg20 --target install --parallel 4

cmake -S .deps/bg20-stage/safe-task -B .deps/bg20-stage/safe-task/build-bg20 \
    -G "Unix Makefiles" -DCMAKE_POLICY_VERSION_MINIMUM=3.10 -DPRX_FREE=0
cmake --build .deps/bg20-stage/safe-task/build-bg20 --target install --parallel 4

cmake -S . -B build-bg20 -G "Unix Makefiles" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.10
cmake --build build-bg20 --parallel 4

test -s build-bg20/EBOOT.PBP
echo "BG20 EBOOT built successfully: /workspace/build-bg20/EBOOT.PBP"
