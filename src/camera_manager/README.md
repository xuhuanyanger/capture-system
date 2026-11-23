# camera_manager

提供模拟 FrameSource、真实 V4l2Camera（NV12/NV12M MMAP）及带边界检查的 NV12 plane 拷贝。真实路径与模拟元数据接口分开，不伪造硬件能力。接口位于 include/camera_manager/；运行与限制见 [板端说明](../../docs/development/board-capture.md)。
