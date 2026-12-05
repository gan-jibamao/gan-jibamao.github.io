# DNFProbe

《地下城与勇士：起源》(`com.tencent.cdnf`) 越狱探针 — Dopamine/roothide 环境, arm64。

## 功能

| 功能 | 说明 |
|---|---|
| 普攻伤害 ×10000 | 按伤害量级自动分档(小额伤害额外 ×100) |
| 技能伤害 ×100 | 大额伤害保持 ×100 |
| 100% 暴击率 | hook `getPhysicalCriticalHitRate` |
| 技能无 CD | hook `GetSkillScriptCoolTime` |
| 城镇时间缩放 | 手动 `ts 5`,换图重置 |

## 编译

iSH/Alpine 环境, clang + lld, 无需 SDK:

```sh
sh build.sh
```

产物 `DNFProbe.dylib`。

## 部署

```sh
cp DNFProbe.dylib /usr/lib/TweakInject/
cp DNFProbe.plist /usr/lib/TweakInject/
killall cdnf
```

## 热控台

- 命令文件: `<App容器>/Documents/dnfhack.txt`
- 输出: `<App容器>/Documents/dnfhack.out`

### 命令

| 命令 | 作用 |
|---|---|
| `dmg <倍数>` | 设置伤害倍率 |
| `nocd 1` | 开关技能无 CD |
| `crit <值>` | 设置暴击率(100 = 必暴) |
| `ts <值>` | 时间缩放(城镇加速) |
| `kill 1` | 开关秒杀(需 locker 线程) |
| `god 1` | 开关锁血(实际无效) |
| `stat` | 打印状态 |
| `hp` | 扫描角色血量 |
| `ai` | 扫描 AI 控制器字段 |
| `h1`–`h36` | 手动挂载各 hook |

## 自动配置

启动 16 秒后自动挂载 CD 钩子并设置:`dmg=100`、`nocd=1`、`crit=100`。

## 关键技术点

- **il2cpp 解析**: `il2cpp_domain_get_assemblies` 遍历 assembly → class → method
- **伤害通道**: `IRDAppendage.onApplyHpAddDamage(ref long, IRDCollisionObject)` — 普攻与技能共用,基础伤害差 18000 倍,需按量级分档
- **MSHookFunction 卡死名单**: `SetTimeScale`(0x7DD4E30)、`getImmuneType`(0x6A9327C)、`getCastTime`(0x6E92A90)、`getOriginalCastTime`(0x6E92618)
- **跨线程访问游戏对象必崩**: locker 线程已验证 SIGBUS,已移除

## 已验证不可用

- 图内三速(帧同步固定 tick)
- 免伤/锁血(死亡判定在服务器)
- 幻境迷城伤害(独立架构)
- 技能范围(Unity 碰撞体)
- 自动加速保持(四种方案全败)

## 免责

仅供学习研究,请勿用于商业用途。
