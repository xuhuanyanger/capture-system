# 板端真实视频链路

## 交付目标

最终交付必须包括五路 SC234HGS、SPI IMU 和音频，并通过微秒级曝光同步验收。capture-video 当前是已编写的真实视频接入路径，用于板端联调；它不是最终完整采集服务。不能将源代码编译成功或视频文件可播放视为最终交付完成。

## 依赖构建

MPP 子模块固定提交，默认模拟构建不加载它：

```sh
git submodule update --init third_party/mpp
cmake -S . -B out/build-mpp -DBUILD_MPP_ENCODER=ON -DCMAKE_BUILD_TYPE=Release
cmake --build out/build-mpp --parallel 2
ctest --test-dir out/build-mpp --output-on-failure
```

这在开发机上验证代码编译及不依赖硬件的检查。另已使用用户 SDK 的预编译 aarch64 GCC 10.3，将六个核心板端模块编译为 ARM aarch64 目标文件；这不是完整链接，也不代表已在板上运行。开发机二进制不能部署到 aarch64 板卡。交叉构建使用工具脚本：

```sh
export CAPTURE_SDK_ROOT=/path/to/TaishanPi-3-Linux
tools/build/build_rk3576.sh
```

脚本使用 SDK 的 Buildroot aarch64 C++ 编译器和 sysroot，缺少编译器或目标 OpenSSL 时直接报错，不修改 SDK。当前用户提供的 SDK 还未生成该 C++ 编译器、OpenSSL/ALSA/FFmpeg 开发文件，须完成对应 SDK 包构建。SDK 中虽有另一套预编译 GCC，也不能据此假定 Buildroot C++ 运行库和 sysroot 已就绪。

脚本默认 CAPTURE_MPP_PROVIDER=SYSTEM，使用 sysroot 中与 SDK 驱动配套的头文件和 librockchip_mpp。要验证本次拉取的上游 MPP，可显式设置 CAPTURE_MPP_PROVIDER=BUNDLED。两者必须分别做驱动兼容性验证，不自动把新版库覆盖进板卡系统目录。

用户 SDK 的 external/mpp 当前提交为 ab796560522c767b610ef1ef7930a73d2f8c77eb，与本次拉取的上游提交不同。记录两者版本并保留回滚路径。

## 板端前置条件

1. SC234HGS 驱动、设备树、MIPI 链路与 ISP 已调通；配置五路稳定 V4L2 输出节点及 NV12 格式。当前 SDK 的相机/IIO 驱动目录未找到 SC234HGS 与 ICM45686 对应实现，仍需硬件负责人确认实际补丁位置或接入驱动。
2. 相机外部触发和时钟接线完成；不能靠五个用户态线程的启动时间实现微秒级曝光同步。
3. 用户对 video/media/MPP/DRM 设备有访问权限；MPP 与内核驱动匹配。
4. 板端真实存储吞吐和剩余空间满足任务需求。

部署应使用目标架构构建。BUNDLED 安装会把 MPP 库、编码测试工具和许可证放入同一 prefix；本项目执行文件从相邻 ../lib 查找其打包依赖，不必覆盖系统库。尚未提供完整生产部署包。

## 运行单路，再扩展五路

先在板上运行 capture-mpp-check。它实际创建 H.264 编码上下文；返回 0 只表示初始化成功，不表示已编码或吞吐达标。无硬件时明确返回非零，不使用软件模拟冒充硬编。

```sh
capture-video --camera /dev/videoN \
  --output /data/capture --task-id video-001 \
  --width 1920 --height 1200 --fps 30 --bitrate 8000000 \
  --frames 300 --timeout-ms 1000 --preconfigured-rate
```

节点名必须替换为调通的 ISP 输出；码率等数值是联调示例，不是已验收生产参数。重复 --camera 指定最多五个独立节点。稳定 udev 符号链接会解析为真实节点，拒绝重复指向同一设备。

--preconfigured-rate 只适用于已经在 sensor subdevice 或外部触发源设置好帧率的情况；程序明确跳过视频节点 G_PARM/S_PARM，不声称验证了实际帧率。未加此选项时要求视频节点支持并接受指定帧率，失败则停止，不静默忽略。

SIGINT/SIGTERM 请求各流停止；轮询可取消，编码有有限输入/输出等待。驱动 ioctl、销毁或存储 fsync 如在内核卡死，当前仍需进程级 watchdog，不能承诺硬性退出时间。

## 当前实现与输出

V4l2Camera 支持单平面 NV12 以及多平面 NV12/NV12M，MMAP 有界缓冲，保留序号、原始时间戳和标志；实际 bytesused 不足时拒绝复制。CPU 将有效像素去除 stride 后复制给 MPP；目前尚不是 DMA-BUF 零拷贝路径。

MppEncoder 使用 CBR H.264、显式帧率及 GOP，IDR 携带头信息；输入复制到对齐的 DRM 缓冲，设置 PTS 和 EOS，接收完整 access unit，检测超时、输出为空及时间戳不匹配。各路独立上下文在命名执行器中运行，串行读帧、编码和写盘；内核相机缓冲是有界的。若吞吐不足导致序号不连续，任务失败并保留诊断，不静默丢帧。

输出 camera1.h264、camera1.jsonl（其余相机依次编号）与 video-manifest.json。逐帧索引记录 V4L2 序号、原始时间戳/标志、主机出队时间、码流字节偏移及长度。H.264 裸码流没有独立时间轴，必须与索引共同保存，不能用播放帧率替代真实曝光时间。当前尚未实现 MP4 分段封装。

清单始终标注 is_simulated=false、is_production_complete=false、is_sync_verified=false、has_audio=false、has_imu=false。只报告视频是否完整；任何故障停止其他流。该链路不生成 .complete，不能被上传程序作为完整生产任务提交。

## 完整交付尚需完成

- ALSA 音频录制、硬件/主机时间关系和 xrun 记录；音频是必需项，最终任务不能在音频失败时静默成功。
- ICM45686 的 SPI 驱动/FIFO/时间戳/FSYNC 与标定接口，按实际驱动输出接入，不能臆造寄存器或时间语义。
- SC234HGS 曝光/触发事件记录及跨流误差报告；最大允许误差仍待用户确定，不能擅自将“微秒级”解释为 1 us。
- MP4 分段、生产任务清单/哈希/恢复、控制 API 与预览上传的完整集成。
- SDK 交叉编译和真实五路长稳、断电、同步及故障验收。
