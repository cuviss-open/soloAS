# HeaderCollector

Module census, classification, sampling and generated-test commands are documented
in [ScaleBinding.md](ScaleBinding.md), including the taxonomy/golden backlog and
the core plugin rollout proposal. `module_collect.py` drives this same helper
through `launcher.py`; it adds no product runtime implementation.

## Resuming project refresh by target

For large selections, run the normal `project_bindings.py refresh` command in
three invocations, retaining the same project, engine, helper and selection:

```text
python project_bindings.py refresh --project-root <project> --engine-root <engine> --collect-target Editor
python project_bindings.py refresh --project-root <project> --engine-root <engine> --collect-target Game
python project_bindings.py refresh --project-root <project> --engine-root <engine>
```

Each `--collect-target` invocation retains only that target's completed IR and
does not publish or configure bindings. The final invocation validates and reuses
both targets before collecting referenced types and publishing the complete plan.
An ordinary refresh also retains a completed Editor collection if Game fails, so
the next invocation collects Game without repeating Editor.

The per-target receipt binds the full refresh input fingerprint, IR checksum,
current UBT compilation database, expanded response-file arguments, forced include
contents and transitive header checksums. The refresh fingerprint includes engine,
selected source and rules, project descriptor plugin states, tool sources/helper,
profile, target configuration and runtime catalog. Project plugin states belong
to the fingerprint rather than a raw `.uproject` frozen-input record: generation
updates its own binding reference. That reference and missing standard required
references are normalized so publication does not invalidate its own inputs.
Changed inputs invalidate the
affected cache; `--force` explicitly recollects the requested targets. Editor and
Game IR are kept separate. Incomplete IR or IR without its authenticated receipt
is not reused, including collections made before this receipt was introduced.

## Target platform header directories

Header selection uses UBT's `GetExcludedFolderNames` set difference: registered
platform/group folder names minus the target platform and its groups. The collector
reads the installed UBT declarations and platform factory registrations and records
their source hashes. When those sources are unavailable, the supported Win64
collector uses the UE 5.8.3 public UBT platform table; the IR identifies that fallback.
Excluded directory segments produce `skipped` header records with
`skipReasonCode=platform-excluded`. They do not run libclang or reduce target-scoped
completeness. Eligible headers retain the existing parse-failure rules, including
missing transitive dependencies. Platform policy source files also invalidate the
project refresh input key.

## Target availability before C++ emission

`emit-direct` and `emit-values` require verified target membership for every
selected callable. After the existing Editor collection and report, use the same
Stock headers and helper to collect only that report's candidate headers in a
real Game consumer context, then join before emission. Run database preparation
natively on Windows through the existing UE scheduler; it generates commands
without executing C++ compilation. An existing inventory avoids another engine
scan. `prepare` writes both consumer targets; the Game database uses MSVC for the
installed Win64 Game libraries.

```text
python module_collect.py prepare --engine-root <engine> --project-root <consumer> --inventory <inventory.json> --output <prepared-inventory.json>
python module_collect.py database --engine-root <engine> --project-root <consumer> --output-dir <game-db> --target AutoBindCoverage
python module_collect.py collect --engine-root <engine> --inventory <prepared-inventory.json> --compile-commands <game-db>/compile_commands.json --helper <helper> --output-dir <game-ir> --engine-profile <stock-profile> --tool-version clang-19.1.5 --target AutoBindCoverage --candidate-report <editor-report.json>
python module_collect.py availability --report <editor-report.json> --editor-ir <editor-ir>/module-ir.json --game-ir <game-ir>/module-ir.json --output <available-report.json>
python generate_tests.py emit-direct --report <available-report.json> --output <direct.cpp>
python generate_tests.py emit-values --report <available-report.json> --output <values.cpp>
```

This join supports Win64 Development Editor (`WITH_EDITOR=1`,
`WITH_EDITORONLY_DATA=1`) and monolithic Game (`0`, `0`). Shared declarations stay
unconditional; Editor-only registrations use `WITH_EDITOR`. A failed or missing
Game header is unknown and prevents publication, rather than proving absence.
Public declarations can outlive their native implementation in a Game target.
The exact native identities in `binding_exceptions.json`'s `targetAvailability`
section restrict the seven audited Stock UE 5.8.3 functions whose definitions
are enclosed by `WITH_EDITOR`, even though their exported declarations are
visible in both headers. The join records Game `unsupported` exclusions with
the reason and source evidence; both emitters reapply these restrictions to
previously collected reports. Editor registration and native calls remain
available under the existing `WITH_EDITOR` guard. These restrictions do not
grant unknown target membership or establish a complete native Game link audit.

Project emission also checks installed Win64 Development Game definitions against
UBT's `UnrealGame` module `.precompiled` object inputs. The COFF symbol table must
contain an external definition for an out-of-line entry; an undefined reference
or an Editor export is insufficient. Inline definitions use the actual Game
compiler observation, rather than scanning inactive branches in raw header text. The Game proof records hashes of the manifest and objects and is
cached by those bytes. Missing definitions restrict only Game availability;
Editor keeps its independent DLL/import-library checks. Source-built project
modules are compiled and linked as part of the Game consumer itself.

Both observations must use identical header bytes and helper; their compile
context digests are recorded separately. The original Editor coverage
`complete` value is preserved: successful candidate-header collection does not
claim complete engine coverage or qualify other Game data configurations.

`AngelscriptAutoBindHeaderCollector` is an external development-time helper.
It uses the libclang C API (`clang-c/Index.h`) to walk a fixed compilation
unit and emits the portable Header IR contract consumed by the Generator. It
does not run in Unreal Runtime, does not load an Unreal module, and does not
vendor libclang, an engine, or a binary.

Build it with the exact Visual Studio LLVM SDK selected by the engine profile:

```text
cmake -S . -B build -DLIBCLANG_INCLUDE_DIR=<llvm-sdk>/include -DLIBCLANG_LIBRARY=<llvm-sdk>/lib/libclang.lib
cmake --build build --config Release
```

On Windows, keep `libclang.dll` beside the helper executable when moving or installing it. The build copies the matching DLL there.

The caller must provide `--module` (the generated target module) and
`--declaring-module` (the module that owns the header), plus the complete compile
argument list. Small manual invocations may use repeated `--compile-arg` options;
the trusted launcher uses `--compile-args-file`, a bounded NUL-delimited transient
file, so a real UBT command cannot exceed the Windows process command-line limit.
The helper never guesses includes or defines. Raw
machine paths are used only for this process; persisted command arguments are
replaced with `<path>` tokens and the contract records category evidence and a
digest instead. The digest is computed from a complete, normalized command
record while it is still in memory, so distinct SDK roots remain distinct; the
raw record itself is never persisted. The caller must provide the SHA-256 of
the helper, the header input, and the canonical compile command. Missing
provenance or a command whose match count is not exactly one is rejected.
The emitted contract intentionally marks digest verification as
`external-required`: a trusted launcher must hash the helper, header, and
canonical command before accepting the output. `toolSha256` is source
provenance for the invocation, not an allowlist or an identity grant; the
launcher still requires the selected tool, input, command, and helper output
to agree. The helper does verify that the loaded libclang version contains the
requested `--tool-version`.

`compileArgumentSemantics` is a non-empty, positional array with one stable
category for every cleaned compile argument. The categories are `language`,
`include-paths`, `defines`, `warning-policy`, or `frontend`; paired options
such as `-I <path>`, `-include <path>`, and `/FI <path>` contribute two
`include-paths` entries.
The launcher derives the same array and rejects missing, reordered, or forged
categories. Slash-prefixed clang-cl switches such as `/std:c++20`, `/EHsc`,
and `/Zc:__cplusplus` remain switches; slash-prefixed POSIX/WSL paths and
Windows root-relative paths are redacted as paths. `/FI` remains a forced
include option and its path value is redacted independently. `-include path`,
`-include<path>`, and `-include=<path>` are the supported include spellings;
joined forms retain the `-include` identity and delimiter while carrying one
include-path semantic entry. Empty or switch-looking joined values are
rejected as ambiguous. The separate and equals forms of `-include-pch` are
handled before the generic `-include` prefix, normalized to the established
`-include-pch` plus path pair, and keep `frontend` semantics without entering
ordinary `includePaths`; unknown, missing, empty, or option-looking PCH forms
are rejected.

Use `launcher.py` as the trust boundary. It selects exactly one compile
database entry by the portable `--tu-selector`, recursively expands bounded
response files, removes compile-only output/code-generation flags while retaining
header-parse semantics, computes the three SHA-256 digests, invokes the helper
with the complete cleaned arguments, and validates
every contract identity and count. Only after all checks pass it atomically
publishes the output and changes `digestVerification` to
`launcher-verified-v1`; raw helper output remains `external-required`.

The launcher accepts only standard-library Python 3 and passes real paths to
the helper transiently. Canonical commands and final JSON contain portable or
redacted paths. Generator consumers must accept `launcher-verified-v1` as the
trusted state while rejecting raw `external-required` as unverified.

The helper parses a synthetic unsaved `.cpp` that includes the selected header.
This preserves normal header semantics (`#pragma once` is not treated as a
main-file error) while emitted symbols remain restricted to the requested header.

The root `inheritanceEdges` array is the Header facet of the inheritance graph.
Each edge records framed derived/base canonical identities, optional USRs,
target/declaring module provenance, an explicit `derivedOwnerModule`, and an
optional `baseOwnerModule` guarded by `baseOwnerKnown`. The derived owner must
equal `declaringModule`; when `baseOwnerKnown` is false, the empty base owner is
deliberate and never means same-module. The later global type-owner registry
resolves that owner by USR first and canonical identity only when unique. Until
then an unknown base owner cannot form a final type token. A portable source
location, access, and explicit `virtual`, `virtualKnown`, `templateDependent`,
`templateDependentKnown`, and `resolved` facts are also recorded. Unresolved or
dependent bases remain in the contract; they are not inferred from an `F`/`U`
prefix or silently discarded. Edges are sorted by framed USR identity when
available, otherwise canonical identity, and duplicate declarations are merged
only when all known facts agree; a conflict fails closed. Template base
specializations are conservatively marked `templateDependent=true` and
`resolved=false`, including non-dependent forms such as `Base<int>`. A forward
declaration is unresolved unless libclang can provide its definition cursor. The
launcher repeats these checks and publishes only the verified, portable edge
array.

The root `typeFacets` array records only facts directly observable in the
requested header: explicit target/declaring/owner module provenance, canonical
identity and USR, definition knownness, direct virtual-method scan and its
completion state, and direct slicing-risk knownness/value. A complete scan means
that this type's children were traversed; it does not claim ancestor closure.
Inherited virtuals and final slicing risk are propagated by the Generator/Core
graph. Unknown facts must remain unknown and cannot be represented as a false
value. Facet identities are framed and sorted deterministically; duplicate
facets with conflicting facts fail closed.

The current VS LLVM evidence has been observed separately; this source does
not hard-code an SDK path. If `clang-c/Index.h` is absent, CMake fails closed.


### Declaration status in plugin coverage

`plugin_coverage.py` keeps the existing `state`, `sources`, `routes`, native union,
source overlap and legacy `unknown` counts. Each declaration also has one `status`
and `statusReason`, using the existing `module_collect.classify` rules:

- `bound`: an exact native registration route was joined (including manual and reflection routes).
- `handleable`: the classifier accepts the signature and known types; this is source eligibility, not proof of emission or runtime activation.
- `needs-adaptation`: the classifier requires an adapter, type mapping, ownership or lifecycle proof.
- `not-exported`: the classifier specifically denies the consumer ABI link route.
- `unsupported`: an explicit current denial for access, deleted declarations, open templates or variadic ABI.
- `unknown`: missing facts, unverified reflection coverage or a reason outside that explicit denial policy.

`observedCounts.statusCounts` partitions the observed public denominator;
`allCollectedStatusCounts` also includes non-public/excluded declarations.
`statusReasons` gives exact reason counts and declarations retain their own reasons.
The legacy `unknown` still counts every declaration without an exact joined route.
Type eligibility uses a complete Runtime type catalog only when its supplied source
pin matches the expected pin. Missing evidence leaves type-dependent candidates blocked.

Repeat `--ir` for the actual Editor and Game collections. Each plugin's `targets`
contains independently joined declarations, module completeness and counts for the
literal target recorded in those IR inputs. Missing targets are absent; no Editor
set is copied into Game. Unlabelled historical inputs use `UNKNOWN`. Conflicting
IR/header target contracts are rejected. The existing top-level plugin entry remains
the union across supplied IRs for compatibility, and its counts are not a target
coverage claim. Descriptor modules absent from a target collection remain listed as
missing; the report does not assume target applicability from module names.
No status changes `runtimeActivationComplete`, and AB10 remains deferred.

### Editor native link availability

Collection records `linkEvidence` from the installed owning module's exact PE
export name and import-library entry, using libclang's `mangledName` without
reconstructing or approximating the ABI name. Direct emission skips unavailable
symbols, including `symbol-not-exported-by-module`, and project reports require
`linkProof.scheme=module-export-table-v1`. Snapshots are cached under the consumer
project's `Intermediate/AngelscriptAutoBind/ExportCache`; binary, import-library
and engine-version hashes invalidate the cache. Source eligibility counts remain
separate from these emission decisions. This Editor proof does not prove
monolithic Game object availability; existing Game policy remains in force.

### Extended native signatures

`[AngelscriptAutoBind] bBindExtendedNativeSignatures` (default `True`) selects the classifier table. `False`
restores the 0.4.0 classification and emission byte for byte. Enabled, two blockers are relaxed:

- Public virtual calls on registered UObject owners (`registered-object-native-virtual-call`) also accept
  class/struct-prefixed registered UObject pointers, script-registered by-value templates and value-type references.
  Protected, non-UObject, inline (with a new shape), wide-enum and `&&`/pointer/enum/UObject reference shapes stay curated.
- Non-virtual calls whose reference parameters are value types become `known-value-reference-signature`.

A value-type reference is a scalar, a registered USTRUCT/value type, `FString`/`FName`/`FText` or `TArray<E>` with a
runtime-proven element. It binds the caller's address, never a temporary: `const T&` is `&in`, a non-const `T&` whose
parameter name matches `^[Oo]ut[A-Z_0-9]` or is exactly `Out` is `&out`, every other `T&` is `&inout`.
Each argument's storage is checked at registration; a mismatch skips that binding and logs it.

New shapes are emitted in their own shard family (`*-extended-NNN.cpp`: virtual calls in `Values`, value references in
`Direct`), numbered after every published source, so published shards keep their bytes. Audited signatures
(`binding_exceptions.json`) keep priority over the synthesized route.

An extended virtual row skips its binding when another planned owner of the same slot is an ancestor of its class, as the
published rows do. The published rows spell every such owner inside each row's guard (text and bracket nesting grow with the
square of a slot's owner count). Extended rows call one generated `*_PlannedPeers<batch>_<slot>` table function per slot
instead: the same ordered OR of module-mode and ancestor checks, owners guarded by `WITH_EDITOR` where they only exist there.

Script virtual-override slots are not a classifier input. `emit_project` turns every direct call binding that would
shadow a slot listed in the project's `Virtuals` (`args.script_virtual_slots`, see `Docs/ProjectBindings.md`) into
`excluded` / `script-virtual-override-slot`, published and extended rows alike; with the switch off the extended shapes are
not direct, so only the 0.4.0 rows are ever excluded.

### Private header cache

The launcher keeps verified single-header results outside project `Intermediate`:
`%LOCALAPPDATA%/Cuviss/AutoBind/HeaderCache-v1` on Windows, or
`$XDG_CACHE_HOME/Cuviss/AutoBind/HeaderCache-v1` (default `~/.cache`) elsewhere.
Set `SOLOAS_AUTOBIND_HEADER_CACHE` for a private pool directory, or use the
launcher's `--header-cache` argument. These files contain engine-derived IR:
keep them local or in the private pool; never include them in public packages,
public CI artifacts, or source control. Removing this directory forces collection.

Keys retain physical roots and expanded command identity, header content,
engine Build.version, target/platform/configuration/provenance, collector source,
helper bytes and adjacent frontend libraries. Catalog content and selection lists
are validated by refresh/generation and are not AST cache inputs. Cross-root
reuse is deliberately conservative: a changed physical root misses.

Each collection sweep rehashes the complete observed dependency closure (including
SDK and resource headers from declaration and semantic proof translation units)
and checks include-directory membership for new/shadowing/missing files. The
existing in-process `CollectionSession` shares these verified content hashes,
collector/frontend hashes and directory listings across headers in that sweep.
Inputs must remain unchanged during a sweep, as required by its command and
content caches; a new refresh creates a new session and reads/enumerates them
again. Standalone launcher calls validate independently. Every hit still checks
its own identity and payload hash. No filesystem timestamp is used as proof,
and no directory/content validation state persists across refreshes. Publication uses atomic
replacement and per-key OS locks so concurrent readers/writers cannot expose
partial JSON or conflict with Windows replacement. Cached JSON
preserves field order and the launcher publishes the same bytes on a hit.
Private absolute dependency paths stay in the receipt, never in published IR.

With adjacent frontend libraries, commands that use default include paths incur
one probe per compile command per sweep. Caching checks the frontend's reported
search order, directory membership and toolchain environment without changing
normal parse arguments or output. If the probe fails, reports inconsistent or
incomplete paths, or reports framework paths, collection proceeds without caching.
PCH inputs are also collected without caching. MSVC-compatible CMake builds use
`/Brepro` at compile and link time with incremental linking disabled to keep the
existing binary authentication stable across identical helper rebuilds.
