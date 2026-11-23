# 采集运行框架

## 能力与依赖

capture-service 当前是 Linux 主机/板端可编译的 C++17 模拟运行框架，不包含真实图像或硬件同步。另有 capture-video 真实 V4L2/MPP 视频联调入口，见 [板端说明](board-capture.md)，两者不混用数据或完成标记。依赖 Threads 与 OpenSSL Crypto；OpenSSL 用于 SHA-256，不自行实现密码算法。主机构建见根 README，CMake 关闭 BUILD_CAPTURE_RUNTIME 可只构建原有 C 工具及 IMU 库。

完整框架目录保留；空模块的职责说明不表示已有实现。实现遵循根 AGENTS.md。

## 运行与退出

capture-service 必须显式传 --simulate、--output（绝对路径）和 --task-id。只接受字母、数字、下划线、连字符和点，不能以点开头；任务 ID 最长 64 字符。任务目录独占创建，绝不复用或覆盖已有目录。输出根及祖先目录必须由可信用户管理，任务目录权限 0700、文件 0600。

--help 展示默认参数。--streams、--frames、--fps 控制模拟记录数量和节奏；--queue-capacity 和 --queue-timeout-ms 控制有界队列及等待期限；--workers 和 --executor-capacity 显式控制执行器。默认值与限制来自 include/common/runtime_constants.h，不在各业务模块复制。

退出码：0 表示模拟任务持久化成功；1 表示任务失败或收到停止信号；2 表示命令参数/初始化异常。SIGINT/SIGTERM 在信号上下文仅设置无锁原子标记，拥有者线程停止生产、排空已接收记录并将任务标记失败，防止把截断任务当作完整任务。不会捕获 SIGKILL，未提交任务由检查工具识别，不能自动续写。

状态转换为 IDLE → PREPARING → READY → RECORDING → STOPPING → COMPLETED/FAILED；RECORDING 在首条记录到达后进入。一个 CaptureManager 实例只执行一次任务，后续任务创建新实例；控制 API 与跨重启幂等尚未实现。

生产者在命名执行器中工作，主调用线程拥有存储。队列采用有界阻塞，超时计数并使任务失败，不静默丢记录。停止采用原子标记和可唤醒条件等待；关闭队列唤醒读写两端，执行器 join 在途工作后退出。文件 write/fsync 由操作系统完成，当前无法取消内核中阻塞的存储 IO，不能承诺磁盘卡死时的硬性退出期限，后续需进程级 watchdog。

## 故障验证

例如在正常命令上添加 --fail-after 7，可在交付七条记录后注入数据源故障（必须小于总记录数）。添加 --queue-capacity 1 --queue-timeout-ms 1 --write-delay-ms 50，可模拟慢存储触发背压超时。延迟只用于测试，不是录像节流方案。所有人工注入参数默认关闭。

python3 tools/selfcheck/inspect_simulation_task.py TASK_DIRECTORY 以只读方式核对帧记录大小、SHA-256、清单摘要和模拟完成标记；拒绝损坏、缺失标记及符号链接。它不修复数据、不验证真实录像、不替代逐帧语义和硬件验收。

## 板端接入

用户确认平台为 RK3576 / aarch64 / Linux 6.1 / MIPI，见 config/devices/rk3576-board.json。其余 null 字段需要实际传感器型号、media graph、视频节点、IMU 总线和触发接线确认，不能靠猜测填充。

板上可运行 python3 tools/selfcheck/probe_rk3576.py 收集只读诊断信息；安装 media-ctl、v4l2-ctl、arecord 后可获取拓扑和设备。多 media controller 时须分别采集各控制器信息，默认探测报告不能代表完整五路拓扑。指定 --device /dev/videoN 可检查单节点格式。缺工具或设备查询失败返回非零，并保留报告，不启动视频流。

已另提供 V4l2Camera 像素适配与 MppEncoder；模拟 FrameSource 元数据接口不能直接代替像素接口。NV12/多平面、stride、DMA-BUF 和曝光语义以实际驱动为准，不能把模拟 FrameRecord 当作像素缓冲。编码、音频、IMU 及同步模块继续按架构文档实现。
