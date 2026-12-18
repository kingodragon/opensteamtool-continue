-- Crusader Kings III / 十字军之王3 (AppId 1158310)
-- depot 结构（api.steamcmd.net）：
--   1158311 = base content
--   1158312 = windows content
--   1158313 = macos / 1158314 = linux（跳过）
--   1158315 = windows content
--   1158316 = macos / 1158317 = linux（跳过）
--   228981 / 228988 / 228989 = 228980（Steamworks）的共享 depot
-- 不写 setManifestid：跟随 Steam 最新版本，由 manifestdex 自动取码。
addappid(1158310)
addappid(1158311,0,"d2ead3e2e963a05fbe46ed87bce1375e97e07940fb0b73551acbd416d7d789f7")
addappid(1158312,0,"d178a07d53f6aaef043e6e015c9d656307e459426598b5d568ebb2b3b82b9608")
addappid(1158315,0,"5ef7e854e3cbd7d65529fcbefeffce4ac0ef29e88b86d27cee52a7690216107e")
addappid(228980)
addappid(228981)
addappid(228988)
addappid(228989)
