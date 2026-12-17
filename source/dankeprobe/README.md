# 弹壳特攻队助手（DankeProbe）源码

《弹壳特攻队》(`com.habby.danke`) iOS 越狱插件源码。当前版本 **0.51.6**。

## 文件

| 文件 | 说明 |
|---|---|
| `DankeProbe.c` | 主源码（IL2CPP hook、控制台命令、广告奖励直发、技能链 hook） |
| `DankeUI.m` | 悬浮窗 UI（Objective-C，手写 UIKit 声明） |
| `mini_uikit.h` | UIKit 最小声明头，供 DankeUI.m 使用 |
| `build.sh` | 编译脚本（clang + lld，iSH / Alpine aarch64 已验证） |
| `DankeProbe.plist` | TweakInject 过滤器，只注入 `com.habby.danke` |

## 构建

需要 `clang`、`ld.lld`、`llvm-strip`：

```sh
sh build.sh
# 产物：DankeProbe.dylib
```

目标为 `arm64-apple-ios15.0`，使用 `-Wl,-adhoc_codesign` 做 ad-hoc 签名。

## 打包 deb

```sh
W=/tmp/deb
mkdir -p $W/DEBIAN $W/usr/lib/TweakInject
cp DankeProbe.dylib DankeProbe.plist $W/usr/lib/TweakInject/
cat > $W/DEBIAN/control << 'EOF'
Package: com.minis.dankeprobe
Name: 弹壳特攻队助手
Version: 0.51.5
Architecture: iphoneos-arm64e
Maintainer: minis
Author: 几把毛
Section: Tweaks
Description: 弹壳特攻队游戏辅助
EOF
dpkg-deb --build $W com.minis.dankeprobe_0.51.5_iphoneos-arm64e.deb
```

`Architecture` 必须是 `iphoneos-arm64e`（roothide / Dopamine 系统架构），写 `iphoneos-arm64` 会被 dpkg 拒绝安装。

## 安装

- 越狱环境：Dopamine（roothide）或同等 ElleKit 注入环境
- deb 安装后文件落在 `/usr/lib/TweakInject/DankeProbe.dylib`
- 卸载即还原

## 版本

| 版本 | 变更 |
|---|---|
| 0.51.6 | 适配 5.5.1：GOD 五方法 RVA 更新（修开局闪退） |
| 0.51.5 | 链满级判定 hook（进化优先）、满配预设、具名属性方法直改 |
| 0.51.1 | 满级技能只 hook `LearnSkill`，不再污染升级候选池 |
| 0.49.3 | costType 修正 |
| 0.48.0 | PET 静态签名修复 |

## 说明

纯研究用途，修改的是本机运行时内存，不涉及服务端。
