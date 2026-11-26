# 板卡热点与摄像头网页

本目录仅存放部署配置与安装脚本。Python 后端源码位于
`backend/wifi_portal/server.py`，网页前端位于 `web/`。
部署时保留项目相对目录结构，在板卡执行本目录的 `install.sh`。

此目录保存已在 RK3576 板卡部署的网页服务及系统配置，取代小程序蓝牙配网入口。

## 使用

手机连接板卡热点后访问 `http://10.42.0.1/`。热点门户检测支持弹出登录入口，具体行为取决于手机系统。

- 配网：由 wlan0 扫描路由器，网页提交名称和密码，经 NetworkManager 连接并保存。
- 热点：wlan1，地址 10.42.0.1/24，开机启动，不依赖 wlan0 已连接路由器。
- 实时画面：3840×1200、15 fps 原始采集，网页缩小为 1280×400 MJPEG；录像保留原分辨率。进入相册停止实时传输，返回实时页恢复。录制时先停止录制再切换页面。
- 热点优化：5 GHz 信道 36；现场实测运行于 5180 MHz、80 MHz 带宽。旧 2.4 GHz 路由器的失败自动重连可能导致同信道并发驱动切回 2.4 GHz。
- 录制：一个按钮切换开始/停止，保存 H.264 MP4 到 `/data/recordings/web_时间戳.mp4`；停止完成后更新列表。
- 回放：列出 `/data/recordings` 下的 MP4，支持 HTTP Range、独立进度条及包含进度条的网页全屏。

## 部署

将本目录复制到板卡，安装 `python3 network-manager dnsmasq-base iw ffmpeg`，然后在板卡执行：

```sh
sudo sh install.sh
```

首次部署且没有 `apsta-hotspot` 连接时：

```sh
sudo env HOTSPOT_SSID=OmniEgo-135 HOTSPOT_PASSWORD='自行设置密码' sh install.sh
```

已有热点密码保留；脚本不删除 wlan0 已保存配置。服务文件安装到 `/etc/systemd/system/`，程序安装到 `/usr/local/lib/wifi-portal/`。更新会重启网页并短暂断开热点，应在停止录像后执行。

## 当前实现限制

实时预览只允许一个客户端占用摄像头。录制依赖实时预览页面持续打开；刷新画面或关闭页面会中断视频输入，先停止录制再刷新。录制使用软件 H.264 编码，无音频。手机浏览器是否支持全屏与横屏锁定取决于浏览器，无法锁定时手动旋转手机。

## 接口

`GET /api/scan` 扫描 Wi-Fi；`POST /api/connect` 接收 JSON `{ssid,password}`；`GET /camera.mjpg` 实时流；`POST /api/camera/refresh` 重启采集；`GET /api/record` 查询录制状态；`POST /api/record/start` 与 `/stop` 控制录制；`GET /api/videos` 列出录像；`GET /recordings/<相对路径>` 支持字节范围读取。

现场验证：USB 采集流为 `/dev/video73`，`/dev/video74` 是元数据；程序通过 `/dev/v4l/by-id/*video-index0` 查找视频接口。已验证 3840×1200 预览、录制 MP4 的 H.264 编码和有效时长、录像 HTTP 206 响应。手机 UI 的横屏和拖动体验仍以手机实测为准。
