#!/bin/sh
# Build only inside this repository; never patch or rebuild the user's SDK implicitly.
set -eu
: "${CAPTURE_SDK_ROOT:?set CAPTURE_SDK_ROOT to the TaishanPi-3-Linux SDK directory}"
project_root=$(CDPATH='' cd -- "$(dirname -- "$0")/../.." && pwd)
compiler_prefix=${CAPTURE_COMPILER_PREFIX:-"$CAPTURE_SDK_ROOT/buildroot/output/rockchip_rk3576/host/bin/aarch64-buildroot-linux-gnu-"}
target_sysroot=${CAPTURE_TARGET_SYSROOT:-"$CAPTURE_SDK_ROOT/buildroot/output/rockchip_rk3576/host/aarch64-buildroot-linux-gnu/sysroot"}
build_directory=${CAPTURE_BUILD_DIRECTORY:-"$project_root/out/build-rk3576"}
build_jobs=${CAPTURE_BUILD_JOBS:-2}
mpp_provider=${CAPTURE_MPP_PROVIDER:-SYSTEM}
if [ ! -x "${compiler_prefix}g++" ]; then
    echo "SDK C++ compiler missing: ${compiler_prefix}g++" >&2
    echo "Enable the SDK C++ toolchain (Buildroot BR2_INSTALL_LIBSTDCPP) and finish its build first." >&2
    exit 2
fi
if [ ! -f "$target_sysroot/usr/include/openssl/evp.h" ]; then
    echo "Target OpenSSL development files missing from $target_sysroot; finish the SDK OpenSSL package build." >&2
    exit 2
fi
cmake -S "$project_root" -B "$build_directory" \
    -DCMAKE_TOOLCHAIN_FILE="$project_root/cmake/toolchains/aarch64-linux-gnu.cmake" \
    -DCAPTURE_COMPILER_PREFIX="$compiler_prefix" -DCAPTURE_SYSROOT="$target_sysroot" \
    -DBUILD_TESTING=OFF -DBUILD_MPP_ENCODER=ON -DBUILD_SHARED_LIBS=OFF \
    -DCAPTURE_MPP_PROVIDER="$mpp_provider" -DCMAKE_BUILD_TYPE=Release
cmake --build "$build_directory" --parallel "$build_jobs"
