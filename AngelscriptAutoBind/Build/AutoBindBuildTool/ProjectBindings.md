# Project binding bootstrap host

`project_bindings.py` configures a project plugin from the version 1 project selection contract in `Docs/ProjectBindings.md`. Configure/prebuild run without UBT/UE; the explicit `refresh` bootstrap invokes UBT to collect native compile contexts before configuring. Python 3.9+ is required on the build machine (the existing HeaderCollector toolchain also uses Python). Install AutoBind under the project's or engine's Plugins directory before configuring. Use the installed copy of the host, not a different checkout.

## Upgrade or cold-start recovery

Bindings belong to the project. After upgrading Runtime, ManualBindCore or AutoBind,
regenerate the project's bindings with the newly installed tools. A plan with old
SDK hashes is rejected; it must never be reused by editing its hashes.

A new project can build and start its Editor before generating bindings. AutoBind
exports a missing native API catalog to
`Saved/AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz` immediately before
its first AS compilation. This export contains registered native APIs, not project
scripts, and does not require successful script compilation or an Automation test.
The normal live catalog is still published only after successful compilation.

If existing generated bindings prevent the Editor from building or scripts require
bindings before the first successful launch, close the Editor and use this sequence:

1. Back up the `.uproject`, `Plugins/AngelscriptProjectBindings`, and both
   `Config/AngelscriptAutoBind/AutoBindGenerated.manifest.json` and
   `Intermediate/AngelscriptAutoBind/<project>/AutoBindGenerated.manifest.json`
   when present. Also move any existing
   `Saved/AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz` into the
   backup, so the next launch collects current native registrations. Use the configured module name in place of
   `AngelscriptProjectBindings` if customized.
2. Temporarily set only that generated plugin's `Enabled` field to `false` in
   the `.uproject`. Move the old generated plugin directory and both old manifests
   to the backup directory outside the project. Keep any custom files from the
   old plugin in the backup for review. Keep `DefaultAngelscriptAutoBind.ini` and its selection unchanged.
   Do not disable AutoBind or ManualBindCore. Remove this project's cached
   `Intermediate/Build/<platform>/<Editor-target>/Development/Makefile.bin`
   if UBT still executes an obsolete generated prebuild command.
3. Build the project's Editor target normally against the installed plugins.
   Launch it once using the command below. A script error can produce a nonzero
   exit; the catalog must nevertheless have been freshly exported, with
   `registry_scope` equal to `native-precompile`. Check the log for
   `Native bootstrap catalog exported before script compilation`. A missing
   export is a failure; do not continue using an old catalog. The exit-on-error
   option avoids the usual script-repair dialog during this recovery step.

   ```text
   <engine>/Engine/Binaries/Win64/UnrealEditor-Cmd.exe <project>/<name>.uproject -as-exit-on-error -unattended -nocrashreports -NoMessaging -NoASDebugServer
   ```

4. Restore the generated plugin's original `.uproject` entry, then run refresh
   from the installed AutoBind directory:

   ```text
   python Build/AutoBindBuildTool/project_bindings.py refresh --project-root <project> --engine-root <engine-parent> --editor-target <Editor-target> --game-target <Game-target>
   ```

   Refresh requires the current HeaderCollector helper; build instructions are
   in `Tools/HeaderCollector/README.md`. If it is installed elsewhere, supply
   `--helper <path>`. A missing helper or catalog stops before changing a plan.
5. Build the normal Editor and Game targets, then restart the Editor normally.
   Check the full AS compile and your application tests. APIs outside the dynamic
   backend's supported signatures require **Compile project bindings** and a
   restart for static bindings. Do not work around missing native bindings by
   changing project scripts or by accepting an incompatible manifest.

Run refresh again after changing the selection or native declarations. If scripts
still fail after refresh, the new errors identify missing selections or unsupported
bindings; the exported native catalog remains available for fixing that selection.
The recovery launch parameters are not required during normal project use.

## Refresh a project selection

From the installed AutoBind directory, run one command after changing
`Config/DefaultAngelscriptAutoBind.ini` or native declarations:

```text
python Build/AutoBindBuildTool/project_bindings.py refresh --project-root <project> --engine-root <engine-parent>
```

The same entry is **SoloAS → AutoBind → Refresh project bindings** in the Editor.
Refresh reads the project's selection, builds isolated Editor and Game collector
consumers, runs the existing public-header collector and target availability join,
emits project sources, and configures the generated plugin. Game collection excludes
Editor-family modules. Supporting-header and target availability policy belong to
`module_collect.py`; refresh does not maintain a second header allowlist.

First install the current HeaderCollector helper as described in
`Tools/HeaderCollector/README.md`. Its default executable is
`Tools/HeaderCollector/build/Release/AngelscriptAutoBindHeaderCollector.exe` under
the installed AutoBind plugin. Refresh reads the normal Publication export at
`<project>/Saved/AngelscriptAutoBind/Mcp/runtime-api-metadata-v1.json.gz` by default.
An explicit `--runtime-type-catalog` takes precedence. If the export is absent,
an existing `<project>/Config/AngelscriptAutoBind/runtime-type-catalog.json` is
used with a notice. A cold project without either snapshot retains the existing
setup error. This complete, ready Runtime v3 snapshot is the
existing `module_collect report --runtime-type-catalog` input, not a reflection
coverage receipt. Launch from the LLVM environment used to build the helper so
its matching libclang library is available. Alternative locations can be supplied
with `--helper <executable> --runtime-type-catalog <snapshot.json-or-json.gz>`;
the menu uses the default locations. Refresh does not download a compiler or
invent a Runtime type catalog.


Selected project plugins use the same public-header collector, Editor/Game compile
contexts, identity arbitration and module link proof as engine plugins. The isolated
collector consumers link their local `Plugins` directory to the original project's
plugins (a Windows junction, or a directory symlink on other hosts). This lets both
native and managed UHT-plugin discovery use the same sources without copying them.
Header and transitive-include hashes retain their project or engine root in the
frozen generation inputs.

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

The current collector bootstrap supports native Windows, Win64 Development.
`--editor-target` defaults to `<project-name>Editor`; `--game-target` defaults to
`<project-name>`. Set these explicitly for projects such as MyProjectEditor/MyProject.
`--engine-profile` and `--tool-version` retain the collector provenance inputs
(defaults `ue-5.8.3-stock` and `clang-19.1.5`); select values matching the installed
engine/helper. Project-local selected plugins outside the engine-relative collector
IR root currently fail explicitly; this entry does not relocate plugin source.

Unchanged recorded inputs reuse the collection. `--force` reruns collection for both targets; validated per-header receipts can still be reused.
The cache key includes the selection, selected descriptors and rules, public-header
inventory/bytes, generator tools, helper and Runtime catalog. Reuse also checks
recorded transitive includes, SDK files, reports and emitted sources. New inputs
stay under the project's `Intermediate/AngelscriptAutoBind/<project>/Refresh/`;
collector consumer projects are rebuilt at stable paths under
`Intermediate/ABR/v<12-hex>/<E|G>/`, scoped to the physical project and engine roots.
This keeps UBT response files below Windows path limits and lets per-header
receipts retain their dependency paths across refreshes. The owner record checks
the full digest before reuse, and published plans refer to sealed copies of
consumer headers, not the mutable workspace. An unusually long project root
fails early with a move-to-shorter-path diagnostic. The resulting
`project-bindings-inputs.json` uses the existing generation input
schema and remains available to prebuild. Failed collection or a non-empty
selection emitting zero translation units exits nonzero and prints its diagnostic
and the exact `refresh ... --force` command to run after addressing the cause.

After configure changes the plan, generated rules, descriptor or PreBuildSteps,
AutoBind removes only `Makefile.bin` for that project's targets under
`Intermediate/Build/<platform>/` (with or without an architecture directory).
The next normal UBT invocation regenerates the makefile and PreBuild scripts;
manual cache deletion is unnecessary. Other projects, platforms, engine caches
and unrelated files remain untouched. Warm configure preserves valid caches.
Do not refresh/configure while a native build is running. Refresh does not recurse
from prebuild and does not compile project bindings: use the existing **Compile
project bindings** action, then restart the Editor for static takeover.

## Frozen-input configure

```text
python Build/AutoBindBuildTool/project_bindings.py --project-root <project> --engine-root <engine-parent> --project-name MyProject --target MyProjectEditor --target-type Editor --platform Win64 --configuration Development --input-list Config/AutoBindGeneration.inputs.json
```

`--module` defaults to `AngelscriptProjectBindings`; `--output-root` defaults to `Plugins/<module>`. The matching `<project-name>.uproject` must exist. `engine-root` contains `Engine/Build/Build.version`. `--installed-tool-root` is only for a caller running the identical tool from another location; tool bytes are checked. Paths in the input list are relative POSIX paths. No product source is a generation destination.

Advanced callers can still run the existing `module_collect.py` prepare/database/collect/report and `generate_tests.py` emitters before calling this host. It supplies their frozen source/input list as follows. This is a generation input, not a new qualification receipt; fixture inputs in tool tests do not grant native coverage. Context files, emitted source files and the list itself must remain available for ordinary builds. Incomplete collection, changed inputs, missing target context and unknown availability fail with a configure/collect diagnostic. The host never invents Game availability from descriptor Type and never invokes UBT recursively.

```json
{
  "schemaVersion": 2,
  "supportVersion": 1,
  "sourceComplete": true,
  "sdkRoot": {"root": "project", "path": "Plugins/Angelscript/ThirdParty"},
  "sdkProfile": "foundation-profile-2",
  "sdkFilesSha256": [
    {"path": "include/angelscript.h", "sha256": "<digest>"},
    {"path": "source/as_objecttype.h", "sha256": "<digest>"},
    {"path": "source/as_objecttype.cpp", "sha256": "<digest>"},
    {"path": "source/as_context.h", "sha256": "<digest>"},
    {"path": "source/as_context.cpp", "sha256": "<digest>"}
  ],
  "inputs": [
    {"root": "engine", "path": "Engine/Build/Build.version", "sha256": "<digest>"},
    {"root": "project", "path": "Intermediate/BindingInputs/editor-context.json", "sha256": "<digest>"}
  ],
  "contexts": [
    {"target": "MyProjectEditor", "targetType": "Editor", "platform": "Win64", "configuration": "Development", "root": "project", "path": "Intermediate/BindingInputs/editor-context.json"}
  ],
  "dependencyClosure": {"Runtime": ["GameplayTags"], "Editor": ["UnrealEd"]},
  "dependencyFacts": [
    {"module": "GameplayTags", "root": "engine", "rule": "Engine/Source/Runtime/GameplayTags/GameplayTags.Build.cs", "ruleSha256": "<digest>", "header": "GameplayTagContainer.h", "headerSha256": "<digest>", "visibility": "public", "plugin": null, "type": "Runtime", "binding": "ExampleRuntime|FExample::Query()", "symbol": "FExample::Query", "target": "Game", "requirement": "link-owner"}
  ],
  "sources": [
    {"id": "ExampleShard000", "path": "Intermediate/BindingInputs/ExampleShard000.cpp", "module": "ExampleRuntime", "sha256": "<digest>", "targetAvailability": ["Editor", "Game"], "dependencyFactIds": [0]}
  ]
}
```

`dependencyFacts` is the single normalized table of native dependency records; each emitted source refers to its records by index in `dependencyFactIds` instead of repeating the table per source. The recorded order and duplicate references are preserved, and the configure/prebuild host expands them back to the per-source view before any owner, closure or graph check. A list with another `schemaVersion` is refused with a refresh/configure diagnostic; it is never interpreted as the current format. `sources.json` written by the emitter uses the same `schemaVersion: 2` envelope with `dependencyFacts` and `sources`.

Include source/helper/classifier/compile-context digests in `inputs`; include one authenticated context per target/platform/configuration to be built. The five SDK digests are checked as a complete row against the existing Foundation `SdkDigests` table, not independently guessed. `foundation-profile-N` is the zero-based row index in that table, not a new Runtime SDK ABI. Each emitted source has a stable unique C++ identifier `id`, an owning selected descriptor module and actual target availability. A source with only Editor availability goes to the Editor module even if its descriptor module is Runtime. Native closure arrays come from real consumer actions; do not derive them by parsing Build.cs. Editor-family descriptor modules cannot enter the Runtime closure. All selected descriptor modules remain in the generated INI, including modules with no emitted sources.

The host copies emitted source bodies into per-target Intermediate `.inl` files, each consumed by its own stable project CPP translation unit; unity compilation is disabled to preserve existing shard-local static names. A source template can use `{{MODULE_NAME}}` and `{{MODULE_API}}`. Existing script/reflection identities and explicit FBind order are preserved. No existing product shard moves in this step. Emitted headers use an optional `destination` under module `Public/` or `Private/` and are materialized before UHT. Handwritten bindings are carried in `ProjectTemplates/templates.json`; the host copies a file only when every `requiresModules` owner is selected. Supporting headers can have an empty owner set. Templates retain their original FBind priorities and exact VM checks. The catalog is source ownership data, not a second runtime registry; it reuses the existing transaction, hash and cleanup protocol.

Runtime/Editor Build.cs files declare selected native modules plus the corresponding consumer closure. Descriptor platform/target/configuration allow/deny lists are emitted as conditional native dependencies; selected plugin reference restrictions from `.uproject` are preserved. Explicitly disabled selected native dependencies are an error; explicitly disabled optional binding Packs are omitted. Public-header closure and final link still require native qualification; supplying this list does not establish those facts. The Runtime dispatcher embeds the validated project config and module list, checks `AngelscriptAutoBind::ProjectBindingsSupportVersion == 1`, and calls the approved 2B `RegisterProjectBindings` API once at Startup. The Editor dispatcher does not reinitialize config. Startup occurs at Default, before AngelscriptLoader PostDefault; callbacks retain their emitter-defined execution order.

Direct native includes in emitted sources, fixed bridges and project templates also contribute their resolved module owners. Resolution uses frozen public-header inputs and the Engine public module roots; ambiguous owners are rejected. The resulting header and module-rule witnesses participate in the generated graph, static input identity and UBT external dependencies.

The generated descriptor invokes this same host with `--prebuild` on Win64/Mac/Linux. It uses `python` on Windows and `python3` elsewhere. Build.cs creates the per-target include directory during rules evaluation and registers config, project descriptor, selected descriptors, tools, SDK files and frozen inputs as ExternalDependencies. Source/module/descriptor graph changes require configure and a new UBT invocation; content changes within an unchanged graph can update through prebuild. The caller must not configure while UBT is compiling the project; the host serializes concurrent generators, not the entire UBT process lifetime. The product descriptor no longer invokes the legacy fixed-template prebuild or registers AngelscriptAutoBindGenerated. Its checked-in generated shards are retained temporarily as an uncompiled regression baseline. New generated sources go through `emit-project` and this host; no optional native plugin is declared by the product modules.

Outputs use the existing `AutoBindGenerated.manifest.json` and `AutoBindGenerated.stamp` names under the contract's per-target Intermediate path. The same final manifest is copied to `Intermediate/AngelscriptAutoBind/<project>/AutoBindGenerated.manifest.json` as the shared latest ownership snapshot across targets; it is the same schema/bytes, not another evidence format. Project plugin files are listed with hash and exact ownership marker. The manifest records source/context/tool/SDK/descriptor inputs and the stamp authenticates final manifest bytes. Unchanged bytes preserve timestamps. A stale path is removed only when registered in the previous snapshot with matching marker and SHA; user edits, collisions, symlinks, unsafe paths and unknown versions fail before publication. Unrelated files remain untouched.

Publication uses the fixed host's prepared/applying/restoring group-journal protocol, extended to the project-owned files and per-target outputs. A complete durable candidate group is prepared before replacing files; the stamp is last. Ordinary publication failure restores the old group; a later invocation restores an interrupted group before validating current inputs. Unexpected edits to an interrupted group refuse recovery. A partially prepared or corrupted journal requires inspection rather than discarding unknown files. Automatic rollback preserves the previous generation but the failed invocation exits nonzero and cannot count as a successful build.

Tool checks:

```text
python -m unittest discover -s Build/AutoBindBuildTool -p test_project_bindings.py
python -m unittest discover -s Tools/HeaderCollector/tests -p test_project_selection.py
```

Tool tests qualify generation mechanics only. Integration still needs the existing cold collector/bootstrap caller, migrated shards/UCLASS surfaces, the 2B support implementation, final Editor/Game links, full AS regression and platform checks.

## Selected native modules and templates

`AngelscriptAutoBind.Project.EngineModules` is an optional comma list (absent means empty), independent of plugin descriptor names. Runtime/Editor ownership comes from exact `Engine/Source/<Runtime|Editor>/<Name>/<Name>.Build.cs` facts; the host requires those rule files in authenticated `inputs`, and the generated module list records `Plugin=Engine` and the actual Type. Editor support rechecks physical ownership. Packaged games use the compiled validated table. Modules in other engine source families need an explicit contract extension. Engine modules required by selected bindings are currently explicit in this list; automatic implied selection is follow-up work. Empty Plugins plus empty EngineModules produces no typed plugin implementation.

Generate selected source bodies through the existing emitters:

```text
python Tools/HeaderCollector/generate_tests.py emit-project --report <classified-input> --enum-report <complete-enum-input> --project-root <project> --engine-root <engine-parent> --output-dir <project>/Inputs/Emitted
```

The resulting `sources.json` is a `schemaVersion: 2` envelope with one shared `dependencyFacts` table and per-source `dependencyFactIds`. Each TU contains one native owner and one target family; Editor-only includes and dependencies stay in the Editor module. The normal value emitter sorts operators together with the other accepted families. External FBind symbols are qualified per native module/family; source helpers remain local. Typed owning-call headers have unique module/family filenames and their StaticJIT include path resolves to the generated project module Public directory. `{{MODULE_PUBLIC_DIR}}` is resolved by the host alongside the existing module/export tokens.

Core/Adapter retain request identities, priority, epochs, VM guards and provenance merging. A selected project Runtime module installs its typed probe/commit/out-reference provider before PreCompile and unregisters function pointers at shutdown. Missing providers reject requests. The forward-declared GameplayTags public entry points remain compatible, while the native include/reset/interface checks live in project templates; Foundation stores only an opaque output address.

Moved reflected Manual classes receive exact old-to-project CoreRedirects at module startup, before assets/scripts use them. Script API names and registration order are preserved. No package-wide redirect or redirect for an unselected class is added.

## Fixed native bridge renderer

Native configure calls the existing C# `Program.cs` / `OwnedTargetEmitter.cs` renderer using only the selected engine bundled .NET SDK. `SourceRoot` isolates the rendered inputs under the project `Inputs/AutoBindFixed`; `ModuleName`, selected owners and active owners are derived by the Python host from the normal project INI. The source product is read-only. Existing fixed rendering and public-header/ABI guards are reused. The same host publishes the resulting CPP and UHT headers through its normal ownership transaction and records them in the existing project manifest as `fixedSources`. Startup submits their descriptors after configuration and typed providers, before the Loader phase.

Fixed source cache validity includes the selected/active owners, module, comment tag, engine Build.version, accepted SDK files, C# sources/templates and the Core/Adapter contracts that the renderer checks. Intact warm inputs can be reused by configure; prebuild rejects stale/edited fixed inputs and requests configure/restart rather than using an old facade. Fresh configuration needs the native host for the selected engine SDK; regular builds reuse the frozen generated inputs. No new runtime switch is involved.

AnimInstance retains its original selected-Engine class materialization; descriptor submission remains Off unless the Engine Direct/global gates permit it. Other fixed families retain the original active gates. GameplayAbilityTargetData and GameplayEffectFindComponent legacy policy names are translated to their selected native GameplayAbilities owner in project output, without changing script method names or canonical native calls. The original UE-AS fork-5.7-only ActorBeginPlay and InputTriggerEvents qualification remains closed on Stock; moving the renderer does not grant those paths new Stock qualification.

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

Use **SoloAS → AutoBind → Compile project bindings** after configuring a selection. The action uses the project's selected local or managed UBT toolchain, then verifies the generated inputs, Editor build identity and module binaries. The equivalent generator invocation adds `--build-static` to the normal Editor configure arguments; this is the product compile entry. It consumes frozen generation inputs; use `refresh` first when the selection or native declarations change.

The published manifest records `managedEditorTargetDenyList`, containing only exclusions inserted by AutoBind. Compilation temporarily removes those entries so ordinary UBT can include the project plugin. Failed compilation restores dynamic selection. A pre-existing or ambiguous legacy `Editor` exclusion belongs to the user and must be resolved explicitly; AutoBind never removes it. Other target and platform restrictions remain intact.

After successful compilation, restart the Editor. The static module embeds the same authenticated input digest; the Editor backend verifies that digest and the compiled binary hashes before accepting static takeover with zero dynamic claims. The running VM is never reconfigured. Changed inputs or binaries invalidate qualification on configure. If compilation is interrupted by terminating its process, rerun configure before opening the project to restore the dynamic startup graph.

Game configure/prebuild requires exact native identities in authenticated, Game-available emitted source groups. Removing any shard invalidates that group's proof. A selected Game declaration without static output fails with `Game requires static project binding` before UBT linking. Dynamic execution sources and libffi remain confined to the modular Editor Generator module.
