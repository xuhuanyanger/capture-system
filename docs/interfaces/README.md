# 模块接口契约

公共时间模型见 include/common/timestamp.h，错误类型见 include/common/status.h。每个实际模块在实现前定义 init/start/stop/destroy、输入输出、线程安全、所有权、超时、取消及状态事件。当前控制 API 尚未实现；C++ 模拟运行接口见下文。

init 获取资源，start 启动处理；stop 接收截止时间并可重复调用；destroy 仅在 worker 和缓冲引用释放后执行。回调不得在持有业务锁时调用外部模块。异步交付必须明确复制或转移所有权；禁止传递栈对象给异步消费者。

事件包含版本、event_id、task_id、stream_id、单调时间、严重性、错误码和上下文；高频重复事件可聚合，但须保留次数及首次/末次时间。状态查询返回快照版本，订阅端允许通过快照恢复丢失事件。

控制接口规划：GET /v1/status、GET /v1/capabilities、POST /v1/tasks、GET /v1/tasks/{id}、POST /v1/tasks/{id}/stop、GET /v1/events。创建请求携带 request_id 和配置，校验失败返回字段级原因，状态冲突返回 409；异步接收返回 202 和任务查询地址。能力接口仅报告已探测能力。WebSocket 需有界发送队列与重连游标，慢消费者不得阻塞总控。

API 与蓝牙使用同一命令模型及授权策略。蓝牙规划支持设备发现、配对绑定、Wi-Fi 配网和控制接入，不提供视频传输或精密同步。配网流程为：手机与板卡完成认证配对后，通过加密蓝牙连接发送 SSID 和密码；板卡交由系统网络管理服务发起连接，并通过蓝牙返回连接状态和可操作的失败原因。不得将凭据写入日志、任务快照或明文配置，也不得通过拼接 shell 命令传递凭据。

蓝牙协议、手机端形态、系统网络管理服务、凭据安全存储和断连/重试策略尚未确认，因此配网功能尚未实现；确认这些约束后再定义版本化消息、长度限制、超时、错误码和状态转换。蓝牙只作为配网控制通道，不作为时间同步源。当前 MediaMTX 配置允许局域网匿名观看，仅适用于明确接受该策略的部署；非可信网络启用认证与传输保护。


## 已实现的 C++ 运行接口

- FrameSource::produce 在命名执行器中阻塞运行；request_stop 必须唤醒等待。当前只有模拟实现，FrameRecord 只承载元数据，不承载像素。
- BoundedQueue 返回 Success/Timeout/Closed；close 可重复调用，拒绝新写入并允许排空已有记录。容量计量单位为记录条数，超时不会静默当成成功。
- NamedExecutor 显式配置名称、worker 数、待执行队列容量及提交超时；通过 future 传递异常。shutdown 由拥有者调用，排空已接收工作并 join，禁止 worker 自己销毁执行器。回调须支持协作停止，执行器不能强制终止任意阻塞 IO。
- CaptureManager::run 仅由一个拥有者线程调用一次；request_stop 和 state 可跨线程调用。总控是唯一状态写入者，未实现并发命令 API 或跨重启幂等。
- TaskStorage 单写者使用，独占创建任务目录；append 后不能并发 finalize，成功 finalize 后不允许继续写入或再次提交。

相关协议：[模拟数据格式](../data_format/README.md#已实现的模拟格式-capture-simulationv1)、[运行说明](../development/runtime.md)。


## 真实视频联调接口

V4l2Camera::read 输出紧密排列的 NV12、驱动序号和未经修饰的 V4L2 时间信息。MppEncoder::encode 同步消费 NV12 并返回带原始 PTS 的 H.264 access unit；只允许一个拥有者调用，失败后不可复用。硬件操作必须显式启用 BUILD_MPP_ENCODER，当前不与模拟 FrameRecord 混用。

接口、资源所有权和板端前置条件见 [真实视频说明](../development/board-capture.md)；该路径仍缺必需音频和 IMU，不属于完整生产任务协议。
