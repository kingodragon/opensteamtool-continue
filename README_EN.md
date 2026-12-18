<div align="center">
  <img src="docs/logo-animated.svg" width="160" alt="OpenSteamTool Continue logo">

  <h1>OpenSteamTool Continue</h1>

  <p>
    <strong>Community continuation of OpenSteamTool</strong><br/>
    Steam library unlock / automatic manifest request codes / latest-client adaptation
  </p>

  <p>
    <img src="https://img.shields.io/badge/C%2B%2B-20%2B-2ea44f?logo=cplusplus&logoColor=white" alt="C++ 20+">
    <img src="https://img.shields.io/badge/CMake-3.20%2B-2ea44f?logo=cmake&logoColor=white" alt="CMake 3.20+">
    <img src="https://img.shields.io/badge/Steam%20build-1797451042-blue" alt="Steam build 1797451042">
    <img src="https://img.shields.io/badge/platform-Windows%20x64-d73a49?logo=windows&logoColor=white" alt="Windows">
    <img src="https://img.shields.io/badge/license-GPL--3.0-important" alt="GPL-3.0">
  </p>
</div>

<p align="center">
  <a href="README.md">中文</a> &nbsp;|&nbsp; <a href="README_EN.md"><b>English</b></a>
</p>

> **Notice**: An unofficial community fork of [OpenSteam001/OpenSteamTool](https://github.com/OpenSteam001/OpenSteamTool).
> For technical research and study only — please support the games you play.

---

## Features

- **Steam library unlock** — add games to your library via lua config
- **Automatic manifest request codes** — built-in manifestdex provider, no manual manifest files
- **One-click install** — deploy script locates Steam, verifies the build, backs up and installs
- **Adapted to Steam build 1797451042** — signatures and IPC metadata included

---

## 🚀 Quick start

### 1. Install

**Option A — download a Release (recommended)**

Grab `OpenSteamTool-Continue-vX.Y.Z-win64.zip` from Releases, then:

1. **Exit Steam completely** (including the tray icon)
2. Right-click `install.ps1` → *Run with PowerShell*
3. The script locates Steam, verifies the Steam build, backs up and installs
4. Start Steam

**Option B — build from source**

```powershell
git clone https://github.com/kingodragon/opensteamtool-continue.git
cd opensteamtool-continue
.\build.bat                     # needs VS 2022 + CMake 3.20+
.\scripts\build-release.ps1    # produces dist\...win64.zip
```

> ⚠️ Signatures target **Steam build 1797451042** (`steamclient64.dll` SHA256 starting with `ab7eded1…`).

### 2. Configure lua

Put a lua file at `<Steam>\config\lua\<AppID>_<name>.lua` (**UTF-8 without BOM**):

```lua
addappid(526870)                                        -- the game itself (required)
addappid(526871,0,"ae0ab673da3c9d0f444b1cd61fe8f2235d43e6c0401684a78f4fbdfc8f0d9bc1")  -- content depot + key
addappid(228980)                                        -- Steamworks common redistributables
addappid(228989)
```

More samples: [examples/lua/](examples/lua/).

> 💡 If a new lua does not show up in the library, re-save the file while Steam is running.

### 3. Start downloading

Click **Install** in your library.

---

## 🧭 Compatibility

| Steam client build | Status |
|---|---|
| **1797451042** (2026-12-16) | ✅ supported (default signatures here) |
| 1794536281 (2026-12) | ⚠️ historical signatures kept in `pattern/` |

> Check your build: `Get-FileHash <Steam>\steamclient64.dll -Algorithm SHA256`.

---

## 📁 Layout

```
opensteamtool-continue/
├─ src/                  source (C++20 / MSVC x64)
├─ tools/                helper tools
├─ docs/                 logo assets
├─ pattern/              signature TOMLs (named by steamclient64 / SteamUI SHA256)
├─ ipc/                  IPC metadata TOMLs
├─ deploy/               install.ps1 / uninstall.ps1 / default config
├─ examples/lua/         lua samples and template
├─ scripts/              build-release.ps1 / publish-github.ps1
├─ video/                promo short and assets
├─ build.bat             one-command build
└─ opensteamtool.example.toml
```

---

## 🙏 Credits

- [OpenSteam001/OpenSteamTool](https://github.com/OpenSteam001/OpenSteamTool) — upstream project and all base capabilities
- manifestdex (PR #200) for manifest request codes

## ⚖️ Disclaimer

This project is for **technical research and study** only. Unlocking content you did not purchase may violate Steam's Subscriber Agreement and carries account risk.
Delete related files within 24 hours and support the original games. You use it at your own risk.

## 📄 License

[GPL-3.0](LICENSE) (same as upstream).
