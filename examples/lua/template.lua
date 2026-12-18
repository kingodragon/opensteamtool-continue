-- ============================================================
--  入库配置模板（放到 <Steam>/config/lua/<AppID>_<名字>.lua）
--  注意：文件必须是 UTF-8 无 BOM
-- ============================================================

-- 1) 游戏本体（必须有一行，用来让 Steam 认为你拥有这个 App）
addappid(526870)

-- 2) 内容 depot：addappid(DepotID, 0, "64位十六进制解密密钥")
--    只写 Windows 能用的 depot（oslist 非 linux/macos）
addappid(526871,0,"ae0ab673da3c9d0f444b1cd61fe8f2235d43e6c0401684a78f4fbdfc8f0d9bc1")

-- 3) 可选：钉住某个 list manifest 版本（配合 depotcache\<depot>_<gid>.manifest）
--    不写 setManifestid 时，Steam 会通过 manifestdex 自动取最新 gid
-- setManifestid(526871,"2954229942009623178")

-- 4) Steamworks 公共运行库（几乎每个游戏都需要）
addappid(228980)
addappid(228989)

-- 说明：
--  * 入库新游戏后若库里看不到：在 Steam 运行状态下重新保存一次本 lua 文件，
--    会触发 PICS 刷新。
--  * 只有不加密的公共 depot 可以不写 key；加密 depot 缺 key 会显示“内容仍处于加密状态”。
