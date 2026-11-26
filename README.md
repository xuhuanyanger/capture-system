# capture-system

基于 RK3576 的五路视频、IMU 与音频同步采集工程，目标视频规格为 1920×1200、30 fps。

当前已实现 C++17 采集运行框架：任务状态机、命名执行器、有界队列、模拟帧源、任务落盘和完整性检查。另有可选的真实 V4L2 → MPP H.264 视频联调链路，尚未经过板端验证；IMU、必需音频、MP4 封装和精密同步仍待集成。目标板为 RK3576、aarch64、Linux 6.1，五路相机使用 MIPI。

## 构建与测试

需要 C/C++17 编译器、CMake 3.20+、Python 3 和 OpenSSL 开发包（Debian/Ubuntu 为 `libssl-dev`）。在仓库根目录执行：

```sh
cmake --preset host-test
cmake --build --preset host-test --parallel 2
ctest --preset host-test
```

产物位于 `out/build-host-test/bin/` 和 `out/build-host-test/lib/`。交叉编译见 [构建说明](cmake/README.md)。

## 运行模拟任务

```sh
out/build-host-test/bin/capture-service --simulate \
  --output /tmp/capture-tasks --task-id demo-001 --streams 5 --frames 30 --fps 30
python3 tools/selfcheck/inspect_simulation_task.py /tmp/capture-tasks/demo-001
```

任务 ID 必须唯一；重复运行需换 ID。模拟任务只保存时间和序号元数据，使用独立完成标记，不生成录像，也不证明曝光同步。参数与故障注入见 [运行说明](docs/development/runtime.md)。

## 板端真实视频

MPP 已以固定版本子模块引入。启用 `BUILD_MPP_ENCODER=ON` 可构建 `capture-video` 和 `capture-mpp-check`，真实链路的使用、SDK 前置条件和完整交付差距见 [板端接入说明](docs/development/board-capture.md)。

## 配置

配置示例为 [capture.example.json](config/examples/capture.example.json)，其中 `null` 表示待确认参数。

```sh
python3 tools/selfcheck/validate_config.py config/examples/capture.example.json --allow-incomplete
```

检查实际配置时去掉 `--allow-incomplete`，拒绝未确定参数。配置校验不替代硬件能力与同步精度验收。

## 蓝牙配网（规划中）

手机与板卡完成蓝牙配对后，手机可通过经过认证和加密的蓝牙连接向板卡发送 Wi-Fi 名称（SSID）和密码；板卡调用系统网络管理服务连接 Wi-Fi，并通过蓝牙返回连接中、成功或失败状态。凭据不得写入日志或采集任务数据，也不得通过 shell 命令拼接传递。

此功能尚未实现。蓝牙协议、手机端形态、板卡使用的 Wi-Fi 管理服务及凭据安全存储方式待确认。蓝牙用于配对、配网和控制接入，不承担视频传输或高精度采集同步。

## 目录结构

```text
capture-system/
├── .github/workflows/        # 主机构建与测试 CI
├── cmake/toolchains/         # 交叉编译配置
├── config/
│   ├── calibration/          # 标定资料
│   ├── defaults/             # 默认配置
│   ├── devices/              # RK3576 板端信息与设备映射
│   ├── examples/             # 采集与 Chrony 配置示例
│   ├── protocol/             # 模拟格式常量（单一来源）
│   └── schemas/              # 配置结构定义
├── deploy/
│   ├── mediamtx/             # 预览服务配置
│   ├── packaging/            # 打包规则预留
│   ├── scripts/              # 部署与上传脚本
│   ├── systemd/              # 服务单元
│   └── udev/                 # 设备规则预留
├── docs/
│   ├── architecture/         # 模块边界、运行架构、时间模型与状态机
│   ├── data_format/          # 数据格式与恢复协议
│   ├── development/          # 开发约定
│   ├── errors/               # 错误处理
│   ├── hardware/             # 硬件确认清单
│   ├── interfaces/           # 接口契约
│   └── testing/              # 验收要求
├── include/                  # 按模块组织的公开头文件
├── src/
│   ├── aligner/              # 时间映射与数据关联
│   ├── api/                  # 控制与状态接口
│   ├── audio_manager/        # 音频采集
│   ├── camera_manager/       # 帧源接口与模拟采集
│   ├── capture_manager/      # 主程序、命令参数与任务状态机
│   ├── common/               # 公共类型与基础能力
│   ├── encoder/              # 硬件编码
│   ├── health_monitor/       # 健康监控
│   ├── imu_manager/          # IMU 样本处理与采集
│   ├── storage_manager/      # 模拟任务持久化；录像封装待实现
│   ├── streaming/            # 实时预览
│   ├── sync_manager/         # 同步源与时钟状态
│   └── upload_manager/       # 任务上传
├── tests/
│   ├── fault_injection/      # 故障注入预留
│   ├── fixtures/             # 测试样例
│   ├── integration/          # 主程序集成与故障测试
│   ├── performance/          # 性能测试预留
│   ├── system/               # 整机测试预留
│   └── unit/                 # 按模块组织的单元测试
├── third_party/mpp/          # 固定版本的 Rockchip MPP 子模块
├── tools/
│   ├── build/                # RK3576 交叉构建
│   ├── capture/              # 真实视频联调入口
│   ├── benchmark/            # 性能工具预留
│   ├── debug/wifi_time/      # Wi-Fi 校时诊断
│   ├── export/               # 导出工具预留
│   ├── playback/             # 回放工具预留
│   └── selfcheck/            # 配置自检
├── web/                      # 网页控制端预留
├── AGENTS.md                 # 代码规范与 PR 约定
├── CMakeLists.txt            # 构建入口
└── CMakePresets.json         # 构建与测试预设
```

`src/`、`include/`、`tests/unit/` 下的同名目录对应同一模块；多数业务模块仍为骨架。

## 文档

- 架构：[模块边界](docs/architecture/module-boundaries.md)、[运行架构](docs/architecture/runtime.md)、[时间模型](docs/architecture/time-model.md)、[任务状态机](docs/architecture/task-lifecycle.md)。
- 契约：[模块接口](docs/interfaces/README.md)、[数据格式与恢复](docs/data_format/README.md)、[配置说明](config/README.md)。
- 验证：[硬件清单](docs/hardware/README.md)、[测试验收](docs/testing/README.md)。
- 开发：[代码规范](AGENTS.md)、[运行说明](docs/development/runtime.md)、[实施路线](docs/architecture/roadmap.md)、[工具使用](tools/README.md)、[预览与上传部署](deploy/README.md)。
