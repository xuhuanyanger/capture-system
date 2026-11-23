# 第三方依赖

MPP 来自 https://github.com/rockchip-linux/mpp ，通过 Git 子模块固定在 `9b56348cc61393c84662e6d6dd78feae67773a36`。更新必须通过 PR 修改子模块指针并执行构建及板端回归，不自动跟随 develop。

```sh
git submodule update --init third_party/mpp
```

源码保持上游原样，许可证位于 mpp/LICENSES。默认主机构建不依赖 MPP；显式打开 BUILD_MPP_ENCODER 后构建。生产 SDK 已有与内核配套的 MPP 时可以选择 SYSTEM provider。拉取源码、编译成功都不表示五路性能或同步验收通过。
