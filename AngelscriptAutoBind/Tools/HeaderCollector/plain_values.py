# SPDX-License-Identifier: MPL-2.0
"""Static registration of public, concrete native records without UHT identity."""
import pathlib
import copy
import re

import module_collect as mc


def linkable(member):
    return (member.get('access') == 'public' and not member.get('deleted')
            and (member.get('inline') or member.get('linkEvidence', {}).get('status') == 'exported'))


def candidates(report, require_targets=True):
    existing = mc.registered_runtime_types(report)
    members = {}
    for symbol in report['symbols']:
        members.setdefault(symbol.get('owner'), []).append(symbol)
    accepted, rejected = [], []
    for symbol in report['symbols']:
        if (symbol.get('kind') != 'type' or not symbol.get('definition')
                or symbol.get('reflectionKind') or symbol.get('access') != 'public'
                or symbol.get('declarationKind') not in {'StructDecl', 'ClassDecl', 'ClassTemplate', 'ClassTemplatePartialSpecialization'}):
            continue
        name = symbol['canonicalName']
        reason = None
        if name in existing:
            reason = 'existing-native-type-registration'
        elif symbol.get('templateDependent') or symbol.get('templateInstantiated') or '<' in name:
            reason = 'template-not-instantiated'
        elif not re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', name):
            reason = 'native-type-name-not-script-compatible'
        elif symbol.get('generated') or symbol.get('deprecated'):
            reason = 'generated-or-deprecated-type'
        elif require_targets and not symbol.get('targetAvailability'):
            reason = 'type-target-availability-unknown'
        else:
            destructor = next((s for s in members.get(name, []) if s.get('declarationKind') == 'Destructor'), None)
            if destructor and not linkable(destructor):
                reason = ('plain-destructor-inaccessible' if destructor.get('access') != 'public' or destructor.get('deleted')
                          else 'plain-destructor-not-linkable')
        if not reason and require_targets:
            proof = symbol.get('plainCompilerProof') or {}
            if proof.get('version') != 1:
                reason = 'plain-compiler-proof-missing'
            elif not proof.get('complete'):
                diagnostic = proof.get('diagnostics', {}).get('complete', '')
                reason = ('plain-incomplete-type' if not diagnostic or 'incomplete' in diagnostic
                          else 'plain-owner-include-unresolved')
            elif not proof.get('destruct'):
                reason = 'plain-destructor-not-instantiable'
            elif not proof.get('fields'):
                reason = 'plain-field-not-addressable'
        if not reason and symbol.get('plainLinkRejection'):
            reason = symbol['plainLinkRejection']['reason']
        if reason:
            rejected.append(dict(symbol=mc.identity(symbol), type=name, reason=reason))
        else:
            accepted.append(symbol)
    return sorted(accepted, key=mc.identity), rejected


def availability_symbols(report):
    records, _ = candidates(report, require_targets=False)
    names = {s['canonicalName'] for s in records}
    return records + [s for s in report['symbols'] if s.get('owner') in names
                      and s.get('access') == 'public' and s.get('kind') in {'method', 'data-member'}]


DEPENDENT_CALL = 'generated-plain-dependent-call'
DEPENDENCY_COOKIE = 'SoloAS.AutoBind.PlainNative:'


def dependency_calls(report):
    """Identify by-value uses of concrete generated records, without granting target availability."""
    runtime = mc.registered_runtime_types(dict(report, generatedPlainTypeNames=[]))
    directory = report.get('runtimeTypeDirectory', {})
    objects = set(directory.get('nativeObjectTypeNames', []))
    structs = set(directory.get('ownedValueTypeNames', []))
    records = {s['canonicalName'] for s in candidates(dict(report, generatedPlainTypeNames=[]), require_targets=False)[0]}
    definitions, members = {}, {}
    for s in report['symbols']:
        if s.get('kind') == 'type' and s.get('definition'):
            definitions.setdefault(s['canonicalName'], []).append(s)
        if s.get('owner'):
            members.setdefault(s['owner'], []).append(s)
    enabled = set(report.get('enabledBindingModules', []))
    for symbol in report['symbols']:
        if (symbol.get('disposition') != 'curated'
                or symbol.get('reason') not in {'owner-type-registration-required', 'dependency-type-registration-required'}
                or symbol.get('access') != 'public' or symbol['declaringModule'] not in enabled
                or any(symbol.get(flag) for flag in ('inline', 'virtual', 'final', 'templateDependent',
                    'templateInstantiated', 'variadic', 'generated', 'deleted', 'deprecated', 'reflectionKind',
                    'nativeSignatureAudit', 'nativeLinkRejection'))
                or symbol.get('refQualifier', 0) > 0 or mc.non_bindable_operator(symbol)
                or symbol.get('declarationKind') not in {'CXXMethod', 'FunctionDecl'}
                or symbol.get('linkEvidence', {}).get('status') != 'exported'):
            continue
        used = {}
        values = [symbol['returnType'], *[p['type'] for p in symbol.get('parameters', [])]]
        for index, value in enumerate(values):
            canonical = mc.base_type(dict(value, sourceSpelling=value['canonicalName']))
            source = mc.base_type(value)
            if (value.get('reference') or value.get('pointer') or value.get('enumUnderlyingBytes')
                    or any(c in spelling for c in '*&<>()[]' for spelling in
                           (value['canonicalName'], value.get('sourceSpelling', '')))
                    or any(re.search(r'\bvolatile\b', spelling) for spelling in
                           (value['canonicalName'], value.get('sourceSpelling', '')))):
                break
            if canonical in mc.SCALARS - {'char', 'void'} or (canonical == 'void' and index == 0):
                continue
            if canonical == source and canonical in {'FName', 'FString'} & runtime:
                continue
            if canonical not in records:
                break
            used.setdefault(canonical, set()).add('return' if index == 0 else 'parameter')
        else:
            owner = symbol.get('owner', '')
            instance = symbol['declarationKind'] == 'CXXMethod' and not symbol.get('static')
            reflected = None
            if instance and owner in records:
                used.setdefault(owner, set()).add('owner')
            elif instance:
                kind = symbol.get('ownerReflectionKind')
                if not ((kind == 'UCLASS' and owner in objects) or (kind == 'USTRUCT' and owner in structs)):
                    continue
                rows = definitions.get(owner, [])
                static_name = 'StaticClass' if kind == 'UCLASS' else 'StaticStruct'
                accessors = [s for s in members.get(owner, []) if s['canonicalName'] == owner + '::' + static_name]
                if len(rows) != 1 or len(accessors) != 1 or rows[0].get('reflectionKind') != kind:
                    continue
                accessor = accessors[0]
                if accessor.get('linkEvidence', {}).get('status') != 'exported' and not (
                        kind == 'UCLASS' and accessor.get('inline') and accessor.get('definition')):
                    continue
                reflected = (rows[0], accessor)
            if used:
                yield symbol, used, definitions, members, reflected


def dependency_check_source(symbol):
    import generate_tests as gt
    conditions = []
    for name, row in sorted(symbol['plainDependencies'].items()):
        if row['module'] != symbol['declaringModule']:
            conditions.append('Registry.GetModuleMode(FName(TEXT("' + row['module'] + '"))) == EAutoBindModuleMode::Direct')
        conditions.append('AutoBindPlainDependencyReady<' + name + '>(Engine, "' + name + '", '
                          + ('true' if set(row['roles']) - {'owner'} else 'false') + ')')
    if symbol.get('plainDependencyReflectedOwner'):
        owner = symbol['owner']
        kind = symbol['ownerReflectionKind']
        identity = ('GetClass() == ' + owner + '::StaticClass()' if kind == 'UCLASS' else
                    'GetUnrealStruct() == ' + owner + '::StaticStruct()')
        conditions.append('[&] { const int Id = Engine->GetTypeIdByDecl("' + owner + '"); '
                          'return Id >= 0 && FAngelscriptTypeUsage::FromTypeId(Id).' + identity + '; }()')
    return ('        if (!(' + ' && '.join(conditions) + ')) { '
            + gt.conditional_skip_statement(symbol, 'plain-dependency-provider-unavailable') + ' return; }')


DEPENDENCY_CHECKS = r'''
template<class T> static bool AutoBindPlainDependencyReady(asIScriptEngine* Engine, const char* Name, bool Copy) {
    FAngelscriptBinds::FNamespace Global("");
    const int Id = Engine->GetTypeIdByDecl(Name);
    if (Id < 0) return false;
    auto Usage = FAngelscriptTypeUsage::FromTypeId(Id);
    // The alias is registered only by the Plain declaration for this exact name.
    const FString Provider = TEXT("AB_PLAIN_COOKIE") + FString(ANSI_TO_TCHAR(Name));
    if (!Usage.IsValid() || Usage.Type != FAngelscriptType::GetByAngelscriptTypeName(Provider)) return false;
    return Usage.GetValueSize() == sizeof(T) && Usage.GetValueAlignment() == alignof(T)
        && Usage.CanConstruct() && Usage.CanDestruct() && (!Copy || Usage.CanCopy());
}
'''.replace('AB_PLAIN_COOKIE', DEPENDENCY_COOKIE)


def public_definition(record):
    path = record.get('definitionIncludeHeader') or record['headerPath']
    parts = pathlib.PurePosixPath(path).parts
    return (bool({'Public', 'Classes'} & set(parts))
            and not {'private', 'internal'} & {p.casefold() for p in parts}
            and pathlib.PurePosixPath(path).suffix in {'.h', '.hpp'})


def dependency_shape(value):
    return dict(value, sourceSpelling=value['canonicalName'])


def prepare_dependency_calls(report, pending, check_dependencies):
    """Reuse selected Plain providers; never let one callable create an unproved type."""
    records = {s['canonicalName']: s for s in candidates(dict(report, generatedPlainTypeNames=[]))[0]}
    enabled = set(report.get('enabledBindingModules', []))
    bases = {e['derivedCanonicalName'] for e in report.get('inheritanceEdges', [])}
    short_names = {}
    for name in set(records) | mc.registered_runtime_types(dict(report, generatedPlainTypeNames=[])):
        short_names.setdefault(name.rpartition('::')[2].casefold(), set()).add(name)
    rejected = []

    def reject(s, name, reason):
        rejected.append(dict(symbol=mc.identity(s), type=name, reason=reason))

    for symbol, used, definitions, members, reflected in pending:
        if symbol.get('disposition') == 'direct':
            continue  # The published Plain method route already owns this callable.
        providers = {}
        for name, roles in used.items():
            record = records.get(name)
            if len(definitions.get(name, [])) != 1 or not record or not public_definition(record):
                reject(symbol, name, 'plain-dependency-definition-unavailable')
                break
            if len(short_names[name.rpartition('::')[2].casefold()]) != 1:
                reject(symbol, name, 'plain-dependency-short-name-collision')
                break
            if record['declaringModule'] not in enabled:
                reject(symbol, name, 'plain-dependency-provider-not-selected')
                break
            flags = lifecycle_flags(record, members.get(name, []))
            if not flags[0] or (roles - {'owner'} and not all(flags)):
                reject(symbol, name, 'plain-dependency-lifecycle-unavailable')
                break
            # Only return/parameter transport moves values, so only those roles need
            # the owned-storage field proof; the owner role merely receives values the
            # script already holds and keeps the default-constructible gate above.
            # A one-byte enum field is a trivially copyable owned scalar.
            if set(roles) - {'owner'} and (name in bases or any(
                    not (shape := field.get('returnType')) or shape.get('pointer') or shape.get('reference')
                    or (shape.get('enumUnderlyingBytes') != 1
                        and mc.base_type(dependency_shape(shape)) not in (mc.SCALARS - {'void'}) | {'FName', 'FString'})
                    or any(c in shape['canonicalName'] for c in '*&<>()[]')
                    for field in members.get(name, []) if field.get('declarationKind') == 'FieldDecl')):
                # Plain metadata has no reference traversal or borrow owner. Do not
                # extend methods or value transport to native graphs or view records.
                reject(symbol, name, 'plain-dependency-owned-storage-unproved')
                break
            providers[name] = record
        else:
            owner_record, accessor = reflected or (None, None)
            if owner_record and (not public_definition(owner_record) or not linkable(accessor)):
                reject(symbol, owner_record['canonicalName'], 'plain-dependency-owner-identity-unproved')
                continue
            targets = []
            for target in symbol.get('targetAvailability') or []:
                if owner_record and target == 'Game' and owner_record['headerPath'].startswith('Engine/'):
                    evidence = accessor.get('gameLinkEvidence', {})
                    if not (evidence.get('headerDefinition') or evidence.get('headerInline')
                            or evidence.get('status') == 'defined'):
                        continue
                if all(target in (p.get('targetAvailability') or []) and check_dependencies(p, target)
                       for p in providers.values()) and check_dependencies(symbol, target):
                    targets.append(target)
            if 'Editor' not in targets:
                reject(symbol, symbol['canonicalName'], 'plain-dependency-target-unavailable')
                continue
            symbol['targetAvailability'] = targets
            symbol['plainDependencies'] = {name: dict(module=row['declaringModule'],
                header=row.get('definitionIncludeHeader') or row['headerPath'], roles=sorted(used[name]))
                for name, row in providers.items()}
            if owner_record:
                symbol['plainDependencyReflectedOwner'] = owner_record.get('definitionIncludeHeader') or owner_record['headerPath']
            # Do not mistake a native typedef that shares an AS spelling for a
            # distinct VM type. Both the renderer and ledger use these facts.
            symbol['returnType'] = dependency_shape(symbol['returnType'])
            symbol['parameters'] = [dict(p, type=dependency_shape(p['type'])) for p in symbol['parameters']]
            symbol['disposition'], symbol['reason'] = 'direct', DEPENDENT_CALL
    return rejected


# Type traits also cover implicit deletion and access inherited from base/member
# types. Every use is dependent, so a missing capability never instantiates it.
LIFECYCLE = r'''
template<class T, bool Default, bool Copy, bool Assign>
struct TAutoBindPlainType final : FAngelscriptType {
    FString Name;
    explicit TAutoBindPlainType(const TCHAR* InName) : Name(InName) {}
    FString GetAngelscriptTypeName() const override { return Name; }
    bool GetCppForm(const FAngelscriptTypeUsage&, FCppForm& Out) const override { Out.CppType = Name; return true; }
    bool CanConstruct(const FAngelscriptTypeUsage&) const override { return Default && std::is_default_constructible_v<T>; }
    bool NeedConstruct(const FAngelscriptTypeUsage& U) const override { return CanConstruct(U); }
    void ConstructValue(const FAngelscriptTypeUsage&, void* Address) const override {
        if constexpr (Default && std::is_default_constructible_v<T>) new(Address) T();
    }
    bool CanCopy(const FAngelscriptTypeUsage&) const override { return Copy && Assign && std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>; }
    bool NeedCopy(const FAngelscriptTypeUsage& U) const override { return CanCopy(U); }
    void CopyValue(const FAngelscriptTypeUsage&, void* Source, void* Destination) const override {
        if constexpr (Copy && Assign && std::is_copy_constructible_v<T> && std::is_copy_assignable_v<T>) *static_cast<T*>(Destination) = *static_cast<T*>(Source);
    }
    bool CanDestruct(const FAngelscriptTypeUsage&) const override { return true; }
    bool NeedDestruct(const FAngelscriptTypeUsage&) const override { return true; }
    void DestructValue(const FAngelscriptTypeUsage&, void* Address) const override { static_cast<T*>(Address)->~T(); }
    int32 GetValueSize(const FAngelscriptTypeUsage&) const override { return sizeof(T); }
    int32 GetValueAlignment(const FAngelscriptTypeUsage&) const override { return alignof(T); }
};
template<class T, bool Default, bool Copy, bool Assign>
static void AutoBindDeclarePlain(const char* Name, const TCHAR* NativeName, bool DependencyProvider = false) {
    if constexpr (std::is_destructible_v<T> && !std::is_abstract_v<T>) {
        FBindFlags Flags;
        FAngelscriptBinds::ValueClass<T>(Name, Flags);
        auto Metadata = MakeShared<TAutoBindPlainType<T, Default, Copy, Assign>>(NativeName);
        FAngelscriptType::Register(Metadata);
        if (DependencyProvider) {
            const FString Provider = TEXT("AB_PLAIN_COOKIE") + FString(NativeName);
            if (!FAngelscriptType::GetByAngelscriptTypeName(Provider).IsValid())
                FAngelscriptType::RegisterAlias(Provider, Metadata);
        }
    } else {
        UE_LOG(Angelscript, Display, TEXT("AutoBind skipped plain type %s: plain-native-lifecycle-unavailable"), NativeName);
    }
}
template<class T, bool Default, bool Copy, bool Assign>
static void AutoBindPlainLifecycle(const char* Name) {
    if constexpr (std::is_destructible_v<T> && !std::is_abstract_v<T>) {
        auto Bind = FAngelscriptBinds::ExistingClass(Name);
        if constexpr (Default && std::is_default_constructible_v<T>)
            Bind.Constructor("void f()", [](T* Address) { new(Address) T(); });
        if constexpr (Copy && std::is_copy_constructible_v<T>)
            Bind.Constructor(FString::Printf(TEXT("void f(const %s&in Other)"), ANSI_TO_TCHAR(Name)), [](T* Address, const T& Other) { new(Address) T(Other); });
        if constexpr (Assign && std::is_copy_assignable_v<T>)
            Bind.Method(FString::Printf(TEXT("%s& opAssign(const %s&in Other)"), ANSI_TO_TCHAR(Name), ANSI_TO_TCHAR(Name)), [](T& Value, const T& Other) -> T& { Value = Other; return Value; });
        Bind.Destructor("void f()", [](T* Address) { Address->~T(); });
    }
}
template<class T, class... A>
static void AutoBindPlainConstructor(const char* Name, const char* Signature) {
    if constexpr (std::is_destructible_v<T> && !std::is_abstract_v<T> && std::is_constructible_v<T, A...>)
        FAngelscriptBinds::ExistingClass(Name).Constructor(Signature, [](T* Address, A... Args) { new(Address) T(std::forward<A>(Args)...); });
}
'''.replace('AB_PLAIN_COOKIE', DEPENDENCY_COOKIE)


def lifecycle_flags(record, members):
    proof = record.get('plainCompilerProof') or {}
    if proof.get('version') == 1:
        return [proof.get(key) is True and linked and key not in record.get('plainLinkCapabilities', {}) for key, linked in
                zip(('default', 'copy', 'assign'), declared_lifecycle_flags(record, members))]
    return [False, False, False]


def declared_lifecycle_flags(record, members):
    name = record['canonicalName']
    constructors = [s for s in members if s.get('declarationKind') == 'Constructor']
    default = [s for s in constructors if not s.get('parameters') or s.get('defaultConstructor')]
    copy = [s for s in constructors if s.get('copyConstructor') or ('copyConstructor' not in s
            and len(s.get('parameters', [])) == 1 and mc.base_type(s['parameters'][0]['type']) == name
            and s['parameters'][0]['type'].get('reference')
            and '&&' not in s['parameters'][0]['type'].get('sourceSpelling', s['parameters'][0]['type']['canonicalName']))]
    assign = [s for s in members if s.get('copyAssignment') or ('copyAssignment' not in s
              and s['canonicalName'].endswith('::operator=') and len(s.get('parameters', [])) == 1
              and mc.base_type(s['parameters'][0]['type']) == name and not s['parameters'][0]['type'].get('pointer')
              and '&&' not in s['parameters'][0]['type'].get('sourceSpelling', s['parameters'][0]['type']['canonicalName']))]
    copy_enabled = not copy or any(linkable(s) for s in copy)
    assign_enabled = not assign or any(linkable(s) and
        (s['parameters'][0]['type'].get('reference') or copy_enabled) for s in assign)
    return [not constructors or any(linkable(s) for s in default), copy_enabled, assign_enabled]



# Queries run only after Runtime/MBC have finished binding template operations.
# Never instantiate the enclosing template before checking its family/subtypes.
SCRIPT_TYPE_CHECKS = r'''
static bool AutoBindPlainTemplateReady(asIScriptEngine* Engine, const char* Name, asUINT Arity) {
    FAngelscriptBinds::FNamespace Global("");
    auto* Type = Engine->GetTypeInfoByName(Name);
    return Type && (Type->GetFlags() & asOBJ_TEMPLATE) != 0 && Type->GetSubTypeCount() == Arity;
}
static bool AutoBindPlainUsageReady(asIScriptEngine* Engine, const char* Name,
                                   const TCHAR* ExpectedName, unsigned Capabilities) {
    FAngelscriptBinds::FNamespace Global("");
    const int TypeId = Engine->GetTypeIdByDecl(Name);
    if (TypeId < 0) return false;
    auto Usage = FAngelscriptTypeUsage::FromTypeId(TypeId);
    if (!Usage.IsValid()) return false;
    if (ExpectedName && Usage.Type != FAngelscriptType::GetByAngelscriptTypeName(ExpectedName)) return false;
    if ((Capabilities & 1u) && !(Usage.CanBeTemplateSubType() && Usage.CanConstruct()
            && Usage.CanCopy() && Usage.CanDestruct())) return false;
    if ((Capabilities & 2u) && !(Usage.CanHashValue() && Usage.CanCompare())) return false;
    return true;
}
'''


def script_context(report):
    records = {s['canonicalName']: s for s in candidates(dict(report, generatedPlainTypeNames=[]))[0]}
    runtime = mc.registered_runtime_types(report)
    import generate_tests as gt
    runtime.update(gt.ALIASES.get(name, name) for name in mc.SCALARS)
    runtime.update(records)
    owners = {}
    for name in runtime:
        owners.setdefault(name.rpartition('::')[2], set()).add(name)
    aliases = {name for name in records if '::' in name and len(owners[name.rpartition('::')[2]]) == 1}
    members = {}
    for symbol in report['symbols']:
        members.setdefault(symbol.get('owner'), []).append(symbol)
    capabilities = {name: lifecycle_flags(record, members.get(name, [])) for name, record in records.items()}
    return records, runtime, aliases, capabilities


def script_type_plan(value, scope, report, context=None):
    import generate_tests as gt
    records, runtime, aliases, lifecycle = context or script_context(report)
    # Both the admission check and emitted declaration consume this exact name.
    script = gt.script_type(value, scope, runtime)
    equality = set(report.get('runtimeTypeDirectory', {}).get('equalityTypeNames', []))
    if script != 'void' and not mc.existing_script_type({'canonicalName': script}, runtime, equality):
        raise gt.UnsupportedScriptType('plain-field-type-registration-required', script)
    checks = []
    def visit(name, capabilities=0):
        template = mc._template_parts(name)
        if template:
            family, arguments = template
            reason = mc.script_template_failure(family, len(arguments), runtime)
            if reason:
                raise gt.UnsupportedScriptType(reason, name)
            checks.append(dict(family=family, arity=len(arguments)))
            for index, argument in enumerate(arguments):
                required = 1 if family in mc.CONTAINER_SCRIPT_TEMPLATES else 0
                if family in {'TMap','TMultiMap','TSet'} and index == 0:
                    required |= 2
                visit(argument, required)
        elif name in records and '::' in name and name not in aliases:
            raise gt.UnsupportedScriptType('plain-subtype-short-name-collision', name)
        if name in records and capabilities & 1 and not all(lifecycle[name]):
            raise gt.UnsupportedScriptType('plain-container-subtype-lifecycle-unavailable', name)
        if name in records and capabilities & 2:
            # The generated ordinary metadata does not supply hash/equality.
            raise gt.UnsupportedScriptType('plain-container-subtype-hash-unavailable', name)
        if name != 'void':
            checks.append(dict(type=name, expected=name if name in records else None, capabilities=capabilities))
    visit(script)
    return script, checks


def script_checks_expression(checks):
    expressions = []
    for check in checks:
        if 'family' in check:
            expression = 'AutoBindPlainTemplateReady(Engine, "' + check['family'] + '", ' + str(check['arity']) + ')'
        else:
            expected = 'TEXT("' + check['expected'] + '")' if check['expected'] else 'nullptr'
            expression = 'AutoBindPlainUsageReady(Engine, "' + check['type'] + '", ' + expected + ', ' + str(check['capabilities']) + 'u)'
        if expression not in expressions:
            expressions.append(expression)
    return ' && '.join(expressions) or 'true'


def checked_member(lines, checks, symbol):
    if not checks:
        return lines
    import generate_tests as gt
    name = symbol['canonicalName']
    return ['            if (' + script_checks_expression(checks) + ') {', *lines,
            '            } else {',
            '                ' + gt.conditional_skip_statement(symbol, 'plain-script-type-or-capability-unavailable'),
            '                UE_LOG(Angelscript, Display, TEXT("AutoBind skipped plain member ' + name
            + ': plain-script-type-or-capability-unavailable"));', '            }']


def canonical_scalar_shape(value):
    canonical = value.get('canonicalName', '')
    if mc.base_type({'canonicalName': canonical}) in mc.SCALARS:
        return dict(value, sourceSpelling=canonical)
    return value


def prepare(report):
    """Expose generated owner names to the existing direct-method emitter."""
    records, _ = candidates(dict(report, generatedPlainTypeNames=[]))
    names = {s['canonicalName'] for s in records}
    report['generatedPlainTypeNames'] = sorted(names)
    context = script_context(report)
    runtime = context[1]
    for symbol in report['symbols']:
        if (symbol.get('plainDependencies') or symbol.get('nativeLinkRejection') or symbol.get('nativeSignature')
                or symbol.get('owner') not in names or symbol.get('declarationKind') != 'CXXMethod'
                or symbol.get('access') != 'public' or not linkable(symbol)
                or symbol.get('templateDependent') or symbol.get('templateInstantiated')
                or symbol.get('variadic') or symbol.get('generated') or symbol.get('deprecated')
                or symbol.get('refQualifier', 0) > 0
                or symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator')):
            continue
        types = [symbol['returnType'], *[p['type'] for p in symbol.get('parameters', [])]]
        if any(t.get('enumUnderlyingBytes', 0) > 1 for t in types):
            symbol['disposition'], symbol['reason'] = 'unsupported', 'plain-method-enum-width-unproven'
            continue
        if any('&&' in t.get('sourceSpelling', t.get('canonicalName', '')) for t in types):
            continue
        import generate_tests as gt
        try:
            symbol['plainScriptChecks'] = [check for value in types
                for check in script_type_plan(value, symbol['owner'], report, context)[1]]
        except (gt.UnsupportedScriptType, ValueError) as error:
            symbol['disposition'], symbol['reason'] = 'unsupported', getattr(error, 'reason', 'plain-script-type-shape-unproven')
            symbol['plainScriptRejection'] = dict(reason=symbol['reason'], type=getattr(error, 'spelling', symbol['canonicalName']))
            continue
        # Link eligibility was checked above; use the existing shape/lifetime
        # policy without its separate inline/vtable export gate.
        probe = dict(symbol, inline=False, virtual=False, exported=True,
            returnType=canonical_scalar_shape(symbol['returnType']),
            parameters=[dict(p, type=canonical_scalar_shape(p['type'])) for p in symbol.get('parameters', [])])
        directory = report.get('runtimeTypeDirectory', {})
        owned_values = names | set(directory.get('ownedValueTypeNames', []))
        object_types = set(directory.get('nativeObjectTypeNames', []))
        array_types = set(directory.get('nativeArrayTypeNames', []))
        disposition, reason = mc.classify(probe, {}, runtime, value_owners=names,
            owned_value_types=owned_values, native_object_types=object_types,
            native_array_types=array_types,
            # Generated plain methods keep their own admission; extended signatures
            # are not part of it except for the value-reference retry below.
            extended_signatures=False)
        references = (mc.known_value_reference_arguments(symbol, runtime, owned_values, object_types, array_types)
                      if any(p['type'].get('reference') for p in symbol.get('parameters', [])) else None)
        if (disposition != 'direct' and references
                and all(plan['abi'] == 'in' for plan in references.values())):
            # Every reference parameter is a const value-type reference (scalar,
            # named string or registered value type) and keeps its caller-owned
            # address; retry the audited extended proof and accept only that route.
            # Mutable and output-named references keep their existing policy.
            disposition, reason = mc.classify(probe, {}, runtime, value_owners=names,
                owned_value_types=owned_values, native_object_types=object_types,
                native_array_types=array_types, extended_signatures=True)
            if disposition == 'direct' and reason != mc.KNOWN_VALUE_REFERENCE_REASON:
                disposition = 'curated'
            elif disposition == 'direct':
                symbol['nativeSignature'] = dict(backend='static', arguments=references)
        if disposition == 'direct':
            symbol['disposition'], symbol['reason'] = 'direct', 'generated-plain-native-method'
    return records


def emit(args):
    # Import lazily: generate_tests owns type spelling, dependencies and target
    # guards for every static emitter, including this one.
    import generate_tests as gt
    report = args.project_report
    if hasattr(args, 'plain_records'):
        records, rejected = args.plain_records, []
    else:
        records, rejected = candidates(dict(report, generatedPlainTypeNames=[]))
        records = [s for s in records if gt.project_emission_symbol(s, args)]
        output = pathlib.Path(args.output)
        chunks = [records[i:i + 32] for i in range(0, len(records), 32)]
        expected = {output.with_name(output.stem + '-shard-%03d.cpp' % i) for i in range(len(chunks))} if len(chunks) > 1 else set()
        for stale in output.parent.glob(output.stem + '-shard-*.cpp'):
            if stale not in expected:
                stale.unlink()
        if len(chunks) > 1:
            args.project_emitted_identities = set()
            for index, chunk in enumerate(chunks):
                options = copy.copy(args)
                options.plain_records = chunk
                options.output = output.with_name(output.stem + '-shard-%03d.cpp' % index)
                rejected.extend(emit(options))
                args.project_emitted_identities.update(options.project_emitted_identities)
            output.write_text('// Native plain values are emitted in the adjacent shards.\n', encoding='utf-8')
            return rejected
    context = script_context(report)
    runtime = context[1]
    dependency_providers = {name for s in report['symbols'] for name in s.get('plainDependencies', {})}
    owned_types = set(report.get('runtimeTypeDirectory', {}).get('ownedValueTypeNames', [])) | set(report.get('generatedPlainTypeNames', []))
    equality_types = set(report.get('runtimeTypeDirectory', {}).get('equalityTypeNames', []))
    cpp_types = {s['canonicalName'] for s in report['symbols'] if s.get('kind') == 'type'}
    lines = ['// Generated native plain value declarations; do not edit.',
             '#include "AngelscriptBinds.h"', '#include "AngelscriptType.h"',
             '#include "AngelscriptManager.h"', '#include "AngelscriptManualBindCoreRegistry.h"', '#include "AngelscriptManualBindCoreAdapter.h"',
             '#include "AngelscriptInclude.h"', '#include <type_traits>', '#include <utility>', '#include <new>']
    headers = {gt.public_header_include(s.get('definitionIncludeHeader') or s['headerPath']) for s in records}
    lines += gt.registration_header_lines(records, headers)
    lines += ['namespace {', LIFECYCLE, SCRIPT_TYPE_CHECKS, 'static TSet<const asITypeInfo*> AutoBindPlainOwners;']
    declaration, lifecycle, bindings = [], [], []
    emitted = set()
    members_by_owner = {}
    for symbol in report['symbols']:
        members_by_owner.setdefault(symbol.get('owner'), []).append(symbol)
    for record in records:
        name = record['canonicalName']
        members = members_by_owner.get(name, [])
        rejected_links = getattr(args, 'external_link_rejections', {})
        destructor = next((s for s in members if s.get('declarationKind') == 'Destructor'), None)
        if destructor and mc.identity(destructor) in rejected_links:
            rejected.append(dict(symbol=mc.identity(record), type=name, reason='plain-destructor-not-linkable'))
            continue
        members = [dict(s, deleted=True) if mc.identity(s) in rejected_links else s for s in members]
        proof = record.get('plainCompilerProof') or {}
        for capability, reason in [('default', 'plain-default-not-instantiable'),
                                   ('copy', 'plain-copy-not-instantiable'),
                                   ('assign', 'plain-assignment-not-instantiable')]:
            if proof.get(capability) is False:
                diagnostic = proof.get('diagnostics', {}).get(capability, '')
                if 'operator new' in diagnostic and ('private' in diagnostic or 'protected' in diagnostic):
                    reason = 'plain-placement-new-inaccessible'
                rejected.append(dict(symbol=mc.identity(record), type=name, reason=reason))
        for capability, failure in record.get('plainLinkCapabilities', {}).items():
            rejected.append(dict(symbol=mc.identity(record), type=name, capability=capability, **failure))
        flags = ', '.join(str(f).lower() for f in lifecycle_flags(record, members))
        namespace, _, short = name.rpartition('::')
        guard = gt.target_guard(record)
        begin = ['#if ' + guard] if guard else []
        end = ['#endif'] if guard else []
        condition = ('Registry.GetModuleMode(FName(TEXT("' + record['declaringModule']
                     + '"))) == EAutoBindModuleMode::Direct')
        declaration += begin + ['    if (' + condition + ') {',
            '        FAngelscriptBinds::FNamespace Scope("' + namespace + '");',
            '        if (!Engine->GetTypeInfoByDecl("' + name + '")) {',
            '            AutoBindDeclarePlain<' + name + ', ' + flags + '>("' + short + '", TEXT("' + name + '")'
            + (', true' if name in dependency_providers else '') + ');',
            '            if (auto* Type = Engine->GetTypeInfoByDecl("' + name + '")) AutoBindPlainOwners.Add(Type);',
            '        }', '    }'] + end
        if namespace:
            # Runtime concatenates the full owner into each helper function name.
            declaration += begin + ['    if (' + condition + ') {',
                '        FAngelscriptBinds::FNamespace Push("__Evt_PushArgument__' + namespace + '");',
                '        FAngelscriptBinds::FNamespace PushRef("__Evt_PushArgumentRef__' + namespace + '");']
            if name in context[2]:
                declaration += ['        auto Metadata = FAngelscriptType::GetByAngelscriptTypeName(TEXT("' + name + '"));',
                    '        if (Metadata.IsValid() && !FAngelscriptType::GetByAngelscriptTypeName(TEXT("' + short + '")).IsValid())',
                    '            FAngelscriptType::RegisterAlias(TEXT("' + short + '"), Metadata.ToSharedRef());']
            declaration += ['    }'] + end
        lifecycle += begin + ['    if (' + condition + ') {',
            '        FAngelscriptBinds::FNamespace Scope("' + namespace + '");',
            '        auto* Type = Engine->GetTypeInfoByDecl("' + name + '");',
            '        if (Type && AutoBindPlainOwners.Contains(Type))',
            '            AutoBindPlainLifecycle<' + name + ', ' + flags + '>("' + short + '");',
            '    }'] + end
        # Keep Existing/Manual owners untouched even if they appeared after the
        # snapshot. The exact custom type marks declarations owned by this TU.
        bindings += begin + ['    if (' + condition + ') {',
            '        FAngelscriptBinds::FNamespace Scope("' + namespace + '");',
            '        auto* Type = Engine->GetTypeInfoByDecl("' + name + '");',
            '        if (Type && AutoBindPlainOwners.Contains(Type)) {']
        for member in members:
            if member.get('access') != 'public' or member.get('deleted') or member.get('templateDependent'):
                continue
            if member.get('targetAvailability') not in (['Editor'], ['Editor', 'Game']):
                continue
            member_start = len(bindings)
            if member.get('plainScriptRejection'):
                rejected.append(dict(symbol=mc.identity(member), **member['plainScriptRejection']))
                continue
            if member.get('declarationKind') == 'FieldDecl':
                value = member.get('returnType', {})
                if member.get('bitField') or value.get('reference') or value.get('pointer'):
                    rejected.append(dict(symbol=mc.identity(member), type=name, reason='plain-field-not-addressable'))
                    continue
                if value.get('enumUnderlyingBytes', 0) > 1:
                    rejected.append(dict(symbol=mc.identity(member), type=value.get('canonicalName', ''), reason='plain-field-enum-width-unproven'))
                    continue
                try:
                    script, checks = script_type_plan(value, name, report, context)
                except (gt.UnsupportedScriptType, ValueError) as error:
                    rejected.append(dict(symbol=mc.identity(member), type=value.get('sourceSpelling', value.get('canonicalName', '')),
                                         reason=getattr(error, 'reason', 'plain-script-type-shape-unproven')))
                    continue
                field = member['canonicalName'].rsplit('::', 1)[-1]
                bindings += checked_member(['            FAngelscriptBinds::ExistingClass("' + short + '").Property("'
                                + script + ' ' + field + '", offsetof(' + name + ', ' + field + '));'], checks, member)
                emitted.add(mc.identity(member))
            elif (member.get('declarationKind') == 'Constructor' and member.get('parameters')
                  and linkable(member) and member.get('plainConstructorProven') is True):
                params = member['parameters']
                if any('&&' in p['type'].get('sourceSpelling', p['type'].get('canonicalName', '')) for p in params):
                    continue
                if len(params) == 1 and mc.base_type(params[0]['type']) == name:
                    continue  # The dependent lifecycle template owns copy.
                try:
                    plans = [script_type_plan(p['type'], name, report, context) for p in params]
                    if not all(mc.value_constructor_parameter(canonical_scalar_shape(p['type']), runtime, owned_types)
                               for p, plan in zip(params, plans)):
                        raise gt.UnsupportedScriptType('plain-constructor-input-shape-unproven', name)
                    script = ', '.join(plan[0] + ' Arg' + str(i) for i, plan in enumerate(plans))
                    native = ', '.join(gt.native_cpp_type(p['type'], name, cpp_types) for p in params)
                except (gt.UnsupportedScriptType, ValueError) as error:
                    rejected.append(dict(symbol=mc.identity(member), type=name,
                        reason=getattr(error, 'reason', 'plain-constructor-input-shape-unproven')))
                    continue
                bindings += checked_member(['            AutoBindPlainConstructor<' + name + ', ' + native + '>("'
                                + short + '", "void f(' + script + ')");'], [c for plan in plans for c in plan[1]], member)
                emitted.add(mc.identity(member))
            member_guard = gt.target_guard(member)
            if len(bindings) > member_start and member_guard:
                bindings.insert(member_start, '#if ' + member_guard)
                bindings.append('#endif')
        bindings += ['        }', '    }'] + end
        emitted.add(mc.identity(record))
    for suffix, order, body in [('Declarations', 'Early + 2', declaration), ('Lifecycle', 'Early + 3', lifecycle),
                                ('Members', 'Late + 19000', bindings)]:
        if not body:
            continue
        lines += ['AS_FORCE_LINK const FAngelscriptBinds::FBind Bind_AutoBindPlain' + suffix + '(',
                  '    (int32)FAngelscriptBinds::EOrder::' + order + ', [] {',
                  '    using namespace AngelscriptAutoBind;',
                  '    const auto& Registry = FAutoBindRegistry::Get();',
                  '    if (!Registry.IsEnabled()) return;',
                  '    auto* Engine = FAngelscriptManager::Get().GetScriptEngine();', *body, '});']
    lines += ['}']
    pathlib.Path(args.output).write_text('\n'.join(lines) + '\n', encoding='utf-8')
    args.project_emitted_identities = emitted
    return rejected
