# web

手机设备中心前端，无需 npm 构建。

- `index.html`：页面结构，按顺序加载脚本。
- `css/main.css`：页面样式和横屏布局，按原级联顺序保留。
- `js/NN-page.js`：从原服务中拆出的顺序脚本，暂保留初始化依赖；不可随意改成 async/defer 或调整顺序。

后端在 `backend/wifi_portal/`，部署文件在 `deploy/wifi-portal/`。后端通过 `PORTAL_WEB_ROOT` 指定静态目录；源码运行默认读取本目录。部署时前后端必须一起更新。

本次是保持功能的机械拆分，历史布局覆盖仍保留，后续可继续按功能整理脚本与合并样式。Logo 仍由后端已有资源接口提供。
