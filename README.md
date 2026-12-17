# SmartGuard v1.1 — GTA VI (PS5) 智能保镖伴生插件

专为折腾版 PS5《GTA VI》（`PPSA38500`，支持 `v01.002.001` 与 `v01.002.002`）打造的轻量级独立载荷（`SmartGuard.elf`）。**不修改 `LeonidaLoader` 原版二进制、不触发防篡改检测**，自动接管并强化你在 `Leonida` 菜单里生成的全部小队保镖。

## 核心功能（v1.1）

1. **搭档级战斗与掩体强化 + 残血自保**
   - 自动发现玩家小队里的全部保镖，写入 15 项 GTA VI 实测战斗属性：主动找掩体（`UseCover=102`）、掩体盲射（`10`）、永不逃跑（`AlwaysFight=7` / `AlwaysFlee=8` 关 / `DisableFleeFromCombat=43`）、自动换最佳武器（`6`）、无限弹匣（`107` + 背包无限弹匣标志）、载具射击（`61`）、默认高枪法 `92` 与专业战斗能力。
   - **残血缩掩体 + 脱战回血回甲**：血量低于 `40%` 时自动切换防守掩体模式（避免无脑冲锋白给），恢复至 `65%` 以上切回正常进攻；脱离交火 5 秒后自动缓慢回血并补充 GTA VI 6 区防弹衣护甲。
2. **听指挥集火 + 受击自动护主**
   - 玩家瞄准并开火时（可在配置里改 `assist_on_aim=1` 为仅瞄准即集火），小队保镖立即集火敌对目标（自动排除队友，绝不误伤）。
   - **受击自动护主**：检测到玩家被敌人打中时，立刻锁定并反打攻击者（步行和车内均生效），战斗追击超出 `35 m` 自动召回。
3. **200ms 秒上副驾、飙车不丢与车战自动切副武器**
   - 玩家上车即优先给 1 号保镖分配副驾并冲刺上车；若车速超 `8 m/s`（约 29 km/h）、距离拉大超 `26 m` 或上车超时 `4.5 秒`，直接强塞进空座；你下车时车里保镖同步下车。
   - 自动写入防翻车安全标志：安全带（`6`）、禁抢驾驶位（`51`）、防被拽下车（`215`）。
   - **车战自动切副武器**：保镖上车自动检索背包里的冲锋枪/手枪/左轮（`GROUP_SMG` → `GROUP_PISTOL` → `GROUP_REVOLVER`）并切到主手方便探身射击；下车后自动切回原主武器。
4. **护翼队形 + 镜头盲区回拉 + 卡墙自救**
   - 自动配置小队护翼队形与合理间距（默认 `group_formation=3`、`formation_spacing_m=2.5`），减少堵门和挡镜头。
   - 步行掉队超过 `38 m`，或中距离（`10–38 m`）非交火状态下原地卡墙超 `4.5 秒`，自动采样 4 个护翼落点并用 `IS_SPHERE_VISIBLE` 优先挑选镜头视野外的盲区传送回位，尽量避免当面凭空闪现。

## 使用方法（与 LeonidaLoader 共存）

> **关键顺序**：把 `SmartGuard.elf` **在 `LeonidaLoader` 之前发送**，这样 `LeonidaLoader` 会自动链式挂接在 `SmartGuard` 之上，按键和菜单零冲突。

1. 开启 PS5 折腾环境（`kstuff` + `ps5debug-NG_v1.3.3.elf`）。
2. 发送 **`SmartGuard.elf`** 到 PS5 的 `9021` 端口（右上角弹 `SmartGuard v1.1 | Ready...` 通知）。
3. 再发送 **`LeonidaLoader_v0.6.elf`**（或 v0.7），进故事模式看到 `SmartGuard v1.1 | Attached!` 后正常用 Leonida 生成保镖。
4. 游戏内按 **`L1 + R1 + 十字键下`** 可随时热开关 SmartGuard。

## 配置与排错日志

首次运行自动在 PS5 生成（FTP 可读写）：

- 配置文件：**`/data/smart-guard/config.txt`**（共 26 项参数，修改后每 3 秒热重载）
- 诊断日志：**`/data/smart-guard/guard.log`**（记录版本指纹校验、首次 `scrThread` 借用状态、以及强化/上车/护主/残血防守/回血/切枪/盲区传送统计）

## 安全说明

- 仅适用于离线故事模式，请勿用于线上模式。
- 附加前自动核对 `eboot.bin` 的 `CheatTable` 指纹，版本不匹配则直接跳过不修改任何内存。

## 开源致谢

- [`ps5-payload-dev/sdk`](https://github.com/ps5-payload-dev/sdk) (GPL-3.0)
- [`gabeparra/gta6-flying-cars`](https://github.com/gabeparra/gta6-flying-cars) — PS5 XO-safe code cave 与 DMAP `phys_rw` 注入思路参考
- [`RAGEngineer/GTAVI-Native-Database`](https://github.com/RAGEngineer/GTAVI-Native-Database) (MIT) — GTA VI 24 字节原生上下文 ABI 与原生函数签名
- [`letilav0/VISE`](https://github.com/letilav0/VISE) (MIT) — GTA VI `eCombatAttributes`、`ePedConfigFlags`、6 区护甲 ABI 与武器组哈希逆向文档
- [`HSgod/ViceTuner`](https://github.com/HSgod/ViceTuner) / [`Kuroosh/vice-mod-menu-ps5`](https://github.com/Kuroosh/vice-mod-menu-ps5) — `PPSA38500 01.002.001 / 01.002.002` RVA 对照参考
