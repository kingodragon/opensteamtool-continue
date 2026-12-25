<div align="center">
  <img src="docs/logo-animated.svg" width="160" alt="OpenSteamTool Continue logo">

  <h1>OpenSteamTool Continue</h1>

  <p>
    <strong>社区续作 · OpenSteamTool 的持续维护分支</strong><br/>
    Steam 库存解锁 / 自动取码 / 最新版本适配
  </p>

  <p>
    <img src="https://img.shields.io/badge/C%2B%2B-20%2B-2ea44f?logo=cplusplus&logoColor=white" alt="C++ 20+">
    <img src="https://img.shields.io/badge/CMake-3.20%2B-2ea44f?logo=cmake&logoColor=white" alt="CMake 3.20+">
    <img src="https://img.shields.io/badge/Steam%20build-1797911173-blue" alt="Steam build 1797911173">
    <img src="https://img.shields.io/badge/platform-Windows%20x64-d73a49?logo=windows&logoColor=white" alt="Windows">
    <img src="https://img.shields.io/badge/license-GPL--3.0-important" alt="GPL-3.0">
  </p>
</div>

<p align="center">
  <a href="README.md"><b>中文</b></a> &nbsp;|&nbsp; <a href="README_EN.md">English</a>
</p>

> **声明**：本项目是 [OpenSteam001/OpenSteamTool](https://github.com/OpenSteam001/OpenSteamTool) 的社区维护分支（非官方）。
> 仅供技术研究与学习使用，请支持正版游戏。

---

## 功能

- **Steam 库存解锁** — 通过 lua 配置把游戏加入库中
- **自动取码** — 内置 manifestdex provider，无需手动放 manifest
- **一键安装** — 部署脚本自动定位 Steam、校验版本、备份并安装
- **适配 Steam build 1797911173** — 当前版本签名与 IPC 元数据已内置

---

## 🚀 快速开始

### 1. 安装

**方式 A：下载 Release（推荐）**

从右侧 Releases 下载 `OpenSteamTool-Continue-vX.Y.Z-win64.zip`，解压后：

1. **完全退出 Steam**（包括系统托盘）
2. 右键 `install.ps1` → *使用 PowerShell 运行*
3. 脚本会自动检测 Steam 目录、校验 Steam 版本、备份旧文件并完成安装
4. 启动 Steam

**方式 B：自己编译**

```powershell
git clone https://github.com/kingodragon/opensteamtool-continue.git
cd opensteamtool-continue
.\build.bat                     # 需要 VS 2022 + CMake 3.20+
.\scripts\build-release.ps1    # 生成 dist\...win64.zip
```

> ⚠️ 签名适配 **Steam build 1797911173**（`steamclient64.dll` SHA256 以 `86733271…` 开头）。

### 2. 配置 lua

把 lua 文件放到 `<Steam>\config\lua\<AppID>_<名字>.lua`（**UTF-8 无 BOM**）：

```lua
addappid(526870)                                        -- 游戏本体（必需）
addappid(526871,0,"ae0ab673da3c9d0f444b1cd61fe8f2235d43e6c0401684a78f4fbdfc8f0d9bc1")  -- 内容 depot + key
addappid(228980)                                        -- Steamworks 公共运行库
addappid(228989)
```

更多样例见 [examples/lua/](examples/lua/)。

> 💡 新写的 lua 在库里看不到时：Steam 运行中重新保存一次该文件即可。

### 3. 开始下载

在库里点 **安装**，即可进入下载。

---

## 🧭 兼容性

| Steam 客户端 build | 状态 |
|---|---|
| **1797911173**（2026-12-22） | ✅ 已适配（本仓库默认签名） |
| 1797451042（2026-12-16） | ⚠️ 旧版签名，见 Release v1.0.0 |

> 查看本机版本：`Get-FileHash <Steam>\steamclient64.dll -Algorithm SHA256`。

---

## 📁 目录结构

```
opensteamtool-continue/
├─ src/                  源码（C++20 / MSVC x64）
├─ tools/                辅助工具
├─ docs/                 logo 资源
├─ pattern/              签名 TOML（按 steamclient64 / SteamUI 的 SHA256 命名）
├─ ipc/                  IPC 元数据 TOML
├─ deploy/               install.ps1 / uninstall.ps1 / 默认配置
├─ examples/lua/         lua 样例与模板
├─ scripts/              build-release.ps1 / publish-github.ps1
├─ video/                宣传短视频与素材
├─ build.bat             一键编译
└─ opensteamtool.example.toml
```

---

## 🙏 Credits

- [OpenSteam001/OpenSteamTool](https://github.com/OpenSteam001/OpenSteamTool) — 上游项目与全部基础能力
- manifestdex（PR #200）提供清单请求码

## ⚖️ 免责声明

本项目仅用于**技术研究与学习**。解锁未购买的游戏内容可能违反 Steam 用户协议，存在封号风险。
请在下载后 24 小时内删除相关文件，并支持正版。使用者自行承担一切后果。

## 📄 License

[GPL-3.0](LICENSE)（与上游一致）。
