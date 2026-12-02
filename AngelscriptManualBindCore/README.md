# AngelscriptManualBindCore

Core Unreal Engine manual bindings and shared Foundation, Adapter and registry modules. Enabled by default and depends on Angelscript core. Existing module and C++ API names are retained.

## 目录与文件职责

| 路径 | 职责 |
| --- | --- |
| `Source/` | Runtime binding modules. |
| `Config/` | Binding defaults and reflection redirects. |
| `AngelscriptManualBindCore.uplugin` | Plugin descriptor. |
| `LICENSE` | MPL-2.0 license for Cuviss code. |
| `.gitignore` | Generated build outputs. |

## 常用命令

Build the consuming Unreal Editor or Game target with this plugin enabled.

## Native delegates

MBC depends only on Angelscript and SoloASBridge. Bind script callbacks with
`BindUFunction` for single delegates and `AddUFunction` for multicast delegates.
The callback must be a `UFUNCTION` whose parameter and return types match exactly.
An incompatible function leaves the current binding unchanged and warns.

| Script value type | Native signature | Callback binding |
| --- | --- | --- |
| `NativeDelegateVoid0_Native` | `void()` | `BindUFunction` |
| `NativeDelegateVoid1_Native` | `void(int)` | `BindUFunction` |
| `NativeDelegateInt1_Native` | `int(int)` | `BindUFunction` |
| `NativeDelegateVoid0_NativeMulticast` | `void()` multicast | `AddUFunction` |
| `NativeDelegateVoid1_NativeMulticast` | `void(int)` multicast | `AddUFunction` |

```angelscript
class UListener : UObject
{
    NativeDelegateVoid1_Native Single;
    NativeDelegateVoid1_NativeMulticast Changed;

    void Start()
    {
        Single.BindUFunction(this, n"OnValue");
        auto Handle = Changed.AddUFunction(this, n"OnValue");
        Single.Execute(7);
        Changed.Broadcast(3);
        Changed.Remove(Handle);
        Single.Unbind();
    }

    UFUNCTION()
    void OnValue(int Value) {}
}
```

BindUFunction/AddUFunction return `FNativeDelegateHandle`, a Foundation-owned
listener identity. It cannot remove a listener from a different delegate value.
Script Lambda language entry points belong to CoreExtensions. When it is enabled,
MBC supplies the core optional native delegate provider by default. Captures are
owned and copied by MBC; reload invalidates them. The returned reflected script
lambda handle works with native `Remove` and `Unbind` without a CE dependency.

Bindings keep their UObject owner weak. Keep the listener alive for as long as
callbacks are needed. Removing a multicast handle removes that listener; clearing
the delegate removes all listeners. A copied delegate has independent binding
storage. Stale epochs and expired owners do not execute script callbacks.

Void `Execute`/`ExecuteIfBound` and multicast `Broadcast` called from a worker
thread copy their arguments and schedule the callback on the game thread. They
return before the callback runs. Script callbacks execute on the game thread.
Non-void `Execute` rejects a worker-thread call, returns its default value and
warns once; it does not schedule a callback. `TryExecute`/`TryBroadcast`, binding
and mutation remain game-thread operations. Callers must synchronize concurrent
access to the same delegate storage.

Native delegates can be ordinary script class members without `UPROPERTY`.
They have no reflected property, Blueprint, serialization or replication surface.
Script-declared delegate/event types retain their reflected dynamic semantics.
The five signatures above do not imply support for arbitrary native delegate
payloads, references, out parameters, containers, sparse events or external
owners with unknown lifetimes. Those forms require their own manual adapter and
lifecycle contract; ordinary function generation cannot replace that contract.

## 正式文档

- [MPL-2.0](LICENSE)
