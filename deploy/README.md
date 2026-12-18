# 部署说明

这里的文件会被 `scripts/build-release.ps1` 打进 Release 压缩包：

- `install.ps1`：一键安装（会校验 Steam 版本 SHA，备份旧 DLL，生成 `dwmapi_real.dll`）
- `uninstall.ps1`：卸载（可选恢复最近备份）
- `opensteamtool.toml`：默认配置（`manifest` 使用 manifestdex）

在部署包根目录（解压后的 zip）运行 `install.ps1` 即可，详细用法见仓库根目录 README.md。
