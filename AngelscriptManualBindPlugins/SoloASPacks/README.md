# SoloASPacks

Optional native plugin bindings. Enable each pack only when its native owner is installed and required.

## 目录与文件职责

| 路径 | 职责 |
| --- | --- |
| `PCG/` | PCG bindings. |
| `Niagara/` | Niagara bindings. |
| `GameFeatures/` | GameFeatures bindings. |
| `CommonUI/` | CommonUI bindings. |
| `GameplayAbilities/` | Manual GAS bindings and mixins. |
| `EnhancedInput/` | Input adapters and mixins. |
| `GameplayGraph/` | Epic Experimental GameplayGraph bindings. |
| `RunIsolationMatrix.ps1` | Windows Editor disable/re-enable tests using one already-built, exclusively leased consumer. |
| `LICENSE` | MPL-2.0 license for Cuviss code. |

## 常用命令

Enable `AngelscriptGameplayAbilitiesBindings`, `AngelscriptEnhancedInputBindings` or `AngelscriptGameplayGraphBindings` in the consuming project, then build its Editor/Game target.

Run `RunIsolationMatrix.ps1` through the workspace UE runner after the all-enabled Editor and script regression pass. Pass the same `EngineRoot`, `ProjectRoot`, `Logs`, and exact `CppTest` selectors; the matrix reuses those binaries, checks seven disabled-pack processes, then reruns the all-enabled selectors and script regression. Keep the build and matrix in the same lease.

## 正式文档

- [MPL-2.0](LICENSE)
