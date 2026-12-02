[English](README.md) | 简体中文

# soloAS

soloAS 是一个为设计而生的 Unreal 脚本系统。它以原版引擎插件的形式提供 AngelScript 脚本支持，无需修改引擎代码，却也能拥有优秀的开发体验。

## 文档

[项目介绍](https://soloas.cuviss.com/docs/zh/overview.html)

[Discord 社区](https://discord.gg/D8W94mvMMU)

## 下载

支持的 Unreal Engine 版本请参阅网站[环境配置](https://soloas.cuviss.com/docs/zh/requirements.html)与[更新日志](https://soloas.cuviss.com/docs/zh/changelog.html)。

[最新发布](https://github.com/cuviss-open/soloAS/releases/latest)：Win64 预编译包（源码与二进制）、符号包（PDB 调试符号）、源码包（需要自行编译）。

## 包含的插件


支持原版 Unreal Engine 5.7.4 / 5.8.4。Windows 从源码包编译前，请先按[说明](AngelscriptAutoBind/ThirdParty/libffi/README.md)构建 libffi。

<!-- soloas-plugins:start -->
| 源码包中的目录 | 插件身份 | 用途 / 启用方式 |
| --- | --- | --- |
| `AngelscriptRuntime/` | `Angelscript` | 核心运行时与编辑器集成；默认启用 |
| `SoloASBridge/` | `SoloASBridge` | 原版引擎适配；由依赖启用 |
| `AngelscriptManualBindPlugins/AngelscriptGAS/` | `AngelscriptGAS` | 可选 Gameplay Ability System 绑定；默认关闭 |
| `AngelscriptManualBindPlugins/AngelscriptEnhancedInput/` | `AngelscriptEnhancedInput` | 可选 Enhanced Input 绑定；默认关闭 |
| `AngelscriptAutoBind/` | `AngelscriptAutoBind` | 开发期绑定生成；默认启用 |
| `AngelscriptManualBindCore/` | `AngelscriptManualBindCore` | 核心手工绑定与绑定基础设施；默认启用 |
| `AngelscriptManualBindPlugins/SoloASPacks/CommonUI/` | `AngelscriptCommonUIBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/EnhancedInput/` | `AngelscriptEnhancedInputBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/GameFeatures/` | `AngelscriptGameFeaturesBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/GameplayAbilities/` | `AngelscriptGameplayAbilitiesBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/GameplayGraph/` | `AngelscriptGameplayGraphBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/ModularGameplay/` | `AngelscriptModularGameplayBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/Niagara/` | `AngelscriptNiagaraBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/PCG/` | `AngelscriptPCGBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptManualBindPlugins/SoloASPacks/PropertyBindingUtils/` | `AngelscriptPropertyBindingUtilsBindings` | 可选原生插件绑定包；默认关闭 |
| `AngelscriptModKit/` | `AngelscriptModKit` | FeatureMod 装卸与脚本更新；默认启用 |
| `SoloASCoreExtensions/` | `SoloASCoreExtensions` | 可选高层脚本扩展；默认启用 |
| `SoloASDeveloperTools/` | `SoloASDeveloperTools` | 编辑器与项目开发工具；默认启用 |
<!-- soloas-plugins:end -->

## 许可

| 组件 | 许可证 |
| --- | --- |
| AngelscriptRuntime（包含 AngelScript 库） | MIT，其中 AngelScript 库为 zlib |
| AngelscriptGAS | Apache-2.0 或 MIT，任选其一 |
| AngelscriptEnhancedInput | MIT |
| 其余所有内容（包括 SoloASBridge） | MPL-2.0 |

- 参见 [NOTICE](NOTICE)、各插件的许可文件及保留的源码声明。

注：凡是从 UE-AS fork（UnrealEngine-Angelscript，由 Hazelight 维护）继承来的插件，我们对其所做的修改沿用该插件原有的许可证；除此之外，皆为 MPL-2.0。

致谢与案例展示（自愿）：欢迎注明使用了 soloAS 并分享公开项目；案例可应请求修改或撤下。

联系：[GitHub Issues](https://github.com/cuviss-open/soloAS/issues) · [contact@cuviss.com](mailto:contact@cuviss.com)。

[UPSTREAM.md](UPSTREAM.md) · [CONTRIBUTING.md](CONTRIBUTING.md) · [LICENSE](LICENSE)
