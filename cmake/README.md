# 构建与交叉编译

使用 CMakePresets.json 的 host-test 预设执行主机检查。产物位于各构建目录的 bin/ 与 lib/，避免主机和交叉编译产物相互覆盖。

仓库工具链配置不写死本机 SDK 路径：

```sh
cmake -S . -B out/build-arm \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/arm-linux-gnueabihf.cmake \
  -DCAPTURE_TOOLCHAIN_ROOT=/path/to/gcc-arm-toolchain \
  -DBUILD_TESTING=OFF -DBUILD_CAPTURE_RUNTIME=OFF -DBUILD_WIFI_TIME_TOOLS=ON
cmake --build out/build-arm
```

该配置针对 arm-none-linux-gnueabihf 用户空间；RK3576 的实际用户空间位宽、ABI、libc 与 SDK 必须匹配。不能把该工具链视为所有 RK3576 镜像的通用选择。交叉编译不在主机执行目标二进制。工具链发行目录不应作为项目源码提交。


## RK3576 aarch64（当前目标）

运行框架需要 SDK 的 C++17 编译器及目标 sysroot 的 OpenSSL 开发库，主机 libcrypto 不能用于交叉链接。

```sh
cmake -S . -B out/build-aarch64 \
  -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/aarch64-linux-gnu.cmake \
  -DCAPTURE_COMPILER_PREFIX=/path/to/sdk/bin/aarch64-linux-gnu- \
  -DCAPTURE_SYSROOT=/path/to/sdk/sysroot \
  -DBUILD_TESTING=OFF -DBUILD_CAPTURE_RUNTIME=ON
cmake --build out/build-aarch64
```

armhf 配置仅保留历史兼容，不用于当前 aarch64 目标。缺少 SDK 时只验证主机构建，不声称已通过板端交叉编译。关闭运行框架可传 -DBUILD_CAPTURE_RUNTIME=OFF，此时不需要 C++ 或 OpenSSL。

启用 MPP 与使用 SDK 的流程见 [板端接入说明](../docs/development/board-capture.md)。新提供 tools/build/build_rk3576.sh 通过 CAPTURE_SDK_ROOT 定位 SDK，缺少目标 C++ 与依赖时立即失败，不自动修改 SDK。
