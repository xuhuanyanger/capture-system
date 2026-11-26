# 网页后端

`server.py` 提供设备状态、Wi-Fi、摄像头、录制、录像回放与文件管理接口，
静态页面来自项目 `web/`，可通过 `PORTAL_WEB_ROOT` 指定目录。

在板卡源码目录运行：

```sh
sudo python3 backend/wifi_portal/server.py
```

启动前需要热点地址 `10.42.0.1` 已就绪。生产安装使用
`deploy/wifi-portal/install.sh`，安装后程序仍为
`/usr/local/lib/wifi-portal/wifi_portal.py`，现有 systemd 启动路径保持兼容。

前端在 `web/`，开机服务、热点配置与安装脚本在 `deploy/wifi-portal/`。
