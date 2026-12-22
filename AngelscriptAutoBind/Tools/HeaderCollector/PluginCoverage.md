# Plugin coverage from native declarations and registration source

`plugin_coverage.py` is a standard-library development tool. It reuses the
HeaderCollector module IR and census public-surface rules, reads real `.uplugin`
module descriptors, and joins native declarations to registration expressions
in the supplied binding source repositories. It neither compiles UE nor invents
an IR from C++ token counts.

```sh
python Tools/HeaderCollector/plugin_coverage.py \
  --plugin <engine>/Engine/Plugins/EnhancedInput/EnhancedInput.uplugin \
  --ir <collection>/module-ir.json \
  --source-root <AngelscriptAutoBind> \
  --source-root <AngelscriptRuntime> \
  --catalog <runtime-api-metadata-v1.json.gz> \
  --catalog-pin <runtime-pin-at-capture> \
  --expected-runtime-pin <runtime-pin-being-assessed> \
  --output <results>/plugin-coverage.json
```

Pass the project's `Config/DefaultAngelscriptAutoBind.ini` as `--config` when it sets
`[AngelscriptAutoBind] bBindExtendedNativeSignatures=False`: the status columns then use the 0.4.0
classifier table, as the generator did. Without `--config` the switch is on (its default), so
public virtual calls and non-virtual calls with value-type references are `handleable`.
Repeat `--plugin`, `--ir`, and `--source-root` for multiple plugins, collection
parts and binding repositories. `--source-root` points to a repository containing
`Source/`, or directly to a source tree. Tests under `Tests/` and comments are
excluded. Every explicit root must exist and contain at least one real `.h` or
`.cpp` file; empty/uninitialized submodules fail before a report is written.
Unversioned source trees remain valid. `gitPin` is recorded only when the supplied
root is the Git worktree root, never from an ancestor repository.
The command writes one JSON document with a per-plugin result and a
sibling Markdown table. Every declaration includes native identity, module,
kind, source location, reflection status, source attributes and route evidence.
Producer modules are retained: handwritten code in `AngelscriptAutoBindRuntime`
is manual binding, regardless of the repository's AutoBind name. Generated
provenance comes from the existing HeaderCollector generator marker.

The JSON records hashes of input IR, descriptor, scanned registration files,
collector and this tool; source Git pins; collection target/header contracts;
and catalog snapshot/pin. Historical IR remains historical. These hashes do
not establish that current installed headers equal the old collection.

## Denominators and meaning

- `allCollected` includes every unique native declaration in the supplied IR;
  `allCollectedByKind` and reflected/non-reflected totals describe that surface.
- `publicApi` follows `module_collect.py`: public effective access, no
  forward-only type declarations or recognized UHT glue. It includes methods,
  free functions, types and data members, with separate `publicByKind` counts.
  Enum constants inherit their UENUM owner's reflection marker.
- Reflection status and binding source are independent dimensions. A public
  declaration counts once in `boundUnion`; source counts can overlap.
  `sourceOverlap` counts declarations having multiple source categories.
- Source routes are syntactically present registrations. Build/module/registry
  guards and runtime activation remain unverified. `boundUnion` therefore
  measures exact source routes plus any independently accepted active reflection
  records, not executed native calls or a complete runtime API count.
- `generatedDirect` means a joined generated route with exported, non-inline
  native declaration and no detected return-type projection. `generatedAdapted`
  includes inline/unexported routes and typed lambda return projections. These
  route facets may overlap if multiple routes exist; they are separate from
  binding source and the independent `generatedExportedNonInline` attribute.
- Unparsed registration forms, uncollected modules, and absent runtime records
  remain UNKNOWN. `unbound` is null. Deleted/dependent/private declarations are
  source eligibility blockers; they do not establish product unsupported policy.
  `explicitlyUnsupported` remains zero without a supplied product policy.
- `observedBoundShare` uses only the observed public denominator. The entire
  plugin's `wholePluginCoverage` remains null until every module in its actual
  descriptor has a complete collection. Descriptor module types and per-module
  completeness are included, so Editor modules cannot silently disappear from
  an all-plugin denominator. This does not imply Game availability.
- Every source count is an observed lower bound. A reflection count of zero
  means no accepted exact reflection observations, not no reflection bindings.
  `runtimeReflectionExactCount` is null and `runtimeActivationComplete` is false.

## Supported exact source forms and catalog limits

Native pointer aliases and `static_cast` registrations require full owner,
return type, parameter list and method cv. `METHODPR`/`METHODPR_NOJIT` supply the
same information. Typed noncapturing lambda adapters require one native call
on the typed receiver, exact cv/parameter types and direct forwarding of named
arguments, or same-type const value copies constructed directly from const-reference
arguments. Multiline bodies and nested blocks are accepted; comments and string
literals do not supply native calls or copy declarations. Mutable locals, casts,
helper-produced values and chained copies remain unknown. Lambda source routes
are adapted and retain the AS declaration, native owner and native signature.
A unique overload is mandatory. Parameters accept the IR's canonical
or recorded source spelling; top-level by-value cv follows C++ function-type
semantics. No AS/name-only matching is used.

A named lambda parameter owned by value may also feed the exact same native
`const T&` parameter: the named local is a real lvalue. This compatibility applies
only inside the parsed lambda join, never to global type normalization. Mutable
references, rvalue references, pointers and different types are not relaxed;
multiple compatible native overloads still remain unknown.

Registered reflection wrappers have a separate, narrow manual route. A source
header must define a `UCLASS` ScriptMixin in a real Build.cs module and a static
`UFUNCTION` whose entire body is one `return receiver->method(named arguments);`.
The typed receiver must match ScriptMixin, and return/parameter/cv types must
join one unique native IR declaration. The catalog must identify that exact
`/Script/<wrapper-module>.<wrapper-class>:<wrapper-function>` and matching module,
registered reflection mechanism and explicit runtime pins. Catalog owner/name are
additional consistency checks against the actual native call, never fallback
identity. Comments, arbitrary expressions, branching, helper calls, multiple calls,
missing paths and ambiguity receive no credit. Routes count as `manual`, adapted,
with `registrationMechanism=reflection-wrapper`; the native method remains
non-reflected when its IR says so. Header SHA and historical catalog SHA/snapshot
are retained. This identifies an existing wrapper route, not a newly bound API,
new execution of that wrapper, or current full runtime activation.

`unresolvedRegistrations` retains source locations and expressions. Arbitrary
argument expressions, multiple native calls, captured/generic lambdas, wrapper
helper calls, constructor/type/property registrations, and other macro families
need additional parsers; they currently give no binding credit. Successfully
parsed declarations outside the supplied IR are distinguished from unparsed
patterns. The tool does not infer control-flow reachability through registration
helpers or evaluate the C++ preprocessor.

The existing provider metadata is accepted as a real input, including gzip and
`current` snapshots. Most provider entries describe AS declarations, which can
project native parameters/returns and do not identify reflection versus manual
provenance. Those entries cannot prove a native overload's binding source.
For UFUNCTION observations, `nativeReflectionPath` from the public docs registry
joins the unique IR `reflectionPath`; `declaringModule` must agree with both the
IR module and `/Script/<module>` path. The native identity and complete C++
signature come from IR, so AS aliases, inherited observations and value/reference
projections require no signature inference. Duplicate aliases count once. A
missing path, ambiguous native identities or module disagreement remain unknown;
a supplied path never falls back to another identity.

For registered C++ types, the exporter uses public Runtime
`FAngelscriptTypeUsage::FromTypeId`, `GetClass()` and `GetUnrealStruct()` mappings.
The mapped UClass or UScriptStruct supplies its actual path and package module;
no AS name or user-data cast supplies native identity. These mappings identify a reflected native declaration, not its registration producer. Hand-written native type registrations can expose the same mappings. Types therefore export `registrationSource=runtime-native-type` and count as `runtime_native_type` with origin unresolved; `registeredOriginUnknown` counts these bound declarations separately from missing-route `UNKNOWN`. Only `/Script/` native
packages are exported. `nativeReflectionKind` is `UCLASS`, `UINTERFACE` (from
`CLASS_Interface`) or `USTRUCT`. The catalog observation must be `kind=type`,
and its exact path, reflection kind and native declaration kind must agree with
one unique IR type definition. Alias observations union once. Missing mapping,
old type metadata without the kind, class/struct/interface disagreement and
multiple native identities remain unknown. Registrar `source_module` is kept
separate from the native owning `declaringModule`. Enums receive no new credit. The optional kind participates in value equality, snapshot and
persisted digests and JSON round trips; its absence preserves historical
function catalog bytes and digest rules.

For direct C++ member properties, public `FAngelscriptBindDatabase::Classes` and
`Structs` records supply a producer link: `Bind_BlueprintType.cpp::BindProperties`
and `Bind_UStruct.cpp::Bind_StructDetails` record the native member name,
AS `PropertyName` alias and exact `Declaration` immediately after `Binds.Property`.
The exporter requires the actual mapped native owner path, exact registered AS
owner and declaration/alias, one unique database record and one unique native
FProperty; offset agreement is a consistency check only. The FProperty supplies
its own declaring owner/module and full path, including for inherited members.
No name/offset-only inference or untyped user-data cast is used.

Only direct records with complete declaration/alias and no generated accessor
flags are supported. Custom `BindProperty` records without declarations, generated
getter/setter/handle records, ambiguous names, mismatched offsets and missing
records remain unknown. Database generation omits EditorOnly fields; cooked
`AS_USE_BIND_DB` clears the database after registration. Thus this observation
is an Editor lower bound, not full Editor or Game property coverage. The exporter
uses `nativeReflectionKind=UPROPERTY`, `registrationSource=runtime-native-property`
and `registered=true`; this records an observed native property route without
claiming a registration producer for arbitrary manual native mappings. Coverage
requires `kind=property` and the unique IR `UPROPERTY`/`data-member`/`FieldDecl`
with exact path and owning module. Aliases and inherited observations union once.
These routes count as `runtime_native_property` with `mode=origin-unresolved`;
`registeredOriginUnknown` includes native types and properties, while absent
routes remain `UNKNOWN`. Existing function and type routes retain their meaning.

Legacy exact `nativeDeclarationId`, or native owner/name/signature/module fields,
remain accepted. Every route requires `registered=true`,
matching explicit catalog/runtime pins. Function routes require `registrationSource=reflection`; native type routes require `registrationSource=runtime-native-type`. Property routes require `registrationSource=runtime-native-property`. Only function reflection routes establish an automatic reflection registration producer.
Entries lacking these facts are counted under `unjoinedEntries`. Stale snapshots
retain their hashes and identity but receive no current activation credit. This
tool consumes the provider's optional value metadata and creates no replacement database.

## Plugin input and existing command chain

Select the real installed `.uplugin` with `--plugin`; no handwritten module list
is needed. `discover`, `prepare` and `collect` resolve **every** descriptor module,
including Editor and UncookedOnly, to exactly one `<Name>.Build.cs`. Missing or
ambiguous Build.cs, duplicate module names and stale/partial supplied inventories
fail before preparing or collecting. Inventories retain descriptor `moduleType`
and every `.h`/`.hpp` under Public and legacy Classes, excluding generated headers.
The explicit descriptor must be under `--engine-root`, matching the existing
engine-relative header contract. Descriptors outside that root require an
explicitly supported source-root contract before collection.

Run Windows-engine discovery/preparation, database generation and collection
natively on Windows through the existing project runner. Do not scan or parse a
Windows engine via WSL `/mnt`. `discover` is an optional inventory-only dry run;
`prepare --plugin` performs the same discovery. `--inventory` may reuse a matching
inventory. Existing `--modules` and the no-option default remain supported;
`--plugin` and `--modules` are mutually exclusive.

```text
python Tools/HeaderCollector/module_collect.py discover --engine-root <engine> --plugin <real.uplugin> --output <inventory.json>
python Tools/HeaderCollector/module_collect.py prepare --engine-root <engine> --plugin <real.uplugin> --inventory <inventory.json> --project-root <new-consumer> --output <prepared-inventory.json>
python Tools/HeaderCollector/module_collect.py database --engine-root <engine> --project-root <new-consumer> --output-dir <editor-database> --target AutoBindCoverageEditor
python Tools/HeaderCollector/module_collect.py collect --engine-root <engine> --plugin <real.uplugin> --inventory <prepared-inventory.json> --compile-commands <editor-database>/compile_commands.json --helper <existing-helper> --engine-profile <profile> --tool-version <clang-version> --output-dir <editor-collection>
python Tools/HeaderCollector/module_collect.py report --ir <editor-collection>/module-ir.json --config Config/DefaultAngelscriptAutoBind.ini --runtime-type-catalog <complete-current-catalog.json.gz> --output <editor-report.json> --summary <editor-report.md>
```

The report's existing `reason`, `firstBlockers` and normalized signature groups
explain the remaining work. Type-capability evidence from additional IR may be
passed to report with repeated `--type-evidence-ir <type-source-ir>` when that
classifier option is available; those inputs supply type definitions, not extra
plugin methods or a replacement plugin denominator. No function selection list
is needed for census or classification.

Preparation retains all module Types and provides a complete Editor target.
Its Game consumer context includes Runtime, RuntimeNoCommandlet and
RuntimeAndProgram modules; other module types remain in the inventory. This is
the collector's Game-context policy, not proof of arbitrary UE target/platform
availability. Collection records the full descriptor set and selected target set
under `pluginSelection`; `targetNotApplicableModules` explains the policy's
excluded modules. A Game collection's `modules` contains only its collected
modules and cannot satisfy the complete-plugin denominator by itself.

For Game qualification, reuse the existing workflow in [README.md](README.md):

```text
python Tools/HeaderCollector/module_collect.py database --engine-root <engine> --project-root <new-consumer> --output-dir <game-database> --target AutoBindCoverage
python Tools/HeaderCollector/module_collect.py collect --engine-root <engine> --plugin <real.uplugin> --inventory <prepared-inventory.json> --compile-commands <game-database>/compile_commands.json --helper <existing-helper> --engine-profile <profile> --tool-version <clang-version> --target AutoBindCoverage --candidate-report <editor-report.json> --output-dir <game-candidates>
python Tools/HeaderCollector/module_collect.py availability --plugin <real.uplugin> --report <editor-report.json> --editor-ir <editor-collection>/module-ir.json --game-ir <game-candidates>/module-ir.json --output <available-report.json>
python Tools/HeaderCollector/generate_tests.py emit-values --report <available-report.json> --output <generated>/values.cpp
python Tools/HeaderCollector/generate_tests.py emit-direct --report <available-report.json> --output <generated>/direct.cpp
python Tools/HeaderCollector/generate_tests.py generate --report <available-report.json> --output-dir <generated-tests>
```

`--candidate-report` clips headers and symbol identities. In plugin mode it
records `collectionScope=candidate-subset` and an empty top-level `modules` list:
no module is asserted to have a complete census. Per-header/symbol module
identities and `pluginSelection.selectedModules` remain intact. `complete` keeps
its existing meaning that all requested headers succeeded, so availability can
verify their native contracts. Pass the complete Editor IR, **not** candidate IR,
to plugin coverage. Failed headers remain failed/incomplete. Missing Game
candidate headers still stop the join with unknown availability. With `--plugin`,
`availability` uses the descriptor's same Runtime module policy to produce a
**separate target report** containing those modules' symbols. It records the full
descriptor set, excluded modules and `exclusionReasons` in `pluginSelection`,
plus the source report and descriptor hashes; it rejects overwriting the full
census report. Editor/UncookedOnly modules stay in the original census/report and
receive a target-policy exclusion reason, not a claim that their native API is
unsupported. Within selected Runtime modules, native source/helper digests,
verified Game/Editor contracts and declaration compatibility are still required;
no missing header is treated as proof of Editor-only availability. Without
`--plugin`, the existing join still requires every candidate from the full input.

Create the emitter's output directory before `emit-values`/`emit-direct`.
Use the separate available target report for those commands and retain the full
Editor report for all-module remaining reasons and coverage.

Join actual binding sources against the same complete IR after generation:

```text
python Tools/HeaderCollector/plugin_coverage.py --plugin <real.uplugin> --ir <editor-collection>/module-ir.json --source-root <AutoBind-source> --source-root <Runtime-source> --source-root <optional-existing-plugin-bindings> --catalog <complete-current-catalog.json.gz> --catalog-pin <actual-runtime-pin> --expected-runtime-pin <expected-runtime-pin> --output <plugin-coverage.json>
```

Use the same descriptor, complete IR, catalog and source-root scope for a before/
after comparison. Inspect `missingModules`, `moduleCompleteness` and
`denominatorComplete`; partial input keeps whole-plugin coverage unknown.
Generated source routes are distinct from native final-link and runtime
activation evidence. Generation is offline; execute the resulting tests only
through the existing AutoBinds runner and authorized UE scheduler. Reusing
historical complete IR must retain its real path, SHA, target and source identity;
it does not establish a fresh collection or current runtime activation.

Validation:

```sh
python -m unittest discover -s Tools/HeaderCollector/tests -p test_plugin_coverage.py -v
```


Explicit typed member pointers naming Owner::operator== are joined by their
native owner, bool return, exact operand type and const receiver. The AS name
opEquals alone supplies no native identity. operator!= is a separate native
declaration and receives no route from AS inequality syntax.


Native return-type joins accept the exact canonical type or sourceSpelling
recorded on that same clang declaration, matching the existing parameter rule.
This recognizes source int32/uint64 aliases without guessing platform widths,
adding native IDs by name, or changing native identity. Report newly recognized
existing routes separately from newly emitted APIs.

The audited GAS query-factory lambda is joined as an adapted static route only
when its single owned FGameplayTagContainer argument is forwarded unchanged in
the entire body `return FGameplayEffectQuery::MakeQuery_...(InTags);`. The explicit
owned return, native exported/static facts and complete const-reference overload
identity must agree with exactly one collected declaration. The enclosing
FAngelscriptBinds namespace and exact AS owned signature must also match. Mutable
references, expressions, side effects, different namespaces/returns and ambiguous
native identities receive no credit. This adds source-route evidence for the
nine audited factories and does not imply that they were linked or activated.
