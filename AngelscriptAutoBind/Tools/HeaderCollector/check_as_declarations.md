# Offline AS declaration preflight

Run after generation and before the native build/Editor launch. Python 3 and its standard library suffice; no UE install or running Editor is needed.

```sh
python3 -B Tools/HeaderCollector/check_as_declarations.py \
  --cpp path/to/GeneratedPlain.cpp \
  --cpp path/to/GeneratedDirect.cpp \
  --catalog path/to/native-catalog.json.gz \
  --output path/to/as-preflight.json
```

Pass every generated shard explicitly with repeated `--cpp`; the tool does not recursively search a project. Use a native catalog from the matching dependency/configuration baseline. The tool does not assert that a supplied catalog matches the candidate. File parsing runs concurrently; replay runs serially because registration order and first template instantiation are shared state. Equal-priority events retain input-file order, which does not prove Runtime cross-TU ordering.

Exit codes: 0 means no findings within the supported checks, 1 means findings (including unproven capabilities), 2 means invalid input. The output contains each finding's file, line, declaration, owner, order, category and explanation, plus input SHA256 values. External inputs use `external/<content-hash-prefix>/<basename>` identifiers, avoiding machine-specific paths. These refer to the corresponding CLI inputs.

The C++ reader supports literal AutoBind `FBind` callbacks, `FNamespace`, `AutoBindDeclarePlain`, lifecycle/constructor calls, `RegisterAlias`, `ExistingClass().Property`, `.Method`, and `BindGlobalFunction`. It synthesizes the Runtime `Bind_BlueprintEvent` value/ref push declarations at Late for generated metadata with default/copy/assignment capabilities. It models Early=-100, Normal=0, Late=100 and flags `TSubclassOf` instantiation before Late-10. It does not execute C++, preprocessor conditions, runtime capability guards or native template callbacks. Conditional registrations are treated as potentially active; generated C++ trait flags are upper bounds rather than native proof.

Checks cover balanced declaration delimiters, registered template family/arity, visible types, metadata short-name aliases, template subtype lifecycle readiness, missing function namespaces, duplicate signatures, default-argument overlap and numeric overload risk. Comparisons include existing global functions and owner methods from the catalog. Identity-guarded matching signatures are excluded. Numeric risks are warnings, not a claim that every call is ambiguous. Reference/const parameter details are simplified and user-defined conversions/inheritance ranking are not fully modeled; this is a conservative static gate, not an AngelScript compiler or an equivalence certificate.

A catalog proves names and template arity, not native callback availability, subtype construction/copy/hash abilities or registration stage. Such gaps remain findings. In particular, `TSharedPtr`, `TWeakPtr`, `TUniquePtr` and `TRawPtr` adapters require runtime callback evidence; arity alone does not prove them usable.

For exact stage and capability facts, use an ordered event manifest:

```json
{
  "events": [
    {"kind":"type", "name":"Value", "metadata":"Value", "capabilities":[true,true,true], "order":-98, "file":"Generated.cpp", "line":10},
    {"kind":"lifecycle", "name":"Value", "order":-97, "file":"Generated.cpp", "line":20},
    {"kind":"property", "owner":"Owner", "declaration":"TArray<Value> Items", "order":19100, "file":"Generated.cpp", "line":30}
  ]
}
```

Use `--manifest declarations.json` alone or alongside generated sources. Supported event kinds are `namespace`, `alias`, `type`, `lifecycle`, `property`, `method`, `global`, and `call`. A type may declare `arity` for a template. Capability flags mean default construction, copy construction and copy assignment. Every event carries `order`, `file` and `line`; input order breaks ties. A `call` carries `name`, optional `owner`, and `arguments` containing normalized AS type names. It checks a limited exact/numeric/UClass-to-TSubclassOf conversion model against registered candidates, including the early-instantiation hazard. Explicit calls are required; arbitrary AS scripts are not parsed.

Historical diagnosis can replay only failed Register operands:

```sh
python3 -B Tools/HeaderCollector/check_as_declarations.py \
  --failed-log path/to/editor.log --catalog path/to/native-catalog.json.gz \
  --output path/to/historical-replay.json
```

This ignores surrounding diagnostics and error codes. The log supplies declarations and line locations, not a ground-truth classifier. The inferred historical stages are specific to AutoBind plain Early+3 fields, Runtime Late helpers and Late+20000 methods. This mode measures recall over known failures only; it cannot establish false-positive rate, clean-input coverage or the exact failing native callback. Use `--cpp` or an explicit manifest for new candidates.

```sh
python3 -B -m unittest discover -s Tools/HeaderCollector/tests -p test_as_declarations.py
```
