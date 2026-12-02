#!/bin/sh
# Run from the PSPDEV container. Install pinned ME dependencies inside the
# SAME container as the EBOOT compilation (docker run --rm is ephemeral).
set -eu

cmake -S .deps/custom-core -B .deps/custom-core/build-bg20 \
    -G "Unix Makefiles" -DCMAKE_POLICY_VERSION_MINIMUM=3.10
cmake --build .deps/custom-core/build-bg20 --target install --parallel 4

cmake -S .deps/safe-task -B .deps/safe-task/build-bg20 \
    -G "Unix Makefiles" -DCMAKE_POLICY_VERSION_MINIMUM=3.10 -DPRX_FREE=0
cmake --build .deps/safe-task/build-bg20 --target install --parallel 4

cmake -S . -B build-bg20 -G "Unix Makefiles" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.10
cmake --build build-bg20 --parallel 4

test -s build-bg20/EBOOT.PBP
echo "BG20 EBOOT built successfully: /workspace/build-bg20/EBOOT.PBP"
