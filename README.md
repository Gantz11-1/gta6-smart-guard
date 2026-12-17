# SmartGuard — GTA VI (PS5) 智能保镖伴生插件

专为折腾版 PS5《GTA VI》（`PPSA38500`，支持 `v01.002.001` 与 `v01.002.002`）打造的轻量级独立载荷（`SmartGuard.elf`）。**不修改 `LeonidaLoader` 原版二进制、不触发防篡改检测**，自动接管并强化你在 `Leonida` 菜单里生成的全部小队保镖。

## 核心功能

1. **搭档级战斗与掩体强化**
   - 自动发现玩家小队里的全部保镖，写入 GTA VI 实测战斗属性枚举：主动找掩体（`UseCover=102`）、掩体盲射（`10`）、永不逃跑（`AlwaysFight=7` / `AlwaysFlee=8` 关 / `DisableFleeFromCombat=43`）、自动换最佳武器（`6`）、无限弹匣（`107`）、载具射击（`61`）、默认高枪法 `92` 与专业战斗能力。
   - 自动写入防翻车配置标志：安全带（`6`）、禁抢驾驶位（`51`）、防被拽下车（`215`）。
   - **听指挥集火**：玩家瞄准并开火时（可在配置里改为仅瞄准就集火），小队保镖立即集火你瞄准的敌对 NPC（自动排除队友，绝不误伤）。
2. **200ms 秒上副驾、飙车不丢与卡墙回拉状态机**
   - **秒上副驾 / 飙车不丢**：玩家上车即优先给 1 号保镖分配副驾并冲刺上车；若你踩油门车速超 `8 m/s`（约 29 km/h）、距离拉大超 `26 m` 或上车超时 `4.5 秒`，自动把保镖直接塞进空座。
   - **同步下车**：你下车时，仍留在车里的保镖同步下车跟随。
   - **卡墙 / 掉队盲区回拉**：步行掉队超过 `38 m`，或中距离（`10–38 m`）非交火状态下原地卡住超 `4.5 秒`，自动清理卡死任务并呈扇形传送回你身后继续跟随；战斗追击超出 `35 m` 自动召回。

## 使用方法（与 LeonidaLoader 共存）

> 建议把 `SmartGuard.elf` **在 `LeonidaLoader` 之前发送**，这样 `LeonidaLoader` 会自动链式挂接在 `SmartGuard` 之上，按键和菜单完全零冲突。

1. 正常开启 PS5 折腾环境（`kstuff` + `etaHEN` / `elfldr` 端口 `9021`）。
2. 发送 **`SmartGuard.elf`** 到 PS5 的 `9021` 端口（可在进 GTA6 前发送，也可在进游戏后发送；屏幕右上角会弹 `SmartGuard v1.0` 系统通知）。
3. 按原习惯加载 `ps5debug-NG` 和 `LeonidaLoader`（v0.6 或 v0.7 均可），进入故事模式并用 Leonida 生成你喜欢的保镖。
4. 游戏内按 **`L1 + R1 + 十字键下`** 可随时热开关 SmartGuard。

## 配置与排错日志

首次运行会自动在 PS5 上生成以下文件（可通过 FTP 访问）：

- 配置文件：**`/data/smart-guard/config.txt`**（修改后每 3 秒自动热重载，无需重启游戏）
- 诊断日志：**`/data/smart-guard/guard.log`**（记录版本指纹校验、代码洞地址、首次 `scrThread` 借用状态、以及强化/上车/传送统计）

## 安全说明

- 仅适用于离线故事模式，请勿用于线上模式。
- 附加前会自动核对 `eboot.bin` 的 `CheatTable` 指纹，若版本不匹配会直接跳过且不修改任何内存。

## 开源致谢

- [`ps5-payload-dev/sdk`](https://github.com/ps5-payload-dev/sdk) (GPL-3.0)
- [`gabeparra/gta6-flying-cars`](https://github.com/gabeparra/gta6-flying-cars) — PS5 XO-safe code cave 与 DMAP `phys_rw` 注入思路参考
- [`RAGEngineer/GTAVI-Native-Database`](https://github.com/RAGEngineer/GTAVI-Native-Database) (MIT) — GTA VI 24 字节原生上下文 ABI 与原生函数签名
- [`letilav0/VISE`](https://github.com/letilav0/VISE) (MIT) — GTA VI `eCombatAttributes` 与 `ePedConfigFlags` 实测枚举
- [`HSgod/ViceTuner`](https://github.com/HSgod/ViceTuner) / [`Kuroosh/vice-mod-menu-ps5`](https://github.com/Kuroosh/vice-mod-menu-ps5) — `PPSA38500 01.002.001 / 01.002.002` RVA 对照参考
