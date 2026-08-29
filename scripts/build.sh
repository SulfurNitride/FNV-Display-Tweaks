#!/usr/bin/env bash
set -euo pipefail

export CMAKE_BUILD_PARALLEL_LEVEL=4

# The llvm4msvc image exports an x64-oriented CL response string. clang-cl
# consumes CL implicitly, so clear it before configuring the explicit x86
# toolchain below.
unset CL _CL_ LINK

cmake_args=(
    --fresh
    -S /work
    -B /work/build
    -G Ninja
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_TOOLCHAIN_FILE=/work/cmake/windows-msvc-clang-x86.cmake
)
cmake "${cmake_args[@]}"

cmake --build /work/build \
    --target FNVDisplayTweaks \
    --parallel 4

echo "Built /work/build/FNVDisplayTweaks.dll"
