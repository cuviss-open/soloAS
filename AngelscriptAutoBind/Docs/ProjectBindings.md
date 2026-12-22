# Project-owned bindings contract (version 1)

Status: frozen interface for generator (2A) and support (2B). This step implements selection input and Core file-config parsing; bootstrap, compiled/cooked config, source migration and UE qualification belong to the following steps. No Engine or Angelscript Runtime change is required by this contract.

## User workflow and ownership

Install AngelscriptAutoBind and set the selection in `Config/DefaultAngelscriptAutoBind.ini`.
Use **SoloAS → AutoBind → Refresh project bindings**, or the same one-command entry
from the installed AutoBind directory:

```text
python Build/AutoBindBuildTool/project_bindings.py refresh --project-root <project> --engine-root <engine-parent>
```

The current bootstrap uses native Windows Win64 Development collection. Install
the current HeaderCollector helper at its
[documented default location](../Build/AutoBindBuildTool/ProjectBindings.md#refresh-a-project-selection).
Refresh reads the normal Publication export at
`Saved/AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz` by default;
`--runtime-type-catalog` takes precedence. If the export is absent, an existing
`Config/AngelscriptAutoBind/runtime-type-catalog.json` is used with a notice.
A cold project without either snapshot retains the existing setup error.
The helper can also be selected with `--helper`. Refresh derives separate
Editor/Game consumer contexts from the selection, collects and joins their real
header observations, emits sources, and configures the project plugin. Unchanged
recorded inputs skip collection; `--force` recollects. Failures, including zero
translation units for a non-empty selection, include the next refresh command.

Refresh automatically collects missing reflected type definitions referenced by the
selected signatures, using only candidate headers in the hash-verified observed
include closure. USTRUCT/UENUM/UCLASS definitions enter the existing type-evidence
IR; their methods and headers do not expand the selected binding census. Collection
stays in project-local Intermediate and engine-header IR must not be published.
Unchanged transitive headers reuse the recorded evidence with the collection cache.
A separate local type-evidence IR cache under `Intermediate/AngelscriptAutoBind/TypeEvidenceCache`
checks engine identity, helper/tool bytes, compile context and included-header hashes.
Cache hits skip definition lookup and parsing. This cache is not part of plugin distribution.
Refresh automatically selects collector concurrency from logical CPU count and available memory (512 MiB per worker, with 25% of available memory reserved). Use `--jobs` to set an upper limit.

After disabling an optional binding Pack in `.uproject`, run refresh before the next
build or Editor launch. Configure removes that Pack from the generated plugin's
references and module dependencies. Selecting a native plugin that is explicitly
disabled remains a configuration error; enable it or remove it from the selection.

Configure invalidates only this project's cached target makefiles when the plan,
rules or descriptor change, so the next UBT build uses the new PreBuild command.
Then use **Compile project bindings** and restart for static bindings. This is an ordinary user setup action. Creating new C++ modules while the Editor is open requires a native build and restart; first setup does not promise live activation. Later project opens build existing modules through UBT. No experimental command-line switch, test scope or DEV-only macro is part of this workflow.

```text
Config/DefaultAngelscriptAutoBind.ini                  # user-owned selection
Plugins/AngelscriptProjectBindings/
  AngelscriptProjectBindings.uplugin                  # generated descriptor
  Config/AutoBindModules.ini                          # generated descriptor-derived module list
  Source/AngelscriptProjectBindings/
    AngelscriptProjectBindings.Build.cs
    Private/...                                      # Runtime dispatcher, shards, bridges
  Source/AngelscriptProjectBindingsEditor/            # absent when no Editor output is needed
    AngelscriptProjectBindingsEditor.Build.cs
    Private/...
Intermediate/AngelscriptAutoBind/<project>/ProjectBindings/<target>/<platform>/<configuration>/
  AutoBindGeneratedShards.inl
  AutoBindGenerated.manifest.json
  AutoBindGenerated.stamp
```

The project owns the generated plugin. The product distributes tools, templates, Editor configuration UI and generic Foundation/Core/Adapter support. Fixed plugin bindings, plans, native wrappers and their plugin-specific dependencies migrate to project output in step 3. Do not rename existing script/reflection identities during this migration. Product directories are never generation destinations.

## Selection INI schema

The single selection authority is project `Config/DefaultAngelscriptAutoBind.ini`:

```ini
[AngelscriptAutoBind]
bEnableAutoBind=False

[AngelscriptAutoBind.Project]
SchemaVersion=1
Plugins=ChaosVehiclesPlugin,CommonUI
EngineModules=Engine,GameplayTags
TargetPolicy=RuntimeAndEditor

[AngelscriptAutoBind.ChaosVehicles]
bEnabled=True
Mode=Direct

[AngelscriptAutoBind.ChaosVehiclesEditor]
bEnabled=False
Mode=Off
bEditorOnly=True
```

| Key | Type / values | Default / validation |
| --- | --- | --- |
| `AngelscriptAutoBind.bEnableAutoBind` | Boolean `True` / `False`, case insensitive | False. Selection and generation alone never enable bindings. Setup may explicitly write True after user confirmation of the selection. |
| `AngelscriptAutoBind.GeneratedCommentTag` | Existing validated single-line comment tag | Safe product default `CS.AngelscriptAutoBind.Generated`; existing delimiter/backslash rejection applies. |
| `AngelscriptAutoBind.bApiTiers` | Existing Boolean | Preserve existing API tier behavior. |
| `AngelscriptAutoBind.bBindExtendedNativeSignatures` | Boolean `True` / `False`, case insensitive | True when absent. Also binds public virtual calls on registered UObject owners and non-virtual calls whose reference parameters are value types (scalars, registered structs, `FString`/`FName`/`FText`, proven `TArray`). A reference is passed as the caller's address with no temporary: `const T&` is `&in`, a non-const `T&` named `Out...` is `&out`, any other `T&` is `&inout`. False restores the 0.4.0 classification and generated source byte for byte. Refresh again after changing it. |
| `AngelscriptAutoBind.Project.SchemaVersion` | Integer spelling `1` | Required when the section exists; unknown versions require regeneration. |
| `AngelscriptAutoBind.Project.Plugins` | Comma-separated exact descriptor stems | Required; empty selects none. Trim spaces around identifiers; preserve order; reject empty entries, paths and duplicates ignoring case. Identifier grammar `[A-Za-z_][A-Za-z0-9_]*`. Resolve exactly one installed descriptor per name. Never infer a plugin name from a module name. |
| `AngelscriptAutoBind.Project.EngineModules` | Optional comma-separated exact engine module identifiers | Empty when absent. Requires authenticated Runtime/Editor module rule facts; never treats a plugin module as engine-owned. Implied binding closure is currently explicit. |
| `AngelscriptAutoBind.Project.TargetPolicy` | `Runtime` / `RuntimeAndEditor` | Required. Runtime excludes Editor-family output even in Editor builds. |
| `AngelscriptAutoBind.<Module>.bEnabled` | Boolean | False for a selected module when omitted. |
| `AngelscriptAutoBind.<Module>.Mode` | `Off` / `Direct` / `ReflectedOnly`, case insensitive | Off when omitted; bEnabled=False forces Off. |
| `AngelscriptAutoBind.<Module>.bEditorOnly` | Optional Boolean assertion | Must equal descriptor classification; never changes Type. |

All modules of a selected descriptor are expanded, including those with no public headers. Runtime Types supported in v1: `Runtime`, `RuntimeNoCommandlet`, `RuntimeAndProgram`. Editor-family Types: `Editor`, `EditorNoCommandlet`, `UncookedOnly`. Other host Types are explicit errors in v1, requiring a contract extension before generating bindings. Descriptor platform/target allow/deny lists still apply; host classification is not proof of actual target availability, include closure or link success.

No selection section retains the safe legacy configuration parser; it does not restore the retired in-product generated bindings. Configure project bindings to materialize selected implementations. An explicit empty Plugins value means an empty selected set, not fallback. In project-selection mode, old plugin defaults do not activate unselected modules or pre-enable selected ones. Unknown module sections, duplicate sections/keys/modules, unknown selection/module keys, malformed identifiers, invalid Boolean/Mode/policy/version and Editor-as-Runtime assertions are errors. Existing `ApiTags` rules and UE-owned `CoreRedirects` retain their existing syntax; the selection schema introduces no new array merge operators. Product configuration retains safe defaults and schema; it is not a project plugin whitelist.

## Collector / bootstrap input interface (2A)

`Tools/HeaderCollector/project_selection.py` exposes:

- `selection(text)` -> None (legacy), or `{schemaVersion:1, plugins:[...], targetPolicy:...}`.
- `expand(text, descriptors, engine_modules=None)` -> selection plus `supportVersion:1, modules:[{name,plugin,type},...]`; descriptors is an exact plugin-name to parsed UE descriptor map. Descriptor and module order are retained.
- `load(project_root, engine_root, read_descriptor)` reads the project INI and resolves selected descriptors in project Plugins and Engine/Plugins. Missing/ambiguous descriptors fail. Use the existing comment/trailing-comma-aware `module_collect.read` callback.
- `module_list(contract)` serializes the generated list below; `validate_module_list(text, contract)` rejects stale/forged/extra/missing entries.

```text
python Tools/HeaderCollector/module_collect.py selection --project-root <project> --engine-root <engine> --output <selection.json>
```

This reads selection without running UBT or libclang. JSON null means legacy mode. The returned module list is the bootstrap input, not a registration receipt. Existing single-plugin census/collect interfaces remain unchanged; 2A must feed selected descriptors through those existing public-header/real-consumer mechanisms, preserve completeness and actual Editor/Game availability, and never invent target facts from descriptor Type. This step does not add an engine-wide collection route.

Generated list at the fixed project-plugin Config path:

```ini
; Generated by AngelscriptAutoBind; ownership=project-bindings-v1
[AutoBindProject]
SchemaVersion=1
SupportVersion=1
Plugins=ChaosVehiclesPlugin,CommonUI
EngineModules=Engine,GameplayTags
TargetPolicy=RuntimeAndEditor

[AutoBindProjectModule.ChaosVehicles]
Plugin=ChaosVehiclesPlugin
Type=Runtime

[AutoBindProjectModule.ChaosVehiclesEditor]
Plugin=ChaosVehiclesPlugin
Type=UncookedOnly
```

Include every selected descriptor module once. Plugins is normalized with no spaces; order matches project selection. Each section has only the shown keys. Core validates selected plugin identities, complete module membership and exact Type against IPluginManager descriptors, rejects duplicate/unknown modules and incompatible versions, and disables configuration on error. Hand editing this generated file cannot turn an Editor module into Runtime. Core requires regeneration when selection/list differs. Generation stamps additionally authenticate descriptor bytes and other inputs; the module list is not a complete incremental cache key.

## Descriptor and Build.cs generation (2A)

The generated descriptor names Runtime module `AngelscriptProjectBindings` and, only when output needs it, Editor module `AngelscriptProjectBindingsEditor`. Both use `LoadingPhase=Default` so FBind callbacks exist before AngelscriptLoader PostDefault; retain explicit bind ordering within callbacks. A project module must not become PostEngineInit. Runtime source/export macro is `ANGELSCRIPTPROJECTBINDINGS_API`; Editor source/export macro is `ANGELSCRIPTPROJECTBINDINGSEDITOR_API`. Source names, dispatcher includes and export identities must be parameters, not hard-coded AutoBindGenerated identities.

Declare plugin dependencies on Angelscript, AngelscriptAutoBind and selected descriptor stems, preserving project enablement/target restrictions. Module dependencies use descriptor module names, not plugin stems. Unselected plugins must not become enabled or linked. Put native dependencies in PrivateDependencyModuleNames unless generated public headers expose their types. Editor-family native modules and editor-only extra public-header closure go exclusively in the Editor module. Never declare Editor modules as Runtime, add Engine Private include roots, or parse Build.cs with regex to guess conditional dependencies. Real UBT consumer actions and final link establish closure.

Bootstrap materializes descriptor, Build.cs, stable dispatcher and any UCLASS public surface before UBT setup/UHT. Rules create required include directories during evaluation and register config, selected descriptors, tool/template and input-list ExternalDependencies. Prebuild updates only the known module graph. A changed graph requires configure/generate followed by a fresh UBT invocation; do not recurse into UBT/database generation from a running prebuild. Cold collection is bootstrap work. Ordinary builds reuse and validate its compile context or fail with an actionable regenerate diagnostic. Win and Mac use the same host contract with native platform helpers.

Runtime and Editor builds must not overwrite each other's shared CPP. Keep stable shared source with appropriate compile guards and put target-specific inl/manifests/stamps in the existing per-target Intermediate directory. Bootstrap/graph changes and project builds are mutually exclusive. Unchanged content preserves timestamps.

## Incremental manifest, stamp and stale cleanup (2A)

Extend the existing `AutoBindGenerated.manifest.json` / `AutoBindGenerated.stamp` protocol and atomic group transaction; do not introduce a parallel evidence format. Preserve existing target/project/engine/template/config/output fields. Add a manifest `projectBindings` object with these required fields:

| Field | Contract |
| --- | --- |
| `schemaVersion` | 1 (project selection/list/ownership contract) |
| `supportVersion` | 1 (Core/Adapter/Foundation generated-support ABI) |
| `generatorVersion` | Exact existing host toolVersion used to produce output |
| `moduleListSha256` | SHA256 of generated AutoBindModules.ini bytes |
| `selectionSha256` | SHA256 of normalized selection and module exceptions |
| `descriptors` | Ordered `{plugin,path,sha256}` records; POSIX paths relative to project or engine, with explicit `root:project|engine` |
| `modules` | Exact `{name,plugin,type}` records from expanded selection |
| `sdkProfile` / `sdkFilesSha256` | Existing Foundation accepted profile and ordered five-file digests; no guessed profile |
| `inputs` | Existing source/helper/compile-context/classifier/template input digests, including UE Build.version, target/platform/configuration |
| `ownedFiles` | Sorted `{path,sha256,marker}` records relative to generated plugin root; no absolute path, `..` or backslash |

The stamp retains existing fields and additionally contains `projectBindingsSchemaVersion=1`, `supportVersion=1`, `selectionSha256=...`, `moduleListSha256=...` and `manifestSha256=...` (SHA256 of final manifest bytes; manifest does not hash itself). Reuse current aggregate outputSha256 semantics; include every managed source/list/descriptor/Build.cs in ownedFiles. Different source/helper/SDK/target/config inputs invalidate output even when product HEAD is unchanged.

Text source/Build.cs ownership marker is a standalone first line `// Generated by AngelscriptAutoBind; ownership=project-bindings-v1`. INI uses the same text with `;` prefix. JSON descriptors store the equivalent top-level string field `AutoBindOwnership: "project-bindings-v1"`. ownedFiles.marker records the exact line or JSON field value expected for its format. Only delete a stale path present in the previous manifest when the file remains under the managed root and both marker and previous SHA256 match. A user edit, unowned collision, traversal or symlink escape is an error; never clear a directory/glob to make generation succeed. Preserve user INI and unrelated files. Reject unknown manifest/support versions before cleanup.

Generate the complete candidate group in a temporary sibling, validate it, then publish with existing atomic group recovery; stamp is the final success indicator. A failed generation preserves the previous generation but blocks its use as this build's success. Graph changes/removal must remove stale descriptor dependencies and source entries in the same transaction. An output rollback is not permission to run stale bindings.

## Generic support / config interface (2B)

Core's file-config path now accepts descriptor-derived modules and keeps selected modules Off/global False by default. Keep the generated list parsing in Core config only; no new registration priority, SDK or lifetime behavior is introduced here. Preserve Manual > Existing > GeneratedDirect > Reflected claim order and exact native identity/signature dedup, inherited/overload VM checks, global/per-module gates, target guards, epoch/quiescence, GC and shutdown. No registration phase may bypass configuration merely because its source moved to a project plugin.

2B must expose the smallest existing support API needed by generated dispatchers and provide the same validated normalized selection/module config to cooked/Game execution without requiring a developer's Default INI on disk. The generator emits a compiled table from this same contract; 2B validates equivalent version/module/Type facts and uses that table when project source configuration is unavailable in packaged builds. It must not fall back to the legacy whitelist for a generated project. Exact C++ table/API signatures belong to 2B; field names and semantics above are frozen. Reconfiguration must clear old module state before applying the new selection.

The v1 C++ interface in `AngelscriptManualBindCoreRegistry.h` is:

```cpp
inline constexpr uint32 ProjectBindingsSupportVersion = 1;
bool RegisterProjectBindings(uint32 SupportVersion, const FString& ProjectConfigText,
    const FString& ModuleListText, FString& OutReason);
```

Generated CPP includes this header and uses `static_assert(AngelscriptAutoBind::ProjectBindingsSupportVersion == 1, "AutoBind support ABI changed; regenerate project bindings");`, where `1` is the manifest `projectBindings.supportVersion`. The generated Runtime module calls `RegisterProjectBindings` once during Startup before submitting descriptors or executing FBind callbacks; the Editor module shares this configuration and must not initialize it again. Embed the validated project INI and generated module-list text in compiled strings. This uses the same Core descriptor/Type/config parser as file configuration and requires no source INI in packaged builds. Changed selection/config requires regeneration through the existing build inputs. A mismatch returns an actionable reason and keeps configuration disabled. Initialization after binding claims or epoch freeze is rejected without resetting existing execution state. Then submit descriptors through the existing public PlanRegistry/Adapter entry points; there is no new registration sink or lifetime policy.

Keep Foundation's five Runtime ThirdParty files and ordered layout/SDK check unchanged: `include/angelscript.h`, `source/as_objecttype.h`, `source/as_objecttype.cpp`, `source/as_context.h`, `source/as_context.cpp`. Support ABI version is independent of selection schema and exact generator version. Generated CPP must compile-time reject an incompatible support ABI with a regenerate diagnostic; no Runtime/JIT change is authorized. Retain typed native function/member pointers, calling conventions and metadata; compilation/registration alone does not grant JIT equivalence.

## Qualification boundary

Step 1 runs selection/config unit tests and the existing HeaderCollector tool suite only. It does not qualify C++ compilation, Editor/Game behavior, bootstrap, migration or cooked execution. Later steps must verify cold/warm/deterministic generation, stale removal preserving user files, no-selection dependency closure, target-specific native links, ordinary project configuration and at least one real AS native call with copy/GC/exit. Binding Editor qualification includes the full existing `--as-regression` set including B9n and actual automation/driver results. Windows is the main platform; Mac requires important editor compile/core selector coverage. AutoBind supports Stock UE + SoloAS only.

Project-target inl/manifest/stamp files live under `Intermediate/AngelscriptAutoBind/<project>/ProjectBindings/<target>/<platform>/<configuration>`. The shared source ownership snapshot stays at `<project>/AutoBindGenerated.manifest.json`. This separates new project bindings from the retired C# product host target artifacts; no legacy stamp is adopted or deleted. An edited project-target stamp/manifest still refuses generation.

### Editor cold startup

When matching Win64 Editor IR is present, configure publishes the existing
`AutoBindGenerated.manifest.json` envelope and `AutoBindModules.ini` under
`Config/AngelscriptAutoBind/`. Install these files, the authenticated IR inputs,
and matching prebuilt product plugins together. They survive removal of
`Intermediate`; the Editor does not run the C++ generator to consume them.

Configure adds `Editor` to the generated project's plugin reference
`TargetDenyList` in the same transaction, preserving other project restrictions.
It also retains the selected product/native plugin dependencies in the project
startup graph. Missing or stale generated project DLLs therefore remain outside
the Editor target. Game keeps the static project plugin enabled. Core reads the
Editor selection once; the generated dispatcher initializes compiled configuration
only for Game. Existing projects need this configure/install transaction before
their first Editor launch; an Editor startup callback cannot repair a missing-module
prompt that occurs before plugins load.

`SoloAS > AutoBind` displays per-module dynamic registrations, rejections and
suppression with reasons. Rejected declarations need the appropriate static
bindings; signature eligibility is not a coverage or packaging guarantee.
Configure conservatively retains the Editor exclusion even when an old project
DLL exists. This change does not certify a DLL for static takeover or remove an
existing user target restriction.

## Compile and restart for static bindings

Use **SoloAS → AutoBind → Compile project bindings** after configuring a selection. The action uses the project's selected local or managed UBT toolchain, then verifies the generated inputs, Editor build identity and module binaries. The equivalent generator invocation adds `--build-static` to the normal Editor configure arguments; this is the product compile entry. It currently consumes the frozen generation inputs; recollecting changed native declarations remains a separate configure step.

The published manifest records `managedEditorTargetDenyList`, containing only exclusions inserted by AutoBind. Compilation temporarily removes those entries so ordinary UBT can include the project plugin. Failed compilation restores dynamic selection. A pre-existing or ambiguous legacy `Editor` exclusion belongs to the user and must be resolved explicitly; AutoBind never removes it. Other target and platform restrictions remain intact.

After successful compilation, restart the Editor. The static module embeds the same authenticated input digest; the Editor backend verifies that digest and the compiled binary hashes before accepting static takeover with zero dynamic claims. The running VM is never reconfigured. Changed inputs or binaries invalidate qualification on configure. If compilation is interrupted by terminating its process, rerun configure before opening the project to restore the dynamic startup graph.

Game configure/prebuild requires exact native identities in authenticated, Game-available emitted source groups. Removing any shard invalidates that group's proof. A selected Game declaration without static output fails with `Game requires static project binding` before UBT linking. Dynamic execution sources and libffi remain confined to the modular Editor Generator module.

## Script overrides of native virtuals

`Config/AngelscriptAutoBind/ScriptVirtualOverrides.ini` selects pure dispatch
adapters. Copy the schema example from
`Build/AutoBindBuildTool/ScriptVirtuals/ScriptVirtualOverrides.ini` and list each
adapter in `Adapters`. Each adapter section declares an exact reflected
`NativeClass`, its C++ `NativeType`, an exact comma-separated reflected
`Interfaces` set, `Headers` (JSON records with `root`, relative `path`, public
`include`, and `module`), `Virtuals` (JSON array of full qualified native
signatures), and required native `Plugins`. Multiple interface sets for one native
class are supported; declare the interfaces after the native AS parent when the
configuration would otherwise be ambiguous. Header roots are `engine` or
`project`; include the native superclass declaration chain and selected interface
headers. Native modules and plugins must be available for both Editor and Game.

Schema 2 also selects batches while retaining the same exact adapter sections:

```ini
[AngelscriptAutoBind.ScriptVirtualOverrides]
SchemaVersion=2
Adapters=
Batches=Abilities

[AngelscriptAutoBind.ScriptVirtualOverrides.Batch.Abilities]
Mode=Plugins
Names=["GameplayAbilities"]
Base=
Limit=200
```

`Mode=Modules` takes module names in `Names`; `Mode=Plugins` takes plugin names;
`Mode=SelectedPlugins` uses the selected plugins and requires `Names=[]`. An
explicitly named module must be present in the collector IR. Plugin scopes use
the modules selected for the current target policy and record unselected modules
in the generated manifest's `batchScopes.skippedModules`. An optional `Base`
restricts a scope to that native class and its descendants.
`Limit` is a positive per-scope adapter cap: exceeding it fails configure
without publishing a partial batch. Refresh collects missing ancestors from the
observed include closure. Only slots available and matching in both Editor and
Game are generated; target-specific slots are omitted. Inheritance, target
availability, header digests, helper identities and the transitive include
closure must agree.
Unsupported or unproven classes and slots are recorded with rejection reasons;
they are not guessed. Project plugin header collection is not yet supported by
refresh. The generated manifest records selected classes, rejected declarations,
translation-unit count and the absence of a measured compilation-time estimate.
Pass the manifest to the existing plugin coverage tool with
`--script-virtual-manifest` to include those details in its report. If every
candidate is rejected, `script_virtual_overrides.py --inventory-ir ...
--batch-config --plugin-descriptor ...` writes a read-only inventory that the
coverage tool can consume with `--script-virtual-inventory`. Generated source
is not evidence that a target compiled or ran successfully.

Call bindings and override slots. The runtime skips an override entry whose slot
already has a script-visible native method with the same name, parameter types
and constness (the return type and declaring class do not matter), and the
native implementation runs instead. A slot listed explicitly in `Virtuals`
therefore owns its script entry point: refresh does not emit the generated native
call bindings that would shadow it, namely the same-signature declarations on the
adapter's `NativeType` and on its ancestors (including a redeclaration on
`NativeType` itself). Descendants of `NativeType` are not affected. The skipped
declarations are recorded in `binding-report.json` as `excluded` with the reason
`script-virtual-override-slot`, and the plugin coverage tool reports them as
unsupported with that reason when given the manifest. Because the binding is
removed from the declaring class, a handle of the base class can no longer call
that method directly; only script classes that override it can. Schema 2 batches
never exclude call bindings. A batch can cover thousands of declarations, so the
generated adapters and all existing call bindings stay as they are. A batch slot
that a kept call binding shadows still gets its adapter, but its override entry is
skipped at runtime. Refresh does not hide this: it logs the reason
`script-virtual-override-shadowed-by-call-binding` with the number of such slots and
the first 20, and records the same in `binding-report.json` under
`scriptVirtualShadowedSlots`. To make one of them overridable, list it in `Virtuals`.
Refresh seals the excluded slots in the input list and configure refuses a list
whose slots differ from the adapters it renders (`script-virtual-slots-stale`);
run refresh again after changing the configuration.

Normal refresh/configure generates and enables the Runtime plugin
`Plugins/AngelscriptScriptVirtuals`; subsequent UBT prebuild validates and updates
its sealed sources. First setup requires a native rebuild and Editor restart.
Changing a native parent, interface set or slot list requires configure, rebuild
and full reload/restart. A running Editor rejects a configuration that differs
from its compiled adapter. Body-only AS changes use the normal script reload.
Keep this INI with the project in packaged builds. The generated plugin depends
on CoreExtensions and the selected native modules/plugins, and does not depend
on SoloASFramework.

The initial supported ABI is deliberately narrow: public/protected non-final,
non-pure virtuals with UObject pointer or by-value `FName`/`FGameplayTag`
arguments, and `void`, `bool`, `FName` or `FGameplayTag` returns; both const and
non-const methods are supported. Protected virtual Super entry points preserve
protected access. Other protected members belong to AutoBind's protected-member
binding path. References (including const references), scalar parameters,
reference/pointer returns, overloads with the same name, ref qualifiers,
noexcept, variadic/templates, private methods, final classes/slots and pure
virtuals are rejected with `script-virtual-*` diagnostics. Private virtuals
are skipped because the generated subclass cannot call their base implementation;
native dispatch for those slots remains unchanged. This is a bounded
collector of ordinary C++ virtual declarations, not a complete C++ frontend;
macro-generated prototypes and incomplete/ambiguous declaration chains are
unsupported. UBT must compile the generated overrides against the actual target
headers; source generation alone does not grant target availability.

The seal records each native class/interface set, exact selected declaration,
access, header digest and generated-file digest. The original AS method names and
`Super::` calls remain the user API. CoreExtensions owns parent substitution,
VM signature validation, dispatch/cache invalidation and exception reporting.
Script overrides run on the game thread; calls on other threads and calls where
script dispatch does not succeed use the native implementation.
Adapters add no registration, initialization, shutdown or replication policy;
script code explicitly organizes its own lifecycle and native Super calls.
