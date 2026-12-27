#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Collect public module headers using real UBT consumer compilation actions."""
import argparse
import ast
import collections
import concurrent.futures
import configparser
import contextlib
import functools
import gzip
import hashlib
import heapq
import itertools
import json
import os
import pathlib
import random
import re
import subprocess
import sys
import shutil
import time

import launcher
import project_selection
import module_exports
from declaration_proofs import VALUE_OPERATOR_NAMES, prove_value_constructor_declarations

HERE = pathlib.Path(__file__).resolve().parent
DEFAULT_MODULES = ['Engine', 'GameplayTags', 'AssetRegistry', 'EnhancedInput', 'GameplayAbilities', 'SlateCore']
CANDIDATE_PLUGINS = ['GameplayAbilities', 'EnhancedInput', 'CommonUI', 'ModularGameplay', 'GameFeatures',
                     'StateTree', 'Niagara', 'PCG', 'MassEntity', 'MassGameplay', 'MassAI', 'MassCrowd']
MISSING_INCLUDE = re.compile(r"['\"](?P<include>[^'\"\r\n]+)['\"] file not found")
SCALARS = {'void', 'bool', 'char', 'signed char', 'unsigned char', 'short', 'unsigned short', 'int',
           'unsigned int', 'long long', 'unsigned long long', 'float', 'double', 'int8', 'uint8', 'int16',
           'uint16', 'int32', 'uint32', 'int64', 'uint64'}
UHT_GLUE_NAME = re.compile(
    r'^(exec[A-Z]|Z_Construct_|__VTableCtorCaller$|__DefaultConstructor$|StaticClass$|'
    r'StaticStruct$|StaticPackage$|StaticConfigName$|StaticClassFlags$|StaticClassCastFlags$|'
    r'GetPrivateStaticClass$|StaticEnum$|__Internal_|_get_|_set_|AddReferencedObjects$)')
UHT_OPERATORS = {'operator new', 'operator delete', 'operator new[]', 'operator delete[]', 'operator<<'}
INCLUDED_THROUGH_HEADER_MAPPINGS = {
    ('Engine', 'Engine/Source/Runtime/Engine/Public/HLOD/HLODBatchingPolicy.h'): {
        'convention': '// HEADER_UNIT_SKIP - Included through other',
        'includers': [
            {'header': 'Engine/Source/Runtime/Engine/Classes/Components/PrimitiveComponent.h',
             'line': 31},
            {'header': 'Engine/Source/Runtime/Engine/Classes/Animation/AnimBank.h',
             'line': 8},
        ],
    },
}

# These Engine headers require an ordinary consumer context rather than a C++
# header unit.  The collector still has to successfully parse each target;
# a failed parse remains an incomplete module, not an availability proof.
ENGINE_HEADER_UNIT_CONSUMER_CANDIDATES = {
    'Engine/Source/Runtime/Engine/Public/Animation/AnimMTStats.h',
    'Engine/Source/Runtime/Engine/Public/Engine/ICookInfo.h',
    'Engine/Source/Runtime/Engine/Public/HLOD/HLODBatchingPolicy.h',
    'Engine/Source/Runtime/Engine/Public/Materials/MaterialInstanceUpdateParameterSet.h',
    'Engine/Source/Runtime/Engine/Public/Net/Iris/ReplicationSystem/ReplicationSystemUtil.h',
}


def read(path):
    path = pathlib.Path(path)
    text = path.read_text(encoding='utf-8-sig')
    if path.suffix == '.uplugin':
        # UE descriptors permit comments and trailing commas. Preserve strings
        # (including URL slashes and quoted punctuation) while removing both.
        text = re.sub(r'("(?:\\.|[^"\\])*")|//[^\r\n]*|/\*[\s\S]*?\*/',
                      lambda m: m.group(1) or '', text)
        text = re.sub(r'("(?:\\.|[^"\\])*")|,\s*(?=[}\]])', lambda m: m.group(1) or '', text)
    try:
        return json.loads(text)
    except ValueError as error:
        raise ValueError(str(path) + ': ' + str(error)) from error


def write(path, value):
    path = pathlib.Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=True, indent=2) + '\n', encoding='utf-8')


class RuntimeTypeNames(set):
    """Registered names and the template-family facts from their same snapshot."""
    def __init__(self, names=(), template_families=None, object_types=()):
        super().__init__(names)
        self.template_families = template_families
        self.object_types = frozenset(object_types)


def registered_runtime_types(report):
    directory = report.get('runtimeTypeDirectory', {})
    return RuntimeTypeNames([*directory.get('nativeTypeNames', []), *report.get('generatedPlainTypeNames', [])], directory.get('scriptTemplateFamilies'), directory.get('nativeObjectTypeNames', []))


def script_template_failure(family, arity, runtime_types):
    families = getattr(runtime_types, 'template_families', None)
    if families is None:
        return 'script-template-family-registry-unavailable'
    if family not in families:
        return 'script-template-family-not-registered'
    if families[family] != arity:
        return 'script-template-arity-mismatch'
    return None


def script_template_type_failure(value, runtime_types, scope=""):
    spelling = strip_top_level_cv(value.get('sourceSpelling') or value.get('canonicalName', ''))
    template = _template_parts(spelling)
    if not template:
        return None
    family, arguments = template
    reason = script_template_failure(family, len(arguments), runtime_types)
    if reason:
        return reason
    for argument in arguments:
        if _template_parts(argument):
            reason = script_template_type_failure({'canonicalName': argument}, runtime_types, scope)
        else:
            reason = (None if (base_type({'canonicalName': argument}) in SCALARS | runtime_types
                               or scope + '::' + base_type({'canonicalName': argument}) in runtime_types)
                      else 'script-template-argument-not-registered')
        if reason:
            return reason
    return None


def runtime_type_directory(path, generated_modules=None):
    """Read the current complete native type/enum directory from the MCP snapshot."""
    path = pathlib.Path(path)
    if path.suffix == '.gz':
        with gzip.open(path, 'rt', encoding='utf-8-sig') as handle:
            catalog = json.load(handle)
    else:
        catalog = read(path)
    snapshot = catalog.get('current', catalog)
    schema = snapshot.get('schema')
    if schema is not None and schema != 'angelscript-auto-bind-provider-metadata-v1':
        raise ValueError('unsupported runtime type catalog schema: ' + str(schema))
    snapshot_id = snapshot.get('snapshot_id')
    if not isinstance(snapshot_id, str) or not snapshot_id.startswith('as-api-snapshot-v4:sha1='):
        raise ValueError('runtime type catalog must be a ready v4 MCP snapshot')
    symbols = snapshot.get('symbols')
    if not isinstance(symbols, list):
        raise ValueError('runtime type catalog has no symbol directory')
    counts = snapshot.get('counts', {})
    expected = counts.get('indexed_symbols', snapshot.get('total_matches'))
    if expected is None and catalog.get('schema') == 'angelscript-auto-bind-provider-metadata-v1':
        expected = len(symbols)
    if expected is None or expected != len(symbols):
        raise ValueError('runtime type catalog is incomplete: expected %s symbols, found %d'
                         % (expected, len(symbols)))
    if generated_modules is None:
        generated_modules = project_selection.generated_binding_modules()
    snapshot_symbol_count = len(symbols)
    # A full consumer snapshot includes its previous generated output. Those
    # entries cannot prove that a provider survives regenerating that output.
    symbols = [s for s in symbols if s.get('source_module') not in generated_modules]
    families = {}
    has_template_facts = False
    for symbol in symbols:
        if symbol.get('kind') != 'type' or symbol.get('origin') != 'cpp' or symbol.get('available') is False:
            continue
        if 'scriptTemplateArity' in symbol:
            arity = symbol['scriptTemplateArity']
            if type(arity) is not int or arity < 0:
                raise ValueError('invalid runtime script template arity')
            has_template_facts = True
            if arity:
                name = (symbol.get('namespace', '') + '::' if symbol.get('namespace') else '') + symbol['name']
                if name in families and families[name] != arity:
                    raise ValueError('conflicting runtime script template arity: ' + name)
                families[name] = arity
    names = RuntimeTypeNames(template_families=families if has_template_facts else None)
    equality_types = set()
    type_count = 0
    for symbol in symbols:
        if symbol.get('kind') == 'method' and symbol.get('name') == 'opEquals' \
                and symbol.get('owner') and symbol.get('available') is not False:
            equality_types.add(symbol['owner'])
        if symbol.get('origin') != 'cpp' or symbol.get('kind') not in {'type', 'enum', 'typedef'}:
            continue
        if symbol.get('available') is False:
            continue
        name = symbol.get('name', '').strip()
        if not name:
            continue
        namespace = symbol.get('namespace', '').strip()
        names.add(name)
        if namespace:
            names.add(namespace + '::' + name)
        type_count += 1
    if type_count == 0:
        raise ValueError('runtime type catalog contains no native types')
    native_array_types = set()
    for symbol in symbols:
        if (symbol.get('origin') != 'cpp' or symbol.get('available') is False
                or symbol.get('registered') is not True):
            continue
        # A registered Runtime signature is a concrete array-use witness: the
        # TArray binder validated its single element subtype and lifecycle.
        native_array_types.update(array_type_names_in_declaration(symbol.get('declaration', '')))
    return names, {'snapshotId': snapshot_id, 'nativeTypeEntries': type_count, 'symbolCount': snapshot_symbol_count,
                   'excludedGeneratedModules': sorted(generated_modules),
                   'excludedGeneratedEntries': snapshot_symbol_count - len(symbols),
                   'nativeTypeNames': sorted(names),
                   **({'scriptTemplateFamilies': families} if has_template_facts else {}),
                   'nativeArrayTypeNames': sorted(native_array_types),
                   'nativeObjectTypeNames': sorted({s['name'] for s in symbols
                       if s.get('origin') == 'cpp' and s.get('kind') == 'type' and s.get('registered') is True
                       and s.get('available') is not False and s.get('nativeReflectionKind') == 'UCLASS'}), 'equalityTypeNames': sorted(equality_types),
                   'fileSha256': launcher.digest_file(path),
                   'nativeProperties': [s for s in symbols if s.get('kind') == 'property'
                       and s.get('available') is not False],
                   'nativeVirtualMethods': [{k: s[k] for k in ('kind', 'owner', 'name', 'declaration', 'available',
                       'registered', 'registrationSource', 'nativeReflectionPath', 'declaringModule') if k in s}
                       for s in symbols if s.get('kind') == 'method' and s.get('available') is not False],
                   'constObjectHandleMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('available') is not False and re.search(r'\(\s*\)\s*const\s*$', s.get('declaration', ''))],
                   'valueEqualityMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('name') == 'opEquals' and s.get('available') is not False],
                   'objectValueScalarMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('available') is not False and s.get('declaration', '').endswith(' const')],
                   'objectIntBoolMethods': [s for s in symbols if s.get('kind') == 'method'
                       and re.fullmatch(r'bool\s+\w+\(\s*(?:int|int32)(?:\s+\w+)?\s*\)\s*const',
                                        s.get('declaration', '').strip())],
                   'objectStringBoolMethods': [s for s in symbols if s.get('kind') == 'method'
                       and re.fullmatch(r'bool\s+\w+\(\s*const\s+FString\s*&(?:in)?(?:\s+\w+)?\s*\)\s*const',
                                        s.get('declaration', '').strip())],
                   'mappingMutatorMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FPlayerKeyMapping' and s.get('name') in MAPPING_CONST_REF_MUTATORS],
                   'builtinAttributeMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') in BUILTIN_ATTRIBUTE_OWNERS
                       and s.get('name') in {'MakeAdditive', 'Interpolate'}],
                   'motionEventMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FMotionEvent' and s.get('name') in MOTION_VECTOR_GETTERS],
                   'actionInstanceArrayMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FInputActionInstance' and s.get('name') in ACTION_INSTANCE_ARRAY_GETTERS],
                   'mappingArrayMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'UInputMappingContext' and s.get('name') in MAPPING_ARRAY_GETTERS],
                   'slateIconMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FSlateIcon' and s.get('name') in SLATE_ICON_GETTERS],
                   'playerMappingMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FPlayerKeyMapping' and s.get('name') in PLAYER_MAPPING_GETTERS],
                   'mappingValueCopyMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner', '') + '::' + s.get('name', '') in MAPPING_VALUE_COPY_GETTERS],
                   'constraintSoftLimitMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FConstraintInstance' and s.get('name') in CONSTRAINT_SOFT_LIMIT_SETTERS],
                   'constraintTargetMethods': [s for s in symbols if s.get('kind') == 'method'
                       and s.get('owner') == 'FConstraintInstance' and s.get('name') in CONSTRAINT_TARGET_GETTERS]}


def value_constructor_parameter(value, runtime_types, owned_value_types):
    spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
    name = base_type(value)
    if any(token in spelling for token in ('&&', '<', '>', 'volatile', '::')):
        return False
    if value.get('pointer') or '*' in spelling:
        return (existing_object_handle_pointer(value, runtime_types) and spelling.count('*') == 1
                and not value.get('reference'))
    if name in SCALARS - {'void'}:
        return not value.get('reference') and '&' not in spelling
    return (name in runtime_types and name in owned_value_types | {'FString', 'FName'}
            and (not value.get('reference') or spelling.startswith('const ')))


def registered_value_constructor(symbol, runtime_types, owned_value_types):
    parameters = symbol.get('parameters', [])
    owner = symbol.get('owner', '')
    return (symbol.get('declarationKind') == 'Constructor' and symbol.get('kind') == 'method'
            and symbol.get('ownerReflectionKind') == 'USTRUCT' and owner in runtime_types
            and owner in owned_value_types and symbol.get('access') == 'public'
            and (symbol.get('inline') or symbol.get('exported'))
            and symbol.get('constructorDeclarationProof', {}).get('noDefaultArguments') is True
            and symbol.get('constructorDeclarationProof', {}).get('notDeprecated') is True
            and not any(symbol.get(f) for f in ('generated', 'deleted', 'deprecated', 'variadic',
                                                'templateDependent', 'templateInstantiated'))
            and bool(parameters)
            and not (len(parameters) == 1 and base_type(parameters[0]['type']) == owner)
            and all(value_constructor_parameter(p['type'], runtime_types, owned_value_types) for p in parameters))


def byte_enum_registrations(report, engine_root, project_root=None):
    """Select native enums whose values fit the runtime signed-byte domain."""
    if not report.get('complete') and 'moduleCompleteness' not in report:
        raise ValueError('enum generation requires complete native input')
    runtime_types = registered_runtime_types(report)
    symbols = report['symbols']
    groups = collections.defaultdict(list)
    for symbol in symbols:
        if symbol.get('kind') == 'type' and symbol.get('definition'):
            groups[symbol['canonicalName']].append(symbol)
    header_records = collections.defaultdict(list)
    for record in report.get('headers', []):
        if record.get('status') == 'collected':
            header_records[(record.get('module'), record.get('header'))].append(record)
    collected_headers = {key: records[0] for key, records in header_records.items() if len(records) == 1}
    result = []
    for name, definitions in sorted(groups.items()):
        if len(definitions) != 1:
            continue
        enum = definitions[0]
        if (enum.get('declarationKind') != 'EnumDecl' or enum.get('access') != 'public'
                or enum.get('generated') or enum.get('reflectionKind') or enum.get('templateDependent')
                or not re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', name)):
            continue
        # Legacy namespace enums can already exist under their enclosing AS name.
        aliases = {name, name.removesuffix('::Type')}
        if aliases & runtime_types:
            continue
        scope, _, short = name.rpartition('::')
        if report.get('moduleCompleteness', {}).get(enum['declaringModule'], report.get('complete')) is not True:
            raise ValueError('enum generation requires complete native module: ' + enum['declaringModule'])
        relative = pathlib.PurePosixPath(enum['headerPath'])
        if relative.is_absolute() or '..' in relative.parts:
            raise ValueError('invalid enum header path')
        header = project_selection.source_path(engine_root, project_root, str(relative))
        header_sha = launcher.digest_file(header)
        input_key, error = resolve_enum_availability_header(enum, collected_headers)
        if error or (relative.suffix.lower() not in {'.h', '.hpp'} and input_key[1] == enum['headerPath']):
            raise ValueError('enum header differs from complete native input: ' + name)
        collected = collected_headers[input_key]
        input_relative = pathlib.PurePosixPath(input_key[1])
        if input_relative.is_absolute() or '..' in input_relative.parts:
            raise ValueError('invalid enum header path')
        input_header = project_selection.source_path(engine_root, project_root, str(input_relative))
        input_sha = header_sha if input_key[1] == enum['headerPath'] else launcher.digest_file(input_header)
        if (collected.get('contract', {}).get('inputDigest') != input_sha
                or (input_key[1] != enum['headerPath']
                    and collected.get('includedHeadersSha256', {}).get(enum['headerPath']) != header_sha)):
            raise ValueError('enum header differs from complete native input: ' + name)
        text = header.read_text(encoding='utf-8-sig')
        lines = text.splitlines()
        line = enum.get('line', 0)
        if not 1 <= line <= len(lines):
            continue
        declaration = '\n'.join(lines[line - 1:])
        declaration = re.sub(r'/\*.*?\*/|//[^\n]*', '', declaration, flags=re.S)
        match = re.match(r'\s*enum(?:\s+class|\s+struct)?\s+' + re.escape(short)
                         + r'\s*(?::\s*(int8|uint8|int16|uint16|int32|uint32|int64|uint64|int))?\s*\{([^{}]*)\}', declaration, re.S)
        if not match:
            continue
        underlying, body = match.groups()
        # Only integral literal/name, shift and OR expressions are proved here.
        # Unknown C++ expressions reject the whole family; C++ rechecks the facts.
        declared = {}
        previous = -1
        def integer(node):
            if isinstance(node, ast.Constant) and type(node.value) is int:
                return node.value
            if isinstance(node, ast.Name) and node.id in declared:
                return declared[node.id]
            if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.UAdd, ast.USub)):
                value = integer(node.operand)
                return -value if isinstance(node.op, ast.USub) else value
            if isinstance(node, ast.BinOp) and isinstance(node.op, (ast.LShift, ast.BitOr)):
                left, right = integer(node.left), integer(node.right)
                if isinstance(node.op, ast.LShift) and 0 <= right <= 7:
                    return left << right
                if isinstance(node.op, ast.BitOr):
                    return left | right
            raise ValueError('unproved enum expression')
        try:
            members = body.strip().removesuffix(',').split(',')
            for member in members:
                value_match = re.fullmatch(r'\s*([A-Za-z_]\w*)\s*(?:=\s*(.+?))?\s*', member, re.S)
                if not value_match or value_match[1] in declared:
                    raise ValueError('invalid enum member')
                value_name, expression = value_match.groups()
                previous = integer(ast.parse(expression, mode='eval').body) if expression else previous + 1
                if not (-128 if underlying is None or underlying.startswith('int') else 0) <= previous <= 127:
                    raise ValueError('enum value outside signed-byte domain')
                declared[value_name] = previous
        except (ValueError, SyntaxError, RecursionError):
            continue
        values = [s for s in symbols if s.get('declarationKind') == 'EnumConstantDecl'
                  and s.get('owner') == name]
        if (not values or {s['canonicalName'] for s in values} != {name + '::' + n for n in declared}
                or any(s.get('headerPath') != enum['headerPath'] or s.get('reflectionKind')
                       or s.get('templateDependent') or s.get('generated') or s.get('access') != 'public'
                       or s.get('declaringModule') != enum['declaringModule'] or not s.get('definition')
                       for s in values)):
            continue
        if len({identity(v) for v in values}) != len(values):
            raise ValueError('duplicate enum value identity: ' + name)
        result.append({'type': enum, 'values': sorted(values, key=identity),
                       'headerSha256': header_sha, 'underlyingType': underlying,
                       **({'includeHeader': input_key[1]} if input_key[1] != enum['headerPath'] else {})})
    return result


def uht_glue_reason(symbol):
    """Return the non-user-facing UHT/generated surface excluded from coverage."""
    short_name = symbol['canonicalName'].rsplit('::', 1)[-1]
    if symbol.get('declarationKind') in {'TypedefDecl', 'TypeAliasDecl'} and short_name in {'Super', 'ThisClass'}:
        return 'generated-body-super-typedef'
    if UHT_GLUE_NAME.match(short_name):
        return 'uht-generated-glue'
    if symbol.get('generated') and symbol.get('declarationKind') in {
            'Constructor', 'Destructor', 'TypedefDecl', 'TypeAliasDecl', 'EnumConstantDecl'}:
        return 'uht-generated-declaration'
    if short_name in UHT_OPERATORS:
        return 'uht-allocation-or-serialization-operator'
    return None


def identity(symbol):
    return symbol['declaringModule'] + '|' + symbol['overloadKey']


def plugin_module_types(descriptor):
    descriptor = pathlib.Path(descriptor)
    if descriptor.suffix != '.uplugin' or not descriptor.is_file():
        raise ValueError('plugin must be an existing .uplugin: ' + str(descriptor))
    document = read(descriptor)
    variants = project_selection.descriptor_module_variants(document)
    restrictions = {k: document[k] for k in ('SupportedTargetPlatforms', 'HasExplicitPlatforms') if k in document}
    return {name: (project_selection.module_applicability(entries, restrictions, 'Editor')[0] or
                   project_selection.module_applicability(entries, restrictions, 'Game')[0] or
                   {'type': entries[0]['Type']})['type'] for name, entries in variants.items()}


def deprecated_forwarding_header(engine, header):
    """Identify a marked deprecated forwarding header and record its covered include."""
    path = pathlib.Path(engine) / header
    text = path.read_text(encoding='utf-8-sig', errors='replace')
    if not re.search(r'\bHEADER_UNIT_SKIP\s*-\s*Deprecated\b', text) \
            or not re.search(r'\bUE_DEPRECATED_HEADER\s*\(', text):
        return None
    includes = sorted(set(re.findall(r'^\s*#\s*include\s*["<]([^">]+)[">]', text, re.MULTILINE)))
    if not includes:
        return None
    return {'reason': 'deprecated-forwarding-header', 'coveredBy': includes}


def public_module_headers(engine, root):
    candidates = sorted({p.relative_to(engine).as_posix() for folder in ['Public', 'Classes']
                         for p in (root / folder).rglob('*')
                         if p.is_file() and p.suffix in {'.h', '.hpp'} and not p.name.endswith('.generated.h')})
    headers, excluded_headers = [], []
    for header in candidates:
        exclusion = deprecated_forwarding_header(engine, header)
        if exclusion:
            excluded_headers.append(dict(header=header, **exclusion))
        else:
            headers.append(header)
    return headers, excluded_headers


def plugin_modules(engine, descriptor, selected=None):
    """Resolve every descriptor module; missing/ambiguous Build.cs is an input error."""
    engine = pathlib.Path(engine).resolve()
    descriptor = pathlib.Path(descriptor).resolve()
    types = plugin_module_types(descriptor)
    document = read(descriptor)
    variants = project_selection.descriptor_module_variants(document)
    descriptor.relative_to(engine)  # Header paths use the existing engine-relative IR contract.
    modules = {}
    for name, kind in types.items():
        if selected is not None and name not in selected:
            continue
        builds = sorted((descriptor.parent / 'Source').rglob(name + '.[Bb][Uu][Ii][Ll][Dd].[Cc][Ss]'))
        if len(builds) != 1:
            raise ValueError('expected one Build.cs for plugin module %s, found %d' % (name, len(builds)))
        root = builds[0].parent
        headers, excluded_headers = public_module_headers(engine, root)
        modules[name] = {'name': name, 'directory': root.relative_to(engine).as_posix(),
                         'plugin': descriptor.stem, 'moduleType': kind,
                         'moduleVariants': variants[name],
                         'pluginRestrictions': {k: document[k] for k in ('SupportedTargetPlatforms', 'HasExplicitPlatforms') if k in document},
                         'headers': headers, 'publicHeaderCount': len(headers),
                         'excludedHeaders': excluded_headers}
    return modules


def inventory_module_applicability(row, target):
    variants = row.get('moduleVariants', [{'Name': row.get('name', ''), 'Type': row.get('moduleType', 'Runtime'),
        **row.get('restrictions', {})}])
    return project_selection.module_applicability(variants, row.get('pluginRestrictions', {}), target)


def engine_module_index(engine):
    """Index engine module public headers by the module's Build.cs location."""
    engine = pathlib.Path(engine).resolve()
    roots = [engine / 'Engine/Source', engine / 'Engine/Plugins', engine / 'Engine/Platforms']
    modules = []
    for search_root in roots:
        if not search_root.is_dir():
            continue
        for build in sorted(search_root.rglob('*.[Bb][Uu][Ii][Ll][Dd].[Cc][Ss]')):
            module_root = build.parent
            include_dirs = [module_root / name for name in ('Public', 'Classes')
                            if (module_root / name).is_dir()]
            if not include_dirs:
                continue
            modules.append({
                'module': build.name[:-len('.Build.cs')],
                'buildCs': build.relative_to(engine).as_posix(),
                'includeDirectories': [path.relative_to(engine).as_posix() for path in include_dirs],
                '_includeDirectories': include_dirs,
            })
    modules.sort(key=lambda row: row['buildCs'])
    portable_index = [{key: value for key, value in row.items() if not key.startswith('_')}
                      for row in modules]
    digest = hashlib.sha256(json.dumps(portable_index, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    return modules, digest


def resolve_engine_public_header(modules, include):
    """Resolve an include only through module Public/Classes directories."""
    relative = pathlib.PurePosixPath(include.replace('\\', '/'))
    if relative.is_absolute() or not relative.parts or '..' in relative.parts or '.' in relative.parts:
        return None, 'invalid-engine-include-spelling', []
    owners = {}
    for module in modules:
        if any((directory / pathlib.Path(*relative.parts)).is_file()
               for directory in module['_includeDirectories']):
            owners[module['buildCs']] = module
    if not owners:
        return None, 'engine-public-header-owner-not-found', []
    if len(owners) != 1:
        return None, 'engine-public-header-owner-ambiguous', [owners[key] for key in sorted(owners)]
    return next(iter(owners.values())), None, []


def platform_header_policy(engine_root, platform='Win64'):
    """Mirror UBT GetExcludedFolderNames: all platforms/groups minus this platform/groups."""
    engine = pathlib.Path(engine_root).resolve()
    ubt = engine / 'Engine/Source/Programs/UnrealBuildTool'
    rules = ubt / 'Configuration/UEBuildPlatform.cs'
    types = ubt / 'Configuration/UEBuildTarget.cs'
    if rules.is_file() and types.is_file():
        rule_text = rules.read_text(encoding='utf-8-sig')
        declarations = re.findall(
            r'public\s+static\s+(?:readonly\s+)?(UnrealTargetPlatform|UnrealPlatformGroup)\s+'
            r'(\w+)\s*(?:\{\s*get;\s*\})?\s*=\s*FindOrAddByName\("([A-Za-z0-9_]+)"\)',
            types.read_text(encoding='utf-8-sig'))
        platforms = {field: name for kind, field, name in declarations if kind == 'UnrealTargetPlatform'}
        groups = {field: name for kind, field, name in declarations if kind == 'UnrealPlatformGroup'}
        included, sources = {platform}, [rules, types]
        for factory in sorted((ubt / 'Platform').rglob('UEBuild*.cs')):
            text = re.sub(r'/\*.*?\*/|//[^\n]*', '', factory.read_text(encoding='utf-8-sig'), flags=re.S)
            registrations = re.findall(
                r'RegisterPlatformWithGroup\s*\(\s*UnrealTargetPlatform\.(\w+)\s*,\s*'
                r'UnrealPlatformGroup\.(\w+)\s*\)', text)
            names = {groups[group] for target, group in registrations
                     if platforms.get(target) == platform and group in groups}
            if names:
                included.update(names)
                sources.append(factory)
        if (platform in platforms.values() and len(included) > 1
                and 'GetPlatformFolderNames().Except(GetIncludedFolderNames())'
                    in re.sub(r'\s+', '', rule_text)):
            return dict(platform=platform, source='ubt-source',
                excludedFolders=sorted((set(platforms.values()) | set(groups.values())) - included),
                sources=[dict(path=p.relative_to(engine).as_posix(), sha256=launcher.digest_file(p))
                         for p in sources])
    if platform != 'Win64':
        raise ValueError('UBT platform directory policy is unavailable: ' + platform)
    # UE 5.8.3 UEBuildTarget.cs platform/group declarations and UEBuildWindows.cs
    # Win64 registrations; UEBuildPlatform.cs:379-422 applies this set difference.
    return dict(platform=platform, source='ue-5.8.3-ubt-win64-fallback', sources=[],
        excludedFolders=['30Hz', 'Android', 'Apple', 'IOS', 'Linux', 'LinuxArm64', 'Mac',
                         'PosixOS', 'SDLPlatform', 'TVOS', 'Unix', 'VisionOS'])


def platform_excluded_folder(header, policy):
    path = pathlib.PurePosixPath(header)
    if path.is_absolute() or '..' in path.parts or '\\' in header or ':' in header:
        raise ValueError('header must be an engine-relative POSIX path')
    excluded = {name.casefold(): name for name in policy['excludedFolders']}
    return next((excluded[part.casefold()] for part in path.parts[:-1]
                 if part.casefold() in excluded), None)


def standalone_header_exclusion(root, header, project_root=None):
    """Use UE header-unit annotations and complementary include-state names."""
    base = pathlib.Path(project_root) if project_root is not None and project_selection.source_root_name(header) == 'project' else pathlib.Path(root)
    path = base / header
    text = path.read_text(encoding='utf-8-sig')
    annotation = re.search(r'//[ \t]*HEADER_UNIT_UNSUPPORTED[ \t]*-[ \t]*(Unsupported platform)\b', text)
    if annotation:
        return dict(reason='platform-implementation', convention=annotation.group(0).strip(),
                    headerSha256=launcher.digest_file(path))
    pair = re.fullmatch(r'(Allow|Hide|Disallow|Pre|Post)(.+)', path.name)
    if pair:
        opposites = {'Allow': ('Hide', 'Disallow'), 'Hide': ('Allow',), 'Disallow': ('Allow',),
                     'Pre': ('Post',), 'Post': ('Pre',)}[pair[1]]
        for opposite in opposites:
            companion = path.with_name(opposite + pair[2])
            if not companion.is_file():
                continue
            companion_text = companion.read_text(encoding='utf-8-sig')
            annotation = re.search(r'//[ \t]*HEADER_UNIT_SKIP[ \t]*-[ \t]*(Not included directly)\b',
                                   text + '\n' + companion_text)
            if annotation:
                return dict(reason='include-pair', convention=annotation.group(0).strip(),
                    pairedHeader=companion.relative_to(base).as_posix(),
                    headerSha256=launcher.digest_file(path), pairedHeaderSha256=launcher.digest_file(companion))
    annotation = re.search(r'^\s*//[ \t]*HEADER_UNIT_SKIP\b([^\r\n]*)', text, re.MULTILINE)
    if annotation:
        return dict(reason='header-unit-skip', convention=annotation.group(0).strip(),
                    headerSha256=launcher.digest_file(path))
    return None


def soft_failure_without_enums(root, record, counterpart, counterpart_dir, engine_profile, project_root=None):
    """Prove one failed Game header cannot contribute an enum to its module."""
    if (record.get('status') != 'skipped' or record.get('hardFailure') is not False
            or not record.get('recordedHeaderFailure') or not record.get('skipReasonCode')
            or counterpart.get('complete') is not True
            or counterpart.get('target') != 'AutoBindCoverageEditor'
            or counterpart.get('engineProfile') != engine_profile
            or not isinstance(counterpart.get('headers'), list)):
        return None
    relative = pathlib.PurePosixPath(record.get('header', ''))
    if relative.is_absolute() or '..' in relative.parts or '\\' in str(relative):
        return None
    base = pathlib.Path(project_root) if project_root is not None and project_selection.source_root_name(str(relative)) == 'project' else root
    source = (base / relative).resolve()
    if not source.is_relative_to(base) or not source.is_file():
        return None
    try:
        text = source.read_text(encoding='utf-8-sig')
    except (OSError, UnicodeError):
        return None
    if (re.search(r'\b(?:enum|UENUM)\b', text)
            or re.search(r'^[ \t]*#[ \t]*(?:if|ifdef|ifndef|elif|else)\b', text, re.MULTILINE)):
        return None
    matches = [header for header in counterpart.get('headers', [])
               if header.get('module') == record.get('module') and header.get('header') == record.get('header')]
    if len(matches) != 1 or matches[0].get('status') != 'collected':
        return None
    observed = matches[0]
    contract = observed.get('contract', {})
    if not isinstance(contract, dict):
        return None
    source_sha = launcher.digest_file(source)
    if (contract.get('target') != 'AutoBindCoverageEditor' or contract.get('engineProfile') != engine_profile
            or contract.get('headerPath') != record['header'] or contract.get('inputDigest') != source_sha):
        return None
    output = pathlib.PurePosixPath(observed.get('output', ''))
    if output.is_absolute() or '..' in output.parts or '\\' in str(output):
        return None
    output_file = (counterpart_dir / output).resolve()
    if not output_file.is_relative_to(counterpart_dir.resolve()) or not output_file.is_file():
        return None
    try:
        collected = read(output_file)
    except (OSError, ValueError):
        return None
    if (not isinstance(collected, dict) or collected.get('contract') != contract
            or not isinstance(collected.get('symbols'), list)
            or not all(isinstance(symbol, dict) for symbol in collected['symbols'])):
        return None
    declarations = [symbol for symbol in collected['symbols'] if symbol.get('headerPath') == record['header']]
    if not declarations or any(symbol.get('declarationKind') in {'EnumDecl', 'EnumConstantDecl'} for symbol in declarations):
        return None
    return dict(module=record['module'], header=record['header'], headerSha256=source_sha,
                counterpartTarget='AutoBindCoverageEditor', counterpartOutputSha256=launcher.digest_file(output_file),
                declarations=[dict(kind=s.get('declarationKind'), name=s.get('canonicalName'))
                              for s in declarations])


def header_collection_summary(headers):
    reasons = collections.Counter(row.get('skipReasonCode') for row in headers
                                  if row.get('status') == 'skipped' and row.get('skipReasonCode'))
    failures = [row for row in headers if row.get('recordedHeaderFailure')]
    return {'recordedHeaderFailures': len(failures),
            'failureReasons': dict(sorted(collections.Counter(row['failureReason'] for row in failures).items())),
            'totalHeaders': len(headers),
            'collectedHeaders': sum(row.get('status') == 'collected' for row in headers),
            'skippedHeaders': sum(row.get('status') == 'skipped' for row in headers),
            'skipReasons': dict(sorted(reasons.items()))}


def missing_include_from_diagnostic(diagnostic):
    match = MISSING_INCLUDE.search(diagnostic)
    return match.group('include').replace('\\', '/') if match else None


def helper_exit_status(diagnostic):
    match = re.search(r'helper exited with status (\d+)', diagnostic)
    return int(match.group(1)) if match else None


def header_skip_reason_code(diagnostic, helper_status=None):
    if 'USR parameter/return signature mismatch' in diagnostic:
        return 'usr-parameter-return-signature-mismatch'
    if 'dllimport cannot be applied to non-inline function definition' in diagnostic:
        return 'dllimport-on-non-inline-definition'
    if 'header-parse-timeout' in diagnostic:
        return 'header-parse-timeout'
    if missing_include_from_diagnostic(diagnostic):
        return 'unresolved-engine-include'
    return 'helper-nonzero-status-' + str(helper_status) if helper_status is not None else 'collector-launch-failure'


def selected_modules(args, inventory):
    descriptor = getattr(args, 'plugin', None)
    if descriptor:
        if getattr(args, 'modules', None):
            raise ValueError('--plugin and --modules are mutually exclusive')
        expected = plugin_modules(args.engine_root, descriptor)
        for name, module in expected.items():
            actual = inventory['modules'].get(name)
            if actual is None or any(actual.get(k) != module[k] for k in
                    ('directory', 'plugin', 'moduleType', 'headers', 'excludedHeaders')):
                raise ValueError('inventory does not cover plugin module %s; prepare again with --plugin' % name)
        names = list(expected)
    else:
        names = list(getattr(args, 'modules', None) or DEFAULT_MODULES)
        if not any(inventory['modules'].get(n, {}).get('moduleType') for n in names):
            return names, None
        if any(n not in inventory['modules'] for n in names):
            raise ValueError('inventory missing requested module')
    target = 'Game' if getattr(args, 'target', 'AutoBindCoverageEditor') == 'AutoBindCoverage' else 'Editor'
    types = {n: inventory['modules'][n].get('moduleType', 'Runtime') for n in names}
    decisions = {n: inventory_module_applicability(inventory['modules'][n], target) for n in names}
    selected = [n for n in names if decisions[n][0] is not None]
    selection = {'modules': names, 'moduleTypes': types, 'selectedModules': selected,
        'effectiveModuleTypes': {n: decisions[n][0]['type'] for n in selected},
        'targetNotApplicableModules': [n for n in names if n not in selected],
        'exclusionReasons': {n: (('module-type-not-in-Game-consumer-policy:' + types[n])
            if decisions[n][1] == 'dependency-module-editor-only' else decisions[n][1]) for n in names if n not in selected}}
    if descriptor:
        selection['descriptor'] = pathlib.Path(descriptor).resolve().relative_to(pathlib.Path(args.engine_root).resolve()).as_posix()
    return selected, selection


def discover(engine, plugin=None):
    """Run natively on the engine's filesystem (Windows for Windows installations)."""
    engine = pathlib.Path(engine).resolve()
    if os.name != 'nt' and re.match(r'^/mnt/[a-zA-Z](?:/|$)', str(engine)):
        raise ValueError('scan a Windows engine with native Windows Python, not through /mnt')
    if plugin:
        modules = plugin_modules(engine, plugin)
        return {'schemaVersion': 1, 'engineVersion': read(engine / 'Engine/Build/Build.version'),
                'headerScope': 'Public and legacy Classes; .h/.hpp; no generated headers',
                'modules': modules, 'candidatePlugins': [],
                'plugin': pathlib.Path(plugin).resolve().relative_to(engine).as_posix()}
    source = engine / 'Engine/Source/Runtime'
    plugins = engine / 'Engine/Plugins'
    modules = {}
    for build in sorted(source.rglob('*.[Bb][Uu][Ii][Ll][Dd].[Cc][Ss]')):
        name = build.name[:-len('.Build.cs')]
        modules[name] = {'name': name, 'directory': build.parent.relative_to(engine).as_posix(), 'plugin': None}
    candidates = []
    collisions = {}
    for descriptor in sorted(plugins.rglob('*.uplugin')):
        plugin = read(descriptor)
        names = []
        runtime = [m for m in plugin.get('Modules', []) if m.get('Type') in {'Runtime', 'RuntimeNoCommandlet', 'RuntimeAndProgram'}]
        for module in runtime:
            name = module['Name']
            builds = list((descriptor.parent / 'Source').rglob(name + '.[Bb][Uu][Ii][Ll][Dd].[Cc][Ss]'))
            if len(builds) == 1:
                row = {'name': name, 'directory': builds[0].parent.relative_to(engine).as_posix(), 'plugin': descriptor.stem,
                       'moduleType': module['Type'], 'moduleVariants': [m for m in plugin['Modules'] if m['Name'] == name],
                       'pluginRestrictions': {k: plugin[k] for k in ('SupportedTargetPlatforms', 'HasExplicitPlatforms') if k in plugin}}
                if name in modules and modules[name].get('plugin') != descriptor.stem:
                    collisions.setdefault(name, [modules[name]['directory']]).append(row['directory'])
                elif name not in collisions:
                    modules[name] = row
                names.append(name)
        if descriptor.stem in CANDIDATE_PLUGINS or descriptor.stem.startswith('Mass'):
            candidates.append({'plugin': descriptor.stem, 'descriptor': descriptor.relative_to(engine).as_posix(),
                               'modules': list(dict.fromkeys(names)), 'experimental': 'Experimental' in descriptor.parts,
                               'beta': plugin.get('IsBetaVersion', False)})
    for name in collisions:
        modules.pop(name, None)
    for candidate in candidates:
        candidate['modules'] = [m for m in candidate['modules'] if m not in collisions]
    for module in modules.values():
        root = engine / module['directory']
        headers, excluded_headers = public_module_headers(engine, root)
        module['headers'] = headers
        module['publicHeaderCount'] = len(module['headers'])
        module['excludedHeaders'] = excluded_headers
    for candidate in candidates:
        candidate['publicHeaderCount'] = sum(modules[m]['publicHeaderCount'] for m in candidate['modules'])
    return {'schemaVersion': 1, 'engineVersion': read(engine / 'Engine/Build/Build.version'),
            'headerScope': 'Public and legacy Classes; .h/.hpp; no generated headers',
            'modules': modules, 'candidatePlugins': candidates, 'moduleCollisions': collisions}


def dependency_include_closure(engine_root, inventory, modules, project_root=None):
    """Plan parser includes; same-module Internal never extends the public census."""
    engine = pathlib.Path(engine_root).resolve()
    owners = project_selection.HeaderOwners(project_root or engine, engine, read)
    platform_policy = platform_header_policy(engine)
    index = collections.defaultdict(set)
    descriptors = {}
    indexed = False

    def add(header):
        parts = pathlib.PurePosixPath(header).parts
        for marker in ('Public', 'Classes'):
            if marker in parts:
                index['/'.join(parts[parts.index(marker) + 1:])].add(header)
                break

    for row in inventory['modules'].values():
        for header in row.get('headers', []):
            add(header)

    def filesystem_index():
        nonlocal indexed
        if indexed:
            return
        indexed = True
        for base in (engine / 'Engine/Source', engine / 'Engine/Plugins', engine / 'Engine/Platforms',
                     *([pathlib.Path(project_root) / 'Plugins'] if project_root else [])):
            for directory, dirs, files in os.walk(base):
                dirs[:] = sorted(d for d in dirs if d.casefold() not in
                    {'private', 'internal', 'intermediate', 'binaries', 'content', 'saved', '.git'})
                for name in sorted(files):
                    path = pathlib.Path(directory) / name
                    if name.endswith('.uplugin'):
                        descriptors.setdefault(path.stem, []).append(path)
                    elif name.endswith(('.h', '.hpp')) and not name.endswith('.generated.h'):
                        add(path.relative_to(pathlib.Path(project_root) if project_root and path.is_relative_to(project_root) else engine).as_posix())

    pending = collections.deque(sorted({h for m in modules for h in inventory['modules'][m].get('headers', [])
        if platform_excluded_folder(h, platform_policy) is None}))
    selected_rules = {rule.relative_to(pathlib.Path(project_root) if inventory['modules'][m].get('root') == 'project' else engine).as_posix() for m in modules
                      for rule in ((pathlib.Path(project_root) if inventory['modules'][m].get('root') == 'project' else engine) / inventory['modules'][m]['directory']).glob(
                          m + '.[Bb][Uu][Ii][Ll][Dd].[Cc][Ss]') if rule.is_file()}
    visited, facts, parser_headers, unresolved, ambiguities = set(), {}, {}, [], []

    def internal_owner(header, source_owner):
        if not source_owner or source_owner['rule'] not in selected_rules:
            return None
        fact = owners.owner(header)
        if not fact or fact['rule'] != source_owner['rule'] or fact['root'] != source_owner['root']:
            return None
        directory = pathlib.PurePosixPath(fact['rule']).parent
        parts = pathlib.PurePosixPath(header).relative_to(directory).parts
        if parts[0] != 'Internal' or any(p.casefold() == 'private' for p in parts):
            return None
        return dict(fact, includeDirectory=(directory / 'Internal').as_posix())
    while pending:
        header = pending.popleft()
        if header in visited:
            continue
        visited.add(header)
        path = project_selection.source_path(engine, project_root, header)
        if not path.is_file():
            continue
        text = path.read_text(encoding='utf-8-sig', errors='replace')
        text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
        source_owner = owners.owner(header)
        for include in re.findall(r'^\s*#\s*include\s*[<"]([^>"\n]+)[>"]', text, re.M):
            relative = pathlib.PurePosixPath(include)
            if relative.is_absolute() or '..' in relative.parts or '\\' in include:
                unresolved.append({'header': header, 'include': include, 'reason': 'non-public-include-path'})
                continue
            local = path.parent / include
            matches = []
            if local.is_file():
                local_header = local.relative_to(pathlib.Path(project_root) if project_root and local.is_relative_to(project_root) else engine).as_posix()
                fact = owners.owner(local_header)
                if fact and (fact['visibility'] == 'public' or internal_owner(local_header, source_owner)):
                    matches = [local_header]
                else:
                    unresolved.append({'header': header, 'include': include,
                                       'reason': 'dependency-header-not-public' if fact else 'include-owner-unresolved'})
                    continue
            if not matches:
                filesystem_index()
                matches = sorted(index.get(include, []))
            if not matches and source_owner and source_owner['rule'] in selected_rules:
                directory = (pathlib.Path(project_root) if source_owner['root'] == 'project' else engine) / pathlib.PurePosixPath(source_owner['rule']).parent
                for candidate in (directory / 'Internal' / include, directory / include):
                    if candidate.is_file():
                        candidate_header = candidate.relative_to(pathlib.Path(project_root) if source_owner['root'] == 'project' else engine).as_posix()
                        if internal_owner(candidate_header, source_owner):
                            matches = [candidate_header]
                            break
            if not matches:
                if not include.endswith('.generated.h'):
                    unresolved.append({'header': header, 'include': include, 'reason': 'include-owner-unresolved'})
                continue
            # The importing module can disambiguate its own public header.
            # Otherwise a textual include cannot prove search-path precedence.
            local_matches = [h for h in matches if source_owner and owners.owner(h)
                             and owners.owner(h)['module'] == source_owner['module']]
            if len(local_matches) == 1:
                matches = local_matches
            if len(matches) > 1:
                ambiguity = {'header': header, 'include': include, 'candidates': matches,
                             'reason': 'include-owner-ambiguous'}
                ambiguities.append(ambiguity)
                unresolved.append(ambiguity)
                continue
            resolved = matches[0]
            fact = owners.owner(resolved)
            parser_owner = internal_owner(resolved, source_owner)
            if parser_owner:
                parser_headers.setdefault(resolved, dict(parser_owner, header=resolved, includedBy=header,
                    reason='same-module-internal-include', parserOnly=True))
                pending.append(resolved)
                continue
            if not fact or fact['visibility'] != 'public':
                unresolved.append({'header': header, 'include': include, 'reason': 'include-owner-unresolved'})
                continue
            if fact['module'] not in modules:
                facts.setdefault(fact['module'], dict(fact, header=resolved, includedBy=header,
                                                     reason='public-include-owner'))
            pending.append(resolved)
    plugins = {f['plugin'] for f in facts.values() if f.get('plugin')}
    # Descriptor dependencies are parser enablement, never selection membership.
    if plugins:
        filesystem_index()
    queue = collections.deque(sorted(plugins))
    while queue:
        plugin = queue.popleft()
        paths = descriptors.get(plugin, [])
        if len(paths) != 1:
            unresolved.append({'plugin': plugin, 'reason': 'plugin-descriptor-unresolved'})
            continue
        for dependency in read(paths[0]).get('Plugins', []):
            if dependency.get('Enabled') is True and dependency['Name'] not in plugins:
                plugins.add(dependency['Name'])
                queue.append(dependency['Name'])
    return {'schemaVersion': 1, 'modules': [facts[m] for m in sorted(facts)], 'plugins': sorted(plugins),
            'parserOnlyHeaders': [parser_headers[h] for h in sorted(parser_headers)],
            'platformExclusions': platform_policy,
            'unresolved': unresolved, 'ambiguities': ambiguities, 'truncated': [],
            'scannedHeaderCount': len(visited), 'status': 'planned'}


def consumer_dependency_plan(closure, target):
    return [fact['module'] for fact in closure['modules']
            if project_selection.dependency_unavailable(fact, target) is None]


def write_consumer_dependencies(project, names, context_types, parser_headers=()):
    context_game = [m for m, kind in context_types.items() if kind in project_selection.RUNTIME_TYPES]
    context_editor = sorted(set(context_types) - set(context_game))
    dependencies = sorted(set(context_game) | {'Core', 'CoreUObject', 'Engine', 'InputCore', 'Slate', 'SlateCore',
        'GameplayTags', 'GameplayTasks', 'AdpcmAudioDecoder', 'OpusAudioDecoder', 'VorbisAudioDecoder',
        'PerfCounters', 'GameplayDebugger'})
    for name in names:
        internal_roots = sorted({(f.get('root', 'engine'), f['includeDirectory']) for f in parser_headers if name == 'Coverage' + f['module']})
        directory = project / 'Source' / name
        directory.mkdir(parents=True, exist_ok=True)
        (directory / (name + '.Build.cs')).write_text(
            'using UnrealBuildTool;\npublic class ' + name + ' : ModuleRules {\npublic ' + name +
            '(ReadOnlyTargetRules Target) : base(Target) {\nPCHUsage = PCHUsageMode.NoPCHs;\n'
            'PrivateDependencyModuleNames.AddRange(new string[] {' + ','.join('"' + d + '"' for d in dependencies) + '});\n'
            'if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("DerivedDataCache");\n'
            + ('if (Target.bBuildEditor) PrivateDependencyModuleNames.AddRange(new string[] {'
               + ','.join('"' + d + '"' for d in context_editor) + '});\n' if context_editor else '')
            + ''.join('PrivateIncludePaths.Add(' + (
                'System.IO.Path.Combine(EngineDirectory, "' + root.removeprefix('Engine/') + '")' if domain == 'engine' else
                '"' + (project / root).as_posix() + '"') + ');\n' for domain, root in internal_roots)
            + '}}\n', encoding='utf-8')


def prepare(args):
    inventory = read(args.inventory) if getattr(args, 'inventory', None) else discover(args.engine_root, getattr(args, 'plugin', None))
    args.modules, selection = selected_modules(args, inventory)
    for module in args.modules:
        if module not in inventory['modules']:
            raise ValueError('inventory missing requested module: ' + module)
    write(args.output, inventory)
    project = pathlib.Path(args.project_root).resolve()
    project.mkdir(parents=True, exist_ok=True)
    names = ['Coverage' + m for m in args.modules]
    plugins = sorted({inventory['modules'][m]['plugin'] for m in args.modules if inventory['modules'][m]['plugin']})
    disabled_plugins = {'UdpMessaging', 'TcpMessaging', 'AndroidFileServer'}
    selection_project = getattr(args, 'selection_project', None)
    if selection_project:
        descriptors = list(pathlib.Path(selection_project).glob('*.uproject'))
        if len(descriptors) != 1:
            raise ValueError('collector selection project requires exactly one .uproject')
        disabled_plugins.update(row['Name'] for row in read(descriptors[0]).get('Plugins', [])
                                if row.get('Enabled') is False)

    write(project / 'AutoBindCoverage.uproject', {
        'FileVersion': 3, 'Modules': [{'Name': n, 'Type': ((inventory['modules'][m].get('moduleType', 'Runtime')
                                       if inventory['modules'][m].get('moduleType', 'Runtime') not in project_selection.EDITOR_TYPES else 'Runtime')
                                      if inventory_module_applicability(inventory['modules'][m], 'Game')[0] else
                                      inventory['modules'][m].get('moduleType', 'Runtime')
                                      if inventory['modules'][m].get('moduleType', 'Runtime') not in project_selection.RUNTIME_TYPES else 'Editor') if selection else 'Runtime',
                                    'LoadingPhase': 'Default'} for n, m in zip(names, args.modules)],
        'Plugins': [{'Name': n, 'Enabled': True} for n in plugins if n not in disabled_plugins] + [
            {'Name': n, 'Enabled': False} for n in sorted(disabled_plugins)]})
    source = project / 'Source'
    source.mkdir(exist_ok=True)
    game_modules = [m for m in args.modules if inventory_module_applicability(inventory['modules'][m], 'Game')[0]]
    context_types = {m: ('Runtime' if inventory_module_applicability(inventory['modules'][m], 'Game')[0] else
                         inventory['modules'][m].get('moduleType', 'Runtime') if inventory['modules'][m].get('moduleType', 'Runtime') in project_selection.EDITOR_TYPES else 'Editor') for m in args.modules}
    if selection_project:
        contract = project_selection.load(selection_project, args.engine_root, read)
        if contract is None:
            raise ValueError('collector context requires a project selection')
        context_types.update({m['name']: m['type'] for m in contract['modules'] if m['plugin'] == 'Engine'})
    closure = dependency_include_closure(args.engine_root, inventory, args.modules, selection_project)
    closure['consumerModules'] = names
    closure['baseContextTypes'] = dict(context_types)
    closure['basePlugins'] = plugins
    legal = set(consumer_dependency_plan(closure, 'Editor'))
    for fact in closure['modules']:
        if fact['module'] in legal:
            game_fact = (project_selection.module_applicability(fact['moduleVariants'],
                fact.get('pluginRestrictions', {}), 'Game')[0] if fact.get('moduleVariants') else fact)
            context_types[fact['module']] = ((game_fact or fact)['type'] if fact['module'] in
                consumer_dependency_plan(closure, 'Game') else 'Editor')
    enabled_plugins = set(plugins) | {f['plugin'] for f in closure['modules']
                                    if f['module'] in legal and f.get('plugin')}
    enabled_plugins |= set(closure['plugins'])
    document = read(project / 'AutoBindCoverage.uproject')
    if selection_project and any(inventory['modules'][m].get('root') == 'project' for m in args.modules):
        # UBT's managed-plugin discovery scans <consumer>/Plugins, excluding
        # AdditionalPluginDirectories. Use the same sources for both discoverers.
        source_plugins = (pathlib.Path(selection_project) / 'Plugins').resolve()
        consumer_plugins = project / 'Plugins'
        if consumer_plugins.exists():
            if consumer_plugins.resolve() != source_plugins:
                raise ValueError('collector Plugins directory has a different source owner')
        elif os.name == 'nt':
            import _winapi
            _winapi.CreateJunction(str(source_plugins), str(consumer_plugins))
        else:
            consumer_plugins.symlink_to(source_plugins, target_is_directory=True)
    document['Plugins'] = [{'Name': n, 'Enabled': True} for n in sorted(enabled_plugins - disabled_plugins)] + [
        {'Name': n, 'Enabled': False} for n in sorted(disabled_plugins)]
    write(project / 'AutoBindCoverage.uproject', document)
    write(project / 'AutoBindCoverage.include-closure.json', closure)
    write_consumer_dependencies(project, names, context_types, closure['parserOnlyHeaders'])
    for target, kind in [('AutoBindCoverageEditor', 'Editor'), ('AutoBindCoverage', 'Game')]:
        target_names = names if kind == 'Editor' else ['Coverage' + m for m in game_modules]
        (source / (target + '.Target.cs')).write_text(
            'using UnrealBuildTool;\npublic class ' + target + 'Target : TargetRules {\n'
            'public ' + target + 'Target(TargetInfo Target) : base(Target) {\n'
            'Type = TargetType.' + kind + '; DefaultBuildSettings = BuildSettingsVersion.Latest;\n'
            'ExtraModuleNames.AddRange(new string[] {' + ','.join('"' + n + '"' for n in target_names) + '});\n}}\n', encoding='utf-8')
    for name, module in zip(names, args.modules):
        directory = source / name
        directory.mkdir(exist_ok=True)
        (directory / (name + '.cpp')).write_text('#include "Modules/ModuleManager.h"\nIMPLEMENT_MODULE(FDefaultModuleImpl, ' + name + ')\n', encoding='utf-8')
    print('Prepared UBT consumer contexts: ' + ', '.join(args.modules), flush=True)


def database(args):
    # Build.bat selects the bundled .NET host. GenerateClangDatabase does not
    # compile C++ here; source-generation actions are explicitly disabled.
    build = pathlib.Path(args.engine_root) / 'Engine/Build/BatchFiles/Build.bat'
    project = pathlib.Path(args.project_root).resolve() / 'AutoBindCoverage.uproject'
    output = pathlib.Path(args.output_dir).resolve()
    output.mkdir(parents=True, exist_ok=True)
    command = [str(build), '-Mode=GenerateClangDatabase', getattr(args, 'target', 'AutoBindCoverageEditor'), 'Win64', 'Development',
               '-Project=' + str(project), '-NoUBA', '-WaitMutex', '-NoExecCodeGenActions', '-NoEngineChanges',
               '-OutputDir=' + str(output), '-Include=' + str(project.parent / 'Source') + '/...']
    if getattr(args, 'target', 'AutoBindCoverageEditor') == 'AutoBindCoverage':
        # Installed Win64 Game libraries use the MSVC toolchain, including Core.
        command.append('-Compiler=VisualStudio2022')
    try:
        subprocess.run(command, check=True, timeout=2400)
    except subprocess.CalledProcessError as error:
        closure_path = project.parent / 'AutoBindCoverage.include-closure.json'
        closure = read(closure_path) if closure_path.is_file() else {}
        if not closure.get('modules') or closure.get('status') == 'degraded':
            raise
        closure.update(status='degraded', reason='consumer-dependency-closure-unavailable',
                       databaseExit=error.returncode)
        write_consumer_dependencies(project.parent, closure['consumerModules'], closure['baseContextTypes'],
                                    closure.get('parserOnlyHeaders', []))
        document = read(project)
        document['Plugins'] = [{'Name': n, 'Enabled': True} for n in closure['basePlugins']] + [
            {'Name': n, 'Enabled': False} for n in ['UdpMessaging', 'TcpMessaging', 'AndroidFileServer']]
        write(project, document)
        write(closure_path, closure)
        print('Include closure degraded: consumer-dependency-closure-unavailable', flush=True)
        subprocess.run(command, check=True, timeout=2400)
    entries = read(output / 'compile_commands.json')
    if not entries:
        raise ValueError('UBT produced no consumer compile actions')
    print('UBT consumer compile actions: ' + str(len(entries)), flush=True)


def command_for(database_path, module, target='AutoBindCoverageEditor'):
    entries = read(database_path)
    name = 'Coverage' + module + '.cpp'
    matches = [e for e in entries if pathlib.PurePosixPath(launcher.portable(e['file'])).name == name]
    if len(matches) != 1:
        raise ValueError('expected one UBT consumer action for %s, found %d' % (module, len(matches)))
    # Also verify response expansion and that this is a public importing context.
    arguments, _, _, _ = launcher._load_command(database_path, matches[0]['file'])
    definitions = [a for a in arguments if a.startswith(('-D', '/D'))]
    expected = module.upper() + '_API='
    imported = any(expected in a and ('dllimport' in a or 'DLLIMPORT' in a) for a in definitions)
    definition_text = '\n'.join('#define ' + a[2:].replace('=', ' ', 1) for a in definitions)
    for index, argument in enumerate(arguments[:-1]):
        if argument in {'-include', '/FI'}:
            forced = pathlib.Path(arguments[index + 1])
            if forced.is_file():
                definition_text += '\n' + forced.read_text(encoding='utf-8-sig')
                imported |= bool(re.search(r'^\s*#define\s+' + re.escape(module.upper()) + r'_API\s+(?:DLLIMPORT|__declspec\(dllimport\))\s*$',
                                           forced.read_text(encoding='utf-8-sig'), re.MULTILINE))
    if target == 'AutoBindCoverage':
        flags = dict(re.findall(r'^#define[ \t]+(UE_GAME|IS_MONOLITHIC|WITH_EDITOR|WITH_EDITORONLY_DATA)[ \t]+([01])[ \t]*$',
                                definition_text, re.MULTILINE))
        public_api = re.search(r'^#define[ \t]+' + re.escape(module.upper()) + r'_API[ \t]*$',
                               definition_text, re.MULTILINE)
        if flags != {'UE_GAME': '1', 'IS_MONOLITHIC': '1', 'WITH_EDITOR': '0', 'WITH_EDITORONLY_DATA': '0'} or not public_api:
            raise ValueError('UBT context is not the monolithic Game (0,0) public consumer: ' + module)
    elif not imported:
        raise ValueError('UBT context lacks the target module import macro: ' + module)
    return matches[0]['file']


def classify_header_failure(document, returncode):
    if document.get('schemaVersion') == 1 and document.get('helperCrash') is True:
        return 'helper-crash', []
    if (returncode == 4 and document.get('schemaVersion') == 1
            and document.get('helperStatus') == 4 and document.get('parseError') == 2):
        return 'helper-crash', document.get('diagnostics', [])
    if returncode == 4 and document.get('schemaVersion') == 1 and document.get('helperStatus') == 4:
        diagnostics = document.get('diagnostics', [])
        if document.get('parseError', 0) != 0 or not diagnostics or any(
                re.search(r'out of memory|not enough memory|cannot allocate memory|bad_alloc',
                          d.get('message', ''), re.I) for d in diagnostics):
            return 'collector-contract', diagnostics
        missing = [d for d in diagnostics if d.get('kind') == 'missing-include' and d.get('include')
                   and d.get('includer') and isinstance(d.get('line'), int) and d['line'] > 0]
        if missing and len(missing) == len(diagnostics):
            return 'not-self-contained-under-public-include-paths', missing
        reason = ('dllimport-on-non-inline-definition' if any(
            'dllimport cannot be applied to non-inline function definition' in d.get('message', '')
            for d in diagnostics) else 'header-parse-error')
        return reason, diagnostics
    return 'collector-contract', []


def public_includes_private(root, header, diagnostics, project_root=None):
    """Skip only native-observed include chains into the selected header's own Private tree."""
    owners = project_selection.HeaderOwners(project_root or root, root, read)
    source = owners.owner(header)
    if not source or source['visibility'] != 'public':
        return []
    directory = pathlib.PurePosixPath(source['rule']).parent
    if pathlib.PurePosixPath(header).relative_to(directory).parts[0] not in {'Public', 'Classes'}:
        return []
    details = []
    for diagnostic in diagnostics:
        chain = diagnostic.get('includeChain', [])
        if not chain or chain[0] != header or chain[-1] != diagnostic['includer']:
            return []
        for included in chain:
            fact = owners.owner(included)
            if not fact or fact['rule'] != source['rule'] or fact['root'] != source['root']:
                return []
        include = pathlib.PurePosixPath(diagnostic['include'])
        if include.is_absolute() or '..' in include.parts or '\\' in str(include) or ':' in str(include):
            return []
        matches = []
        for candidate in (pathlib.PurePosixPath(diagnostic['includer']).parent / include,
                          directory / 'Private' / include, directory / include):
            fact = owners.owner(candidate.as_posix())
            if (fact and fact['rule'] == source['rule'] and fact['root'] == source['root']
                    and 'Private' in candidate.relative_to(directory).parts):
                matches.append(candidate.as_posix())
        matches = sorted(set(matches))
        if len(matches) != 1:
            return []
        details.append(dict(diagnostic, privateHeader=matches[0], includeChain=[*chain, matches[0]]))
    return details


def _observation_key(value):
    if isinstance(value, dict):
        return ('dict', tuple(sorted((key, _observation_key(item)) for key, item in value.items())))
    if isinstance(value, list):
        return ('list', tuple(_observation_key(item) for item in value))
    return value


def _init_header_aggregation(candidate_ids, supporting_headers):
    global _header_aggregation
    _header_aggregation = (candidate_ids, supporting_headers)


def _aggregate_header_shard_process(items):
    return _aggregate_header_shard((*items, *_header_aggregation))


def _aggregate_header_shard(items):
    """Load and filter independent header observations before ordered reduction."""
    output, results, candidate_ids, supporting_headers = items
    loaded = []
    for result in results:
        if result['status'] != 'collected':
            loaded.append((result, None))
            continue
        document = read(output / result['output'])
        if candidate_ids is not None and (result['module'], result['header']) not in supporting_headers:
            document['symbols'] = [symbol for symbol in document['symbols'] if identity(symbol) in candidate_ids]
        loaded.append((result, document))
    return loaded


def collect(args):
    inventory = read(args.inventory)
    args.modules, selection = selected_modules(args, inventory)
    for module in args.modules:
        if module not in inventory['modules']:
            raise ValueError('inventory missing requested module: ' + module)
    if not args.modules:
        raise ValueError('no plugin modules applicable to the selected target')
    output = pathlib.Path(args.output_dir)
    output.mkdir(parents=True, exist_ok=True)
    root = pathlib.Path(args.engine_root).resolve()
    project_root = getattr(args, 'project_root', None)
    module_index, module_index_digest = engine_module_index(root)
    platform = getattr(args, 'platform', 'Win64')
    platform_policy = platform_header_policy(root, platform)
    work, platform_excluded = [], []
    candidate_report = read(args.candidate_report) if getattr(args, 'candidate_report', None) else None
    if candidate_report is not None:
        _, _, binding_headers, enum_headers, candidate_ids = availability_collection_inputs(candidate_report, args.modules)
        candidate_headers = binding_headers | enum_headers
    else:
        candidate_ids = None
        candidate_headers = None
    requested_headers = {(module, header) for module in args.modules
                         for header in inventory['modules'][module]['headers']
                         if candidate_headers is None or (module, header) in candidate_headers}
    supporting_headers = alias_adapter_supporting_headers(requested_headers)
    selectors = {m: command_for(args.compile_commands, m, getattr(args, 'target', 'AutoBindCoverageEditor')) for m in args.modules}
    for module in args.modules:
        headers = list(dict.fromkeys(inventory['modules'][module]['headers']
                       + sorted(header for owner, header in supporting_headers if owner == module)))
        for header in headers:
            if (candidate_headers is not None and (module, header) not in candidate_headers
                    and (module, header) not in supporting_headers):
                continue
            excluded_folder = platform_excluded_folder(header, platform_policy)
            if excluded_folder:
                platform_excluded.append(dict(module=module, header=header, status='skipped',
                    reason='platform-excluded', skipReasonCode='platform-excluded',
                    platform=platform, excludedFolder=excluded_folder))
                continue
            exclusion = standalone_header_exclusion(root, header, project_root)
            if exclusion and not (module == 'Engine' and header in ENGINE_HEADER_UNIT_CONSUMER_CANDIDATES
                                  and exclusion['reason'] == 'header-unit-skip'):
                platform_excluded.append(dict(module=module, header=header, status='skipped',
                    skipReasonCode=exclusion['reason'], diagnostic='', **exclusion))
                continue
            token = hashlib.sha256(header.encode()).hexdigest()[:20]
            work.append((module, header, output / 'headers' / module / (token + '.json')))

    resource_gate = getattr(args, 'resource_gate', None)
    if resource_gate is None:
        args.jobs = launcher.collection_jobs(getattr(args, 'jobs', None))
    else:
        args.jobs = min(resource_gate.limit, getattr(args, 'jobs', None) or resource_gate.limit)
    print('Header collection workers: %d' % args.jobs, flush=True)
    session = launcher.CollectionSession(resource_gate=resource_gate)
    # Account for declaration collection plus semantic qualification, and
    # leave proportional room for the CPU share granted to this UE job.
    compiler_budget = int(os.environ.get('SOLOAS_UBT_MAX_ACTIONS_BUDGET', '0'))
    timeout_scale = (min(4, max(2, ((os.cpu_count() or 1) + compiler_budget - 1) // compiler_budget))
                     if compiler_budget > 0 and args.jobs > 1 else 2)
    header_timeout = args.header_timeout * timeout_scale

    def one(item):
        module, header, destination = item
        started = time.perf_counter()
        destination.parent.mkdir(parents=True, exist_ok=True)
        command = [sys.executable, str(HERE / 'launcher.py'), '--compile-commands', str(args.compile_commands),
                   '--tu-selector', selectors[module], '--header', str(project_selection.source_path(root, project_root, header)), '--header-root', str(root),
                   '--module', module, '--declaring-module', module, '--engine-profile', args.engine_profile,
                   '--target', getattr(args, 'target', 'AutoBindCoverageEditor'), '--platform', platform, '--config', 'Development',
                   '--engine-provenance', args.engine_profile, '--ubt-provenance', 'GenerateClangDatabase-consumer-v1',
                   '--tool-version', args.tool_version, '--helper', str(args.helper), '--output', str(destination),
                   '--timeout', str(header_timeout)]
        if project_root is not None:
            command += ['--project-root', str(project_root)]
        try:
            slots = getattr(args, 'parse_slots', None)
            if resource_gate is not None:
                with resource_gate:
                    if slots is None:
                        result = session.run(command)
                    else:
                        with slots:
                            result = session.run(command)
            elif slots is None:
                result = session.run(command)
            else:
                with slots:
                    result = session.run(command)
            success = result.returncode == 0
            failure_path = destination.with_suffix('.failure.json')
            failure = read(failure_path) if failure_path.is_file() else {}
            reason, detail = classify_header_failure(failure, result.returncode) if not success else (None, [])
            diagnostic = result.stderr[-6000:] if not success else ''
            if result.returncode == 124:
                reason, detail = 'header-parse-timeout', []
            elif result.returncode == 7:
                # Helper status 7 rejects this header's symbol/identity facts;
                # the SDK/provenance guards use separate exit statuses.
                reason = ('usr-parameter-return-signature-mismatch'
                          if 'USR parameter/return signature mismatch:' in diagnostic
                          else 'header-canonical-identity-conflict'
                          if 'duplicate canonical overload:' in diagnostic
                          else 'header-symbol-contract-rejected')
                detail = [dict(kind='symbol-identity-conflict', includer=header,
                               includeChain=[header], message=diagnostic)]
            for path, replacement in [(str(root), '<engine>'), (str(output.resolve()), '<output>'), (str(HERE), '<tool>')]:
                diagnostic = diagnostic.replace(path, replacement).replace(path.replace('\\', '/'), replacement)
            diagnostic = re.sub(r'[A-Za-z]:[/\\][^\r\n\'\"]*', '<path>', diagnostic)
            if reason == 'not-self-contained-under-public-include-paths':
                private = public_includes_private(root, header, detail, project_root)
                if private:
                    return {'module': module, 'header': header, 'status': 'skipped',
                            'reason': 'parser-unreachable', 'skipReasonCode': 'public-includes-private',
                            'skipReason': 'parser-unreachable: public-includes-private',
                            'includeChains': private, 'diagnostic': diagnostic,
                            'recordedHeaderFailure': True, 'failureReason': 'public-includes-private',
                            'failureDetail': detail}
        except subprocess.TimeoutExpired:
            success, diagnostic = False, 'header-parse-timeout'
            reason, detail = 'header-parse-timeout', []
        if not success and not destination.with_suffix('.failure.json').is_file():
            write(destination.with_suffix('.failure.json'), dict(schemaVersion=1,
                kind=reason, diagnostics=detail, diagnostic=diagnostic))
        isolated = not success and reason != 'collector-contract'
        return {'module': module, 'header': header,
                'status': 'collected' if success else 'skipped' if isolated else 'failed',
                'output': destination.relative_to(output).as_posix(), 'diagnostic': diagnostic,
                **({'elapsedSeconds': round(time.perf_counter() - started, 3)}
                   if reason == 'header-parse-timeout' else {}),
                **({'failureReason': reason, 'failureDetail': detail,
                    'hardFailure': not isolated,
                    **({'reason': 'parser-unreachable', 'skipReasonCode': reason,
                        'skipReason': 'parser-unreachable: ' + reason, 'recordedHeaderFailure': True,
                        'includeChains': detail or [dict(includer=header, includeChain=[header])]}
                       if isolated else {})} if not success else {})}

    parse_started = time.perf_counter()
    results = list(platform_excluded)
    # Bound submitted work so a contract/SDK failure stops the sweep promptly.
    # A slow header is isolated; contract failures and repeated native crashes stop the sweep.
    consecutive_crashes = 0
    pending = iter(work)
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as executor:
        active = {executor.submit(one, item) for item in [next(pending, None) for _ in range(args.jobs)]
                  if item is not None}
        stopped = False
        while active:
            done, active = concurrent.futures.wait(active, return_when=concurrent.futures.FIRST_COMPLETED)
            for future in done:
                result = future.result()
                consecutive_crashes = (consecutive_crashes + 1
                    if result.get('failureReason') == 'helper-crash' else 0)
                if consecutive_crashes >= 3:
                    result.update(status='failed', hardFailure=True, recordedHeaderFailure=False)
                stopped |= bool(result.get('hardFailure'))
                results.append(result)
                if result['status'] != 'collected':
                    print(result['status'].upper() + ' ' + result['header'] + ': '
                          + str(result.get('failureReason')) + '\n' + result['diagnostic'], flush=True)
            if not stopped:
                for _ in done:
                    item = next(pending, None)
                    if item is not None:
                        active.add(executor.submit(one, item))
            if len(results) % 25 < len(done) or not active:
                collected = sum(r['status'] == 'collected' for r in results)
                skipped = sum(r['status'] == 'skipped' for r in results)
                print('%d/%d headers; %d collected, %d skipped' % (
                    len(results), len(work) + len(platform_excluded), collected, skipped), flush=True)
        if stopped:
            results.extend(dict(module=module, header=header, status='failed',
                failureReason='collection-aborted-infrastructure', hardFailure=True, diagnostic='not attempted')
                for module, header, _ in pending)
    order = {(module, header): index for index, (module, header, _) in enumerate(work)}
    order.update({(row['module'], row['header']): len(work) + index
                  for index, row in enumerate(platform_excluded)})
    results.sort(key=lambda row: order[(row['module'], row['header'])])
    aggregate_started = time.perf_counter()
    print('Header parsing and IR: %.2fs' % (aggregate_started - parse_started), flush=True)
    records = []
    if selection and 'descriptor' not in selection:
        for module in selection['targetNotApplicableModules']:
            records.extend({'module': module, 'header': header, 'status': 'skipped',
                            'reason': selection['exclusionReasons'][module]}
                           for header in inventory['modules'][module]['headers'])
    inheritance_edges = []
    seen_edges = set()
    type_facets = {}
    symbols = {}
    shards = [(output, results[index:index + 16], candidate_ids, supporting_headers)
              for index in range(0, len(results), 16)]
    def merge_shards(loaded_shards):
        for shard in loaded_shards:
            yield from shard
    aggregate_jobs = getattr(args, 'aggregate_jobs', args.jobs)
    aggregate_workers = min(aggregate_jobs, len(shards) or 1, 61 if os.name == 'nt' else aggregate_jobs)
    print('Header aggregation workers: %d' % aggregate_workers, flush=True)
    # Aggregation workers share the same budget as the other lane's parsers.
    with contextlib.ExitStack() as reservations:
        slots = getattr(args, 'parse_slots', None)
        if slots is not None:
            for _ in range(aggregate_workers):
                reservations.enter_context(slots)
        if aggregate_workers > 1:
            # Keep at most one shard per worker in flight; collected IR can be large.
            def parallel_shards():
                with concurrent.futures.ProcessPoolExecutor(max_workers=aggregate_workers,
                        initializer=_init_header_aggregation, initargs=(candidate_ids, supporting_headers)) as pool:
                    pending = collections.deque()
                    iterator = iter(shards)
                    for shard in itertools.islice(iterator, aggregate_workers):
                        pending.append(pool.submit(_aggregate_header_shard_process, shard[:2]))
                    while pending:
                        yield pending.popleft().result()
                        shard = next(iterator, None)
                        if shard is not None:
                            pending.append(pool.submit(_aggregate_header_shard_process, shard[:2]))
            loaded_shards = parallel_shards()
        else:
            loaded_shards = map(_aggregate_header_shard, shards)
        for result, document in merge_shards(loaded_shards):
            if document is None:
                records.append(result)
                continue
            records.append(dict(result, contract=document['contract'],
                                **({key: document[key] for key in ('includedHeaders', 'includedHeadersSha256', 'publicIncludeChains')
                                    if key in document})))
            new_edges = [(edge, _observation_key(edge)) for edge in document.get('inheritanceEdges', [])]
            inheritance_edges.extend(edge for edge, key in new_edges if key not in seen_edges)
            seen_edges.update(key for _, key in new_edges)
            for facet in document.get('typeFacets', []):
                key = (facet['declaringModule'], facet['canonicalName'], facet['headerPath'])
                if key in type_facets and type_facets[key] != facet:
                    raise ValueError('conflicting type facet: ' + facet['canonicalName'])
                type_facets[key] = facet
            for symbol in document['symbols']:
                key = identity(symbol)
                if (candidate_ids is not None and key not in candidate_ids
                        and (result['module'], result['header']) not in supporting_headers):
                    continue
                if key in symbols:
                    old = symbols[key]
                    for fact in ['parameterSignature', 'access']:
                        if old[fact] != symbol[fact]:
                            raise ValueError('conflicting header observations: ' + key + ' ' + fact)
                    for fact in ('pureVirtual', 'pureVirtualKnown', 'refQualifier', 'exceptionSpecification'):
                        if fact in old and fact in symbol and old[fact] != symbol[fact]:
                            raise ValueError('conflicting header observations: ' + key + ' ' + fact)
                    if old.get('reflectionPath') and symbol.get('reflectionPath') and old['reflectionPath'] != symbol['reflectionPath']:
                        raise ValueError('conflicting reflection paths: ' + key)
                    if old.get('definition') and not symbol.get('definition'):
                        continue
                    if not symbol.get('reflectionPath') and old.get('reflectionPath'):
                        symbol = dict(symbol, reflectionPath=old['reflectionPath'], reflectionKind=old['reflectionKind'],
                                      reflectionPathSource=old['reflectionPathSource'])
                symbols[key] = symbol
    merged_at = time.perf_counter()
    print('Header aggregation read and merge: %.2fs' % (merged_at - aggregate_started), flush=True)
    failed_headers = {(r['module'], r['header']) for r in records if r.get('recordedHeaderFailure')}
    symbols = {key: symbol for key, symbol in symbols.items()
               if (symbol['declaringModule'], symbol['headerPath']) not in failed_headers}
    inheritance_edges = [edge for edge in inheritance_edges
                         if (edge.get('declaringModule'), edge.get('headerPath')) not in failed_headers]
    type_facets = [facet for _, facet in sorted(type_facets.items())
                   if (facet.get('declaringModule'), facet.get('headerPath')) not in failed_headers]
    closure_path = pathlib.Path(next(iter(selectors.values()))).parent.parent.parent / 'AutoBindCoverage.include-closure.json'
    closure = read(closure_path) if closure_path.is_file() else None
    enum_free_failures = {}
    counterpart_path = getattr(args, 'counterpart_ir', None)
    if args.target == 'AutoBindCoverage' and counterpart_path and any(
            r.get('recordedHeaderFailure') and r.get('hardFailure') is False for r in records):
        counterpart_path = pathlib.Path(counterpart_path)
        counterpart = read(counterpart_path)
        for record in records:
            proof = soft_failure_without_enums(root, record, counterpart, counterpart_path.parent, args.engine_profile, project_root)
            if proof:
                enum_free_failures[(record['module'], record['header'])] = proof
    module_complete = {m: all(r['status'] == 'collected' or (r['status'] == 'skipped'
        and (r.get('skipReasonCode') == 'platform-excluded'
             or (r['module'], r['header']) in enum_free_failures)) for r in records if r['module'] == m)
        for m in args.modules}
    not_self_contained = [dict(module=r['module'], header=r['header'], **detail)
                          for r in records if r.get('failureReason') == 'not-self-contained-under-public-include-paths'
                          for detail in r['failureDetail']]
    complete = all(r['status'] in {'collected', 'skipped'} for r in records)
    header_summary = header_collection_summary(records)
    failure_count = header_summary['recordedHeaderFailures']
    collection_status = ('complete with %d recorded header failures' % failure_count if complete else
                         'stopped on infrastructure failure')
    document = {'schemaVersion': 1, 'complete': complete, 'collectionStatus': collection_status,
          'moduleCompleteness': module_complete,
          **({'enumFreeSoftFailures': [enum_free_failures[key] for key in sorted(enum_free_failures)]}
             if enum_free_failures else {}),
          'headerCollection': header_summary, 'engineModuleIndexSha256': module_index_digest,
          'platformExclusions': platform_policy,
          'notSelfContained': not_self_contained, 'engineProfile': args.engine_profile,
          'target': getattr(args, 'target', 'AutoBindCoverageEditor'),
          'compileDatabaseSha256': launcher.digest_file(args.compile_commands), 'commandSelection': 'per-module-UBT-public-consumer',
          'headerScope': inventory['headerScope'],
          **({'includeClosure': closure} if closure else {}),
          **({'supportingHeaders': [{'module': module, 'header': header, 'reason': 'alias-adapter-required-header'}
                                   for module, header in sorted(supporting_headers)]} if supporting_headers else {}),
          'modules': [] if selection and candidate_report is not None else args.modules, 'headers': records,
          **({('pluginSelection' if 'descriptor' in selection else 'moduleSelection'): selection,
              'collectionScope': 'candidate-subset' if candidate_report is not None else 'full-public-headers'} if selection else {}),
          'symbols': sorted(symbols.values(), key=identity), 'inheritanceEdges': inheritance_edges,
          'typeFacets': type_facets}
    exports_started = time.perf_counter()
    print('Header aggregation finalize: %.2fs' % (exports_started - merged_at), flush=True)
    module_exports.annotate_link_evidence(document, root, inventory,
        getattr(args, 'export_cache', None) or closure_path.parent / 'Intermediate/AngelscriptAutoBind/ExportCache', project_root=project_root)
    write_started = time.perf_counter()
    print('Header aggregation exports: %.2fs' % (write_started - exports_started), flush=True)
    write(output / 'module-ir.json', document)
    print('Header aggregation IR write: %.2fs' % (time.perf_counter() - write_started), flush=True)
    print('Module collection aggregation: %.2fs' % (time.perf_counter() - aggregate_started), flush=True)
    print('Header collection results: collected=%d skipped=%d timeouts=%d' % (
        header_summary['collectedHeaders'], header_summary['skippedHeaders'],
        header_summary['failureReasons'].get('header-parse-timeout', 0)), flush=True)
    print('Header cache (%s): hits=%d misses=%d bypassed=%d' % (document['target'],
        session.cache_hits, session.cache_misses, session.cache_bypasses), flush=True)
    print('Module IR ' + collection_status, flush=True)
    return 0 if complete and not any(r.get('hardFailure') for r in records) else 2



def binding_candidates(report):
    return [s for s in report['symbols'] if (s.get('disposition') == 'direct'
            or (s.get('disposition') == 'curated' and s.get('reason') == 'audited-center-extents-alias-out-adapter'))
            and s.get('access') in {'public', 'protected'} and not s.get('generated')
            and (s.get('kind') in {'function', 'method'}
                 or s.get('reason') in {'registered-value-scalar-field', 'registered-static-scalar-field'})]


def enum_declarations(report):
    return [s for s in report.get('symbols', [])
            if s.get('kind') == 'type' and s.get('declarationKind') == 'EnumDecl'
            and s.get('definition') and s.get('access') == 'public' and not s.get('generated')]


def availability_collection_inputs(report, modules):
    import plain_values
    selected = set(modules)
    candidates = {identity(s): s for s in binding_candidates(report) + plain_values.availability_symbols(report)}
    # A dependency-bound callable still needs its own per-target declaration
    # observation, even when the initial pass cannot name its script types.
    candidates.update((identity(s), s) for s, *_ in plain_values.dependency_calls(report))
    bindings = [s for s in candidates.values() if s['declaringModule'] in selected]
    enums = [s for s in enum_declarations(report) if s['declaringModule'] in selected]
    binding_headers = {(s['declaringModule'], s['headerPath']) for s in bindings}
    enum_headers = {(s['declaringModule'], s['headerPath']) for s in enums}
    binding_headers |= alias_adapter_supporting_headers(binding_headers)
    headers = binding_headers | enum_headers
    symbols = {identity(s) for s in report['symbols']
               if (s['declaringModule'], s['headerPath']) in headers}
    return bindings, enums, binding_headers, enum_headers, symbols


def resolve_enum_availability_header(enum, headers):
    """Use a collected including header only when its IR proves a fragment include."""
    module = enum['declaringModule']
    header = enum['headerPath']
    key = (module, header)
    if key in headers:
        return key, None
    if pathlib.PurePosixPath(header).suffix.lower() in {'.h', '.hpp'}:
        return None, 'standalone enum header was not collected'

    definition_header = enum.get('definitionIncludeHeader')
    if not definition_header:
        return None, 'definitionIncludeHeader is missing'

    def includes_fragment(record, fragment):
        digest = record.get('includedHeadersSha256', {}).get(fragment)
        return (fragment in record.get('includedHeaders', [])
                and isinstance(digest, str) and re.fullmatch(r'[0-9a-fA-F]{64}', digest))

    definition_key = (module, definition_header)
    definition_record = headers.get(definition_key)
    if pathlib.PurePosixPath(definition_header).suffix.lower() in {'.h', '.hpp'}:
        if not definition_record or definition_record.get('status') != 'collected':
            return None, 'definitionIncludeHeader is not collected in the enum module'
        if not includes_fragment(definition_record, header):
            return None, 'definitionIncludeHeader does not record the fragment path and SHA-256'
        return definition_key, None

    fragments = {header, definition_header}
    includers = [record for record in headers.values()
                 if record.get('module') == module and record.get('status') == 'collected'
                 and all(includes_fragment(record, fragment) for fragment in fragments)]
    if len(includers) == 1:
        including = includers[0]
        return (module, including['header']), None
    if not includers:
        return None, 'no collected same-module includer records the fragment path and SHA-256'
    return None, 'multiple collected same-module includers record the fragment path and SHA-256'


def included_through_header_mapping(key, headers):
    mapping = INCLUDED_THROUGH_HEADER_MAPPINGS.get(key)
    record = headers.get(key, {})
    if (mapping and record.get('status') == 'skipped'
            and record.get('convention') == mapping['convention']):
        return mapping
    return None


def target_configuration_exclusion(record):
    if record.get('status') != 'skipped' or record.get('skipReasonCode') != 'header-unit-skip':
        return None
    convention = record.get('convention', '')
    marker = '// HEADER_UNIT_SKIP - '
    if not convention.startswith(marker):
        return None
    reason = convention[len(marker):]
    if (re.search(r'\bif\s+[A-Za-z_]\w*\s+is\s+not\s+set\b', reason, re.IGNORECASE)
            or re.search(r'\bmodule\b.*\b(?:is\s+)?not\s+enabled\b', reason, re.IGNORECASE)):
        return convention
    return None


# SOLOAS-COMPAT-BEGIN(5.4) Prove the UHT-only UModel description against both native targets [test: HeaderCollector.test_header_failures] [id: CS.Compatibility.AutoBind.ModuleCollect.IntrinsicModelUhtOnly]
def uht_intrinsic_model_non_candidate(key, editor, game, editor_headers, game_headers):
    """Prove the UE 5.4 UHT-only UModel description has a separate C++ definition."""
    intrinsic = ('Engine', 'Engine/Source/Runtime/Engine/Classes/Intrinsic/Model.h')
    native = ('Engine', 'Engine/Source/Runtime/Engine/Public/Model.h')
    if key != intrinsic:
        return False
    # These hashes bind the no-CPP UHT description and the actual class header.
    intrinsic_sha = '9f64268b30a4955c137bd1b4992e7210b4e047ba8ad8baa1ec9249eff60557ba'
    native_sha = '3aec66c7537bc04b5f49555fc479ed438331590a3ca93dddb110d55a6e0c20cc'
    for lane, headers, target in ((editor, editor_headers, 'AutoBindCoverageEditor'),
                                  (game, game_headers, 'AutoBindCoverage')):
        skipped, observed = headers.get(intrinsic, {}), headers.get(native, {})
        contract = observed.get('contract', {})
        if (lane.get('complete') is not True or lane.get('target') != target
                or skipped.get('status') != 'skipped' or skipped.get('skipReasonCode') != 'header-unit-skip'
                or skipped.get('convention') != '// HEADER_UNIT_SKIP' or skipped.get('headerSha256') != intrinsic_sha
                or observed.get('status') != 'collected' or contract.get('target') != target
                or contract.get('inputDigest') != native_sha):
            return False
        definitions = [symbol for symbol in lane.get('symbols', [])
                       if symbol.get('canonicalName') == 'UModel' and symbol.get('definition') is True]
        if len(definitions) != 1 or any(definitions[0].get(name) != value for name, value in {
                'kind': 'type', 'declarationKind': 'ClassDecl', 'declaringModule': 'Engine',
                'headerPath': native[1], 'usr': 'c:@S@UModel'}.items()):
            return False
    return True

# SOLOAS-COMPAT-END

def enum_values(report, enum):
    name = enum['canonicalName']
    return [s for s in report.get('symbols', [])
            if s.get('declarationKind') == 'EnumConstantDecl'
            and (s.get('owner') == name or s.get('canonicalName', '').startswith(name + '::'))]


class EnumDependencyMatcher:
    """Match enum names in type spellings without changing identifier boundaries."""

    def __init__(self, enum_names):
        self.names = tuple(enum_names)
        self.transitions = [{}]
        self.failures = [0]
        self.outputs = [[]]
        self.output_links = [-1]
        self.empty_names = []

        for index, name in enumerate(self.names):
            if not name:
                self.empty_names.append(index)
                continue
            state = 0
            for character in name:
                next_state = self.transitions[state].get(character)
                if next_state is None:
                    next_state = len(self.transitions)
                    self.transitions[state][character] = next_state
                    self.transitions.append({})
                    self.failures.append(0)
                    self.outputs.append([])
                    self.output_links.append(-1)
                state = next_state
            self.outputs[state].append((index, len(name)))

        queue = collections.deque()
        for state in self.transitions[0].values():
            queue.append(state)
        while queue:
            state = queue.popleft()
            fallback = self.failures[state]
            self.output_links[state] = (fallback if self.outputs[fallback]
                                        else self.output_links[fallback])
            for character, next_state in self.transitions[state].items():
                fallback = self.failures[state]
                while fallback and character not in self.transitions[fallback]:
                    fallback = self.failures[fallback]
                self.failures[next_state] = self.transitions[fallback].get(character, 0)
                queue.append(next_state)

    @staticmethod
    def _is_identifier_character(character):
        return (character == '_' or 'A' <= character <= 'Z'
                or 'a' <= character <= 'z' or '0' <= character <= '9')

    def find(self, text):
        matched = set()
        state = 0
        for end, character in enumerate(text, 1):
            while state and character not in self.transitions[state]:
                state = self.failures[state]
            state = self.transitions[state].get(character, 0)
            output_state = state
            while output_state >= 0:
                for index, length in self.outputs[output_state]:
                    start = end - length
                    if ((start == 0 or not self._is_identifier_character(text[start - 1]))
                            and (end == len(text)
                                 or not self._is_identifier_character(text[end]))):
                        matched.add(index)
                output_state = self.output_links[output_state]

        if self.empty_names:
            for position in range(len(text) + 1):
                left = position == 0 or not self._is_identifier_character(text[position - 1])
                right = position == len(text) or not self._is_identifier_character(text[position])
                if left and right:
                    matched.update(self.empty_names)
                    break

        return [self.names[index] for index in sorted(matched)]


def enum_dependencies(symbol, matcher):
    types = [symbol.get('returnType', {})] + [p.get('type', {}) for p in symbol.get('parameters', [])]
    spellings = ' '.join(value for item in types if isinstance(item, dict)
                         for value in (item.get('canonicalName', ''), item.get('sourceSpelling', '')))
    return matcher.find(spellings)


def restrict_target_availability(symbols):
    """Apply audited native implementation limits without granting target membership."""
    restrictions = read(HERE / 'binding_exceptions.json').get('targetAvailability', {})
    applied = 0
    for symbol in symbols:
        restriction = restrictions.get(identity(symbol))
        if restriction is None:
            continue
        if (restriction.get('availableTargets') != ['Editor'] or not restriction.get('reason')
                or not restriction.get('evidence')):
            raise ValueError('invalid target restriction: ' + identity(symbol))
        availability = symbol.get('targetAvailability')
        if availability not in (['Editor', 'Game'], ['Editor']):
            continue  # Unknown header membership must still fail at emission.
        symbol['targetAvailability'] = ['Editor']
        symbol['targetExclusions'] = {'Game': {
            'disposition': 'unsupported', 'reason': restriction['reason'],
            'evidence': restriction['evidence']}}
        applied += 1
    return applied


def target_availability(args):
    """Join real header observations, then apply audited native implementation limits."""
    report, game = read(args.report), read(args.game_ir)
    if 'schemaVersion' in report and (type(report['schemaVersion']) is not int or report['schemaVersion'] != 1):
        raise ValueError('unsupported classifier report schemaVersion')
    editor = read(args.editor_ir)
    if (game.get('target') != 'AutoBindCoverage' or not isinstance(game.get('headers'), list)
            or not isinstance(game.get('symbols'), list)):
        raise ValueError('Game target availability is unknown: require AutoBindCoverage collection')
    if getattr(args, 'plugin', None):
        if pathlib.Path(args.report).resolve() == pathlib.Path(args.output).resolve():
            raise ValueError('--plugin requires a distinct target report output; preserve the full census')
        types = plugin_module_types(args.plugin)
        observed_modules = {s['declaringModule'] for s in report['symbols']}
        if observed_modules - types.keys():
            raise ValueError('report contains modules outside the selected plugin: ' + ', '.join(sorted(observed_modules - types.keys())))
        document = read(args.plugin)
        variants = project_selection.descriptor_module_variants(document)
        rows = {n: {'name': n, 'moduleType': types[n], 'moduleVariants': entries,
                    'pluginRestrictions': {k: document[k] for k in ('SupportedTargetPlatforms', 'HasExplicitPlatforms') if k in document}}
                for n, entries in variants.items()}
        selected = [n for n in types if inventory_module_applicability(rows[n], 'Game')[0]]
        if not selected:
            raise ValueError('no plugin modules applicable to the selected target')
        excluded = [n for n in types if n not in selected]
        report['pluginSelection'] = {
            'descriptor': pathlib.Path(args.plugin).name, 'descriptorSha256': launcher.digest_file(args.plugin),
            'sourceReportSha256': launcher.digest_file(args.report),
            'modules': list(types), 'moduleTypes': types, 'selectedModules': selected,
            'targetNotApplicableModules': excluded,
            'exclusionReasons': {n: ('module-type-not-in-Game-consumer-policy:' + types[n]
                if inventory_module_applicability(rows[n], 'Game')[1] == 'dependency-module-editor-only'
                else inventory_module_applicability(rows[n], 'Game')[1]) for n in excluded}}
        report['symbols'] = [s for s in report['symbols'] if s['declaringModule'] in selected]
        report['modules'] = [m for m in report['modules'] if m['module'] in selected]
    isolated = {(h['module'], h['header']) for lane in (editor, game) for h in lane['headers']
                if h.get('recordedHeaderFailure')}
    report['symbols'] = [s for s in report['symbols']
                         if (s['declaringModule'], s['headerPath']) not in isolated]
    bindings, enums, binding_headers, enum_headers, _ = availability_collection_inputs(
        report, {s['declaringModule'] for s in report['symbols']})
    editor_header_rows = {(h['module'], h['header']): h for h in editor['headers']}
    game_header_rows = {(h['module'], h['header']): h for h in game['headers']}
    candidate_ids = {identity(symbol) for symbol in bindings}
    for enum in enums:
        candidate_ids.add(identity(enum))
        candidate_ids.update(identity(value) for value in enum_values(report, enum))
    configuration_exclusions = []
    fully_unavailable_ids = set()
    for key in sorted(binding_headers | enum_headers):
        target_reasons = {}
        for target, lane_headers in (('Editor', editor_header_rows), ('Game', game_header_rows)):
            reason = target_configuration_exclusion(lane_headers.get(key, {}))
            if reason:
                target_reasons[target] = {'reasonCode': 'header-unit-skip', 'reason': reason}
        if not target_reasons:
            continue
        candidates = [symbol for symbol in report['symbols']
                      if identity(symbol) in candidate_ids
                      and (symbol['declaringModule'], symbol['headerPath']) == key]
        if not candidates:
            continue
        configuration_exclusions.append({
            'module': key[0], 'header': key[1], 'targets': target_reasons,
            'symbols': sorted(identity(symbol) for symbol in candidates),
            'candidateCount': len(candidates),
        })
        if set(target_reasons) == {'Editor', 'Game'}:
            fully_unavailable_ids.update(identity(symbol) for symbol in candidates)
    if fully_unavailable_ids:
        report['symbols'] = [symbol for symbol in report['symbols']
                             if identity(symbol) not in fully_unavailable_ids]
        bindings, enums, binding_headers, enum_headers, _ = availability_collection_inputs(
            report, {s['declaringModule'] for s in report['symbols']})
    editor_only = set()
    if not getattr(args, 'plugin', None) and editor.get('moduleSelection'):
        selection = editor['moduleSelection']
        game_selection = game.get('moduleSelection', {})
        editor_types, game_types = selection['moduleTypes'], game_selection.get('moduleTypes', {})
        if editor_types != game_types:
            editor_only_modules = sorted(set(editor_types) - set(game_types))
            game_only_modules = sorted(set(game_types) - set(editor_types))
            mismatched_modules = sorted(name for name in set(editor_types) & set(game_types)
                                        if editor_types[name] != game_types[name])
            differences = []
            if editor_only_modules:
                differences.append('Editor-only modules: ' + ', '.join(editor_only_modules))
            if game_only_modules:
                differences.append('Game-only modules: ' + ', '.join(game_only_modules))
            if mismatched_modules:
                differences.append('type-mismatch modules: ' + ', '.join(
                    '%s (Editor=%s, Game=%s)' % (name, editor_types[name], game_types[name])
                    for name in mismatched_modules))
            raise ValueError('Editor/Game aggregate module types differ: ' + '; '.join(differences))
        if set(selection['moduleTypes'].values()) - project_selection.MODULE_TYPES:
            raise ValueError('unsupported aggregate module type')
        if {s['declaringModule'] for s in report['symbols']} - selection['moduleTypes'].keys():
            raise ValueError('aggregate selection does not cover report modules')
        editor_only = set(game_selection.get('targetNotApplicableModules',
            [n for n, kind in selection['moduleTypes'].items() if kind not in project_selection.RUNTIME_TYPES]))
        report['moduleSelection'] = game_selection
    editor_binding_headers = {key for key in binding_headers if key[0] in editor_only}
    editor_enum_headers = {key for key in enum_headers if key[0] in editor_only}
    binding_headers -= editor_binding_headers
    enum_headers -= editor_enum_headers
    headers = {(h['module'], h['header']): h for h in game['headers']}
    editor_headers = {(h['module'], h['header']): h for h in editor['headers']}
    game_symbols = {identity(s): s for s in game['symbols']}
    game_enum_header_keys, game_enum_header_errors = {}, {}
    editor_enum_header_keys = {}
    game_enum_includer_keys, editor_enum_includer_keys = {}, {}
    for enum in enums:
        enum_id = identity(enum)
        game_key, game_error = resolve_enum_availability_header(enum, headers)
        editor_key, _ = resolve_enum_availability_header(enum, editor_headers)
        source_key = (enum['declaringModule'], enum['headerPath'])
        game_mapping = included_through_header_mapping(source_key, headers)
        editor_mapping = included_through_header_mapping(source_key, editor_headers)
        if game_mapping:
            game_enum_includer_keys[enum_id] = [(enum['declaringModule'], row['header'])
                                                for row in game_mapping['includers']]
            game_key = game_enum_includer_keys[enum_id][0]
            game_error = None
        if editor_mapping:
            editor_enum_includer_keys[enum_id] = [(enum['declaringModule'], row['header'])
                                                  for row in editor_mapping['includers']]
            editor_key = editor_enum_includer_keys[enum_id][0]
        if game_key:
            game_enum_header_keys[enum_id] = game_key
        if game_error:
            game_enum_header_errors[enum_id] = game_error
        if editor_key:
            editor_enum_header_keys[enum_id] = editor_key

    def format_headers(keys):
        return ', '.join('%s: %s' % key for key in sorted(keys))

    game_enum_headers = set()
    editor_enum_required_headers = set()
    for enum in enums:
        enum_id = identity(enum)
        if enum['declaringModule'] not in editor_only:
            game_enum_headers.update(game_enum_includer_keys.get(enum_id, [
                (enum['declaringModule'], enum['headerPath']) if enum_id not in game_enum_header_keys
                else game_enum_header_keys[enum_id]]))
        editor_enum_required_headers.update(editor_enum_includer_keys.get(enum_id, [
            (enum['declaringModule'], enum['headerPath']) if enum_id not in editor_enum_header_keys
            else editor_enum_header_keys[enum_id]]))
    required = binding_headers | game_enum_headers
    adapters = [s for s in bindings if s.get('reason') == 'audited-center-extents-alias-out-adapter']
    if adapters:
        required.add(('Core', CENTER_EXTENTS_ALIAS_SUPPORT_HEADER))
        runtime_types = registered_runtime_types(report)
        for symbol in adapters:
            for lane in (editor, game):
                observed = next((s for s in lane['symbols'] if identity(s) == identity(symbol)), None)
                if observed is None or not center_extents_alias_adapter(observed, lane['symbols'], runtime_types):
                    raise ValueError('center/extents adapter requires observed method and existing aliases in both targets')

    direct_missing = [key for key in binding_headers
                      if key not in headers or (headers[key].get('status') != 'collected'
                                                and not (headers[key].get('status') == 'skipped'
                                                         and (target_configuration_exclusion(headers[key])
                                                              or included_through_header_mapping(key, headers))))]
    if direct_missing:
        raise ValueError('Game target availability is unknown: a binding candidate header was not collected: '
                         + format_headers(direct_missing))
    for enum_id, keys in game_enum_includer_keys.items():
        missing = [key for key in keys if headers.get(key, {}).get('status') != 'collected']
        if missing:
            raise ValueError('Game target availability is unknown: included-through enum requires collected includers: '
                             + format_headers(missing))
    for enum_id, keys in editor_enum_includer_keys.items():
        missing = [key for key in keys if editor_headers.get(key, {}).get('status') != 'collected']
        if missing:
            raise ValueError('Editor target availability is unknown: included-through enum requires collected includers: '
                             + format_headers(missing))
    known_standalone_skip_reasons = {'include-pair', 'platform-implementation'}
    # A header-unit annotation excludes a standalone TU, not the whole target.
    # Candidate headers still require the direct/enum proofs checked above and below.
    non_candidate_skips = {key for key, value in headers.items()
                           if key not in required | enum_headers
                           and value.get('status') == 'skipped'
                           and value.get('skipReasonCode') == 'header-unit-skip'
                           and (re.fullmatch(r'// HEADER_UNIT_SKIP - \S[^\r\n]*',
                                             value.get('convention', ''))
                                or uht_intrinsic_model_non_candidate(key, editor, game, editor_headers, headers))}
    failed_game_headers = {key for key, value in headers.items()
                           if value.get('status') != 'collected' and key[0] not in editor_only
                           and value.get('skipReasonCode') != 'platform-excluded'
                           and not target_configuration_exclusion(value)
                           and not included_through_header_mapping(key, headers)
                           and not (value.get('status') == 'skipped'
                                    and value.get('skipReasonCode') in known_standalone_skip_reasons)}
    failed_game_headers -= non_candidate_skips
    unexpected_failures = failed_game_headers - enum_headers - game_enum_headers - isolated
    if unexpected_failures:
        raise ValueError('Game target availability is unknown: a non-enum candidate header was not collected: '
                         + format_headers(unexpected_failures))
    missing_enum_headers = {(enum['declaringModule'], enum['headerPath']) for enum in enums
                            if enum['declaringModule'] not in editor_only
                            and identity(enum) not in game_enum_header_keys}
    if game.get('complete') is True and ((failed_game_headers - isolated) or missing_enum_headers):
        failed_headers = (failed_game_headers - isolated) | missing_enum_headers
        unresolved = sorted({
            '%s: %s (%s)' % (enum['declaringModule'], enum['headerPath'],
                             game_enum_header_errors.get(identity(enum), 'no collected header record'))
            for enum in enums if (enum['declaringModule'], enum['headerPath']) in missing_enum_headers})
        detail = '; enum header resolution failed: ' + ', '.join(unresolved) if unresolved else ''
        raise ValueError('Game collection claims complete with failed header records: '
                         + format_headers(failed_headers) + detail)
    if game.get('complete') is False and not failed_game_headers and not missing_enum_headers:
        raise ValueError('Game collection is incomplete without failed header records')

    editor_required = required | editor_binding_headers | editor_enum_required_headers
    for key in editor_required:
        previous = editor_headers.get(key, {})
        if previous.get('status') != 'collected':
            if target_configuration_exclusion(previous):
                continue
            raise ValueError('Editor target availability is unknown: a binding or enum header was not collected')

        editor_contract = previous.get('contract', {})
        contract = headers.get(key, {}).get('contract', {})
        if editor_contract.get('target') != 'AutoBindCoverageEditor' or editor_contract.get('digestVerification') != 'launcher-verified-v1':
            raise ValueError('Editor target availability requires verified Editor header contracts')
        if key in headers and headers[key].get('status') == 'collected':
            if contract.get('target') != 'AutoBindCoverage' or contract.get('digestVerification') != 'launcher-verified-v1':
                raise ValueError('Game target availability requires verified Game header contracts')
            for fact in ['inputDigest', 'toolSha256', 'toolVersion']:
                if not contract.get(fact) or contract[fact] != editor_contract.get(fact):
                    raise ValueError('Editor/Game source or collector mismatch: ' + key[1] + ' ' + fact)

    counts = collections.Counter({'shared': 0, 'editorOnly': 0, 'unknown': 0})
    for symbol in bindings:
        observed = game_symbols.get(identity(symbol))
        key = (symbol['declaringModule'], symbol['headerPath'])
        editor_skip = target_configuration_exclusion(editor_headers.get(key, {}))
        game_skip = target_configuration_exclusion(headers.get(key, {}))
        compatible = (symbol['declaringModule'] not in editor_only and observed is not None
                      and observed.get('access') == symbol.get('access')
                      and all(symbol.get(fact) == observed.get(fact)
                              for fact in ['declarationKind', 'static', 'constMethod']))
        if editor_skip and game_skip:
            raise ValueError('candidate was not filtered despite both targets excluding its header: ' + format_headers([key]))
        if editor_skip:
            symbol['targetAvailability'] = ['Game'] if compatible else None
            symbol['targetExclusions'] = {'Editor': {
                'disposition': 'not-applicable', 'reason': 'editor-header-skipped:header-unit-skip',
                'evidence': editor_skip}}
        elif game_skip:
            symbol['targetAvailability'] = ['Editor']
            symbol['targetExclusions'] = {'Game': {
                'disposition': 'not-applicable', 'reason': 'game-header-skipped:header-unit-skip',
                'evidence': game_skip}}
        else:
            symbol['targetAvailability'] = ['Editor', 'Game'] if compatible else ['Editor']
            symbol.pop('targetExclusions', None)
    for symbol in bindings:
        if symbol.get('targetAvailability') != ['Editor', 'Game']:
            continue
        other = game_symbols.get(identity(symbol), {})
        # The shared generated call is also compiled under Game conditionals.
        # Preserve Editor export evidence for common references; a Game-only
        # variable without that evidence remains explicitly unproved.
        references = {(r['headerPath'], r['mangledName']): r for r in symbol.get('variableReferences', [])}
        for reference in other.get('variableReferences', []):
            references.setdefault((reference['headerPath'], reference['mangledName']), reference)
        if references:
            symbol['variableReferences'] = list(references.values())
        proof = symbol.get('plainCompilerProof')
        if proof:
            game_proof = other.get('plainCompilerProof') or {}
            symbol['plainCompilerProof'] = dict(proof, **{
                key: proof.get(key) is True and game_proof.get(key) is True
                for key in ('complete', 'destruct', 'default', 'copy', 'assign', 'fields')})
        if 'plainConstructorProven' in symbol:
            symbol['plainConstructorProven'] = (symbol['plainConstructorProven'] is True
                                                and other.get('plainConstructorProven') is True)
    for symbol in report['symbols']:
        observed = game_symbols.get(identity(symbol))
        if observed:
            symbol['gameLinkEvidence'] = observed.get('linkEvidence', {})
    restrictions = restrict_target_availability(bindings)

    enum_status = {}
    enum_results = []
    for enum in enums:
        enum_id = identity(enum)
        key = game_enum_header_keys.get(enum_id, (enum['declaringModule'], enum['headerPath']))
        values = enum_values(report, enum)
        record = headers.get(key)
        reason = None
        source_header_key = (enum['declaringModule'], enum['headerPath'])
        editor_skip = target_configuration_exclusion(editor_headers.get(source_header_key, {}))
        game_skip = target_configuration_exclusion(headers.get(source_header_key, {}))
        if enum['declaringModule'] in editor_only:
            availability = ['Editor']
            reason = 'module-type-not-in-Game-consumer-policy:' + selection['moduleTypes'][enum['declaringModule']]
        elif editor_skip and game_skip:
            raise ValueError('candidate was not filtered despite both targets excluding its header: '
                             + format_headers([source_header_key]))
        elif editor_skip:
            availability = ['Game']
            reason = 'editor-header-skipped:header-unit-skip'
        elif enum_id in game_enum_includer_keys and enum_id in editor_enum_includer_keys:
            availability = ['Editor', 'Game']
        elif record is None or record.get('status') != 'collected':
            availability = None
            reason = game_enum_header_errors.get(enum_id, 'enum-target-availability-unknown')
        elif record.get('status') == 'skipped':
            availability = ['Editor']
            reason = ('game-header-skipped:header-unit-skip' if game_skip
                      else 'game-header-skipped:' + record.get('skipReasonCode', 'unspecified'))
        else:
            observed_type = game_symbols.get(identity(enum))
            observed_values = [game_symbols.get(identity(value)) for value in values]
            availability = (['Editor', 'Game'] if observed_type is not None
                            and all(value is not None for value in observed_values) else ['Editor'])
            if observed_type is None:
                reason = 'enum-not-present-in-game'
            elif any(value is None for value in observed_values):
                reason = 'enum-values-not-present-in-game'
        for symbol in [enum] + values:
            symbol['targetAvailability'] = availability
            if reason:
                symbol['targetExclusions'] = {'Game': {
                    'disposition': 'unknown' if availability is None else 'not-applicable',
                    'reason': reason, 'evidence': enum['headerPath']}}
            else:
                symbol.pop('targetExclusions', None)
        enum_status[enum['canonicalName']] = {'targetAvailability': availability,
                                               'reason': reason,
                                               'module': enum['declaringModule'],
                                               'header': enum['headerPath']}
        enum_results.append({'module': enum['declaringModule'], 'enum': enum['canonicalName'],
                             'targetAvailability': availability, 'reason': reason,
                             'header': enum['headerPath']})

    enum_dependency_matcher = EnumDependencyMatcher(enum_status)
    dependent_unknown = 0
    for symbol in bindings:
        dependencies = enum_dependencies(symbol, enum_dependency_matcher)
        unknown = [name for name in dependencies if enum_status[name]['targetAvailability'] is None]
        editor_only = [name for name in dependencies if enum_status[name]['targetAvailability'] == ['Editor']]
        if unknown:
            dependency = unknown[0]
            reason = enum_status[dependency]['reason']
            symbol['targetAvailability'] = None
            symbol['targetExclusions'] = {
                target: {'disposition': 'unknown', 'reason': reason,
                         'evidence': enum_status[dependency]['header'] + '|' + dependency}
                for target in ('Editor', 'Game')}
            dependent_unknown += 1
        elif editor_only and symbol['targetAvailability'] == ['Editor', 'Game']:
            dependency = editor_only[0]
            symbol['targetAvailability'] = ['Editor']
            symbol.setdefault('targetExclusions', {})['Game'] = {
                'disposition': 'not-applicable',
                'reason': 'enum-not-available-in-game:' + dependency,
                'evidence': enum_status[dependency]['header']}

    counts.update('shared' if s['targetAvailability'] == ['Editor', 'Game'] else
                  'editorOnly' if s['targetAvailability'] == ['Editor'] else
                  'gameOnly' if s['targetAvailability'] == ['Game'] else 'unknown'
                  for s in bindings)
    enum_counts = collections.Counter(
        'unknown' if row['targetAvailability'] is None else
        'shared' if row['targetAvailability'] == ['Editor', 'Game'] else
        'editorOnly' if row['targetAvailability'] == ['Editor'] else 'gameOnly'
        for row in enum_results)
    report['targetAvailability'] = {
        'editorTarget': 'AutoBindCoverageEditor', 'gameTarget': game['target'],
        'editorCompileDatabaseSha256': editor['compileDatabaseSha256'],
        'editorIrSha256': launcher.digest_file(args.editor_ir),
        'gameCompileDatabaseSha256': game['compileDatabaseSha256'],
        'editorCompileCommandDigests': sorted({editor_headers[key]['contract']['compileCommandDigest'] for key in editor_required}),
        'gameCompileCommandDigests': sorted({headers[key]['contract']['compileCommandDigest'] for key in required
                                              if key in headers and headers[key].get('status') == 'collected'}),
        'gameIrSha256': launcher.digest_file(args.game_ir),
        'scope': 'Editor binding candidates and public enum declarations; Win64 Development Editor (1,1) and Game (0,0) WITH_EDITOR/WITH_EDITORONLY_DATA',
        'candidateHeaders': len(editor_required), 'bindingCandidateHeaders': len(binding_headers | editor_binding_headers),
        'enumHeaders': len(enum_headers | editor_enum_headers),
        'dependentBindingsRejectedForUnknownEnums': dependent_unknown,
        'enumAvailability': {'shared': enum_counts['shared'], 'editorOnly': enum_counts['editorOnly'],
                             'gameOnly': enum_counts['gameOnly'], 'unknown': enum_counts['unknown'],
                             'declarations': enum_results},
        'auditedImplementationRestrictions': restrictions,
        'implementationScope': 'Exact audited restrictions only; header membership is not a full native Game link audit',
        **dict(counts), 'unknown': counts['unknown'] + enum_counts['unknown']}
    report['gameLinkProof'] = game.get('linkProof', {})
    report['dependencyHeaders'] = {'Editor': editor['headers'], 'Game': game['headers']}
    report['collectionStatus'] = {target: lane.get('collectionStatus')
                                  for target, lane in [('Editor', editor), ('Game', game)]}
    report['recordedHeaderFailures'] = [dict(h, target=target)
        for target, lane in [('Editor', editor), ('Game', game)]
        for h in lane['headers'] if h.get('recordedHeaderFailure')]
    definition_requests = {entry['header']: set(entry.get('types', []))
                           for entry in editor.get('supportingHeaders', [])
                           if entry.get('reason') == 'complete-type-definition'}
    supporting_definitions = []
    for symbol in editor['symbols']:
        if (symbol.get('kind') != 'type' or not symbol.get('definition')
                or symbol.get('declarationKind') not in {'ClassDecl', 'StructDecl', 'EnumDecl'}
                or symbol.get('canonicalName') not in definition_requests.get(symbol.get('definitionIncludeHeader') or symbol.get('headerPath'), set())):
            continue
        other = game_symbols.get(identity(symbol))
        availability = (['Editor', 'Game'] if other and other.get('definition')
                        and other.get('headerPath') == symbol['headerPath'] else ['Editor'])
        supporting_definitions.append(dict(symbol, targetAvailability=availability))
    if supporting_definitions:
        report['supportingTypeDefinitions'] = supporting_definitions
    report['schemaVersion'] = 1
    exclusions_output = getattr(args, 'exclusions_output', None)
    if exclusions_output:
        included_through_mappings = [
            {'module': module, 'header': header, 'includers': mapping['includers']}
            for (module, header), mapping in INCLUDED_THROUGH_HEADER_MAPPINGS.items()
            if any(enum.get('declaringModule') == module and enum.get('headerPath') == header
                   and identity(enum) in game_enum_includer_keys
                   and identity(enum) in editor_enum_includer_keys for enum in enums)]
        write(exclusions_output, {
            'schemaVersion': 1,
            'excludedHeaderCount': len(configuration_exclusions),
            'excludedCandidateCount': sum(row['candidateCount'] for row in configuration_exclusions),
            'configurationExclusions': configuration_exclusions,
            'includedThroughMappings': included_through_mappings,
        })
    write(args.output, report)
    print('Target availability: %d shared, %d Editor-only, %d enum headers, %d unknown'
          % (counts['shared'], counts['editorOnly'], len(enum_headers), report['targetAvailability']['unknown']))


def family(symbol):
    kind = symbol.get('declarationKind', '')
    if kind == 'EnumConstantDecl':
        return 'enum-value'
    if kind in {'TypedefDecl', 'TypeAliasDecl'}:
        return 'alias'
    if kind in {'Constructor', 'Destructor'}:
        return kind.lower()
    if symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator'):
        return 'operator'
    if symbol['templateDependent']:
        return 'template'
    if symbol['kind'] == 'type':
        return {'EnumDecl': 'enum', 'ClassDecl': 'class', 'StructDecl': 'struct'}.get(kind, 'type')
    if symbol['kind'] == 'data-member':
        return 'static-field' if symbol['static'] else 'field'
    if symbol['inline']:
        return 'inline'
    if symbol['kind'] == 'function':
        return 'free-function'
    if symbol['static']:
        return 'static-method'
    if symbol['virtual']:
        return 'virtual-method'
    return 'member-method'


def non_bindable_operator(symbol):
    if family(symbol) != 'operator':
        return False
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    if name in {'operator.', 'operator->', 'operator->*'}:
        return True
    if name == 'operator*':
        unary_parameter_count = 0 if symbol.get('declarationKind') == 'CXXMethod' else 1
        return len(symbol.get('parameters', [])) == unary_parameter_count
    return False



def restrict_game_native_links(report):
    """Check out-of-line Game entries without reading inactive header branches."""
    failures = {}
    for symbol in report['symbols']:
        if (symbol.get('kind') not in {'method', 'function', 'constructor'}
                or symbol.get('disposition') in {'unsupported', 'excluded'}
                or 'Game' not in (symbol.get('targetAvailability') or [])
                or not symbol.get('headerPath', '').startswith('Engine/')):
            continue
        evidence = symbol.get('gameLinkEvidence', {})
        # Inline/header definitions are compiler facts from the Game header TU.
        # Raw header text can also contain inactive WITH_EDITORONLY_DATA bodies.
        if evidence.get('headerDefinition') or evidence.get('headerInline'):
            continue
        if (symbol.get('virtual') and not symbol.get('static')
                and not symbol.get('final') and not symbol.get('ownerFinal')):
            continue  # Ordinary virtual calls reference a slot, not this body.
        if evidence.get('status') == 'defined':
            continue
        failure = dict(symbol=identity(symbol), reason=evidence.get('reason', 'game-native-definition-unproved'),
                       type=symbol['canonicalName'])
        failures[identity(symbol)] = failure
        symbol['targetAvailability'] = [t for t in symbol['targetAvailability'] if t != 'Game'] or None
        symbol.setdefault('targetExclusions', {})['Game'] = failure
    return failures


def external_native_link_rejections(report, engine_root, project_root=None):
    """Prove direct references; ordinary non-final vcalls only need their slot."""
    symbols = report['symbols']
    types = {s['canonicalName']: s for s in symbols if s.get('kind') == 'type' and s.get('definition')}
    by_name, by_owner, by_header, type_members = {}, {}, {}, {}
    for symbol in symbols:
        if symbol.get('kind') not in {'method', 'function', 'constructor', 'data-member'}:
            continue
        name = symbol['canonicalName'].rpartition('::')[2]
        by_name.setdefault(symbol['canonicalName'], []).append(symbol)
        by_owner.setdefault((symbol.get('owner', ''), name), []).append(symbol)
        type_members.setdefault(symbol.get('owner', ''), []).append(symbol)
        by_header.setdefault((symbol['headerPath'], name), []).append(symbol)
    bases = {}
    for edge in report.get('inheritanceEdges', []):
        if edge.get('resolved') and not edge.get('templateDependent'):
            bases.setdefault(edge['derivedCanonicalName'], []).append(edge['baseCanonicalName'])
    import plain_values
    plain_records, _ = plain_values.candidates(report)
    plain_names = {s['canonicalName'] for s in plain_records}
    sources, memo = {}, {}
    unresolved_kept, unavailable_kept = set(), set()
    syntax = {'return', 'if', 'for', 'while', 'switch', 'sizeof', 'alignof', 'decltype', 'noexcept',
              'static_cast', 'const_cast', 'reinterpret_cast', 'dynamic_cast'} | SCALARS

    def declaration(symbol):
        lines = source(symbol.get('headerPath', '')).splitlines(keepends=True)
        line = symbol.get('line', 0)
        if not 0 < line <= len(lines):
            return ''
        before = lines[line - 1]
        position = line - 2
        while position >= 0 and not re.search(r'[;{}]|^\s*#', lines[position]):
            before = lines[position] + before
            position -= 1
        return before

    def api(symbol):
        if not symbol.get('canonicalName'):
            return False
        if symbol.get('exported') or re.fullmatch(r'\w+_API', symbol.get('exportMacro', '')):
            return True
        text = declaration(symbol)
        name = symbol['canonicalName'].rpartition('::')[2].split('<', 1)[0]
        prefix = text.split(name, 1)[0] if name in text else ''
        prefix = re.split(r'[;{}]', prefix)[-1]
        if symbol.get('declarationKind') in {'ClassDecl', 'StructDecl', 'EnumDecl'}:
            prefix = re.split(r'\b(?:class|struct|enum)\b', prefix)[-1]
        return bool(re.search(r'\b\w+_API\b', prefix))

    def exported(symbol):
        status = symbol.get('linkEvidence', {}).get('status')
        if symbol.get('owner') in plain_names and status in {'exported', 'not-exported', 'not-linkable'}:
            return status == 'exported'
        owner = types.get(symbol.get('owner'), {})
        return api(symbol) or (api(owner) and 'MinimalAPI' not in owner.get('reflectionSpecifiers', ''))

    def source(header):
        if header not in sources:
            path = project_selection.source_path(engine_root, project_root, header)
            text = path.read_text(encoding='utf-8-sig') if path.is_file() else ''
            sources[header] = re.sub(r"""//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'""",
                lambda m: ''.join('\n' if c == '\n' else ' ' for c in m[0]), text)
        return sources[header]

    def body(symbol):
        text = source(symbol['headerPath'])
        line = symbol.get('line', 0)
        if not line:
            return None
        offset = sum(len(part) for part in text.splitlines(keepends=True)[:line - 1])
        name = symbol['canonicalName'].rpartition('::')[2]
        pattern = (r'operator\s*' + re.escape(name[len('operator'):]).lstrip()
                   if name.startswith('operator') else re.escape(name))
        match = re.search(pattern + r'\s*\(', text[offset:text.find('\n', offset) if '\n' in text[offset:] else len(text)])
        if not match:
            return None
        start = offset + match.end() - 1
        depth = 0
        for pos in range(start, len(text)):
            depth += (text[pos] == '(') - (text[pos] == ')')
            if depth == 0:
                start = pos + 1
                break
        brace, semicolon = text.find('{', start), text.find(';', start)
        if brace < 0 or (semicolon >= 0 and semicolon < brace):
            return None
        depth = 0
        for pos in range(brace, len(text)):
            depth += (text[pos] == '{') - (text[pos] == '}')
            if depth == 0:
                return text[start:pos] if symbol.get('declarationKind') == 'Constructor' else text[brace + 1:pos]
        return None

    def members(owner, name):
        result, pending, seen = [], [owner], set()
        while pending:
            current = pending.pop()
            if current in seen:
                continue
            seen.add(current)
            result.extend(by_owner.get((current, name), []))
            pending.extend(bases.get(current, []))
        return result

    def resolve(symbol, name):
        if '::' in name:
            return by_name.get(name, [])
        return members(symbol.get('owner', ''), name) or [target for target in
            by_header.get((symbol['headerPath'], name), []) if target.get('owner') not in types]

    def variable_dependency(symbol):
        for reference in symbol.get('variableReferences', []):
            if reference.get('linkEvidence', {}).get('status') != 'exported':
                return ('native-variable-reference-not-linkable', reference['canonicalName'])
        return None

    def check(symbol, qualified=False, stack=frozenset()):
        key = (identity(symbol), qualified)
        if key in memo:
            return memo[key]
        if key in stack:
            return None
        if symbol.get('declarationKind') == 'FieldDecl' and not symbol.get('static'):
            return None
        if symbol.get('declarationKind') == 'EnumConstantDecl':
            return None
        if symbol.get('declarationKind') == 'VarDecl' and (symbol.get('definition')
                or '=' in declaration(symbol).split(';', 1)[0]):
            return None
        variable = variable_dependency(symbol)
        if variable:
            memo[key] = variable
            return variable
        owner = types.get(symbol.get('owner'), {})
        if (symbol.get('kind') == 'method' and symbol.get('virtual') and not qualified
                and not symbol.get('static') and not symbol.get('final') and not owner.get('final')):
            return None
        is_function = symbol.get('kind') in {'method', 'function', 'constructor'}
        defined = is_function and (symbol.get('inline') or symbol.get('definition')
            or symbol.get('declarationKind') == 'FunctionTemplate' or symbol.get('definitionIncludeHeader'))
        if not defined:
            result = None if exported(symbol) else ('native-direct-reference-not-exported', symbol['canonicalName'])
            memo[key] = result
            return result
        contents = body(symbol)
        if contents is None:
            if symbol.get('owner') in plain_names and not exported(symbol):
                return ('native-inline-body-unavailable', symbol['canonicalName'])
            unavailable_kept.add(identity(symbol))
            memo[key] = None
            return None
        stack = stack | {key}
        calls = list(re.finditer(r'(?<![\w:])((?:[A-Za-z_]\w*::)*[A-Za-z_]\w*)(?:\s*<[^;{}]*?>)?\s*\(', contents))
        for call in calls:
            name = call[1]
            if name in syntax:
                continue
            previous = contents[:call.start()].rstrip()
            foreign = previous.endswith('.') or (previous.endswith('->') and not previous.endswith('this->'))
            targets = [] if foreign else resolve(symbol, name)
            if foreign and symbol.get('owner') in plain_names:
                receiver = re.search(r'([A-Za-z_]\w*)\s*(?:\.|->)$', previous)
                if receiver:
                    for field in members(symbol.get('owner', ''), receiver[1]):
                        field_type = base_type(dict(field.get('returnType') or {'canonicalName': ''},
                                                    sourceSpelling=(field.get('returnType') or {}).get('canonicalName', '')))
                        targets.extend(members(field_type, name))
                if not targets:
                    memo[key] = ('native-inline-reference-unresolved', name)
                    return memo[key]
            if not targets and name in types:
                targets = by_owner.get((name, name.rpartition('::')[2]), [])
                if not targets:
                    continue  # An implicit constructor is supplied by the header definition.
            depth, commas, end = 1, 0, call.end()
            while end < len(contents) and depth:
                char = contents[end]
                depth += (char == '(') - (char == ')')
                if char == ',' and depth == 1:
                    commas += 1
                end += 1
            arguments = contents[call.end():end - 1]
            if not any(char in arguments for char in '<>[]{}') and (not arguments or arguments.strip()):
                count = commas + 1 if arguments.strip() else 0
                targets = [target for target in targets if target.get('variadic') or
                    (len(target['parameters']) if 'parameters' in target else target.get('parameterCount',
                     max(0, target.get('overloadKey', '').count('{c=') - 1))) >= count]
            if not targets:
                unresolved_kept.add((identity(symbol), name))
                continue
            failures = [failure for target in targets if (failure := check(target, '::' in name, stack))]
            if failures:
                memo[key] = next((failure for failure in failures
                    if failure[0] == 'native-variable-reference-not-linkable'), ('native-inline-reference-not-linkable', name))
                return memo[key]
        for name in set(re.findall(r'(?<![\w:])(?:[A-Za-z_]\w*::)*[A-Za-z_]\w*', contents)):
            targets = resolve(symbol, name)
            variables = [target for target in targets if target.get('declarationKind') in {'FieldDecl', 'VarDecl'}]
            if any(check(target, '::' in name, stack) for target in variables):
                memo[key] = ('native-inline-reference-not-linkable', name)
                return memo[key]
        memo[key] = None
        return None

    result = {}
    # A value constructor materializes its vtable, unlike an ordinary vcall.
    # Reuse the same direct/inline dependency proof for lifecycle functions,
    # inherited virtual slots and member subobjects before registering a value.
    type_memo = {}
    def disable_capability(name, capability, failure):
        record = types.get(name)
        if record is not None:
            record.setdefault('plainLinkCapabilities', {})[capability] = dict(reason=failure[0], dependency=failure[1])

    def inherit_capabilities(name, dependency):
        for capability, reason in types.get(dependency, {}).get('plainLinkCapabilities', {}).items():
            disable_capability(name, capability, (reason['reason'], reason['dependency']))

    def plain_type_check(name, stack=frozenset()):
        if name in type_memo:
            return type_memo[name]
        if name in stack:
            return None
        stack = stack | {name}
        for base in bases.get(name, []):
            rejected = plain_type_check(base, stack)
            if rejected:
                return rejected
            inherit_capabilities(name, base)
        initialized_fields = [failure for member in type_members.get(name, [])
            if member.get('declarationKind') == 'FieldDecl' and not member.get('static')
            and (failure := variable_dependency(member))]
        if initialized_fields:
            disable_capability(name, 'default', initialized_fields[0])
        for member in type_members.get(name, []):
            if member.get('deleted') or member.get('pureVirtual'):
                continue
            lifecycle = member.get('declarationKind') in {'Constructor', 'Destructor'} or member.get('copyAssignment')
            if member.get('virtual') or (lifecycle and member.get('access') == 'public'):
                rejected = check(member, qualified=True)
                if rejected:
                    # A failed optional operation must not discard a usable value
                    # type. Destruction and materialized virtual slots remain required.
                    if rejected[0] == 'native-variable-reference-not-linkable' and lifecycle \
                            and member.get('declarationKind') != 'Destructor' and not member.get('virtual'):
                        capability = ('copy' if member.get('copyConstructor') else
                                      'assign' if member.get('copyAssignment') else 'default')
                        disable_capability(name, capability, rejected)
                    else:
                        type_memo[name] = rejected
                        return rejected
            if member.get('declarationKind') == 'FieldDecl' and not member.get('static'):
                field_shape = member.get('returnType') or {}
                field_type = base_type(dict(field_shape, canonicalName=field_shape.get('canonicalName', ''),
                                            sourceSpelling=field_shape.get('canonicalName', '')))
                if not field_shape.get('pointer') and not field_shape.get('reference'):
                    # Owning containers instantiate element destruction too.
                    dependencies = plain_owned_field_types(field_type)
                    for dependency in dependencies:
                        if dependency not in types:
                            continue
                        rejected = plain_type_check(dependency, stack)
                        if rejected:
                            type_memo[name] = rejected
                            return rejected
                        inherit_capabilities(name, dependency)
        type_memo[name] = None
        return None

    for record in plain_records:
        rejected = plain_type_check(record['canonicalName'])
        if rejected:
            record['plainLinkRejection'] = dict(reason='plain-native-dependency-not-linkable',
                                                dependency=rejected[1], cause=rejected[0])
            result[identity(record)] = dict(symbol=identity(record), type=record['canonicalName'],
                                           **record['plainLinkRejection'])
    rejected_owners = {s['canonicalName'] for s in plain_records if s.get('plainLinkRejection')}
    for symbol in symbols:
        if symbol.get('owner') in rejected_owners:
            result[identity(symbol)] = dict(symbol=identity(symbol), reason='plain-owner-not-linkable', type=symbol['owner'])
        if symbol.get('owner') in plain_names and symbol.get('kind') in {'method', 'constructor'}:
            rejected = check(symbol)
            if (not rejected and symbol.get('declarationKind') == 'Constructor' and symbol.get('inline')
                    and not symbol.get('copyConstructor')):
                for field in type_members.get(symbol['owner'], []):
                    if field.get('declarationKind') == 'FieldDecl' and not field.get('static'):
                        rejected = variable_dependency(field)
                        if rejected:
                            break
            if rejected:
                result[identity(symbol)] = dict(symbol=identity(symbol), reason=rejected[0], type=rejected[1])
        if symbol.get('kind') in {'method', 'function', 'constructor'}:
            variable = variable_dependency(symbol)
            if variable:
                result[identity(symbol)] = dict(symbol=identity(symbol), reason=variable[0], type=variable[1])
            if identity(symbol) in result:
                symbol['nativeLinkRejection'] = result[identity(symbol)]
        if symbol.get('disposition') not in {'direct', 'curated'} or symbol.get('kind') not in {'method', 'function', 'constructor'}:
            continue
        rejected = check(symbol)
        if rejected:
            result[identity(symbol)] = dict(symbol=identity(symbol), reason=rejected[0], type=rejected[1])
    print('Native external link proof (all report candidates): excluded=' + str(len(result))
          + ' unresolved-kept=' + str(len(unresolved_kept))
          + ' unavailable-body-kept=' + str(len(unavailable_kept)))
    return result


def base_type(value):
    return re.sub(r'\b(const|volatile|struct|class|enum)\b|[&*]', '', value.get('sourceSpelling') or value['canonicalName']).strip()


def object_pointer_shape(value):
    """A single native object pointer, not a reference slot or a pointer typedef."""
    parsed = []
    for spelling in (value.get('canonicalName', ''), value.get('sourceSpelling') or value.get('canonicalName', '')):
        match = re.fullmatch(r'\s*(const\s+)?(?:(?:class|struct)\s+)?([A-Za-z_]\w*)(\s+const)?\s*\*\s*', spelling)
        if not match or value.get('reference'):
            return None
        parsed.append((match[2], bool(match[1] or match[3])))
    return parsed[0] if parsed[0] == parsed[1] else None


def existing_object_handle_pointer(value, runtime_types=frozenset()):
    spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
    return ((value.get('pointer') or '*' in spelling)
            and base_type(value).startswith(('U', 'A'))
            and base_type(value) in runtime_types)


# These existing VM primitives have same-width native address storage.
REFERENCE_SCALARS = (SCALARS - {'void', 'char'})


def reference_argument_plan(value, fact, runtime_types, native_object_types):
    if not isinstance(fact, dict) or fact.get('mode') not in {'in', 'inout'}:
        return None
    mode = fact['mode']
    spellings = (value.get('canonicalName', ''), value.get('sourceSpelling') or value.get('canonicalName', ''))
    matches = [re.fullmatch(r'\s*(const\s+)?(?:(?:struct|class)\s+)?([A-Za-z_]\w*(?: [A-Za-z_]\w*)*?)(\s+const)?\s*&\s*',
                            spelling) for spelling in spellings]
    if not all(matches) or value.get('pointer') or not value.get('reference') or value.get('enumUnderlyingBytes'):
        return None
    if any(bool(m[1] or m[3]) != (mode == 'in') for m in matches):
        return None
    canonical, source = (m[2] for m in matches)
    if fact.get('type') == 'scalar' and canonical in REFERENCE_SCALARS and source in REFERENCE_SCALARS:
        return dict(abi=mode, native=canonical, storage='scalar')
    header = fact.get('header', '')
    if (source != canonical or canonical not in runtime_types or canonical in native_object_types
            or not re.fullmatch(r'[A-Za-z_]\w*', canonical)
            or not re.search(r'/(?:Public|Classes)/.+\.h(?:pp)?$', header)):
        return None
    if fact.get('type') == 'ustruct':
        return dict(abi=mode, native=canonical, storage='ustruct', header=header)
    if fact.get('type') == 'native-name' and canonical == 'FName':
        return dict(abi=mode, native=canonical, storage='native-name', header=header)
    return None


# Extended native signatures ([AngelscriptAutoBind] bBindExtendedNativeSignatures, default True):
# public virtual calls with value-type reference parameters, and non-virtual calls whose reference
# parameters are value types. A reference is always bound to the caller's address (no temporary).
EXTENDED_SIGNATURES_OPTION = 'bBindExtendedNativeSignatures'
KNOWN_VALUE_REFERENCE_REASON = 'known-value-reference-signature'
# UE output-parameter naming convention: OutFoo, outFoo, Out_Foo, Out0 and exactly Out.
OUT_PARAMETER_NAME = re.compile(r'(?:[Oo]ut[A-Z_0-9]|Out\Z)')
VALUE_REFERENCE_NAMED_STRINGS = {'FString': 'native-string', 'FText': 'native-string', 'FName': 'native-name'}
# Read-only referent families whose script storage is the native handle template itself: the Runtime
# registers them as value classes over the UObject template argument (TWeakObjectPtr<T>, TSubclassOf<T>),
# so script storage equals native storage for every registered object subtype. A const borrow reads the
# handle and transfers no ownership; mutable references to these families keep their lifecycle blocker.
VALUE_REFERENCE_HANDLE_TEMPLATES = frozenset({'TWeakObjectPtr', 'TSubclassOf'})


def extended_signatures_enabled(config):
    """Read the project switch; absent means enabled. Disabled restores the 0.4.0 classification."""
    parser = configparser.ConfigParser(strict=False)
    parser.read(config, encoding='utf-8-sig')
    return parser.getboolean('AngelscriptAutoBind', EXTENDED_SIGNATURES_OPTION, fallback=True)


def lvalue_reference_parts(value):
    """(source referent, canonical referent, const) for a plain T& / const T&; None otherwise.

    Rvalue references, references to pointers and volatile references are not value references.
    Source and canonical spellings must agree on the reference's constness.
    """
    if not value.get('reference') or value.get('pointer'):
        return None
    spellings = (value.get('sourceSpelling') or value.get('canonicalName', ''), value.get('canonicalName', ''))
    parsed = []
    for spelling in spellings:
        if not spelling or '&&' in spelling or '*' in spelling or 'volatile' in spelling:
            return None
        match = re.fullmatch(r'\s*(const\s+)?(?:(?:struct|class)\s+)?(.+?)(\s+const)?\s*&\s*', spelling)
        if not match or '&' in match[2]:
            return None
        parsed.append((re.sub(r'\s+', ' ', match[2]).strip(), bool(match[1] or match[3])))
    if parsed[0][1] != parsed[1][1]:
        return None
    return parsed[0][0], parsed[1][0], parsed[0][1]


def enum_like_name(name):
    short = name.rsplit('::', 1)[-1]
    return short.startswith('E') and short[1:2].isupper()


def object_like_name(name):
    short = name.rsplit('::', 1)[-1]
    return short.startswith(('U', 'A')) and short[1:2].isupper()


def value_reference_referent(value, runtime_types, owned_value_types, native_object_types, native_array_types):
    """Referent of a value-type reference whose script storage equals native storage by address.

    Scalars, registered USTRUCT/value types, FString/FName/FText, TArray<E> with a runtime-proven
    element lifecycle, and read-only const references to the native handle-template families in
    VALUE_REFERENCE_HANDLE_TEMPLATES over a registered object subtype. Enums (width is not proven),
    UObjects, other templates, plain/unregistered types, pointers and rvalue references are not
    value references.
    """
    parts = lvalue_reference_parts(value)
    if not parts or value.get('enumUnderlyingBytes'):
        return None
    source, canonical, readonly = parts
    if source in REFERENCE_SCALARS and canonical in REFERENCE_SCALARS:
        return dict(native=canonical, storage='scalar', readonly=readonly)
    template = _template_parts(source)
    if template:
        family_name, arguments = template
        if len(arguments) == 1 and readonly and family_name in VALUE_REFERENCE_HANDLE_TEMPLATES:
            # The Runtime registers the family as a native value class over the object template
            # argument; a registered object subtype keeps the native handle layout, and the
            # registration-time size/alignment guard re-proves it before the row can bind.
            element = re.sub(r'\b(?:struct|class)\s+', '', arguments[0]).strip()
            if (not element or any(token in element for token in '<>*&')
                    or re.search(r'\b(?:const|volatile|enum)\b', element)
                    or not object_like_name(element)
                    or element not in native_object_types
                    or script_template_failure(family_name, 1, runtime_types)):
                return None
            return dict(native=family_name + '<' + element + '>',
                        storage='object-handle-template', readonly=True)
        if family_name != 'TArray' or len(arguments) != 1:
            return None
        element = re.sub(r'\b(?:struct|class)\s+', '', arguments[0]).strip()
        container = 'TArray<' + ARRAY_SCRIPT_ALIASES.get(element, element) + '>'
        if (not element or any(token in element for token in '<>*&') or re.search(r'\b(?:const|volatile|enum)\b', element)
                or container not in native_array_types
                or not (element in SCALARS or element in runtime_types)
                or element in {'void', 'char'} or element in native_object_types
                or object_like_name(element) or enum_like_name(element)
                or script_template_type_failure(dict(canonicalName='TArray<' + element + '>'), runtime_types)):
            return None
        return dict(native='TArray<' + element + '>', storage='array', readonly=readonly)
    if not re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', source) or source not in runtime_types:
        return None
    # A nested name visible inside a member declaration may resolve to an
    # unrelated global script type when used outside the class.
    if '::' not in source and canonical.endswith('::' + source):
        return None
    if source in VALUE_REFERENCE_NAMED_STRINGS:
        return dict(native=source, storage=VALUE_REFERENCE_NAMED_STRINGS[source], readonly=readonly)
    if (source in native_object_types or source in SCALARS or object_like_name(source) or enum_like_name(source)):
        return None
    return dict(native=source, storage='ustruct' if source in owned_value_types else 'registered-value',
                readonly=readonly)


def value_reference_mode(parameter, readonly):
    """in for const T&; out for UE output-named T&; inout for every other T&."""
    if readonly:
        return 'in'
    return 'out' if OUT_PARAMETER_NAME.match(parameter.get('name') or '') else 'inout'


def known_value_reference_arguments(symbol, runtime_types, owned_value_types, native_object_types, native_array_types):
    """Per-parameter plan for the reference parameters, or None when any reference is not a value reference."""
    arguments = {}
    for index, parameter in enumerate(symbol.get('parameters', [])):
        value = parameter['type']
        if not value.get('reference'):
            continue
        referent = value_reference_referent(value, runtime_types, owned_value_types, native_object_types,
                                            native_array_types)
        if not referent:
            return None
        arguments[str(index)] = dict(abi=value_reference_mode(parameter, referent['readonly']),
                                     native=referent['native'], storage=referent['storage'])
    return arguments


def known_value_reference_plan(symbol, runtime_types, owned_value_types, native_object_types, native_array_types):
    """nativeSignature plan for a synthesized value-reference route; same shape as an audited plan."""
    arguments = known_value_reference_arguments(symbol, runtime_types, owned_value_types, native_object_types,
                                                native_array_types)
    return dict(backend='static', arguments=arguments) if arguments else None


def readonly_tchar_pointer(value):
    # Source must actually say TCHAR; wchar_t/char16_t are only canonical
    # representations selected by UE on the collection platform.
    return (value.get('pointer') and not value.get('reference')
            and re.fullmatch(r'\s*(?:const\s+TCHAR|TCHAR\s+const)\s*\*\s*(?:const\s*)?', value.get('sourceSpelling', ''))
            and re.fullmatch(r'\s*(?:const\s+(?:TCHAR|wchar_t|char16_t)|(?:TCHAR|wchar_t|char16_t)\s+const)\s*\*\s*(?:const\s*)?',
                             value.get('canonicalName', ''))
            and value.get('ownership') in {None, 'unknown', 'borrowed'})


def native_shared_result(value, pointee, proven_struct, runtime_types, native_object_types):
    if (not isinstance(pointee, dict) or not pointee or pointee != proven_struct or value.get('pointer') or value.get('reference')
            or value.get('ownership') not in {None, 'value'}):
        return None
    name = pointee.get('name', '')
    if (not re.fullmatch(r'[A-Za-z_]\w*', name) or name not in runtime_types or name in native_object_types
            or not re.search(r'/(?:Public|Classes)/.+\.h(?:pp)?$', pointee.get('header', ''))
            or script_template_failure('TSharedPtr', 1, runtime_types)):
        return None
    pattern = rf'\s*(TSharedPtr|TSharedRef)\s*<\s*(?:(?:struct|class)\s+)?{name}\s*(?:,\s*ESPMode::ThreadSafe\s*)?>\s*'
    source = re.fullmatch(pattern, value.get('sourceSpelling', ''))
    canonical = re.fullmatch(pattern, value.get('canonicalName', ''))
    if source and canonical and source[1] == canonical[1]:
        # C++ overload resolution independently enforces the template mode even
        # when clang preserves the default argument as abbreviated spelling.
        return dict(abi='native-shared-owner', native=name, header=pointee['header'])
    return None


def audited_reflected_value(symbol, fact, runtime_types, native_object_types):
    if not isinstance(fact, dict):
        return None
    name, header = fact.get('name', ''), fact.get('header', '')
    if (not re.fullmatch(r'[A-Za-z_]\w*', name) or name not in runtime_types or name in native_object_types
            or not re.search(r'/(?:Public|Classes)/.+\.h(?:pp)?$', header)
            or symbol.get('nativeSignatureStructs', {}).get(name) != header):
        return None
    return dict(native=name, header=header)


def native_lvalue_result(symbol, value, fact, runtime_types, native_object_types):
    # Only receiver-independent storage whose lifetime covers the script VM.
    # A live UObject at call entry is not a lifetime proof for a returned lvalue.
    if symbol['parameters'] or family(symbol) == 'member-method' or not isinstance(fact, dict):
        return None
    storage = fact.get('type')
    if storage == 'native-guid':
        # Core's FGuid is reflected through CoreUObject's no-export struct, not a
        # definition in the selected Engine IR. Registration checks TBaseStructure.
        arg = reference_argument_plan(value, dict(mode='in', type='ustruct',
            header='Engine/Source/Runtime/Core/Public/Misc/Guid.h'), runtime_types, native_object_types)
        return (dict(arg, abi='stable-lvalue', readonly=True)
                if arg and arg['native'] == 'FGuid' and fact.get('mode') == 'in' else None)
    arg = reference_argument_plan(value, fact, runtime_types, native_object_types)
    if not arg:
        return None
    if storage == 'ustruct' and (fact.get('name') != arg['native'] or not
            audited_reflected_value(symbol, fact, runtime_types, native_object_types)):
        return None
    return dict(arg, abi='stable-lvalue', readonly=arg['abi'] == 'in')


def native_raw_pointer(symbol, value, audit, runtime_types, native_object_types):
    pointee = audited_reflected_value(symbol, audit.get('pointee'), runtime_types, native_object_types)
    if (not pointee or not value.get('pointer') or value.get('reference')
            or value.get('ownership') not in {None, 'unknown', 'borrowed'}
            or object_pointer_shape(value) != (pointee['native'], False)
            or script_template_failure('TRawPtr', 1, runtime_types)):
        return None
    return pointee


def additive_native_audit(audit):
    return (audit.get('result') in {'native-shared-owner', 'tchar-copy-null-empty', 'stable-lvalue', 'raw-lease'}
            or any(arg.get('type') == 'tchar-nul' or arg.get('mode') == 'raw-borrow'
                   for arg in audit.get('arguments', {}).values()))


def native_signature_plan(symbol, audit, runtime_types, native_object_types):
    """Use a reviewed native contract, not a type spelling as lifetime evidence.

    The exact overload key and declaration header identify the audit; ordinary
    target/link/closure checks still have to run on the resulting direct row.
    Existing direct bindings never acquire a new declaration implicitly.
    """
    if (not audit or not audit.get('evidence') or audit.get('header') != symbol.get('headerPath')
            or any(symbol.get(flag) for flag in ('deprecated', 'deleted', 'variadic', 'generated'))
            or symbol.get('access') != 'public' or family(symbol) not in {'member-method', 'static-method', 'free-function'}
            or symbol.get('refQualifier', 0) not in (-1, 0) or symbol.get('nativeLinkRejection')):
        return None
    result = symbol['returnType']
    plan = dict(backend='static')
    result_policy = audit.get('result')
    if result_policy == 'stable-lvalue':
        lvalue = native_lvalue_result(symbol, result, audit.get('referent'), runtime_types, native_object_types)
        if not lvalue:
            return None
        plan['result'] = lvalue
    elif result_policy == 'raw-lease':
        pointee = native_raw_pointer(symbol, result, audit, runtime_types, native_object_types)
        provider = audit.get('leaseProvider', '')
        if (not pointee or symbol['parameters'] or audit.get('borrowLifetime') != 'game-thread-owner-lease'
                or not re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)+', provider)
                or re.match(r'^(?:Create|Clone|Alloc|New|Duplica|Release|Detach|Extract|Make|Destroy|Free)',
                            symbol['canonicalName'].rsplit('::', 1)[-1])):
            return None
        plan['result'] = dict(pointee, abi='raw-lease', leaseProvider=provider)
    elif result_policy == 'tchar-copy-null-empty':
        if 'FString' not in runtime_types or not readonly_tchar_pointer(result):
            return None
        plan['result'] = dict(abi=result_policy)
    elif result_policy == 'native-shared-owner':
        shared = native_shared_result(result, audit.get('pointee'), symbol.get('nativeSignatureSharedStruct'),
                                      runtime_types, native_object_types)
        if not shared:
            return None
        plan['result'] = shared
    elif result_policy == 'gc-object':
        result_shape = object_pointer_shape(result)
        if (not result_shape or result_shape[0] not in native_object_types or result_shape[0] not in runtime_types
                or symbol.get('returnReflectionKind') != 'UCLASS'
                or not re.search(r'/(?:Public|Classes)/.+\.h(?:pp)?$', symbol.get('returnHeaderPath', ''))
                or result.get('ownership') not in {None, 'unknown', 'borrowed'}
                or re.search(r'^(?:Create|Clone|Alloc|New|Duplica|Release|Detach|Extract|Make|Destroy|Free)',
                             symbol['canonicalName'].rsplit('::', 1)[-1])):
            return None
        name, readonly = result_shape
        plan['result'] = dict(abi='gc-object', native=name, readonly=readonly, header=symbol['returnHeaderPath'])
    elif result_policy is not None or result.get('reference') or result.get('pointer') or not (
            result.get('canonicalName') in SCALARS
            or (result.get('canonicalName') == 'FString' and 'FString' in runtime_types
                and any(arg.get('type') == 'tchar-nul' for arg in audit.get('arguments', {}).values()))):
        # Do not widen return ABIs as a side effect of allowing reference inputs.
        return None
    contracts = audit.get('arguments', {})
    if (any(arg.get('type') == 'tchar-nul' for arg in contracts.values())
            and any(re.search(r'length|capacity|buffer|bytes|(?:char|text|string)count|^(?:len|count|size)$', p.get('name', ''), re.I)
                    for p in symbol['parameters'])):
        return None
    has_raw_argument = any(arg.get('mode') == 'raw-borrow' for arg in contracts.values())
    if has_raw_argument and (len(symbol['parameters']) != 1  # No pointer-plus-length shape, regardless of parameter names.
            or result.get('canonicalName') not in REFERENCE_SCALARS | {'void'}
            or result_policy is not None or audit.get('borrowLifetime') != 'game-thread-synchronous-single-value'
            or re.match(r'^(?:Destroy|Free|Release|Delete|Recycle)', symbol['canonicalName'].rsplit('::', 1)[-1])):
        return None
    # New routes do not inherit legacy pointer-parameter guesses. In particular,
    # do not admit pointer + length, multi-level pointers or function pointers.
    for index, parameter in enumerate(symbol['parameters']):
        value = parameter['type']
        if str(index) in contracts:
            contract = contracts[str(index)]
            if contract.get('mode') == 'raw-borrow':
                pointee = native_raw_pointer(symbol, value, audit, runtime_types, native_object_types)
                arg = (dict(pointee, abi='in', storage='raw-borrow', nullable=contract['nullable'])
                       if pointee and type(contract.get('nullable')) is bool else None)
            elif contract == {'mode': 'in', 'type': 'tchar-nul'} and 'FString' in runtime_types and readonly_tchar_pointer(value):
                arg = dict(abi='in', native='FString', storage='tchar-nul')
            else:
                arg = reference_argument_plan(value, contract, runtime_types, native_object_types)
            if not arg:
                return None
            plan.setdefault('arguments', {})[str(index)] = arg
        elif (value.get('pointer') or value.get('reference') or
              any(c in (value.get(k) or '') for c in '*&[]()' for k in ('sourceSpelling', 'canonicalName')) or
              not existing_script_type(value, runtime_types) or base_type(value) in native_object_types):
            return None
    if set(contracts) != set(plan.get('arguments', {})) or len(plan) == 1:
        return None
    if (has_raw_argument or result_policy == 'raw-lease') and family(symbol) == 'member-method':
        owner = symbol.get('owner', '')
        header = symbol.get('nativeSignatureStructs', {}).get(owner, '')
        if not audited_reflected_value(symbol, dict(name=owner, header=header), runtime_types, native_object_types):
            return None
        plan['rawReceiver'] = dict(native=owner, header=header)
    return plan


NATIVE_SIGNATURE_REASON = 'audited-exact-native-signature'


def taxonomy(symbol):
    tags = {family(symbol)}
    if symbol.get('generated'):
        tags.add('generated-header-spelling')
    if symbol['kind'] == 'method':
        tags.add('static-method' if symbol['static'] else 'instance-method')
    if symbol.get('constMethod'):
        tags.add('const')
    if symbol['inline']:
        tags.add('inline')
    if symbol['templateDependent']:
        tags.add('template')
    if symbol.get('templateInstantiated'):
        tags.add('template-instantiation')
    if symbol['virtual']:
        tags.add('virtual-method')
    if symbol['access'] != 'public':
        tags.add(symbol['access'])
    for value in [symbol['returnType']] + [p['type'] for p in symbol['parameters']]:
        spelling = value['canonicalName']
        if value.get('pointer'):
            tags.add('raw-pointer')
        elif value.get('reference'):
            tags.add('reference')
        else:
            tags.add('value')
        if re.search(r'\bconst\b', spelling):
            tags.add('const')
        for token, tag in [('TSharedPtr<', 'shared-pointer'), ('TSharedRef<', 'shared-reference'),
                           ('TWeakPtr<', 'weak-pointer'), ('TUniquePtr<', 'unique-pointer'),
                           ('FAny', 'erased-value'), ('Carrier', 'carrier')]:
            if token in spelling:
                tags.add(tag)
        if 'Delegate' in spelling:
            tags.add('delegate')
    return sorted(tags)


MODE_SCALARS = SCALARS
MODE_MAP_TEMPLATES = {'TMap', 'TMultiMap', 'TSet'}
CONTAINER_SCRIPT_TEMPLATES = {'TArray', 'TMap', 'TMultiMap', 'TSet', 'TOptional'}
EXISTING_SCRIPT_TEMPLATES = {
    'TArray': 1, 'TMap': 2, 'TMultiMap': 2, 'TSet': 1, 'TOptional': 1,
    'TSharedPtr': 1, 'TWeakPtr': 1, 'TUniquePtr': 1,
    'TObjectPtr': 1, 'TWeakObjectPtr': 1, 'TSoftObjectPtr': 1, 'TSoftClassPtr': 1, 'TSubclassOf': 1,
}


def _template_parts(spelling):
    """Return a balanced C++ template name and its top-level arguments."""
    opening = spelling.find('<')
    if opening <= 0:
        return None
    depth = 0
    closing = -1
    for index in range(opening, len(spelling)):
        if spelling[index] == '<':
            depth += 1
        elif spelling[index] == '>':
            depth -= 1
            if depth == 0:
                closing = index
                break
    if closing < 0 or spelling[closing + 1:].strip():
        return None
    arguments, start, depth = [], opening + 1, 0
    for index in range(opening + 1, closing):
        if spelling[index] in '<([':
            depth += 1
        elif spelling[index] in '>)]':
            depth -= 1
        elif spelling[index] == ',' and depth == 0:
            arguments.append(spelling[start:index].strip())
            start = index + 1
    arguments.append(spelling[start:closing].strip())
    return spelling[:opening].strip().split('::')[-1], arguments



def plain_owned_field_types(spelling):
    """Dependencies whose instances are stored by value, not signature pointees."""
    spelling = strip_top_level_cv(re.sub(r'\[[^\]]*\]', '', spelling))
    depth = 0
    for char in spelling:
        if char == '<':
            depth += 1
        elif char == '>':
            depth -= 1
        elif depth == 0 and char in '*&(':
            return []
    template = _template_parts(spelling)
    if template:
        family, arguments = template
        owner = spelling.split('<', 1)[0].strip()
        if family in {'TFunction', 'TFunctionRef', 'TUniqueFunction', 'TDelegate', 'TMulticastDelegate',
                      'TWeakPtr', 'TWeakObjectPtr', 'TSoftObjectPtr', 'TSoftClassPtr',
                      'TObjectPtr', 'TSubclassOf', 'TScriptInterface'} or owner in {
                          'std::function', 'std::move_only_function', 'std::weak_ptr', 'std::reference_wrapper'}:
            return []
        return [owner] + [dependency for arg in arguments for dependency in plain_owned_field_types(arg)]
    name = re.sub(r'^(?:struct|class|enum)\s+', '', spelling)
    return [name] if re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', name) else []


def contains_script_container(spelling):
    template = _template_parts(spelling)
    if not template:
        return False
    family_name, arguments = template
    return family_name in CONTAINER_SCRIPT_TEMPLATES or any(contains_script_container(arg) for arg in arguments)


def strip_top_level_cv(spelling):
    spelling = spelling.strip()
    while spelling.startswith(('const ', 'volatile ')):
        spelling = spelling.split(None, 1)[1].lstrip()
    for qualifier in (' const', ' volatile'):
        if spelling.endswith(qualifier):
            spelling = spelling[:-len(qualifier)].rstrip()
    return spelling


def weak_object_pointer_shape_supported(value, runtime_types=frozenset()):
    """Accept only registered, non-const UObject class subtypes from Runtime's template block."""
    spelling = value if isinstance(value, str) else (value.get('sourceSpelling') or value.get('canonicalName', ''))
    spelling = spelling.strip().rstrip('&').rstrip()
    template = _template_parts(strip_top_level_cv(spelling))
    if not template:
        return 'TWeakObjectPtr<' not in spelling
    family_name, arguments = template
    if family_name == 'TWeakObjectPtr':
        if len(arguments) != 1 or re.search(r'\b(?:const|volatile)\b', arguments[0]):
            return False
        subtype = base_type({'canonicalName': arguments[0], 'sourceSpelling': arguments[0]})
        short_name = subtype.rsplit('::', 1)[-1]
        return short_name.startswith(('U', 'A')) and subtype in runtime_types
    return all(weak_object_pointer_shape_supported(argument, runtime_types) for argument in arguments)


def existing_script_type(value, runtime_types=frozenset(), equality_types=frozenset()):
    """Return whether a by-value C++ type has an existing direct script representation."""
    raw_spelling = (value.get('sourceSpelling') or value.get('canonicalName', '')).strip()
    if not raw_spelling or '&' in raw_spelling:
        return False
    if '*' in raw_spelling or value.get('pointer'):
        return existing_object_handle_pointer(value, runtime_types)
    spelling = strip_top_level_cv(raw_spelling)
    template = _template_parts(spelling)
    if template:
        family_name, arguments = template
        if script_template_type_failure(value, runtime_types):
            return False
        if family_name == 'TWeakObjectPtr' and not weak_object_pointer_shape_supported(spelling, runtime_types):
            return False
        if family_name in CONTAINER_SCRIPT_TEMPLATES and any(contains_script_container(arg) for arg in arguments):
            return False
        if family_name in {'TMap', 'TMultiMap', 'TSet'}:
            key_type = base_type({'canonicalName': arguments[0], 'sourceSpelling': arguments[0]})
            short_key_type = key_type.rsplit('::', 1)[-1]
            if key_type not in SCALARS and key_type not in equality_types and short_key_type not in equality_types:
                return False
        return all(existing_script_type({'canonicalName': argument, 'sourceSpelling': argument},
                                        runtime_types, equality_types)
                   for argument in arguments)
    return base_type(value) in (SCALARS | runtime_types)


def scalar_typedef_scalar(value):
    """Return the standard scalar spelling when a by-value source typedef alias resolves to it.

    The canonical type name comes from the target's own headers, so mapping the alias
    to its canonical scalar keeps native and script widths identical on every platform;
    a hard-coded per-platform spelling table never would. Only plain by-value aliases
    qualify: pointers, references, template spellings and sized enums are excluded, and
    an enum's canonical name stays the enum type, never a scalar. A source spelling that
    already is the canonical scalar is not an alias and returns None.
    """
    if not isinstance(value, dict) or value.get('pointer') or value.get('reference'):
        return None
    if value.get('enumUnderlyingBytes'):
        return None
    canonical = (value.get('canonicalName') or '').strip()
    if not canonical:
        return None
    canonical_base = base_type({'canonicalName': canonical, 'sourceSpelling': canonical})
    if canonical_base not in SCALARS:
        return None
    source_base = base_type(value)
    if source_base == canonical_base:
        return None
    if not re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', source_base):
        return None
    return canonical_base

# AngelScript enums are int32-backed in VM stack slots and valueRegister.
# On little-endian targets, by-value parameters of width 1, 2, or 4 bytes read
# the low bytes accurately from the 32-bit VM slot; return values are written via
# placement-new into valueRegister and read back as 32-bit DWORDs, so only 4-byte
# enums overwrite all 32 bits without leaving uninitialized upper-byte garbage.
ENUM_PARAM_ALLOWED_BYTES = frozenset({1, 2, 4})
ENUM_RETURN_REQUIRED_BYTES = 4


def resolved_enum_script_name(value, runtime_types=frozenset(), *, for_return=False, non_enum_types=frozenset()):
    """Map a by-value enum parameter/result type onto an already registered script name.

    Native scoped spellings (``EFoo::Type``) and plain spellings (``EFoo``)
    collapse onto the registered name when that exact name exists in the runtime
    directory and is not a known non-enum object/value type. Parameters allow
    1/2/4-byte enums; return values strictly require 4-byte enums so 32-bit
    valueRegister reads never observe uninitialized upper bytes.
    """
    if not isinstance(value, dict) or value.get('pointer') or value.get('reference'):
        return None
    underlying = value.get('enumUnderlyingBytes') or 0
    if for_return:
        if underlying != ENUM_RETURN_REQUIRED_BYTES:
            return None
    elif underlying not in ENUM_PARAM_ALLOWED_BYTES:
        return None
    name = base_type(value)
    if not name:
        return None
    if name in runtime_types and name not in non_enum_types:
        return name
    if name.endswith('::Type'):
        outer = name[:-len('::Type')]
        if outer in runtime_types and outer not in non_enum_types:
            return outer
    return None


def script_type_is_bindable(value, runtime_types, equality_types=frozenset(), *,
                            for_return=False, non_enum_types=frozenset()):
    """A by-value result/argument type is bindable when it has an existing script
    representation, or when it is an enum whose registered script name is already
    known and satisfies the direction-specific ABI width contract."""
    if existing_script_type(value, runtime_types, equality_types):
        return True
    return resolved_enum_script_name(
        value, runtime_types, for_return=for_return, non_enum_types=non_enum_types) is not None


def normalized_type(value, runtime_types=frozenset()):
    """Normalize a C++ type to the emitter-facing shape, retaining ABI qualifiers.

    Concrete unregistered F/U type names collapse to a value/object family so
    repeated signatures cluster together. Strings, names, common math values,
    containers, smart pointers, delegates, pointers and reference qualifiers
    remain distinct because they need different conversion or lifetime rules.
    """
    spelling = (value or {}).get('canonicalName', '?').strip()
    is_const = bool((value or {}).get('const'))
    depth, index, top_level_cv = 0, 0, []
    for match in re.finditer(r'\b(const|volatile|struct|class|enum)\b', spelling):
        depth = 0
        for character in spelling[:match.start()]:
            depth += (character == '<') - (character == '>')
        if depth == 0:
            top_level_cv.append(match.span())
            if match.group(1) == 'const':
                is_const = True
    for start, end in reversed(top_level_cv):
        spelling = spelling[:start] + spelling[end:]
    spelling = spelling.strip()
    suffix = ''
    while spelling.endswith(('&&', '&', '*')):
        if spelling.endswith('&&'):
            suffix = '&&' + suffix
            spelling = spelling[:-2].rstrip()
        elif spelling.endswith('&'):
            suffix = '&' + suffix
            spelling = spelling[:-1].rstrip()
        else:
            suffix = '*' + suffix
            spelling = spelling[:-1].rstrip()

    template = _template_parts(spelling)
    if template:
        family_name, arguments = template
        if family_name in {'TDelegate', 'TMulticastDelegate', 'TFunction', 'TFunctionRef'}:
            base = 'NativeDelegate'
        else:
            selected = arguments[:2] if family_name in MODE_MAP_TEMPLATES else arguments[:1]
            normalized_arguments = ','.join(normalized_type({'canonicalName': arg}, runtime_types) for arg in selected)
            base = family_name + '<' + normalized_arguments + '>'
    elif spelling in MODE_SCALARS or spelling in runtime_types:
        base = spelling
    elif 'Delegate' in spelling or 'Event' in spelling:
        base = 'NativeDelegate'
    elif spelling.startswith(('U', 'A')):
        base = 'UObject'
    elif spelling.startswith('I'):
        base = 'Interface'
    elif spelling.startswith('E'):
        base = 'Enum'
    elif spelling.startswith('F'):
        base = 'Struct'
    else:
        base = 'Native'
    return ('const ' if is_const else '') + base + suffix


def normalized_signature_mode(symbol, runtime_types=frozenset()):
    declaration_kind = symbol.get('declarationKind', '')
    if symbol.get('kind') == 'type':
        result_type = {'EnumDecl': 'Enum', 'ClassDecl': 'Class', 'StructDecl': 'Struct',
                       'ClassTemplate': 'ClassTemplate', 'ClassTemplatePartialSpecialization': 'ClassTemplate'}
        result = result_type.get(declaration_kind, 'Type')
    else:
        result = normalized_type(symbol.get('returnType'), runtime_types)
    mode = {
        'family': family(symbol),
        'declarationKind': declaration_kind,
        'kind': symbol.get('kind', ''),
        'return': result,
        'parameters': [normalized_type(parameter['type'], runtime_types)
                       for parameter in symbol.get('parameters', [])],
        'static': bool(symbol.get('static')),
        'const': bool(symbol.get('constMethod')),
        'virtual': bool(symbol.get('virtual')),
        'final': bool(symbol.get('final')),
        'template': ('dependent' if symbol.get('templateDependent') else
                     'instantiated' if symbol.get('templateInstantiated') else 'none'),
    }
    signature = ', '.join(mode['parameters'])
    qualifiers = []
    if mode['static']:
        qualifiers.append('static')
    if mode['const']:
        qualifiers.append('const')
    if mode['virtual']:
        qualifiers.append('virtual')
    if mode['final']:
        qualifiers.append('final')
    if mode['template'] != 'none':
        qualifiers.append('template-' + mode['template'])
    label = '%s %s %s(%s)%s' % (
        mode['family'], mode['declarationKind'], mode['return'], signature,
        (' [' + ','.join(qualifiers) + ']') if qualifiers else '')
    return json.dumps(mode, sort_keys=True, separators=(',', ':')), label


EXTENDED_SIGNATURE_PLAN_TEXT = {
    'virtual-owner-lifetime-required': 'Public virtual calls are generated on registered UObject owners (call-only; a script overrides through ScriptVirtualOverrides) when the result and every parameter are accepted value, handle or value-reference shapes. This declaration has a non-UObject receiver, is protected or deprecated, is inline with a new shape, or uses a type outside those shapes.',
    'mutable-reference-transaction-required': 'Value-type references (scalars, registered USTRUCT/value types, FString/FName/FText and TArray<E> with a proven element) already bind by address, never through a temporary. This referent is outside that set (UObject, pointer, rvalue, enum, other container or view, plain or unregistered type).',
    'const-reference-call-scope-proof-required': 'Const references to value types already bind by address. This referent is outside the value-reference set, so the borrow scope is not proven.',
    'parameter-reference-lifetime-policy-required': 'Only value-type references (scalars, registered USTRUCT/value types, FString/FName/FText and TArray<E> with a proven element) bind by address. This reference parameter has another referent type.',
}
EXTENDED_SIGNATURE_ACTION_TEXT = {
    'virtual-owner-lifetime-required': 'keep-curated-non-uobject-or-protected-virtual',
    'mutable-reference-transaction-required': 'keep-curated-referent-outside-value-reference-set',
    'const-reference-call-scope-proof-required': 'keep-curated-referent-outside-value-reference-set',
    'parameter-reference-lifetime-policy-required': 'keep-curated-referent-outside-value-reference-set',
}


def signature_mode_plan(blocker, extended=True):
    """Explain whether a clustered shape has a reusable block or needs a new rule."""
    if extended and blocker in EXTENDED_SIGNATURE_PLAN_TEXT:
        return EXTENDED_SIGNATURE_PLAN_TEXT[blocker]
    plans = {
        'generated-glue-surface-policy-required': 'Curate/exclude generated UHT glue; its thunks are not user-callable API.',
        'smart-pointer-lifecycle-required': 'Reuse Foundation shared/weak/unique pointer wrappers for exact mapped forms; TSharedRef has no generic adapter.',
        'weak-object-pointer-type-registration-required': 'Reuse Runtime TWeakObjectPtr<T> only for registered, non-const UObject class subtypes; references keep their own borrow-lifetime blocker.',
        'delegate-or-callback-lifecycle-required': 'Reuse Foundation descriptors only for the five concrete native signatures; dynamic UHT delegates need the Runtime route.',
        'move-or-forwarding-reference': 'Foundation pointer moves do not adapt arbitrary C++ &&; retain until the AS ownership transfer is explicit.',
        'container-conversion-required': 'Needs a generated TArray/TMap/TSet conversion rule; do not infer element ownership from the container spelling.',
        'const-reference-call-scope-proof-required': 'Retain conservatively until the emitter proves the borrow cannot escape the call.',
        'mutable-reference-transaction-required': 'Needs a temporary plus commit-on-success output adapter; no generic emitter is installed.',
        'return-ownership-policy-required': 'Use a Foundation shared owner or lease only when the native owner/lifetime is explicit; otherwise keep blocked.',
        'pointer-lifetime-policy-required': 'Map only to an explicit Foundation lease/owner; raw pointer spelling alone is insufficient.',
        'enum-width-and-value-proof-required': 'Needs underlying-width/numeric-value facts and an enum runtime recipe before emission.',
        'enum-or-struct-type-registration-required': 'Needs an existing type mapping or a new lifecycle-checked type registration rule.',
        'type-lifecycle-and-layout-proof-required': 'Needs construction/copy/destruction and layout proof; no general type emitter is installed.',
        'owned-value-lifecycle-evidence-required': 'Supply collected USTRUCT definitions for receiver/input; registered names alone do not prove copy/destruct/GC. Generated registration rechecks native value identity and copy behaviors.',
        'constructor-adapter-required': 'Needs a registered owner and a matching native construction/lifecycle recipe.',
        'destructor-adapter-required': 'Needs lifecycle ownership proof; do not emit an independent script destructor.',
        'operator-adapter-required': 'Needs an explicit operator mapping and overload identity rule.',
        'field-adapter-required': 'Needs a generated accessor or proved layout; never infer offsets for bitfields.',
        'static-field-adapter-required': 'Needs a getter/setter wrapper; bitfields remain accessor-only.',
        'inline-dependency-link-proof-required': 'Needs a consumer compile/link closure for that exact wrapper before emission.',
        'virtual-owner-lifetime-required': 'Needs a generated subclass bridge and an explicit owner-lifetime contract.',
        'owner-type-registration-required': 'Needs an already mapped owner or a new type-registration rule.',
        'dependency-type-registration-required': 'Map only after every concrete parameter/result type is already registered.',
        'template-type-adapter-required': 'Reuse only a concrete compiled specialization; do not emit an open template.',
        'template-instantiation-mapping-required': 'Add an explicit specialization mapping before emission.',
        'template-not-instantiated': 'Unsupported as an open template; instantiate a concrete exported specialization first.',
        'abi-not-exported': 'No consumer link route is proved; public spelling does not make an unexported symbol callable.',
        'array-element-lifecycle-unsupported': 'Runtime catalog does not prove a concrete TArray<T> usage with one supported element and construct/copy/destruct lifecycle; skip wrappers with that signature.',
        'bitfield-accessor-required': 'Generate an accessor only; raw offset/address emission is unsupported.',
        'variadic-abi': 'Unsupported by the current native bridge ABI.',
        'deleted-declaration': 'Unsupported because the native declaration is deleted.',
        'private-access': 'Unsupported: private access cannot be widened by generated bindings.',
        'protected-access': 'Unsupported except through a reviewed generated derived accessor.',
        'forward-type-resolution-required': 'Resolve the owning definition before type registration.',
    }
    return plans.get(blocker, 'No emitter for this shape yet; retain the current conservative blocker: ' + blocker + '.')


def signature_mode_action(blocker, extended=True):
    if extended and blocker in EXTENDED_SIGNATURE_ACTION_TEXT:
        return EXTENDED_SIGNATURE_ACTION_TEXT[blocker]
    actions = {
        'generated-glue-surface-policy-required': 'exclude-generated-glue',
        'smart-pointer-lifecycle-required': 'reuse-Foundation-pointer-block; emitter-wiring-pending',
        'weak-object-pointer-type-registration-required': 'reuse-Runtime-TWeakObjectPtr-class-template',
        'delegate-or-callback-lifecycle-required': 'reuse-exact-Foundation-descriptor; dynamic-shapes-deferred',
        'move-or-forwarding-reference': 'reuse-specific-move-wrapper; generic-rvalue-deferred',
        'container-conversion-required': 'new-container-rule-required',
        'enum-width-and-value-proof-required': 'new-enum-rule-required-after-value-proof',
        'mutable-reference-transaction-required': 'new-transactional-out-rule-required',
        'const-reference-call-scope-proof-required': 'defer-until-borrow-scope-proven',
        'return-ownership-policy-required': 'defer-until-return-owner-proven',
        'pointer-lifetime-policy-required': 'defer-until-pointer-owner-proven',
        'abi-not-exported': 'unsupported-without-exported-link-route',
        'array-element-lifecycle-unsupported': 'skip-array-wrapper-without-runtime-container-lifecycle-proof',
        'private-access': 'unsupported-private',
        'protected-access': 'defer-to-reviewed-derived-accessor',
    }
    return actions.get(blocker, 'new-rule-or-proof-required')


ARRAY_SCRIPT_ALIASES = {'int32': 'int', 'uint32': 'uint', 'signed char': 'int8',
                        'unsigned char': 'uint8', 'short': 'int16', 'unsigned short': 'uint16',
                        'unsigned int': 'uint', 'long long': 'int64',
                        'unsigned long long': 'uint64', 'float': 'float32', 'double': 'float64'}


def _array_template_element(spelling, require_complete=True):
    spelling = re.sub(r'^\s*(?:(?:const|volatile)\s+)+', '', spelling.strip())
    spelling = re.sub(r'\s*(?:(?:const|volatile)\s+)?(?:&&|&|\*)\s*$', '', spelling).strip()
    match = re.match(r'^TArray\s*<', spelling)
    if not match:
        return None, 0
    opening = match.end() - 1
    depth = 1
    closing = None
    for index in range(opening + 1, len(spelling)):
        if spelling[index] == '<':
            depth += 1
        elif spelling[index] == '>':
            depth -= 1
            if depth == 0:
                closing = index
                break
    if closing is None:
        return '', len(spelling)
    end = closing + 1
    if require_complete and spelling[end:].strip():
        return '', end
    inner = spelling[opening + 1:closing]
    arguments, depth, start = [], 0, 0
    for index, char in enumerate(inner):
        if char == '<':
            depth += 1
        elif char == '>':
            depth -= 1
        elif char == ',' and depth == 0:
            arguments.append(inner[start:index].strip())
            start = index + 1
    arguments.append(inner[start:].strip())
    if len(arguments) != 1 or not arguments[0]:
        return '', end
    element = re.sub(r'\s+', ' ', arguments[0]).strip()
    object_wrapper = re.fullmatch(r'TObjectPtr\s*<\s*([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)\s*>', element)
    if object_wrapper:
        element = object_wrapper[1]
    elif element.endswith('*'):
        element = element[:-1].strip()
        if not element.startswith(('U', 'A')):
            return '', end
    if '<' in element or '>' in element:
        return '', end
    return ARRAY_SCRIPT_ALIASES.get(element, element), end


def array_element_type(value):
    """Return the mapped script element in a top-level TArray signature."""
    spellings = (value.get('sourceSpelling', ''), value.get('canonicalName', ''))
    for spelling in spellings:
        element, _ = _array_template_element(spelling)
        if element is not None:
            return element
    return None


def array_type_names_in_declaration(declaration):
    names = set()
    depth = 0
    index = 0
    while index < len(declaration):
        if declaration[index] == '<':
            depth += 1
            index += 1
            continue
        if declaration[index] == '>':
            depth -= 1
            index += 1
            continue
        if depth == 0 and declaration.startswith('TArray', index):
            element, end = _array_template_element(declaration[index:], require_complete=False)
            if element:
                names.add('TArray<' + element + '>')
                index += end
                continue
        index += 1
    return names


def array_signature_has_unproven_lifecycle(symbol, runtime_array_types):
    signature_types = [symbol.get('returnType', {})]
    signature_types.extend(parameter.get('type', {}) for parameter in symbol.get('parameters', []))
    for value in signature_types:
        element = array_element_type(value)
        if element is None:
            continue
        container = 'TArray<' + element + '>'
        if not element or container not in runtime_array_types:
            return True
    return False


def _classify_route(symbol, exceptions, runtime_types=frozenset(), value_owners=frozenset(), equality_types=frozenset(), runtime_methods=(), owned_value_types=frozenset(), native_object_types=frozenset(), configured_modules=None, runtime_methods_by_owner=None, native_array_types=frozenset(), extended_signatures=True):
    """Eligibility, not proof of emitter coverage. First matching rule owns the reason."""
    if symbol['access'] != 'public':
        return 'unsupported', symbol['access'] + '-access'
    if non_bindable_operator(symbol):
        return 'unsupported', 'operator-not-bindable'
    glue_reason = uht_glue_reason(symbol)
    if glue_reason:
        return 'excluded', glue_reason
    if symbol.get('generated'):
        return 'curated', 'generated-glue-surface-policy-required'
    if symbol.get('deleted'):
        return 'unsupported', 'deleted-declaration'
    if symbol.get('reflectionKind') and not registered_scalar_field(symbol, runtime_types, owned_value_types):
        return 'reflected', 'uht-annotation-runtime-coverage-unverified'
    exception = exceptions.get(identity(symbol))
    if exception:
        if not exception.get('reason') or not exception.get('evidence'):
            raise ValueError('exception must include reason and evidence: ' + identity(symbol))
        return exception['disposition'], exception['reason']
    if symbol['templateDependent']:
        return 'unsupported', 'template-not-instantiated'
    if symbol.get('templateInstantiated'):
        return 'curated', 'template-instantiation-mapping-required'
    if symbol.get('variadic'):
        return 'unsupported', 'variadic-abi'
    if symbol.get('bitField'):
        return 'curated', 'bitfield-accessor-required'
    if registered_static_scalar_field(symbol, runtime_types):
        return 'direct', 'registered-static-scalar-field'
    if family(symbol) == 'operator':
        if registered_value_equality(symbol, runtime_types, value_owners, owned_value_types):
            if value_equality_overlap(symbol, runtime_methods):
                return 'excluded', 'existing-runtime-value-equality'
            return 'direct', 'registered-value-native-equality'
        operator = registered_value_operator(symbol, runtime_types, owned_value_types)
        if operator:
            if value_operator_overlap(symbol, runtime_methods, operator):
                return 'excluded', 'existing-runtime-value-operator'
            return 'direct', 'registered-value-native-operator'
        return 'curated', 'operator-adapter-required'
    if registered_value_constructor(symbol, runtime_types, owned_value_types):
        return 'direct', 'registered-value-constructor'
    if registered_scalar_field(symbol, runtime_types, owned_value_types):
        if symbol.get('reflectionKind') == 'UPROPERTY' and symbol.get('fieldAccessorMethods') == []:
            return 'excluded', 'existing-native-field-accessor-names'
        if scalar_field_overlap(symbol, runtime_owner_entries(runtime_methods, runtime_methods_by_owner,
                                                              symbol['canonicalName'].rpartition('::')[0])):
            return 'excluded', 'existing-runtime-scalar-field'
        return 'direct', 'registered-value-scalar-field'
    if owned_value_const_bool_query(symbol, runtime_types, value_owners | owned_value_types, owned_value_types):
        if owned_value_const_bool_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-owned-value-const-bool-query'
        return 'direct', 'registered-owned-value-const-bool-query'
    if gas_endtime_duration_output_query(symbol, runtime_types, value_owners):
        return 'direct', 'audited-gas-endtime-duration-output-query'
    if gas_spec_duration_output_query(symbol, runtime_types, value_owners):
        return 'direct', 'audited-gas-spec-float-output-query'
    if gas_owned_query_factory(symbol, runtime_types, value_owners):
        return 'direct', 'audited-gas-owned-query-factory'
    if object_string_bool_query(symbol, runtime_types):
        if object_string_bool_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-object-string-bool-query'
        return 'direct', 'registered-object-owned-string-bool-query'
    if gas_active_effect_float_array_query(symbol, runtime_types, value_owners):
        if object_value_scalar_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-object-value-scalar-query'
        return 'direct', 'audited-gas-active-effect-float-array-query'
    if gas_object_value_scalar_query(symbol, runtime_types):
        if object_value_scalar_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-object-value-scalar-query'
        return 'direct', 'registered-gas-object-value-scalar-query'
    if gas_object_int_bool_query(symbol, runtime_types):
        if object_int_bool_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-object-int-bool-query'
        return 'direct', 'registered-gas-object-int-bool-query'
    if gas_object_scalar_query(symbol, runtime_types):
        if object_inline_value_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-gas-object-scalar-query'
        return 'direct', 'registered-gas-object-scalar-query'
    if object_native_virtual_bool_query(symbol, runtime_types):
        if object_native_virtual_bool_overlap(symbol, runtime_owner_entries(runtime_methods, runtime_methods_by_owner,
                                                                           symbol['owner'], include_uobject=True)):
            return 'excluded', 'existing-runtime-object-native-virtual-bool-query'
        if not symbol.get('nativeVirtualOwnerUnambiguous', False):
            return 'curated', 'virtual-declaration-owner-ambiguous'
        return 'direct', 'registered-object-native-virtual-bool-query'
    published_virtual_call = object_native_virtual_call(symbol, runtime_types, owned_value_types, native_object_types)
    if published_virtual_call or (extended_signatures and object_native_virtual_call(
            symbol, runtime_types, owned_value_types, native_object_types, extended=True,
            equality_types=equality_types, native_array_types=native_array_types)):
        # A row only the extended table accepts keeps its published blocker whenever it is not bound.
        blocker = 'virtual-owner-lifetime-required'
        if symbol.get('declaringModule') not in (configured_modules() if configured_modules is not None else configured_module_names()):
            return 'curated', ('native-virtual-module-configuration-required' if published_virtual_call else blocker)
        if object_native_virtual_call_overlap(symbol, runtime_owner_entries(runtime_methods, runtime_methods_by_owner,
                                                                           symbol['owner'], include_uobject=True), runtime_types):
            return 'excluded', 'existing-runtime-object-native-virtual-call'
        if not published_virtual_call and array_signature_has_unproven_lifecycle(symbol, native_array_types):
            return 'curated', blocker
        return 'direct', 'registered-object-native-virtual-call'
    if object_inline_value_query(symbol, runtime_types):
        if object_inline_value_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-object-inline-value-query'
        return 'direct', 'registered-object-inline-value-query'
    if const_object_handle_query(symbol, runtime_types, value_owners):
        if const_object_handle_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-const-object-handle-getter'
        return 'direct', 'registered-const-object-handle-query'
    if input_action_settings_handle_query(symbol, runtime_types):
        if input_action_settings_handle_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-input-action-settings-getter'
        return 'direct', 'audited-input-action-settings-object-handle'
    if action_instance_array_copy_query(symbol, runtime_types, value_owners):
        if action_instance_array_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-action-instance-array-getter'
        return 'direct', 'audited-action-instance-object-array-copy'
    if mapping_array_copy_query(symbol, runtime_types):
        if mapping_array_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-mapping-array-getter'
        return 'direct', 'audited-enhancedinput-mapping-array-copy'
    if registered_owned_value_copy_query(symbol, runtime_types, owned_value_types):
        if registered_owned_array_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-owned-value-copy-query'
        return 'direct', 'registered-owned-value-copy-query'
    if registered_owned_array_query(symbol, runtime_types, owned_value_types):
        if registered_owned_array_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-owned-array-query'
        return 'direct', 'registered-owned-array-query'
    if slate_icon_copy_query(symbol, runtime_types, value_owners):
        if slate_icon_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-slate-icon-getter'
        return 'direct', 'audited-slate-icon-detached-copy'
    if player_mapping_copy_query(symbol, runtime_types, value_owners):
        if player_mapping_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-player-mapping-getter'
        return 'direct', 'audited-player-mapping-detached-copy'
    if constraint_target_copy_query(symbol, runtime_types, value_owners):
        if constraint_target_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-constraint-target-getter'
        return 'direct', 'audited-constraint-target-detached-copy'
    if motion_vector_copy_query(symbol, runtime_types, value_owners):
        if motion_vector_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-motion-vector-getter'
        return 'direct', 'audited-motion-vector-detached-copy'
    if mapping_value_copy_query(symbol, runtime_types, value_owners):
        if mapping_value_copy_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-mapping-value-copy-getter'
        return 'direct', 'audited-mapping-value-detached-copy'
    if value_query(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-zero-argument-const-query'
    if math_input_query(symbol, runtime_types, value_owners):
        return 'direct', 'audited-native-math-const-reference-query'
    if scalar_argument_value_query(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-scalar-argument-const-query'
    if mutable_value_void_method(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-zero-argument-mutation'
    if scalar_argument_mutable_value_void_method(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-scalar-argument-mutation'
    if enum_argument_mutable_value_void_method(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-int-enum-argument-mutation'
    if constraint_soft_limit_mutation(symbol, runtime_types, value_owners):
        if constraint_soft_limit_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-constraint-soft-limit-mutation'
        return 'direct', 'audited-constraint-soft-limit-mutation'
    if constraint_two_scalar_mutation(symbol, runtime_types, value_owners):
        return 'direct', 'audited-constraint-two-scalar-mutation'
    if fname_value_method(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-fname-argument-method'
    if mapping_const_ref_mutation(symbol, runtime_types, value_owners):
        if mapping_const_ref_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-mapping-const-reference-mutation'
        return 'direct', 'audited-mapping-const-reference-mutation'
    if builtin_attribute_mutation(symbol, runtime_types, value_owners):
        if builtin_attribute_overlap(symbol, runtime_methods):
            return 'excluded', 'existing-runtime-builtin-attribute-mutation'
        return 'direct', 'audited-builtin-attribute-const-reference-mutation'
    if mutable_value_result_method(symbol, runtime_types, value_owners):
        return 'direct', 'known-value-scalar-argument-mutable-result'
    if owned_value_const_bool_shape(symbol):
        if symbol.get('owner') not in runtime_types:
            return 'curated', 'owner-type-registration-required'
        if owned_value_const_bool_input(symbol) not in runtime_types:
            return 'curated', 'dependency-type-registration-required'
        if symbol.get('ownerDeclarationKind') == 'StructDecl':
            return 'curated', 'owned-value-lifecycle-evidence-required'
    if family(symbol) == 'enum-value':
        return 'curated', 'enum-width-and-value-proof-required'
    if family(symbol) == 'field':
        if symbol.get('owner') not in runtime_types:
            return 'curated', 'field-owner-type-registration-required'
        if symbol.get('ownerDeclarationKind') == 'StructDecl' and symbol.get('owner') not in owned_value_types:
            return 'curated', 'field-owner-identity-and-lifecycle-evidence-required'
    if family(symbol) in {'constructor', 'destructor', 'operator', 'field', 'static-field'}:
        return 'curated', family(symbol) + '-adapter-required'
    if symbol['kind'] == 'type':
        if symbol.get('declarationKind') in {'ClassDecl', 'StructDecl', 'EnumDecl', 'ClassTemplate', 'ClassTemplatePartialSpecialization'} and not symbol.get('definition'):
            return 'curated', 'forward-type-resolution-required'
        if symbol.get('declarationKind') == 'EnumDecl':
            return 'curated', 'enum-width-and-value-proof-required'
        return 'curated', 'type-lifecycle-and-layout-proof-required'
    if not symbol['exported'] and not symbol['inline'] and not symbol['virtual']:
        return 'unsupported', 'abi-not-exported'
    if symbol['inline']:
        return 'curated', 'inline-dependency-link-proof-required'
    # A virtual declaration alone does not prove a public destructor/factory or
    # an already registered owner. Preserve this separately from an ABI denial.
    if symbol['virtual']:
        return 'curated', 'virtual-owner-lifetime-required'
    result = symbol['returnType']
    if audit := symbol.get('nativeSignatureAudit'):
        plan = native_signature_plan(symbol, audit, runtime_types, native_object_types)
        if not plan:
            return 'curated', 'exact-native-signature-contract-unproven'
        if symbol['kind'] == 'method' and not symbol['static'] and symbol['owner'] not in runtime_types:
            return 'curated', 'owner-type-registration-required'
        return 'direct', NATIVE_SIGNATURE_REASON
    if result.get('reference') or ((result.get('pointer') or '*' in result.get('canonicalName', ''))
                                   and not existing_object_handle_pointer(result, runtime_types)):
        return 'curated', 'return-ownership-policy-required'
    types = [result] + [p['type'] for p in symbol['parameters']]
    if any((t.get('pointer') or '*' in t.get('canonicalName', ''))
           and not existing_object_handle_pointer(t, runtime_types) for t in types):
        return 'curated', 'pointer-lifetime-policy-required'
    value_references = None
    reference_blocker = 'parameter-reference-lifetime-policy-required'
    if any(p['type'].get('reference') for p in symbol['parameters']):
        # Hidden friend hashes support ADL calls but not &GetTypeHash.
        if symbol.get('kind') == 'function' and symbol.get('canonicalName') == 'GetTypeHash':
            return 'curated', reference_blocker
        if extended_signatures and symbol.get('refQualifier', 0) in (-1, 0):
            value_references = known_value_reference_arguments(
                symbol, runtime_types, owned_value_types, native_object_types, native_array_types)
        if not value_references:
            return 'curated', reference_blocker
        # The referenced parameters are bound by address; every other type keeps its by-value contract.
        # A row that still cannot be bound keeps the published reference blocker, not a later reason.
        types = [result] + [p['type'] for index, p in enumerate(symbol['parameters'])
                            if str(index) not in value_references]
    has_template_type = any('<' in t['canonicalName'] for t in types)
    for value in types:
        reason = script_template_type_failure(value, runtime_types)
        if reason:
            return 'curated', reference_blocker if value_references else reason
    if any(not weak_object_pointer_shape_supported(t, runtime_types) for t in types):
        return 'curated', reference_blocker if value_references else 'weak-object-pointer-type-registration-required'
    non_enum_types = native_object_types | owned_value_types
    if not all(script_type_is_bindable(t, runtime_types, equality_types,
                                       for_return=(index == 0), non_enum_types=non_enum_types)
               or scalar_typedef_scalar(t)
               for index, t in enumerate(types)):
        if value_references:
            return 'curated', reference_blocker
        if has_template_type:
            return 'curated', 'template-type-adapter-required'
        return 'curated', 'dependency-type-registration-required'
    if symbol['kind'] == 'method' and not symbol['static']:
        if symbol['owner'] not in runtime_types:
            return 'curated', reference_blocker if value_references else 'owner-type-registration-required'
        if value_references:
            if array_signature_has_unproven_lifecycle(symbol, native_array_types):
                return 'curated', reference_blocker
            return 'direct', KNOWN_VALUE_REFERENCE_REASON
        return 'direct', ('existing-runtime-template-signature' if has_template_type
                          else 'existing-runtime-owner-signature')
    if value_references:
        if array_signature_has_unproven_lifecycle(symbol, native_array_types):
            return 'curated', reference_blocker
        return 'direct', KNOWN_VALUE_REFERENCE_REASON
    if has_template_type:
        return 'direct', 'existing-script-template-signature'
    return 'direct', 'exported-known-value-signature'


def protected_member(symbol):
    return (symbol.get('access') == 'protected'
            and symbol.get('ownerReflectionKind') == 'UCLASS'
            and symbol.get('kind') in {'method', 'data-member'}
            and family(symbol) not in {'constructor', 'destructor', 'operator', 'static-field'})



def protected_field_copyable(symbol):
    # Primitive/enum storage and the established string/container contracts
    # prove native copies. A registered USTRUCT name alone does not.
    known = (SCALARS - {'void'}) | {'FName', 'FString'}
    if base_type(symbol.get('returnType', {})) in known:
        return True
    if symbol.get('returnDeclarationKind') == 'EnumDecl':
        return True
    return owned_array_element(symbol) in known



def classify(symbol, exceptions, runtime_types=frozenset(), value_owners=frozenset(), equality_types=frozenset(), runtime_methods=(), owned_value_types=frozenset(), native_object_types=frozenset(), native_array_types=frozenset(), configured_modules=None, runtime_methods_by_owner=None, extended_signatures=True):
    """extended_signatures selects the [AngelscriptAutoBind] bBindExtendedNativeSignatures rules; False is the 0.4.0 table.

    Script virtual-override slots are not decided here: emit_project turns every direct call binding that
    would shadow a slot of the project's ScriptVirtualOverrides into excluded / script-virtual-override-slot.
    """
    if symbol.get('access') == 'protected':
        if not protected_member(symbol):
            return 'unsupported', 'protected-access'
        if symbol.get('ownerFinal'):
            return 'unsupported', 'protected-final-owner'
        if symbol.get('static'):
            return 'unsupported', 'protected-static-script-scope-unavailable'
        # The access helper changes C++ accessibility, not type/lifetime policy.
        public = dict(symbol, access='public')
        if (symbol.get('kind') == 'data-member' and symbol.get('bitField')
                and symbol.get('reflectionKind') == 'UPROPERTY'
                and symbol.get('owner') in runtime_types
                and reflected_field_access(symbol) is not None
                and base_type(symbol.get('returnType', {})) in {'bool', 'uint8', 'unsigned char'}):
            result = 'direct', 'registered-value-scalar-field'
        else:
            # Extended signatures bind public members only; protected members keep the 0.4.0 table.
            result = classify(public, exceptions, runtime_types, value_owners, equality_types,
                              runtime_methods, owned_value_types, native_object_types, native_array_types, configured_modules, runtime_methods_by_owner,
                              extended_signatures=False)
        if result[0] == 'direct':
            accessible = symbol.get('ownerDestructorAccessible')
            if accessible is not True:
                return 'unsupported', ('protected-owner-destructor-inaccessible' if accessible is False
                                       else 'protected-owner-destructor-unproven')
            if symbol.get('kind') == 'data-member' and not protected_field_copyable(symbol):
                return 'curated', 'native-field-copyability-unproven'
        return result
    result = _classify_route(symbol, exceptions, runtime_types, value_owners, equality_types,
                             runtime_methods, owned_value_types, native_object_types, configured_modules, runtime_methods_by_owner,
                             native_array_types, extended_signatures)
    existing_signature = {'existing-runtime-template-signature', 'existing-runtime-owner-signature',
                          'existing-script-template-signature'}
    if (result[0] == 'direct' and result[1] not in existing_signature
            and result[1] != 'registered-value-scalar-field'
            and array_signature_has_unproven_lifecycle(symbol, native_array_types)):
        return 'unsupported', 'array-element-lifecycle-unsupported'
    return result


CONSTRAINT_TARGET_GETTERS = {
    'GetLinearPositionTarget': ('FVector', False),
    'GetLinearVelocityTarget': ('FVector', False),
    'GetAngularOrientationTarget': ('FRotator', True),
    'GetAngularVelocityTarget': ('FVector', True),
}


def constraint_target_copy_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Four audited owned drive targets; preserve native receiver constness."""
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    result, read_only = CONSTRAINT_TARGET_GETTERS.get(name, ('', None))
    native_return = symbol['returnType']
    return (bool(result) and symbol.get('access') == 'public'
            and symbol['owner'] == 'FConstraintInstance'
            and symbol.get('headerPath') == 'Engine/Source/Runtime/Engine/Classes/PhysicsEngine/ConstraintInstance.h'
            and symbol.get('declaringModule') == 'Engine'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') == read_only and symbol.get('inline')
            and not symbol['static'] and not symbol['virtual'] and not symbol['parameters']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and {'FConstraintInstance', result} <= runtime_types and 'FConstraintInstance' in value_owners
            and native_return.get('reference') and not native_return.get('pointer')
            and re.sub(r'\s+', '', native_return.get('sourceSpelling', '')) == 'const' + result + '&')


def constraint_target_copy_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == 'FConstraintInstance'
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)'
                             + (r'\s*const' if symbol.get('constMethod') else '') + r'\s*$',
                             method.get('declaration', '')) for method in methods)


def reflected_field_access(symbol):
    """Only source-proven UPROPERTY storage outside Runtime's exposure policy."""
    if symbol.get('deprecated') or symbol.get('canonicalName', '').endswith('_DEPRECATED'):
        return None
    specifiers = symbol.get('reflectionSpecifiers')
    if not isinstance(specifiers, str) or not re.fullmatch(r'\s*UPROPERTY\s*\([\s\S]*\)\s*', specifiers):
        return None
    flags = set(re.findall(r'\b[A-Za-z_]\w*\b', specifiers))
    if flags & {'BlueprintReadWrite', 'BlueprintReadOnly', 'BlueprintAssignable',
                'EditAnywhere', 'EditDefaultsOnly', 'EditInstanceOnly',
                'NotInAngelscript', 'ScriptReadOnly', 'ScriptReadWrite', 'ScriptEditOnly', 'DeprecatedProperty'}:
        return None
    return 'readonly' if flags & {'VisibleAnywhere', 'VisibleDefaultsOnly', 'VisibleInstanceOnly'} else 'readwrite'


def field_accessor_method_index(symbols, inheritance_edges=()):
    """Index accessor candidates and occupied names by owner for one report input."""
    methods_by_owner = collections.defaultdict(lambda: collections.defaultdict(list))
    occupied_names_by_owner = collections.defaultdict(set)
    bases_by_owner = collections.defaultdict(set)
    for edge in inheritance_edges:
        base = edge.get('baseCanonicalName')
        if edge.get('resolved') is True and base and not edge.get('templateDependent'):
            bases_by_owner[edge.get('derivedCanonicalName')].add(base)
    for entry in symbols:
        owner = entry.get('owner')
        if entry.get('disposition') == 'direct' and entry.get('kind') == 'method':
            method_name = entry.get('canonicalName', '').rsplit('::', 1)[-1]
            methods_by_owner[owner][method_name].append(entry)
        if entry.get('declarationKind') == 'CXXMethod' or entry.get('kind') == 'method':
            occupied_names_by_owner[owner].add(
                entry.get('name') or entry.get('canonicalName', '').rsplit('::', 1)[-1])
    return {'methodsByOwner': methods_by_owner, 'occupiedNamesByOwner': occupied_names_by_owner,
            'basesByOwner': bases_by_owner, 'ancestorsByOwner': {}, 'ownersByScope': {}}


def field_accessor_owners(symbol, method_index):
    owner = symbol.get('owner', '')
    observed_ancestors = frozenset(symbol.get('nativeAncestorNames', []))
    key = owner, observed_ancestors
    cached = method_index['ownersByScope'].get(key)
    if cached is not None:
        return cached
    owners = {owner} | set(observed_ancestors)
    pending = list(owners)
    while pending:
        derived = pending.pop()
        ancestors = method_index['ancestorsByOwner'].get(derived)
        if ancestors is None:
            found = set()
            bases = list(method_index['basesByOwner'].get(derived, ()))
            while bases:
                base = bases.pop()
                if base not in found:
                    found.add(base)
                    bases.extend(method_index['basesByOwner'].get(base, ()))
            ancestors = frozenset(found)
            method_index['ancestorsByOwner'][derived] = ancestors
        for base in ancestors:
            if base not in owners:
                owners.add(base)
                pending.append(base)
    result = frozenset(owners)
    method_index['ownersByScope'][key] = result
    return result


def field_accessor_methods(symbol, symbols=(), inheritance_edges=(), method_index=None):
    """Reserve native method names independently, including observed ancestors."""
    methods = ['get']
    value = symbol.get('returnType', {})
    if not (symbol.get('static') or value.get('const') or value.get('canonicalName', '').startswith('const ')
            or reflected_field_access(symbol) == 'readonly'):
        methods.append('set')
    if method_index is None:
        method_index = field_accessor_method_index(symbols, inheritance_edges)
    owners = field_accessor_owners(symbol, method_index)
    name = symbol.get('canonicalName', '').rsplit('::', 1)[-1]
    native_type = strip_top_level_cv(value.get('canonicalName', ''))
    getter_name, setter_name = 'Get' + name, 'Set' + name
    if symbol.get('reflectionKind') != 'UPROPERTY':
        # Ordinary fields keep their writable side when a native getter already
        # owns the same AS call signature, including a native shadow ancestor.
        has_native_getter = any(entry.get('constMethod') and not entry.get('static')
            and not entry.get('parameters', []) for owner in owners
            for entry in method_index['methodsByOwner'].get(owner, {}).get(getter_name, ()))
        return [side for side in methods if side != 'get' or not has_native_getter]
    for owner in owners:
        for entry in method_index['methodsByOwner'].get(owner, {}).get(getter_name, ()):
            result = entry.get('returnType', {})
            if (entry.get('constMethod') and not entry.get('parameters', [])
                    and not result.get('pointer') and not result.get('reference')
                    and strip_top_level_cv(result.get('canonicalName', '')) == native_type):
                methods = [side for side in methods if side != 'get']
        for entry in method_index['methodsByOwner'].get(owner, {}).get(setter_name, ()):
            parameters = entry.get('parameters', [])
            result = entry.get('returnType', {})
            if (not entry.get('constMethod') and result.get('canonicalName') == 'void'
                    and len(parameters) == 1 and not parameters[0]['type'].get('pointer')
                    and not parameters[0]['type'].get('reference')
                    and strip_top_level_cv(parameters[0]['type'].get('canonicalName', '')) == native_type):
                methods = [side for side in methods if side != 'set']
    return [side for side in methods
            if not any(('Get' if side == 'get' else 'Set') + name
                       in method_index['occupiedNamesByOwner'].get(owner, ()) for owner in owners)]


def registered_scalar_field(symbol, runtime_types=frozenset(), owned_value_types=frozenset()):
    """Copy public mapped storage through typed accessors, never inferred offsets."""
    owner = symbol.get('owner', '')
    value = symbol.get('returnType', {})
    name = symbol.get('canonicalName', '').rpartition('::')[2]
    return bool(symbol.get('kind') == 'data-member' and symbol.get('declarationKind') == 'FieldDecl'
                and symbol.get('access') == 'public'
                and owner in runtime_types
                and (owner in owned_value_types and symbol.get('ownerDeclarationKind') == 'StructDecl'
                     or symbol.get('ownerDeclarationKind') == 'ClassDecl'
                     and symbol.get('ownerReflectionKind') == 'UCLASS')
                and symbol.get('canonicalName') == owner + '::' + name and name.isidentifier()
                and not any(symbol.get(flag) for flag in ('static', 'bitField',
                    'generated', 'deleted', 'templateDependent', 'templateInstantiated'))
                and (not symbol.get('reflectionKind') or symbol.get('reflectionKind') == 'UPROPERTY'
                     and reflected_field_access(symbol) is not None)
                and not value.get('pointer') and not value.get('reference')
                and not any(token in value.get('canonicalName', '') for token in ('volatile', '*', '&'))
                and (base_type(value) in (SCALARS - {'void'}) | (runtime_types & (owned_value_types | {'FString', 'FName'}))
                     or base_type(value) in runtime_types and symbol.get('returnDeclarationKind') == 'EnumDecl'
                     or registered_field_array(value, runtime_types, owned_value_types)))


def registered_static_scalar_field(symbol, runtime_types=frozenset()):
    """Expose only exported scalar storage with an unambiguous native scope."""
    value = symbol.get('returnType', {})
    spelling = value.get('canonicalName', '')
    base = base_type(value)
    return bool(symbol.get('kind') == 'data-member' and symbol.get('declarationKind') == 'VarDecl'
                and symbol.get('static') and symbol.get('access') == 'public'
                and re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)+', symbol.get('canonicalName', ''))
                and symbol.get('owner') == symbol['canonicalName'].rpartition('::')[0]
                and symbol.get('linkEvidence', {}).get('status') == 'exported'
                and not symbol.get('reflectionKind')
                and not any(symbol.get(flag) for flag in ('bitField', 'generated', 'deleted',
                                                          'templateDependent', 'templateInstantiated'))
                and not value.get('pointer') and not value.get('reference')
                and not any(token in spelling for token in ('volatile', '*', '&'))
                and (base in SCALARS - {'void'}
                     or (base in runtime_types and symbol.get('returnDeclarationKind') == 'EnumDecl'
                         and value.get('enumUnderlyingBytes') == 1)))


def registered_field_array(value, runtime_types, owned_value_types):
    """Reuse the accepted owning array copy contract with value elements only."""
    element = owned_array_element({'returnType': value})
    return (bool(element) and element in (SCALARS - {'void'})
            | (runtime_types & (owned_value_types | {'FString', 'FName'}))
            and existing_script_type(value, runtime_types))


def runtime_owner_entries(entries, index, owner, include_uobject=False):
    if index is None:
        return entries
    selected = index.get(owner, ())
    if include_uobject and owner != 'UObject':
        selected = heapq.merge(selected, index.get('UObject', ()))
    return [entry for _, entry in selected]


def scalar_field_overlap(symbol, entries):
    owner, _, name = symbol['canonicalName'].rpartition('::')
    return any(entry.get('owner') == owner and entry.get('available') is not False
               and entry.get('kind') == 'property'
               and (symbol.get('reflectionPath') and entry.get('nativeReflectionPath') == symbol['reflectionPath']
                    or entry.get('name') == name)
               for entry in entries)


def owned_value_const_bool_input(symbol):
    parameters = symbol.get('parameters', [])
    return base_type(parameters[0]['type']) if len(parameters) == 1 else ''


def owned_value_const_bool_element(symbol):
    match = re.fullmatch(r'TArray<([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)>', owned_value_const_bool_input(symbol))
    return match[1] if match else ''


def owned_value_const_bool_shape(symbol):
    """A synchronous const-reference call with an owning script value input."""
    result, parameters = symbol.get('returnType', {}), symbol.get('parameters', [])
    if len(parameters) != 1:
        return False
    value = parameters[0]['type']
    input_type = owned_value_const_bool_input(symbol)
    name = symbol.get('canonicalName', '').rsplit('::', 1)[-1]
    return bool(symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and name.isidentifier() and symbol.get('constMethod') and symbol.get('exported')
                and not any(symbol.get(flag) for flag in ('static', 'virtual', 'inline', 'deleted', 'variadic',
                    'templateDependent', 'templateInstantiated', 'reflectionKind', 'generated'))
                and result.get('canonicalName') == 'bool'
                and not result.get('reference') and not result.get('pointer')
                and not result.get('const') and result.get('ownership', 'value') == 'value'
                and value.get('reference') and not value.get('pointer')
                and (re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', input_type)
                     or owned_value_const_bool_element(symbol))
                and normalized_type(value, {input_type, owned_value_const_bool_element(symbol)}) == 'const ' + input_type + '&')


def owned_value_const_bool_query(symbol, runtime_types=frozenset(), value_owners=frozenset(),
                                 owned_value_types=frozenset()):
    """Registered USTRUCT values use Runtime's existing copy/destruct/GC route.

    USTRUCT definition evidence is required in addition to registered names.
    The registration-stage gate rechecks native value identity and copy behaviors.
    """
    owner = symbol.get('owner', '')
    input_type = owned_value_const_bool_element(symbol) or owned_value_const_bool_input(symbol)
    return bool(owned_value_const_bool_shape(symbol) and symbol.get('access') == 'public'
                and symbol.get('ownerDeclarationKind') == 'StructDecl'
                and symbol.get('canonicalName', '').rpartition('::')[0] == owner
                and {owner, input_type} <= value_owners and {owner, input_type} <= runtime_types
                and {owner, input_type} <= owned_value_types)


def owned_value_const_bool_overlap(symbol, methods):
    owner, input_type = symbol.get('owner', ''), owned_value_const_bool_input(symbol)
    name = symbol.get('canonicalName', '').rsplit('::', 1)[-1]
    return any(method.get('owner') == owner and method.get('name') == name
               and method.get('available') is not False
               and re.fullmatch(r'bool\s+' + re.escape(name) + r'\(\s*(?:const\s+)?'
                                + re.escape(input_type) + r'\s*(?:&in|&)?(?:\s+\w+)?\s*\)\s*const',
                                method.get('declaration', '').strip())
               for method in methods)


def gas_owned_query_factory(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Audited query factories copy tag data; only the call borrows the owned input."""
    owner = 'FGameplayEffectQuery'
    result, parameters = symbol.get('returnType', {}), symbol.get('parameters', [])
    return bool({owner, 'FGameplayTagContainer'} <= runtime_types
                and symbol.get('owner') == owner
                and re.fullmatch(owner + r'::MakeQuery_Match(?:Any|All|No)(?:OwningTags|EffectTags|SourceSpecTags)',
                                 symbol.get('canonicalName', ''))
                and symbol.get('declaringModule') == 'GameplayAbilities'
                and symbol.get('headerPath') == 'Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/GameplayEffect.h'
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('access') == 'public' and symbol.get('static') and symbol.get('exported')
                and not any(symbol.get(flag) for flag in ('constMethod', 'virtual', 'deleted', 'variadic',
                    'templateDependent', 'templateInstantiated', 'reflectionKind', 'generated'))
                and result.get('canonicalName') == owner and result.get('ownership') == 'value'
                and not result.get('reference') and not result.get('pointer')
                and len(parameters) == 1 and parameters[0]['type'].get('reference')
                and not parameters[0]['type'].get('pointer')
                and normalized_type(parameters[0]['type'], runtime_types) == 'const FGameplayTagContainer&')


def registered_value_equality(symbol, runtime_types=frozenset(), value_owners=frozenset(), owned_value_types=frozenset()):
    """One same-value const reference maps native equality to AS opEquals."""
    owner = symbol.get('owner', '')
    parameters = symbol.get('parameters', [])
    result = symbol.get('returnType', {})
    return bool(owner in runtime_types and owner in value_owners
                and (owner in owned_value_types or (symbol.get('declaringModule') == 'EnhancedInput'
                     and symbol.get('headerPath', '').startswith('Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/')))
                and symbol.get('ownerDeclarationKind') == 'StructDecl'
                and symbol.get('canonicalName') == owner + '::operator=='
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('access') == 'public' and symbol.get('constMethod')
                and (symbol.get('exported') or symbol.get('inline'))
                and not any(symbol.get(flag) for flag in ('static', 'virtual', 'deleted', 'variadic',
                                                         'templateDependent', 'templateInstantiated', 'reflectionKind'))
                and result.get('canonicalName') == 'bool'
                and not result.get('reference') and not result.get('pointer')
                and len(parameters) == 1 and parameters[0]['type'].get('reference')
                and not parameters[0]['type'].get('pointer')
                and normalized_type(dict(parameters[0]['type'], canonicalName=parameters[0]['type'].get('sourceSpelling')
                                        or parameters[0]['type']['canonicalName']), runtime_types) == 'const ' + owner + '&')


def registered_value_operator(symbol, runtime_types=frozenset(), owned_value_types=frozenset()):
    """Binary native value operations borrow const inputs only for the call."""
    name = symbol.get('canonicalName', '').rsplit('::', 1)[-1]
    parameters = symbol.get('parameters', [])
    member = symbol.get('declarationKind') == 'CXXMethod'
    if (name not in VALUE_OPERATOR_NAMES or symbol.get('access') != 'public'
            or not (symbol.get('deprecated') is False
                    or symbol.get('operatorDeclarationProof', {}).get('notDeprecated') is True)
            or not (symbol.get('inline') or symbol.get('exported'))
            or any(symbol.get(k) for k in ('static', 'virtual', 'deleted', 'deprecated', 'variadic',
                                          'templateDependent', 'templateInstantiated', 'generated', 'reflectionKind'))
            or (member and not symbol.get('constMethod'))
            or (not member and symbol.get('declarationKind') != 'FunctionDecl')
            or len(parameters) != (1 if member else 2)):
        return None
    owner = symbol.get('owner') if member else base_type(parameters[0]['type'])
    if owner not in runtime_types or owner not in owned_value_types:
        return None
    result = symbol.get('returnType', {})
    if result.get('pointer') or result.get('reference'):
        return None
    if base_type(result) != ('bool' if name == 'operator==' else owner):
        return None
    for parameter in parameters:
        value = parameter['type']
        spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
        if (value.get('pointer') or '&&' in spelling or '<' in spelling
                or base_type(value) not in ({owner} | SCALARS)
                or (value.get('reference') and (base_type(value) != owner
                    or not spelling.strip().startswith('const ')))):
            return None
    if name == 'operator==' and base_type(parameters[-1]['type']) != owner:
        return None
    return {'owner': owner, 'name': VALUE_OPERATOR_NAMES[name], 'member': member,
            'parameters': parameters if member else parameters[1:]}


def value_operator_overlap(symbol, methods, shape):
    """Existing overloads of the same AS operation keep their registration ownership."""
    def parameter_key(spelling):
        spelling = re.sub(r'&(?:inout|in|out)?', '', spelling)
        spelling = re.sub(r'\bconst\b', '', spelling).strip()
        spelling = re.sub(r'\s+\w+$', '', spelling) if ' ' in spelling else spelling
        return {'float': 'float32', 'double': 'float64', 'int32': 'int', 'uint32': 'uint'}.get(spelling, spelling)
    expected = [parameter_key(p['type'].get('sourceSpelling') or p['type']['canonicalName'])
                for p in shape['parameters']]
    for method in methods:
        if (method.get('kind') != 'method' or method.get('owner') != shape['owner']
                or method.get('name') != shape['name'] or method.get('available') is False):
            continue
        declaration = method.get('declaration', '')
        match = re.search(r'\(([^()]*)\)\s*(const)?\s*$', declaration)
        if not match:
            continue
        actual = [parameter_key(p.strip()) for p in match[1].split(',') if p.strip()]
        if actual == expected:
            return True
    return False


def value_equality_overlap(symbol, methods):
    owner = symbol['owner']
    return any(method.get('kind') == 'method' and method.get('owner') == owner
               and method.get('name') == 'opEquals' and method.get('available') is not False
               and re.fullmatch(r'bool\s+(?:' + re.escape(owner) + r'::)?opEquals\(\s*(?:const\s+)?' + re.escape(owner)
                                + r'\s*(?:&(?:in)?)?(?:\s+\w+)?\s*\)\s*const',
                                method.get('declaration', '').strip()) for method in methods)


def object_string_bool_query(symbol, runtime_types=frozenset()):
    """Selected module's registered UObject queries with one owned string input."""
    parameters = symbol.get('parameters', [])
    result = symbol['returnType']
    return bool(symbol.get('access') == 'public' and symbol.get('declaringModule') == 'EnhancedInput'
                and symbol.get('headerPath', '').startswith('Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/')
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
                and 'FString' in runtime_types and symbol.get('constMethod')
                and (symbol.get('inline') or symbol.get('exported'))
                and not symbol.get('static') and not symbol.get('virtual') and not symbol.get('deleted')
                and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
                and not symbol.get('variadic') and not symbol.get('reflectionKind')
                and not symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator')
                and result.get('canonicalName') == 'bool' and not result.get('reference') and not result.get('pointer')
                and len(parameters) == 1 and parameters[0]['type'].get('reference')
                and not parameters[0]['type'].get('pointer')
                and re.fullmatch(r'const\s+FString\s*&', parameters[0]['type'].get('sourceSpelling')
                                 or parameters[0]['type']['canonicalName']))


def object_string_bool_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == symbol['owner']
               and method.get('name') == name and method.get('available') is not False
               and re.fullmatch(r'bool\s+' + re.escape(name)
                                + r'\(\s*const\s+FString\s*&(?:in)?(?:\s+\w+)?\s*\)\s*const',
                                method.get('declaration', '').strip()) for method in methods)


OBJECT_INLINE_VALUE_QUERIES = {
    'UInputMappingContext::GetRegistrationTrackingMode': ('InputMappingContext.h', 'EMappingContextRegistrationTrackingMode'),
    'UInputMappingContext::GetInputModeFilterOptions': ('InputMappingContext.h', 'EMappingContextInputModeFilterOptions'),
    'UEnhancedInputPlatformSettings::ShouldLogMappingContextRedirects': ('EnhancedInputPlatformSettings.h', 'bool'),
}


GAS_QUERY_VALUE_INPUTS = {'FGameplayTag', 'FGameplayTagQuery', 'FGameplayEffectQuery',
                        'FActiveGameplayEffectHandle', 'FGameplayAbilitySpecHandle',
                        'FGameplayAttribute', 'FSoftObjectPath'}


def gas_query_input_type(symbol):
    parameters = symbol.get('parameters', [])
    if len(parameters) != 1:
        return ''
    value = parameters[0]['type']
    spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
    return re.sub(r'^const\s+|\s*[&]$', '', spelling).strip()


def gas_active_effect_float_array_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Two owning float arrays; the native query borrows only the owned call local."""
    result = symbol.get('returnType', {})
    return bool(symbol.get('canonicalName') in {
                    'UAbilitySystemComponent::GetActiveEffectsTimeRemaining',
                    'UAbilitySystemComponent::GetActiveEffectsDuration'}
                and symbol.get('owner') == 'UAbilitySystemComponent'
                and symbol.get('headerPath') == 'Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/AbilitySystemComponent.h'
                and symbol.get('exported') and not symbol.get('inline')
                and 'FGameplayEffectQuery' in value_owners
                and result.get('canonicalName') == 'TArray<float>'
                and result.get('ownership') == 'value'
                and not result.get('reference') and not result.get('pointer')
                and gas_query_input_type(symbol) == 'FGameplayEffectQuery'
                and len(symbol.get('parameters', [])) == 1
                and symbol['parameters'][0]['type'].get('reference')
                and gas_object_value_scalar_query(dict(symbol, returnType={'canonicalName': 'float'}), runtime_types))


def gas_object_value_scalar_query(symbol, runtime_types=frozenset()):
    """Owned existing value input; native const reference borrows only that call local."""
    result, parameters = symbol['returnType'], symbol.get('parameters', [])
    input_type = gas_query_input_type(symbol)
    return bool(symbol.get('access') == 'public'
                and symbol.get('declaringModule') == 'GameplayAbilities'
                and symbol.get('headerPath', '').startswith('Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/')
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
                and symbol.get('constMethod') and (symbol.get('inline') or symbol.get('exported'))
                and not any(symbol.get(flag) for flag in ('static', 'virtual', 'generated', 'deleted',
                    'reflectionKind', 'templateDependent', 'templateInstantiated', 'variadic'))
                and not uht_glue_reason(symbol)
                and not symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator')
                and result.get('canonicalName') in {'bool', 'int', 'float'}
                and not result.get('reference') and not result.get('pointer')
                and len(parameters) == 1 and input_type in GAS_QUERY_VALUE_INPUTS
                and input_type in runtime_types
                # Exported by-value methods already belong to the existing direct emitter.
                and (parameters[0]['type'].get('reference') or not symbol.get('exported'))
                and not parameters[0]['type'].get('pointer')
                and (not parameters[0]['type'].get('reference')
                     or re.fullmatch(r'const\s+' + re.escape(input_type) + r'\s*&',
                                     parameters[0]['type'].get('sourceSpelling', ''))))


def object_value_scalar_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    result = {'float': 'float32', 'int32': 'int', 'TArray<float>': 'TArray<float32>'}.get(symbol['returnType']['canonicalName'],
                                                    symbol['returnType']['canonicalName'])
    value = gas_query_input_type(symbol)
    # Existing reflection mixins expose native const references as owned script values.
    argument = (r'(?:' + re.escape(value) + r'(?:\s+\w+)?|const\s+' + re.escape(value)
                + r'\s*&(?:in)?(?:\s+\w+)?)')
    pattern = (r'(bool|int|int32|float|float32|TArray<float(?:32)?>)\s+(?:' + re.escape(symbol['owner']) + r'::)?'
               + re.escape(name) + r'\(\s*' + argument + r'\s*\)\s*const')
    for method in methods:
        if method.get('owner') != symbol['owner'] or method.get('name') != name or method.get('available') is False:
            continue
        match = re.fullmatch(pattern, method.get('declaration', '').strip())
        if match and {'float': 'float32', 'int32': 'int', 'TArray<float>': 'TArray<float32>'}.get(match[1], match[1]) == result:
            return True
    return False


def gas_object_int_bool_query(symbol, runtime_types=frozenset()):
    """Registered GAS UObject, synchronous bool(int32) const inline ABI only."""
    result, parameters = symbol['returnType'], symbol.get('parameters', [])
    return bool(symbol.get('access') == 'public'
                and symbol.get('declaringModule') == 'GameplayAbilities'
                and symbol.get('headerPath', '').startswith('Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/')
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
                and symbol.get('constMethod') and symbol.get('inline')
                and not any(symbol.get(flag) for flag in ('static', 'virtual', 'generated', 'deleted',
                    'reflectionKind', 'templateDependent', 'templateInstantiated', 'variadic'))
                and not uht_glue_reason(symbol)
                and not symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator')
                and result.get('canonicalName') == 'bool' and not result.get('reference') and not result.get('pointer')
                and len(parameters) == 1 and parameters[0]['type'].get('canonicalName') == 'int'
                and parameters[0]['type'].get('sourceSpelling', 'int') in {'int', 'int32'}
                and not parameters[0]['type'].get('reference') and not parameters[0]['type'].get('pointer'))


def object_int_bool_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == symbol['owner']
               and method.get('name') == name and method.get('available') is not False
               and re.fullmatch(r'bool\s+' + re.escape(name)
                                + r'\(\s*(?:int|int32)(?:\s+\w+)?\s*\)\s*const',
                                method.get('declaration', '').strip()) for method in methods)


def gas_object_scalar_query(symbol, runtime_types=frozenset()):
    """Synchronous GAS UObject scalar results; no borrowed state or new types."""
    result = symbol['returnType']
    return bool(symbol.get('access') == 'public'
                and symbol.get('declaringModule') == 'GameplayAbilities'
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
                and symbol.get('constMethod') and symbol.get('inline')
                and not symbol.get('static') and not symbol.get('virtual') and not symbol.get('parameters')
                and not symbol.get('generated') and not uht_glue_reason(symbol)
                and not symbol.get('reflectionKind') and not symbol.get('deleted')
                and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
                and not result.get('pointer') and not result.get('reference')
                and result.get('canonicalName') in {'bool', 'int', 'float'})


def object_native_virtual_bool_query(symbol, runtime_types=frozenset()):
    """Synchronous native dispatch on an existing UObject receiver; no borrowed state."""
    result = symbol.get('returnType', {})
    return bool(symbol.get('access') == 'public'
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('ownerDeclarationKind') == 'ClassDecl'
                and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
                and symbol.get('constMethod') and symbol.get('virtual')
                and not symbol.get('static') and not symbol.get('parameters')
                and not symbol.get('generated') and not uht_glue_reason(symbol)
                and not symbol.get('reflectionKind') and not symbol.get('deleted')
                and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
                and not symbol.get('variadic') and not symbol.get('bitField')
                and not result.get('pointer') and not result.get('reference')
                and result.get('canonicalName') == 'bool')


def object_native_virtual_bool_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    # All UCLASS receivers inherit UObject. Other native ancestry is not present
    # in this IR; repeated declarations are kept curated rather than counted twice.
    for method in methods:
        owner = method.get('owner')
        if method.get('kind') != 'method' or owner not in {symbol['owner'], 'UObject'} \
                or method.get('name') != name or method.get('available') is False:
            continue
        declaration = re.sub(r'\b' + re.escape(owner) + r'::', '', method.get('declaration', ''))
        if re.sub(r'\s+', '', declaration) == 'bool' + name + '()const':
            return True
    return False


def native_virtual_value(value, runtime_types, owned_value_types, native_object_types=frozenset(), *, result=False,
                         extended=False, equality_types=frozenset(), native_array_types=frozenset()):
    """Reuse registered value ABIs; const references cross the wrapper as copies.

    extended additionally accepts the shapes of bBindExtendedNativeSignatures: class/struct-prefixed
    registered UObject pointers, script-registered by-value templates and value-type references (bound by
    address). Everything accepted without extended stays accepted.
    """
    if legacy_native_virtual_value(value, runtime_types, owned_value_types, native_object_types, result=result):
        return True
    if not extended:
        return False
    spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
    if value.get('enumUnderlyingBytes', 0) not in (0, 1) or any(token in spelling for token in ('volatile', '&&')):
        return False
    if value.get('reference'):
        return not result and value_reference_referent(value, runtime_types, owned_value_types, native_object_types,
                                                        native_array_types) is not None
    if value.get('pointer') or '*' in spelling:
        match = re.fullmatch(r'(?:const\s+)?(?:(?:class|struct)\s+)?([UA]\w*)\s*\*', spelling.strip())
        return bool(match and match[1] in native_object_types and match[1] in runtime_types)
    # The virtual wrapper must own an independent copy of the value.
    if 'TUniquePtr<' in spelling or 'TUniquePtr<' in value.get('canonicalName', ''):
        return False
    return ('<' in spelling and not script_template_type_failure(value, runtime_types)
            and weak_object_pointer_shape_supported(value, runtime_types)
            and existing_script_type(value, runtime_types, equality_types))


def legacy_native_virtual_value(value, runtime_types, owned_value_types, native_object_types=frozenset(), *, result=False):
    spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
    if value.get('pointer') or '*' in spelling:
        match = re.fullmatch(r'(?:const\s+)?([UA]\w*)\s*\*', spelling.strip())
        return bool(match and not value.get('reference') and match[1] in native_object_types and match[1] in runtime_types)
    if any(token in spelling for token in ('volatile', '&&', '<')):
        return False
    if value.get('enumUnderlyingBytes', 0) not in (0, 1):
        return False
    name = base_type(value)
    if name == 'void':
        return result and not value.get('reference')
    if value.get('reference'):
        if not re.fullmatch(r'const\s+' + re.escape(name) + r'\s*&', spelling):
            return False
        if not (name in owned_value_types or (name in {'FString', 'FName', 'FText'} and name in runtime_types)):
            return False
    return (name in SCALARS or name in runtime_types) and not name.startswith(('U', 'A'))


def object_native_virtual_call(symbol, runtime_types=frozenset(), owned_value_types=frozenset(), native_object_types=frozenset(),
                               *, extended=False, equality_types=frozenset(), native_array_types=frozenset()):
    """Public native calls on registered UObjects; never script override slots.

    extended also accepts the bBindExtendedNativeSignatures value shapes, never for an inline declaration
    (an inline virtual with a new shape keeps its inline link-proof blocker).
    """
    if not (symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
            and symbol.get('access') == 'public' and symbol.get('virtual')
            and symbol.get('deprecated') is False
            and symbol.get('ownerDeclarationKind') == 'ClassDecl'
            and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
            and symbol.get('canonicalName', '').rpartition('::')[2].isidentifier()
            and not any(symbol.get(flag) for flag in ('static', 'generated', 'deleted', 'deprecated',
                'templateDependent', 'templateInstantiated', 'variadic', 'bitField', 'reflectionKind'))
            and not re.search(r'@deprecated|\bdeprecated\b', symbol.get('documentation', ''), re.I)
            and not uht_glue_reason(symbol)):
        return False
    values = [(symbol.get('returnType', {}), True)] + [(p['type'], False) for p in symbol.get('parameters', [])]
    if all(native_virtual_value(value, runtime_types, owned_value_types, native_object_types, result=is_result)
           for value, is_result in values):
        return True
    return bool(extended and not symbol.get('inline')
                and all(native_virtual_value(value, runtime_types, owned_value_types, native_object_types,
                                             result=is_result, extended=True, equality_types=equality_types,
                                             native_array_types=native_array_types)
                        for value, is_result in values))


def object_native_virtual_call_overlap(symbol, methods, runtime_types=frozenset()):
    # Other ancestors are checked against the real native superclass chain at
    # registration time; do not infer ancestry from similar names in the IR.
    aliases = {'int32': 'int', 'uint32': 'uint', 'float': 'float32', 'double': 'float64',
               'unsigned char': 'uint8', 'signed char': 'int8', 'short': 'int16',
               'unsigned short': 'uint16', 'unsigned int': 'uint',
               'long long': 'int64', 'unsigned long long': 'uint64'}
    def mapped(value):
        name = aliases.get(base_type(value), base_type(value))
        return 'const ' + name if value.get('pointer') and const_object_handle_result(value) else name
    name = symbol['canonicalName'].rpartition('::')[2]
    for method in methods:
        owner = method.get('owner', '')
        if method.get('kind') != 'method' or owner not in {symbol['owner'], 'UObject'} \
                or method.get('name') != name or method.get('available') is False:
            continue
        declaration = re.sub(r'\b' + re.escape(owner) + r'::', '', method.get('declaration', '')).strip()
        params = []
        for parameter in symbol.get('parameters', []):
            type_ = re.escape(mapped(parameter['type']))
            # Existing owning-value or const-input registrations have the same
            # call contract; mutable references must never suppress a new call.
            if parameter['type'].get('pointer'):
                # Pointee const is part of the handle type, not top-level value cv.
                params.append(type_ + r'(?:\s+\w+)?')
            elif parameter['type'].get('reference') and not (lvalue_reference_parts(parameter['type']) or (0, 0, True))[2]:
                # An output reference (extended signatures) is suppressed by the same registered reference.
                params.append(type_ + r'\s*&(?:out|inout)(?:\s+\w+)?')
            else:
                params.append(r'(?:(?:const\s+)?' + type_ + r'|const\s+' + type_ + r'\s*&(?:in|inout)?)(?:\s+\w+)?')
        pattern = re.escape(mapped(symbol['returnType'])) + r'\s+' + re.escape(name) + r'\(\s*' \
            + r'\s*,\s*'.join(params) + r'\s*\)' + (r'\s*const' if symbol.get('constMethod') else '')
        if re.fullmatch(pattern, declaration):
            return True
    return False


def object_inline_value_query(symbol, runtime_types=frozenset()):
    """Three selected synchronous UObject getters; no implicit engine-wide enablement."""
    audit = OBJECT_INLINE_VALUE_QUERIES.get(symbol['canonicalName'])
    result = symbol['returnType']
    return bool(audit and symbol.get('access') == 'public'
                and symbol.get('declaringModule') == 'EnhancedInput'
                and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/' + audit[0]
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('ownerReflectionKind') == 'UCLASS' and symbol.get('owner') in runtime_types
                and symbol.get('constMethod') and symbol.get('inline')
                and not symbol.get('static') and not symbol.get('virtual') and not symbol.get('parameters')
                and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
                and not result.get('pointer') and not result.get('reference')
                and result.get('canonicalName') == audit[1]
                and (audit[1] == 'bool' or (audit[1] in runtime_types and symbol.get('returnDeclarationKind') == 'EnumDecl')))


def object_inline_value_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    declaration = symbol['returnType']['canonicalName'] + ' ' + name + '() const'
    return any(method.get('kind') == 'method' and method.get('owner') == symbol['owner']
               and method.get('name') == name and method.get('available') is not False
               and re.sub(r'\s+', '', method.get('declaration', '')) == re.sub(r'\s+', '', declaration)
               for method in methods)


def const_object_handle_result(value):
    """Pointee const, distinct from top-level const on a pointer or holder."""
    spelling = value.get('sourceSpelling') or value.get('canonicalName', '')
    match = re.fullmatch(r'const\s+([UA]\w*)\s*\*|TObjectPtr\s*<\s*const\s+([UA]\w*)\s*>', spelling.strip())
    if not match or value.get('reference'):
        return None
    return match.group(1) or match.group(2)


def const_object_handle_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    result = const_object_handle_result(symbol['returnType'])
    return bool(family(symbol) != 'operator' and result and result in runtime_types
                and symbol.get('owner') in runtime_types
                and symbol.get('owner') in value_owners and symbol.get('access') == 'public'
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and symbol.get('constMethod') and (symbol.get('inline') or symbol.get('exported'))
                and not symbol.get('static') and not symbol.get('virtual') and not symbol.get('parameters')
                and not symbol.get('templateDependent') and not symbol.get('templateInstantiated'))


def const_object_handle_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == symbol.get('owner')
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


def input_action_settings_handle_query(symbol, runtime_types=frozenset()):
    """One borrowed UObject handle; never expose the TObjectPtr field storage."""
    result = symbol['returnType']
    return (symbol['canonicalName'] == 'UInputAction::GetPlayerMappableKeySettings'
            and symbol['owner'] == 'UInputAction' and symbol.get('access') == 'public'
            and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/InputAction.h'
            and symbol.get('declaringModule') == 'EnhancedInput'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and symbol.get('inline')
            and not symbol['static'] and not symbol['virtual'] and not symbol['parameters']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and {'UInputAction', 'UPlayerMappableKeySettings'} <= runtime_types
            and result.get('reference') and not result.get('pointer')
            and re.sub(r'\s+', '', result.get('sourceSpelling', ''))
                == 'constTObjectPtr<UPlayerMappableKeySettings>&'
            and re.sub(r'\s+', '', result.get('canonicalName', ''))
                == 'constTObjectPtr<UPlayerMappableKeySettings>&')


def input_action_settings_handle_overlap(symbol, methods):
    return any(method.get('kind') == 'method' and method.get('owner') == 'UInputAction'
               and method.get('name') == 'GetPlayerMappableKeySettings' and method.get('available') is not False
               and re.search(r'\bGetPlayerMappableKeySettings\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


ACTION_INSTANCE_ARRAY_GETTERS = {'GetTriggers': 'UInputTrigger', 'GetModifiers': 'UInputModifier'}

def action_instance_array_copy_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Two object-reference snapshots; never expose TObjectPtr storage as raw pointers."""
    element = ACTION_INSTANCE_ARRAY_GETTERS.get(symbol['canonicalName'].rsplit('::', 1)[-1])
    result = symbol['returnType']
    return (element is not None and symbol.get('access') == 'public'
            and symbol['owner'] == 'FInputActionInstance'
            and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/InputAction.h'
            and symbol.get('declaringModule') == 'EnhancedInput'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and symbol.get('inline')
            and not symbol['static'] and not symbol['virtual'] and not symbol['parameters']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and {'FInputActionInstance', element} <= runtime_types
            and 'FInputActionInstance' in value_owners
            and result.get('reference') and not result.get('pointer')
            and re.sub(r'\s+', '', result.get('sourceSpelling', ''))
                == 'constTArray<TObjectPtr<' + element + '>>&')

def action_instance_array_copy_overlap(symbol, methods):
    # Return-only differences are not overloads, including borrowed TObjectPtr arrays.
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == 'FInputActionInstance'
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)

def owned_array_element(symbol):
    spelling = symbol.get('returnType', {}).get('canonicalName', '')
    match = re.fullmatch(r'(?:const\s+)?TArray<\s*([A-Za-z_]\w*(?:\s*\*)?)\s*>\s*(?:&)?', spelling.strip())
    return re.sub(r'\s+', '', match[1]) if match else ''


def registered_owned_value_copy_query(symbol, runtime_types=frozenset(), owned_value_types=frozenset()):
    """Copy a registered native const USTRUCT reference into an owning script value."""
    result = symbol.get('returnType', {})
    owner, value = symbol.get('owner', ''), base_type(result)
    return (symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
            and symbol.get('access') == 'public' and symbol.get('constMethod')
            and symbol.get('ownerDeclarationKind') == 'StructDecl'
            and symbol.get('ownerReflectionKind') == 'USTRUCT'
            and {owner, value} <= runtime_types and {owner, value} <= owned_value_types
            and not any(symbol.get(k) for k in ('static', 'virtual', 'templateDependent',
                       'templateInstantiated', 'deleted', 'generated', 'reflectionKind', 'variadic'))
            and not uht_glue_reason(symbol) and not symbol.get('parameters')
            and not symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator')
            and (symbol.get('inline') or symbol.get('exported'))
            and result.get('reference') and not result.get('pointer')
            and re.fullmatch(r'const\s+' + re.escape(value) + r'\s*&',
                             result.get('sourceSpelling') or result.get('canonicalName', '')) is not None)


def registered_owned_array_query(symbol, runtime_types=frozenset(), owned_value_types=frozenset()):
    """Copy a native const array reference, or an object-pointer array value."""
    element = owned_array_element(symbol)
    result = symbol.get('returnType', {})
    owner = symbol.get('owner', '')
    object_element = element.endswith('*') and element[:-1] in runtime_types
    value_element = element in (SCALARS - {'void'}) | ({'FString', 'FName'} & runtime_types) | owned_value_types
    if not (object_element or value_element):
        return False
    # Existing by-value signatures keep their original direct binding route.
    if not result.get('reference') and existing_script_type(result, runtime_types):
        return False
    return (symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
            and symbol.get('access') == 'public' and symbol.get('constMethod')
            and owner in runtime_types
            and (owner in owned_value_types or symbol.get('ownerDeclarationKind') == 'ClassDecl')
            and not any(symbol.get(k) for k in ('static', 'virtual', 'templateDependent',
                       'templateInstantiated', 'deleted', 'generated', 'reflectionKind', 'variadic'))
            and not symbol.get('parameters') and (symbol.get('inline') or symbol.get('exported'))
            and not result.get('pointer')
            and (not result.get('reference') or result.get('canonicalName', '').startswith('const ')))


def registered_owned_array_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(m.get('kind') == 'method' and m.get('owner') == symbol['owner']
               and m.get('name') == name and m.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$', m.get('declaration', ''))
               for m in methods)


MAPPING_ARRAY_GETTERS = frozenset({'GetMappings', 'GetMappingsForProfile'})


def mapping_array_copy_query(symbol, runtime_types=frozenset()):
    """Two public context snapshots; native references become owned TArray values."""
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    result = symbol['returnType']
    parameters = symbol.get('parameters', [])
    profile = name == 'GetMappingsForProfile'
    if profile:
        if len(parameters) != 1:
            return False
        value = parameters[0]['type']
        if (not value.get('reference') or value.get('pointer')
                or re.sub(r'\s+', '', value.get('sourceSpelling', '')) != 'constFString&'):
            return False
    elif parameters:
        return False
    return (name in MAPPING_ARRAY_GETTERS and symbol.get('access') == 'public'
            and symbol['owner'] == 'UInputMappingContext'
            and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/InputMappingContext.h'
            and symbol.get('declaringModule') == 'EnhancedInput'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and (symbol.get('exported') if profile else symbol.get('inline'))
            and not symbol['static'] and not symbol['virtual']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and {'UInputMappingContext', 'FEnhancedActionKeyMapping', 'FString'} <= runtime_types
            and result.get('reference') and not result.get('pointer')
            and re.sub(r'\s+', '', result.get('sourceSpelling', '')) == 'constTArray<FEnhancedActionKeyMapping>&')


def mapping_array_copy_overlap(symbol, methods):
    # Return-only differences cannot form another overload. An existing
    # borrowed native or adapted by-value return excludes registration.
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    parameter = (r'(?:const\s+)?FString\s*(?:&\s*(?:in\b)?)?(?:\s*[A-Za-z_]\w*)?'
                 if name == 'GetMappingsForProfile' else '')
    return any(method.get('kind') == 'method' and method.get('owner') == symbol['owner']
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*' + parameter + r'\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


SLATE_ICON_GETTERS = frozenset({'GetSmallStyleName', 'GetStyleName', 'GetStyleSetName'})


def slate_icon_copy_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """One AutoBind-owned plain value bootstrap; no unknown-owner blanket allowance."""
    result = symbol['returnType']
    return (symbol.get('access') == 'public' and symbol['owner'] == 'FSlateIcon'
            and symbol['canonicalName'].rsplit('::', 1)[-1] in SLATE_ICON_GETTERS
            and symbol.get('headerPath') == 'Engine/Source/Runtime/SlateCore/Public/Textures/SlateIcon.h'
            and symbol.get('declaringModule') == 'SlateCore'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and symbol.get('inline')
            and not symbol['static'] and not symbol['virtual'] and not symbol['parameters']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and 'FName' in runtime_types and 'FSlateIcon' in value_owners
            and result.get('reference') and not result.get('pointer')
            and re.sub(r'\s+', '', result.get('sourceSpelling', '')) == 'constFName&')


def slate_icon_copy_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == 'FSlateIcon'
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


MAPPING_VALUE_COPY_GETTERS = {
    'FEnhancedActionKeyMapping::GetDisplayName': ('FText', 'EnhancedActionKeyMapping.h'),
    'FEnhancedActionKeyMapping::GetDisplayCategory': ('FText', 'EnhancedActionKeyMapping.h'),
    'FPlayerKeyMapping::GetHardwareDeviceId': ('FHardwareDeviceIdentifier', 'UserSettings/EnhancedInputUserSettings.h'),
}


def mapping_value_copy_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Three exported owned-value snapshots; no reference escapes to script."""
    result, header = MAPPING_VALUE_COPY_GETTERS.get(symbol['canonicalName'], ('', ''))
    native_return = symbol['returnType']
    return (bool(result) and symbol.get('access') == 'public'
            and symbol.get('declaringModule') == 'EnhancedInput'
            and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/' + header
            and symbol['kind'] == 'method' and symbol['declarationKind'] == 'CXXMethod'
            and symbol.get('constMethod') and symbol.get('exported')
            and not any(symbol.get(flag) for flag in ('static', 'virtual', 'templateDependent', 'templateInstantiated'))
            and not symbol['parameters'] and symbol['owner'] in value_owners
            and {symbol['owner'], result} <= runtime_types
            and symbol['owner'] == symbol['canonicalName'].rpartition('::')[0]
            and native_return.get('reference') and not native_return.get('pointer')
            and all(re.sub(r'\s+', '', native_return.get(key, '')) == 'const' + result + '&'
                    for key in ('sourceSpelling', 'canonicalName')))


def mapping_value_copy_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == symbol['owner']
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


PLAYER_MAPPING_GETTERS = {'GetCurrentKey': 'FKey', 'GetDefaultKey': 'FKey',
                          'GetDisplayName': 'FText', 'GetDisplayCategory': 'FText'}


def player_mapping_copy_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Four exported EnhancedInput getters; copy native key/text, never borrow."""
    result = PLAYER_MAPPING_GETTERS.get(symbol['canonicalName'].rsplit('::', 1)[-1])
    native_return = symbol['returnType']
    return (result is not None and symbol.get('access') == 'public'
            and symbol['owner'] == 'FPlayerKeyMapping'
            and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/UserSettings/EnhancedInputUserSettings.h'
            and symbol.get('declaringModule') == 'EnhancedInput'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and symbol.get('exported')
            and not symbol['static'] and not symbol['virtual'] and not symbol['parameters']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and {'FPlayerKeyMapping', result} <= runtime_types and 'FPlayerKeyMapping' in value_owners
            and native_return.get('reference') and not native_return.get('pointer')
            and re.sub(r'\s+', '', native_return.get('sourceSpelling', '')) == 'const' + result + '&')


def player_mapping_copy_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == 'FPlayerKeyMapping'
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


MOTION_VECTOR_GETTERS = frozenset({'GetTilt', 'GetRotationRate', 'GetGravity', 'GetAcceleration'})

# Two adapters to existing Runtime value aliases, never observed instantiations.
CENTER_EXTENTS_ALIAS_ADAPTERS = {
    'UE::Math::TBox2::GetCenterAndExtents': ('FBox2D', 'FVector2D', 'double', 'Box2D', 'TVector2'),
    'UE::Math::TIntRect::GetCenterAndExtents': ('FIntRect', 'FIntPoint', 'int', 'IntRect', 'TIntPoint'),
}
CENTER_EXTENTS_ALIAS_SUPPORT_HEADER = 'Engine/Source/Runtime/Core/Public/Math/MathFwd.h'


def alias_adapter_supporting_headers(headers):
    """Collect the declaration evidence required by the audited alias adapters."""
    owners = {('Core', 'Engine/Source/Runtime/Core/Public/Math/' + adapter[3] + '.h')
              for adapter in CENTER_EXTENTS_ALIAS_ADAPTERS.values()}
    return {('Core', CENTER_EXTENTS_ALIAS_SUPPORT_HEADER)} if owners & set(headers) else set()


def definition_supporting_headers(engine_root, required_types, headers, reflected_only=False, jobs=None, project_root=None):
    """Find declaration candidates only in the verified observed include closure.

    Text narrows the work list; the collector must still observe a real complete
    definition before a candidate can become supporting type evidence.
    """
    required = {name for name in required_types if re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', name)}
    observed = {}
    for header in headers:
        if header.get('status') != 'collected':
            continue
        included = set(header.get('includedHeaders', [])) | {header['header']}
        for path, value in header.get('includedHeadersSha256', {}).items():
            if path not in included:
                continue
            if path in observed and observed[path] != value:
                raise ValueError('conflicting observed definition header digest: ' + path)
            observed[path] = value
    owners = project_selection.HeaderOwners(project_root or pathlib.Path(engine_root), engine_root, read)
    def inspect(item):
        header, expected = item
        owner = owners.owner(header)
        if owner is None or owner['visibility'] != 'public':
            return None
        if owner['headerSha256'] != expected:
            raise ValueError('observed definition header changed: ' + header)
        text = project_selection.source_path(engine_root, project_root, header).read_text(encoding='utf-8-sig')
        text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
        prefix = r'\b(?:USTRUCT|UCLASS|UENUM)\s*\([^;{}]*\)\s*' if reflected_only else ''
        declarations = set(re.findall(
            prefix + r'\b(?:class|struct|enum(?:\s+class)?)\s+(?:(?:alignas\([^)]*\)|\[\[[^]]*\]\]|[A-Za-z_]\w*)\s+)*?'
            r'([A-Za-z_]\w*)\b\s*(?:final\s*)?(?::[^;{}]*)?\{', text))
        if not reflected_only:
            declarations.update(re.findall(r'^\s*#\s*define\s+[A-Za-z_]\w*\s+([A-Za-z_]\w*)[ \t]*$', text, re.M))
        matches = [name for name in sorted(required) if name.rsplit('::', 1)[-1] in declarations]
        return ({'module': owner['module'], 'header': header, 'types': matches,
                 'reason': 'complete-type-definition-candidate'} if matches else None)
    # Each header is independent; ordered map preserves serial output ordering.
    with concurrent.futures.ThreadPoolExecutor(max_workers=launcher.collection_jobs(jobs)) as pool:
        return [item for item in pool.map(inspect, sorted(observed.items())) if item]


def referenced_type_names(ir):
    references = set()
    for symbol in ir.get('symbols', []):
        values = [symbol.get('returnType', {}), *[p.get('type', {}) for p in symbol.get('parameters', [])]]
        for value in values:
            for spelling in ('canonicalName', 'sourceSpelling'):
                references.update(re.findall(r'\b[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', value.get(spelling, '')))
    return references


def collect_referenced_types(args):
    """Collect only missing reflected definitions from observed dependency headers."""
    ir = read(args.ir)
    definitions = {s['canonicalName'] for s in ir.get('symbols', [])
                   if s.get('kind') == 'type' and s.get('definition')}
    references = referenced_type_names(ir) - set(getattr(args, 'exclude_types', ()))
    started = time.perf_counter()
    output = pathlib.Path(args.output)
    root = pathlib.Path(args.engine_root)
    project_root = getattr(args, 'project_root', None)
    observed = {p: sha for h in ir.get('headers', []) if h.get('status') == 'collected'
                for p, sha in h.get('includedHeadersSha256', {}).items()}
    contexts = {}
    for module in (sorted({h['module'] for h in ir.get('headers', []) if h.get('status') == 'collected'})
                   if getattr(args, 'cache_dir', None) else ()):
        selector = command_for(args.compile_commands, module, ir['target'])
        arguments, _, directory, record = launcher._load_command(args.compile_commands, selector)
        consumer = str(pathlib.Path(selector).parent.parent.parent).replace('\\', '/')
        forced = [launcher._path_for(arguments[i + 1], directory) for i, item in enumerate(arguments[:-1])
                  if item in {'-include', '/FI'}]
        contexts[module] = dict(command=record.replace(consumer, '<consumer>'),
                               forced=[launcher.digest_file(path) for path in forced])
    cache = None
    if getattr(args, 'cache_dir', None):
        key = hashlib.sha256(json.dumps(dict(engine=launcher.digest_file(root / 'Engine/Build/Build.version'),
            engineRoot=hashlib.sha256(str(root).encode()).hexdigest(), profile=args.engine_profile,
            helper=launcher.digest_file(args.helper), collector=launcher.digest_file(pathlib.Path(__file__)),
            toolVersion=args.tool_version, target=ir.get('target'), contexts=contexts,
            references=sorted(references - definitions), headers=observed), sort_keys=True).encode()).hexdigest()
        cache = pathlib.Path(args.cache_dir) / key / 'module-ir.json'
        if cache.is_file():
            cached = read(cache)
            checked = {}
            def current_digest(path):
                if path not in checked:
                    checked[path] = launcher.digest_file(project_selection.source_path(root, project_root, path)) if project_selection.source_path(root, project_root, path).is_file() else None
                return checked[path]
            if (not any(h.get('skipReasonCode') == 'header-parse-timeout' for h in cached['headers'])
                    and all(current_digest(p) == sha for h in cached['headers']
                            for p, sha in h.get('includedHeadersSha256', {}).items())):
                output.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(cache, output)
                print('Referenced type evidence cache hit: %.2fs' % (time.perf_counter() - started), flush=True)
                return 0
    candidates = definition_supporting_headers(root, references - definitions, ir.get('headers', []), reflected_only=True, project_root=project_root)
    located = time.perf_counter()
    print('Referenced type lookup: %.2fs' % (located - started), flush=True)

    args.jobs = launcher.collection_jobs(getattr(args, 'jobs', None))
    session = launcher.CollectionSession()

    def one(candidate):
        started = time.perf_counter()
        header = candidate['header']
        context = next(h['module'] for h in ir['headers'] if h.get('status') == 'collected'
                       and header in h.get('includedHeaders', []))
        token = hashlib.sha256(header.encode()).hexdigest()[:20]
        destination = output.parent / 'headers' / (token + '.json')
        selector = command_for(args.compile_commands, context, ir['target'])
        command = [sys.executable, str(HERE / 'launcher.py'), '--compile-commands', str(args.compile_commands),
            '--tu-selector', selector, '--header', str(project_selection.source_path(root, project_root, header)), '--header-root', str(root),
            '--module', context, '--declaring-module', candidate['module'], '--engine-profile', args.engine_profile,
            '--target', ir['target'], '--platform', 'Win64', '--config', 'Development',
            '--engine-provenance', args.engine_profile, '--ubt-provenance', 'GenerateClangDatabase-consumer-v1',
            '--tool-version', args.tool_version, '--helper', str(args.helper), '--output', str(destination),
            '--timeout', '120', '--reflected-types-only']
        destination.parent.mkdir(parents=True, exist_ok=True)
        if project_root is not None:
            command += ['--project-root', str(project_root)]
        try:
            result = session.run(command)
        except subprocess.TimeoutExpired:
            result = subprocess.CompletedProcess(command, 124, '', 'header-parse-timeout')
        if result.returncode:
            failure_path = destination.with_suffix('.failure.json')
            reason, _ = classify_header_failure(read(failure_path) if failure_path.is_file() else {}, result.returncode)
            diagnostic = result.stderr[-2000:]
            timed_out = result.returncode == 124 or header_skip_reason_code(diagnostic) == 'header-parse-timeout'
            if timed_out:
                reason = 'header-parse-timeout'
            for path, replacement in ((root, '<engine>'), (output.parent, '<output>'), (HERE, '<tool>')):
                diagnostic = diagnostic.replace(str(path), replacement).replace(str(path).replace('\\', '/'), replacement)
            if reason == 'collector-contract':
                raise ValueError('referenced type collection contract failed: ' + header + ': ' + diagnostic)
            return dict(module=candidate['module'], header=header, status='skipped',
                reason='referenced-type-definition-unavailable', diagnostic=diagnostic,
                **(dict(skipReasonCode=reason, failureReason=reason, recordedHeaderFailure=True,
                        elapsedSeconds=round(time.perf_counter() - started, 3)) if timed_out else {})), []
        document = read(destination)
        symbols = [s for s in document['symbols'] if s.get('kind') == 'type' and s.get('definition')
                   and s['canonicalName'] in candidate['types']
                   and s.get('reflectionKind') in {'USTRUCT', 'UENUM', 'UCLASS'}]
        record = dict(module=candidate['module'], header=header, status='collected', contract=document['contract'],
            **{key: document[key] for key in ('includedHeaders', 'includedHeadersSha256', 'publicIncludeChains') if key in document})
        return record, symbols

    print('Referenced type candidates: %d headers' % len(candidates), flush=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as executor:
        results = []
        for result in executor.map(one, candidates):
            results.append(result)
            if len(results) % 25 == 0:
                print('Referenced type headers: %d/%d' % (len(results), len(candidates)), flush=True)
    write(output, dict(schemaVersion=1, complete=True, engineProfile=ir.get('engineProfile'), target=ir.get('target'),
        compileDatabaseSha256=ir.get('compileDatabaseSha256'), modules=[],
        headerScope='referenced reflected type definitions only; no binding census',
        headers=[record for record, _ in results], symbols=[s for _, symbols in results for s in symbols]))
    if cache is not None:
        cache.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(output, cache)
    print('Referenced type parse and IR: %.2fs' % (time.perf_counter() - located), flush=True)
    print('Referenced type evidence: %d headers, %d definitions' % (len(results), sum(len(s) for _, s in results)), flush=True)
    return 0


def center_extents_alias_adapter(symbol, symbols, runtime_types=frozenset()):
    audit = CENTER_EXTENTS_ALIAS_ADAPTERS.get(symbol['canonicalName'])
    if audit is None:
        return False
    owner, output, scalar, header, point = audit
    aliases = {s['canonicalName']: s['returnType']['canonicalName'] for s in symbols
               if s.get('kind') == 'type' and s.get('definition')
               and s.get('declarationKind') in {'TypedefDecl', 'TypeAliasDecl'}
               and s.get('headerPath') == CENTER_EXTENTS_ALIAS_SUPPORT_HEADER}
    parameters = symbol['parameters']
    return (symbol.get('access') == 'public' and symbol.get('declaringModule') == 'Core'
            and symbol.get('headerPath') == 'Engine/Source/Runtime/Core/Public/Math/' + header + '.h'
            and symbol['owner'] == symbol['canonicalName'].rpartition('::')[0]
            and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
            and symbol.get('inline') and symbol.get('constMethod') and symbol.get('templateDependent')
            and not any(symbol.get(flag) for flag in ('static', 'virtual', 'templateInstantiated', 'generated', 'deleted', 'variadic'))
            and symbol['returnType']['canonicalName'] == 'void'
            and not symbol['returnType'].get('pointer') and not symbol['returnType'].get('reference')
            and {owner, output} <= runtime_types
            and aliases.get(owner) == symbol['owner'] + '<' + scalar + '>'
            and aliases.get(output) == 'UE::Math::' + point + '<' + scalar + '>'
            and len(parameters) == 2 and all(p['type'].get('reference')
                and not p['type'].get('pointer') and not p['type'].get('const')
                and p['type']['canonicalName'] == point + '<type-parameter-0-0> &'
                for p in parameters))


def motion_vector_copy_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Four owned member vectors; script receives an independent native copy."""
    result = symbol['returnType']
    spelling = re.sub(r'\s+', '', result.get('sourceSpelling', ''))
    return (symbol.get('access') == 'public' and symbol['owner'] == 'FMotionEvent'
            and symbol['canonicalName'].rsplit('::', 1)[-1] in MOTION_VECTOR_GETTERS
            and symbol.get('headerPath') == 'Engine/Source/Runtime/SlateCore/Public/Input/Events.h'
            and symbol.get('declaringModule') == 'SlateCore'
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and symbol.get('inline')
            and not symbol['static'] and not symbol['virtual'] and not symbol['parameters']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and {'FMotionEvent', 'FVector'} <= runtime_types and 'FMotionEvent' in value_owners
            and result.get('reference') and not result.get('pointer')
            and spelling == 'constFVector&')


def motion_vector_copy_overlap(symbol, methods):
    # Return-only differences cannot form a distinct callable overload.
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    return any(method.get('kind') == 'method' and method.get('owner') == 'FMotionEvent'
               and method.get('name') == name and method.get('available') is not False
               and re.search(r'\b' + re.escape(name) + r'\(\s*\)\s*const\s*$',
                             method.get('declaration', '')) for method in methods)


def value_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Native value owners already have Runtime lifecycle/equality mappings.

    No parameters, borrowed returns, callback, allocation ownership or script
    subtype is inferred. A compiled wrapper supplies inline link proof.
    """
    result = symbol['returnType']
    return (symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol.get('constMethod') and not symbol['static'] and not symbol['virtual']
            and not symbol['parameters'] and symbol['owner'] in runtime_types
            and symbol['owner'] in value_owners
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and not result.get('pointer') and not result.get('reference')
            and '<' not in symbol['owner'] and '<' not in result['canonicalName']
            and base_type(result) in (SCALARS | runtime_types) - {'void'}
            and not symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator')
            and (symbol['inline'] or symbol['exported']))


def scalar_argument_value_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Extend inline value queries with one or two primitive arguments by value.

    Exported non-inline methods already use emit-direct. No argument address is
    borrowed; the emitted consumer still has to compile/link each inline body.
    Constness does not establish safe application state for behavior fixtures.
    """
    parameters = symbol.get('parameters', [])
    return (1 <= len(parameters) <= 2 and symbol['inline']
            and value_query(dict(symbol, parameters=[]), runtime_types, value_owners)
            and all(not parameter['type'].get('pointer') and not parameter['type'].get('reference')
                    and '&' not in (parameter['type'].get('sourceSpelling') or parameter['type']['canonicalName'])
                    and '*' not in (parameter['type'].get('sourceSpelling') or parameter['type']['canonicalName'])
                    and base_type(parameter['type']) in SCALARS - {'void'}
                    for parameter in parameters))


def mutable_value_void_method(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Mutate an existing native value receiver without new ABI or ownership.

    Only inline, zero-argument void methods are admitted. Existing Runtime
    construction/copy/destruction remains responsible for the receiver; safe
    application state for behavior calls still needs an explicit native recipe.
    """
    result = symbol['returnType']
    return (symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and not symbol.get('constMethod') and not symbol['static'] and not symbol['virtual']
            and symbol['inline'] and not symbol['parameters']
            and symbol['owner'] in runtime_types and symbol['owner'] in value_owners
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and '<' not in symbol['owner']
            and result['canonicalName'] == 'void' and not result.get('pointer') and not result.get('reference')
            and not symbol['canonicalName'].rsplit('::', 1)[-1].startswith('operator'))


def scalar_argument_mutable_value_void_method(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Extend inline void mutations with exactly one primitive argument by value."""
    parameters = symbol.get('parameters', [])
    return (len(parameters) == 1
            and mutable_value_void_method(dict(symbol, parameters=[]), runtime_types, value_owners)
            and all(not parameter['type'].get('pointer') and not parameter['type'].get('reference')
                    and '&' not in (parameter['type'].get('sourceSpelling') or parameter['type']['canonicalName'])
                    and '*' not in (parameter['type'].get('sourceSpelling') or parameter['type']['canonicalName'])
                    and base_type(parameter['type']) in SCALARS - {'void'}
                    for parameter in parameters))


# Audited existing AS enum mappings, declared with an explicit int underlying
# type in PhysicsCore/Public/Chaos/ChaosEngineInterface.h (113 and 186).
# Generated consumers assert the native underlying type again at compile time.
INT_ENUM_VALUE_ARGUMENTS = frozenset({'EAngularConstraintMotion', 'ELinearConstraintMotion'})


def enum_argument_mutable_value_void_method(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Existing int enum by value, optionally followed by one primitive scalar."""
    parameters = symbol.get('parameters', [])
    return (1 <= len(parameters) <= 2
            and mutable_value_void_method(dict(symbol, parameters=[]), runtime_types, value_owners)
            and base_type(parameters[0]['type']) in INT_ENUM_VALUE_ARGUMENTS & runtime_types
            and all(not p['type'].get('pointer') and not p['type'].get('reference')
                    and not any(mark in (p['type'].get('sourceSpelling') or p['type']['canonicalName'])
                                for mark in ('&', '*', '<', '::')) for p in parameters)
            and all(base_type(p['type']) in SCALARS - {'void'} for p in parameters[1:]))


# These ten bodies and their value-math callees are audited in ScaleBinding.md.
BUILTIN_ATTRIBUTE_OWNERS = frozenset('F' + name + 'AnimationAttribute'
                                  for name in ('Float', 'Integer', 'Vector', 'Quaternion', 'Transform'))


CONSTRAINT_SOFT_LIMIT_SETTERS = frozenset({'SetSoftLinearLimitParams', 'SetSoftSwingLimitParams',
                                          'SetSoftTwistLimitParams'})


def constraint_soft_limit_mutation(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Three audited inline setters, using only five existing by-value scalar ABIs."""
    return (symbol['owner'] == 'FConstraintInstance' and symbol['declaringModule'] == 'Engine'
            and symbol['canonicalName'].rsplit('::', 1)[-1] in CONSTRAINT_SOFT_LIMIT_SETTERS
            and symbol.get('headerPath') == 'Engine/Source/Runtime/Engine/Classes/PhysicsEngine/ConstraintInstance.h'
            and mutable_value_void_method(dict(symbol, parameters=[]), runtime_types, value_owners)
            and [p['type'].get('canonicalName') for p in symbol['parameters']] == ['bool'] + ['float'] * 4
            and all(not p['type'].get('reference') and not p['type'].get('pointer')
                    and p['type'].get('sourceSpelling', p['type']['canonicalName']) == p['type']['canonicalName']
                    for p in symbol['parameters']))


def constraint_soft_limit_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    for method in methods:
        if (method.get('available') is False or method.get('owner') != 'FConstraintInstance'
                or method.get('name') != name or method.get('kind') != 'method'):
            continue
        declaration = method.get('declaration', '')
        match = re.search(r'\((.*)\)', declaration)
        if match:
            arguments = [p.strip().split('=')[0].strip() for p in match[1].split(',')]
            if (len(arguments) == 5 and re.fullmatch(r'bool(?:\s+\w+)?', arguments[0])
                    and all(re.fullmatch(r'float(?:32)?(?:\s+\w+)?', p) for p in arguments[1:])):
                return True
    return False


def constraint_two_scalar_mutation(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Three audited detached setters; no general multi-input admission."""
    return (symbol['owner'] == 'FConstraintInstance'
            and symbol['canonicalName'].rsplit('::', 1)[-1] in {
                'SetLinearBreakable', 'SetAngularBreakable', 'SetAngularPlasticity'}
            and symbol.get('headerPath') == 'Engine/Source/Runtime/Engine/Classes/PhysicsEngine/ConstraintInstance.h'
            and mutable_value_void_method(dict(symbol, parameters=[]), runtime_types, value_owners)
            and [p['type'].get('canonicalName') for p in symbol['parameters']] == ['bool', 'float']
            and all(not p['type'].get('reference') and not p['type'].get('pointer')
                    and p['type'].get('sourceSpelling', p['type']['canonicalName']) == p['type']['canonicalName']
                    for p in symbol['parameters']))
def fname_value_method(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """One existing FName value input; inline mutation or primitive const query."""
    parameters = symbol.get('parameters', [])
    if len(parameters) != 1 or 'FName' not in runtime_types or not symbol['inline']:
        return False
    argument = parameters[0]['type']
    if (base_type(argument) != 'FName' or argument.get('reference') or argument.get('pointer')
            or any(mark in (argument.get('sourceSpelling') or argument['canonicalName']) for mark in ('&', '*', '<'))):
        return False
    receiver = dict(symbol, parameters=[])
    return (mutable_value_void_method(receiver, runtime_types, value_owners)
            or (value_query(receiver, runtime_types, value_owners)
                and base_type(symbol['returnType']) in SCALARS - {'void'}))


MAPPING_CONST_REF_MUTATORS = {
    'SetCurrentKey': 'FKey',
    'SetHardwareDeviceId': 'FHardwareDeviceIdentifier',
    'UpdateDefaultKeyFromActionKeyMapping': 'FEnhancedActionKeyMapping',
    'UpdateMetadataFromActionKeyMapping': 'FEnhancedActionKeyMapping',
}


def mapping_const_ref_mutation(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Four audited synchronous copies; the input borrow ends with the native call."""
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    argument = MAPPING_CONST_REF_MUTATORS.get(name)
    parameters = symbol.get('parameters', [])
    result = symbol['returnType']
    return bool(argument and symbol['canonicalName'] == 'FPlayerKeyMapping::' + name
                and symbol.get('owner') == 'FPlayerKeyMapping'
                and symbol.get('access') == 'public' and symbol.get('declaringModule') == 'EnhancedInput'
                and symbol.get('headerPath') == 'Engine/Plugins/EnhancedInput/Source/EnhancedInput/Public/UserSettings/EnhancedInputUserSettings.h'
                and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
                and not symbol.get('constMethod') and not symbol.get('static') and not symbol.get('virtual')
                and (symbol.get('inline') or symbol.get('exported'))
                and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
                and symbol['owner'] in runtime_types and symbol['owner'] in value_owners
                and argument in runtime_types
                and result.get('canonicalName') == 'void' and not result.get('pointer') and not result.get('reference')
                and len(parameters) == 1 and parameters[0]['type'].get('reference')
                and not parameters[0]['type'].get('pointer')
                and parameters[0]['type'].get('canonicalName') == 'const ' + argument + ' &'
                and parameters[0]['type'].get('sourceSpelling') == 'const ' + argument + ' &')


def mapping_const_ref_overlap(symbol, methods):
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    argument = MAPPING_CONST_REF_MUTATORS[name]
    parameter = r'(?:' + argument + r'|const\s+' + argument + r'\s*&in)(?:\s+\w+)?'
    return any(method.get('available') is not False and method.get('kind') == 'method'
               and method.get('owner') == symbol['owner'] and method.get('name') == name
               and re.fullmatch(r'void\s+(?:FPlayerKeyMapping::)?' + name + r'\(\s*' + parameter + r'\s*\)',
                                method.get('declaration', '')) for method in methods)


def builtin_attribute_mutation(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    parameters = symbol.get('parameters', [])
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    owner = symbol['owner']
    count = {'MakeAdditive': 1, 'Interpolate': 2}.get(name)
    if (owner not in BUILTIN_ATTRIBUTE_OWNERS or count != len(parameters)
            or symbol.get('headerPath') != 'Engine/Source/Runtime/Engine/Classes/Animation/BuiltInAttributeTypes.h'
            or not mutable_value_void_method(dict(symbol, parameters=[]), runtime_types, value_owners)):
        return False
    borrowed = parameters[0]['type']
    return (borrowed.get('reference') and not borrowed.get('pointer')
            and borrowed.get('sourceSpelling') == 'const ' + owner + ' &'
            and borrowed['canonicalName'] == 'const ' + owner + ' &'
            and all(p['type'].get('canonicalName') == 'float'
                    and not p['type'].get('reference') and not p['type'].get('pointer')
                    and p['type'].get('sourceSpelling', 'float') == 'float' for p in parameters[1:]))


def builtin_attribute_overlap(symbol, methods):
    """Value and const-in inputs are callable; out/inout are not input borrows."""
    owner, _, name = symbol['canonicalName'].rpartition('::')
    for method in methods:
        if (method.get('available') is False or method.get('owner') != owner
                or method.get('name') != name or method.get('kind') != 'method'):
            continue
        declaration = method.get('declaration', '')
        match = re.fullmatch(r'void\s+(?:' + re.escape(owner) + r'::)?' + name + r'\((.*)\)', declaration)
        if not match:
            continue
        parameters = [re.sub(r'\s+\w+$', '', p.strip()) for p in match[1].split(',')]
        # The optional argument name is removed only after the complete type.
        raw = [p.strip() for p in match[1].split(',')]
        parameters = [p if p in (owner, 'const ' + owner + '&in', 'const ' + owner + ' &in', 'float', 'float32')
                      else q for p, q in zip(raw, parameters)]
        if (len(parameters) == len(symbol['parameters'])
                and parameters[0] in (owner, 'const ' + owner + '&in', 'const ' + owner + ' &in')
                and all(p in ('float', 'float32') for p in parameters[1:])):
            return True
    return False


def mutable_value_result_method(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Inline mutable receiver, existing value result and at most two by-value scalars."""
    result = symbol['returnType']
    parameters = symbol.get('parameters', [])
    return (len(parameters) <= 2
            and mutable_value_void_method(dict(symbol, parameters=[], returnType={'canonicalName': 'void'}),
                                          runtime_types, value_owners)
            and not result.get('pointer') and not result.get('reference')
            and not any(mark in (result.get('sourceSpelling') or result['canonicalName']) for mark in ('&', '*', '<'))
            and base_type(result) in (SCALARS | runtime_types) - {'void'}
            and all(not parameter['type'].get('pointer') and not parameter['type'].get('reference')
                    and '&' not in (parameter['type'].get('sourceSpelling') or parameter['type']['canonicalName'])
                    and '*' not in (parameter['type'].get('sourceSpelling') or parameter['type']['canonicalName'])
                    and base_type(parameter['type']) in SCALARS - {'void'}
                    for parameter in parameters))


# Audited Stock UE geometry queries; header basename and exact primitive result.
# Body/callee evidence is recorded in ScaleBinding.md, not inferred from const.
MATH_INPUT_QUERIES = {
    'FKBoxElem::GetScaledVolume': ('BoxElem.h', 'double'),
    'FKSphereElem::GetScaledVolume': ('SphereElem.h', 'double'),
    'FKSphylElem::GetScaledVolume': ('SphylElem.h', 'double'),
    'FKSphylElem::GetScaledRadius': ('SphylElem.h', 'float'),
    'FKSphylElem::GetScaledCylinderLength': ('SphylElem.h', 'float'),
    'FKSphylElem::GetScaledHalfLength': ('SphylElem.h', 'float'),
    'FKTaperedCapsuleElem::GetScaledCylinderLength': ('TaperedCapsuleElem.h', 'float'),
    'FKTaperedCapsuleElem::GetScaledHalfLength': ('TaperedCapsuleElem.h', 'float'),
}


def math_input_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Audited bodies read components, use local values and call only math queries.

    This finite list uses Runtime's existing FVector borrow ABI. Other methods
    on the same owners, including mutable/out overloads, gain no borrow policy.
    """
    audit = MATH_INPUT_QUERIES.get(symbol['canonicalName'])
    if audit is None:
        return False
    owner = symbol['canonicalName'].rpartition('::')[0]
    parameters = symbol.get('parameters', [])
    result = symbol['returnType']
    return (symbol.get('headerPath') == 'Engine/Source/Runtime/Engine/Classes/PhysicsEngine/' + audit[0]
            and symbol['declarationKind'] == 'CXXMethod' and symbol['kind'] == 'method'
            and symbol['owner'] == owner and owner in runtime_types
            and owner in value_owners and 'FVector' in runtime_types
            and symbol.get('constMethod') and not symbol['static'] and not symbol['virtual']
            and not symbol.get('templateDependent') and not symbol.get('templateInstantiated')
            and (symbol['inline'] or symbol['exported']) and result['canonicalName'] == audit[1]
            and not result.get('pointer') and not result.get('reference')
            and len(parameters) == 1 and parameters[0]['type'].get('reference')
            and not parameters[0]['type'].get('pointer')
            and parameters[0]['type'].get('sourceSpelling') == 'const FVector &'
            and parameters[0]['type']['canonicalName'] == 'const UE::Math::TVector<double> &')


def gas_endtime_duration_output_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """One audited query with synchronous seed-preserving native float references."""
    parameters = symbol.get('parameters', [])
    return bool(symbol.get('canonicalName') == 'UAbilitySystemComponent::GetActiveEffectsEndTimeAndDuration'
                and symbol.get('owner') == 'UAbilitySystemComponent'
                and symbol.get('headerPath') == 'Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/AbilitySystemComponent.h'
                and symbol.get('exported') and not symbol.get('inline')
                and 'FGameplayEffectQuery' in value_owners
                and len(parameters) == 3
                and all(p['type'].get('reference') and not p['type'].get('pointer')
                        and p['type'].get('canonicalName') == 'float &'
                        and p['type'].get('sourceSpelling') == 'float &' for p in parameters[1:])
                and symbol.get('returnType', {}).get('canonicalName') == 'bool'
                and gas_object_value_scalar_query(dict(symbol, parameters=parameters[:1]), runtime_types)
                and parameters[0]['type'].get('reference')
                and gas_query_input_type(dict(symbol, parameters=parameters[:1])) == 'FGameplayEffectQuery')


def gas_spec_duration_output_query(symbol, runtime_types=frozenset(), value_owners=frozenset()):
    """Two audited synchronous native float writes, including failure writes."""
    parameters = symbol.get('parameters', [])
    result = symbol['returnType']
    return (symbol['canonicalName'] in {
                'FGameplayEffectSpec::AttemptCalculateDurationFromDef',
                'FGameplayEffectSpec::AttemptCalculateMaxDurationFromDef'}
            and symbol.get('headerPath') == 'Engine/Plugins/Runtime/GameplayAbilities/Source/GameplayAbilities/Public/GameplayEffect.h'
            and symbol.get('declaringModule') == 'GameplayAbilities'
            and symbol.get('owner') == 'FGameplayEffectSpec'
            and 'FGameplayEffectSpec' in runtime_types and 'FGameplayEffectSpec' in value_owners
            and symbol.get('kind') == 'method' and symbol.get('declarationKind') == 'CXXMethod'
            and symbol.get('access') == 'public' and symbol.get('exported')
            and symbol.get('constMethod') and not symbol.get('static') and not symbol.get('virtual')
            and not any(symbol.get(key) for key in ('generated', 'deleted', 'reflectionKind',
                        'templateDependent', 'templateInstantiated', 'variadic'))
            and result['canonicalName'] == 'bool' and not result.get('reference') and not result.get('pointer')
            and len(parameters) == 1 and parameters[0]['type'].get('reference')
            and not parameters[0]['type'].get('pointer')
            and parameters[0]['type']['canonicalName'] == 'float &'
            and parameters[0]['type'].get('sourceSpelling') == 'float &')

def first_blocker(symbol, disposition, reason, runtime_types=frozenset()):
    """One blocker per declaration; signature blockers precede inline link proof.

    This is an implementation priority, not a safety approval. In particular,
    neither const references nor raw pointers imply a proven lifetime policy.
    """
    if reason == 'owned-value-lifecycle-evidence-required':
        return reason
    if disposition in {'direct', 'reflected', 'excluded'}:
        return None
    if symbol.get('generated') or symbol.get('deleted') or symbol['access'] != 'public':
        return reason
    if symbol.get('templateDependent') or symbol.get('templateInstantiated') or symbol.get('variadic'):
        return reason
    kind = family(symbol)
    if kind in {'constructor', 'destructor', 'operator', 'field', 'static-field', 'enum-value'} or symbol['kind'] == 'type':
        return reason
    types = [symbol['returnType']] + [p['type'] for p in symbol['parameters']]
    if any('&&' in t['canonicalName'] for t in types):
        return 'move-or-forwarding-reference'
    if symbol['returnType'].get('pointer') or symbol['returnType'].get('reference'):
        return 'return-ownership-policy-required'
    if any(t.get('pointer') for t in types):
        return 'pointer-lifetime-policy-required'
    # libclang's const qualification on a reference itself is false. Inspect
    # the referred-to canonical spelling, not just the top-level const bit.
    def const_input(value):
        referred = value['canonicalName'].rstrip('& ').strip()
        return bool(value.get('const') or referred.startswith('const ') or referred.endswith(' const'))
    if any(p['type'].get('reference') and not const_input(p['type']) for p in symbol['parameters']):
        return 'mutable-reference-transaction-required'
    if any(not weak_object_pointer_shape_supported(t, runtime_types) for t in types):
        return 'weak-object-pointer-type-registration-required'
    spellings = ' '.join(t['canonicalName'] for t in types)
    for tokens, blocker in [
        (('TArray<', 'TMap<', 'TSet<'), 'container-conversion-required'),
        (('TSharedPtr<', 'TSharedRef<', 'TWeakPtr<', 'TUniquePtr<', 'TObjectPtr<'), 'smart-pointer-lifecycle-required'),
        (('Delegate', 'TFunction<', 'TFunctionRef<'), 'delegate-or-callback-lifecycle-required'),
    ]:
        if any(token in spellings for token in tokens):
            return blocker
    if any(p['type'].get('reference') for p in symbol['parameters']) and any(
            'TWeakObjectPtr<' in (t.get('sourceSpelling') or t.get('canonicalName', '')) for t in types):
        return 'const-reference-call-scope-proof-required'
    if '<' in spellings:
        return 'template-type-adapter-required'
    if any(p['type'].get('reference') for p in symbol['parameters']):
        return 'const-reference-call-scope-proof-required'
    if any(base_type(t) not in (SCALARS | runtime_types) for t in types):
        return 'enum-or-struct-type-registration-required'
    if not symbol['exported'] and not symbol['inline'] and not symbol['virtual']:
        return 'abi-not-exported'
    if symbol['kind'] == 'method' and not symbol['static']:
        return 'virtual-owner-lifetime-required' if symbol['virtual'] else 'owner-type-registration-required'
    return reason


def configured_module_names():
    parser = configparser.ConfigParser(strict=False)
    parser.read(HERE.parents[1] / 'Config/DefaultAngelscriptAutoBind.ini', encoding='utf-8-sig')
    return {section.removeprefix('AngelscriptAutoBind.') for section in parser.sections()
            if section.startswith('AngelscriptAutoBind.') and parser.has_option(section, 'Mode')}


def enabled_binding_modules(config):
    parser = configparser.ConfigParser(strict=False)
    parser.read(config, encoding='utf-8-sig')
    if not parser.getboolean('AngelscriptAutoBind', 'bEnableAutoBind', fallback=True):
        return set()
    return {s.removeprefix('AngelscriptAutoBind.') for s in parser.sections()
            if s.startswith('AngelscriptAutoBind.') and parser.getboolean(s, 'bEnabled', fallback=False)
            and parser.get(s, 'Mode', fallback='Off').lower() == 'direct'}


def configured_methods(plugin, config):
    parser = configparser.ConfigParser(strict=False)
    parser.read(config, encoding='utf-8-sig')
    enabled = {s.removeprefix('AngelscriptAutoBind.') for s in parser.sections()
               if s.startswith('AngelscriptAutoBind.') and parser.getboolean(s, 'bEnabled', fallback=False)
               and parser.get(s, 'Mode', fallback='Off').lower() == 'direct'}
    # The existing source templates carry reproducible origin/module/symbol
    # comments. Count unique method entries, never module switches as coverage.
    methods = collections.defaultdict(set)
    for path in (pathlib.Path(plugin) / 'Build/AutoBindBuildTool/ProjectTemplates/Plans').glob('*Bindings.cpp.in'):
        text = path.read_text(encoding='utf-8')
        for module, name in re.findall(r'origin=cpp \| (?:target-)?module=(\w+) \| (?:declaring-module=\w+ \| )?symbol=([^|\r\n]+?) \|', text):
            if module in enabled and '::' in name and name != 'generated-shard':
                methods[module].add(name)
    return methods


def classifier_exceptions(path, engine_root=None):
    entries = read(path).get('symbols', {}) if path else {}
    version = classifier_engine_version(engine_root)
    return {identity: entry for identity, entry in entries.items()
            if 'engineVersion' not in entry or entry['engineVersion'] == version}


def classifier_engine_version(engine_root):
    version_path = pathlib.Path(engine_root) / 'Engine/Build/Build.version' if engine_root else None
    version = read(version_path) if version_path and version_path.is_file() else {}
    return '.'.join(str(version.get(key, '')) for key in ('MajorVersion', 'MinorVersion', 'PatchVersion'))


def report(args):
    ir = read(args.ir)
    engine_root = getattr(args, 'engine_root', None)
    exceptions = classifier_exceptions(args.exceptions, engine_root)
    native_audits = read(args.exceptions).get('nativeSignatures', {}) if args.exceptions else {}
    extended_signatures = extended_signatures_enabled(args.config)
    engine_version = classifier_engine_version(engine_root)
    methods = configured_methods(HERE.parents[1], args.config)
    report_configured_modules = functools.lru_cache(maxsize=1)(configured_module_names)
    runtime_types, runtime_directory = runtime_type_directory(args.runtime_type_catalog,
        project_selection.generated_binding_modules(pathlib.Path(args.config).parent.parent, read,
            getattr(args, 'generated_bindings_module', project_selection.DEFAULT_BINDINGS_MODULE)))
    # Runtime observations are an optional, separate join. A UHT annotation is
    # never treated as proof that the AS registration actually exists.
    catalog = read(args.catalog) if args.catalog else None
    reflected_paths = {s['reflectionPath'] for s in catalog['symbols'] if s.get('reflectionPath') and s.get('registered') is True} if catalog else set()
    reflection_known_paths = {s['reflectionPath'] for s in catalog['symbols']
                              if s.get('reflectionPath') and isinstance(s.get('registered'), bool)} if catalog else set()
    runtime_counts = None
    if args.runtime_log:
        log = args.runtime_log.read_text(encoding='utf-8-sig', errors='replace')
        sinks = collections.defaultdict(set)
        for length, module, name_length, name, signature in re.findall(
                r'LogAngelscriptAutoBindCore: sink ASAB.Binding.v1\|module=(\d+):([^|]+)\|name=(\d+):(.+?)\|signature=(.+?)\|kind=2: [^\r\n]*registered[^\r\n]*', log):
            if len(module) != int(length) or len(name) != int(name_length):
                raise ValueError('runtime binding frame length mismatch')
            sinks[module].add(name + '|' + signature)
        summaries = set(re.findall(r'Adapter PreCompile callback succeeded: epoch=(\d+) generatedValueTypes=(\d+) generatedMethods=(\d+) generatedVirtualOverrides=(\d+)', log))
        if len(summaries) != 1:
            raise ValueError('runtime count log must contain one consistent successful startup epoch')
        epoch, _, methods_count, virtual_count = next(iter(summaries))
        runtime_counts = {'logSha256': launcher.digest_file(args.runtime_log), 'epoch': int(epoch),
            'registeredNativeSinkByTargetModule': {m: len(s) for m, s in sorted(sinks.items())},
            'submittedGeneratedMethods': int(methods_count), 'submittedVirtualOverrides': int(virtual_count),
            'totalNativeMethodEntries': sum(map(len, sinks.values())) + int(methods_count) + int(virtual_count),
            'scope': 'startup native sink registrations plus submitted generated descriptors; excludes manual and reflection routes'}
    if getattr(args, 'engine_root', None):
        prove_value_constructor_declarations(ir, args.engine_root, getattr(args, 'project_root', None))
    symbols = [dict(symbol) for symbol in ir['symbols']]
    inheritance_edges = ir.get('inheritanceEdges', [])
    symbol_method_index = field_accessor_method_index(symbols, inheritance_edges)
    owner_kinds = {symbol['canonicalName']: symbol['declarationKind'] for symbol in symbols
                   if symbol.get('kind') == 'type' and symbol.get('definition')}
    owner_reflection = {symbol['canonicalName']: symbol.get('reflectionKind', '') for symbol in symbols
                        if symbol.get('kind') == 'type' and symbol.get('definition')}
    return_reflection = {}
    return_declaration = {}
    return_headers = {}
    object_definitions = collections.defaultdict(set)
    audited_struct_definitions = collections.defaultdict(set)
    audited_struct_names = {audit['pointee']['name'] for audit in native_audits.values() if 'pointee' in audit}
    audited_struct_names.update(audit['referent']['name'] for audit in native_audits.values()
                                if audit.get('referent', {}).get('type') == 'ustruct')
    audited_struct_names.update(s['owner'] for s in symbols if s.get('owner') and not s.get('static')
                                and (audit := native_audits.get(identity(s)))
                                and any(arg.get('mode') == 'raw-borrow' for arg in audit.get('arguments', {}).values()))

    def record_object_definition(definition):
        name = definition['canonicalName']
        if name in audited_struct_names and definition.get('access') == 'public' and definition.get('reflectionKind') == 'USTRUCT':
            audited_struct_definitions[name].add((definition['declaringModule'],
                definition.get('definitionIncludeHeader') or definition.get('headerPath', '')))
        if definition.get('access') == 'public' and definition.get('reflectionKind') == 'UCLASS':
            header = definition.get('definitionIncludeHeader') or definition.get('headerPath', '')
            object_definitions[definition['canonicalName']].add((definition['declaringModule'], header))
    for symbol in symbols:
        if symbol.get('kind') != 'type' or not symbol.get('definition'):
            continue
        name = symbol['canonicalName']
        record_object_definition(symbol)
        for candidate in (name, name.rsplit('::', 1)[-1]):
            return_reflection[candidate] = symbol.get('reflectionKind', '')
            return_declaration[candidate] = symbol.get('declarationKind', '')
            return_headers[candidate] = symbol.get('definitionIncludeHeader') or symbol.get('headerPath', '')
    value_owners = {name for name, kind in owner_kinds.items() if kind == 'StructDecl'}
    # External value definitions provide type evidence only, never plugin methods
    # or denominator credit. Record exact inputs so the source decision reproduces.
    type_evidence = []
    owned_value_types = {name for name, kind in owner_kinds.items()
                         if kind == 'StructDecl' and owner_reflection.get(name) == 'USTRUCT'}
    for path in getattr(args, 'type_evidence_ir', ()) or ():
        evidence = read(path)
        for definition in evidence['symbols']:
            if (definition.get('kind') != 'type' or not definition.get('definition')
                    or definition.get('reflectionKind') not in {'USTRUCT', 'UENUM', 'UCLASS'}):
                continue
            name = definition['canonicalName']
            record_object_definition(definition)
            if definition.get('reflectionKind') == 'USTRUCT':
                owned_value_types.add(name)
            # Join exact native identities only; dependency definitions never
            # add declarations to the selected module census.
            return_reflection[name] = definition['reflectionKind']
            return_declaration[name] = definition['declarationKind']
            return_headers[name] = definition.get('headerPath', '')
        type_evidence.append({'path': str(path), 'sha256': launcher.digest_file(path)})
    runtime_directory['ownedValueTypeNames'] = sorted(owned_value_types & runtime_types)
    runtime_directory['ownedValueTypeEvidence'] = type_evidence

    constructors = collections.defaultdict(list)
    for symbol in symbols:
        if symbol.get('declarationKind') == 'Constructor':
            constructors[symbol.get('owner', '')].append(symbol)
    default_constructible_owners = {
        name for name in value_owners
        if any(constructor.get('access') == 'public' and not constructor.get('parameters')
               for constructor in constructors[name]) or not constructors[name]
    }
    native_value_equality_types = set()
    for symbol in symbols:
        if family(symbol) != 'operator' or symbol['canonicalName'].rsplit('::', 1)[-1] != 'operator==':
            continue
        candidate = symbol.get('owner') or (
            base_type(symbol['parameters'][0]['type']) if symbol.get('parameters') else '')
        if candidate:
            native_value_equality_types.add(candidate)
            native_value_equality_types.add(candidate.rsplit('::', 1)[-1])
    native_enum_types = {symbol['canonicalName'] for symbol in symbols
                         if symbol.get('kind') == 'type' and symbol.get('declarationKind') == 'EnumDecl'
                         and symbol.get('definition')}
    native_enum_types.update(name.rsplit('::', 1)[-1] for name in list(native_enum_types))
    available_equality_types = set(runtime_directory.get('equalityTypeNames', [])) | native_value_equality_types
    reflected_enums = {symbol['canonicalName']: symbol.get('reflectionKind')
                       for symbol in symbols if symbol.get('declarationKind') == 'EnumDecl'
                       and symbol.get('reflectionKind')}
    # The census does not carry C++ override edges. Only a unique declaration
    # owner for a virtual bool slot is eligible; ambiguous families stay curated.
    virtual_bool_owners = collections.defaultdict(set)
    for symbol in symbols:
        if (symbol.get('virtual') and symbol.get('constMethod') and not symbol.get('parameters')
                and symbol.get('returnType', {}).get('canonicalName') == 'bool'
                and owner_reflection.get(symbol.get('owner')) == 'UCLASS'):
            virtual_bool_owners[symbol['canonicalName'].rsplit('::', 1)[-1]].add(symbol['owner'])
    runtime_methods = (runtime_directory.get('nativeVirtualMethods', [])
                       + runtime_directory.get('constObjectHandleMethods', [])
                       + runtime_directory.get('mappingValueCopyMethods', [])
                       + runtime_directory.get('builtinAttributeMethods', [])
                       + runtime_directory.get('mappingMutatorMethods', [])
                       + runtime_directory.get('objectStringBoolMethods', [])
                       + runtime_directory.get('objectIntBoolMethods', [])
                       + runtime_directory.get('objectValueScalarMethods', [])
                       + runtime_directory.get('valueEqualityMethods', [])
                       + runtime_directory.get('motionEventMethods', [])
                       + runtime_directory.get('constraintTargetMethods', [])
                       + runtime_directory.get('constraintSoftLimitMethods', [])
                       + runtime_directory.get('playerMappingMethods', [])
                       + runtime_directory.get('slateIconMethods', [])
                       + runtime_directory.get('mappingArrayMethods', [])
                       + runtime_directory.get('actionInstanceArrayMethods', [])
                       + runtime_directory.get('nativeProperties', []))
    native_object_types = set(runtime_directory.get('nativeObjectTypeNames', []))
    native_array_types = set(runtime_directory.get('nativeArrayTypeNames', []))
    destructors = {s['owner']: s for s in symbols if s.get('declarationKind') == 'Destructor' and s.get('owner')}
    complete_members = ir.get('collectionScope') == 'full-public-headers'
    private_overloads = {s['canonicalName'] for s in symbols if s.get('kind') == 'method' and s.get('access') == 'private'}
    final_owners = {t['canonicalName'] for t in symbols if t.get('kind') == 'type' and t.get('final')}
    runtime_field_methods = collections.defaultdict(dict)
    runtime_methods_by_owner = collections.defaultdict(list)
    for position, entry in enumerate(runtime_methods):
        runtime_methods_by_owner[entry.get('owner')].append((position, entry))
        if entry.get('kind') == 'method' and entry.get('available') is not False:
            key = (entry.get('owner'), entry.get('name'))
            runtime_field_methods[key][entry.get('declaration', '')] = entry
    rows = []
    for symbol in symbols:
        inherited_kind = reflected_enums.get(symbol.get('owner')) if symbol.get('declarationKind') == 'EnumConstantDecl' else None
        source_reflection_kind = symbol.get('reflectionKind', '')
        if inherited_kind and not source_reflection_kind:
            symbol['reflectionKind'] = inherited_kind
            symbol['reflectionKindInherited'] = True
        else:
            symbol['reflectionKindInherited'] = False
        forward_only = symbol['declarationKind'] in {
            'ClassDecl', 'StructDecl', 'EnumDecl', 'ClassTemplate', 'ClassTemplatePartialSpecialization'
        } and not symbol.get('definition')
        raw_counted_public = symbol['access'] == 'public' and not forward_only
        exclusion = uht_glue_reason(symbol) if raw_counted_public else None
        symbol['ownerDeclarationKind'] = owner_kinds.get(symbol.get('owner'), '')
        symbol['ownerReflectionKind'] = owner_reflection.get(symbol.get('owner'), '')
        symbol['ownerFinal'] = symbol.get('owner') in final_owners
        destructor = destructors.get(symbol.get('owner'))
        symbol['ownerDestructorAccessible'] = (not destructor.get('deleted') and destructor.get('access') in {'public', 'protected'}
            if destructor else True if complete_members and symbol.get('owner') in owner_kinds else None)
        if symbol.get('access') == 'protected' and symbol.get('kind') == 'method':
            symbol['protectedPrivateOverloads'] = symbol['canonicalName'] in private_overloads
        symbol['nativeVirtualOwnerUnambiguous'] = len(virtual_bool_owners.get(symbol['canonicalName'].rsplit('::', 1)[-1], ())) == 1
        if symbol.get('declarationKind') == 'VarDecl':
            symbol['returnDeclarationKind'] = return_declaration.get(base_type(symbol.get('returnType', {})), '')
        if symbol.get('declarationKind') == 'FieldDecl':
            symbol['fieldAccessorMethods'] = field_accessor_methods(symbol, method_index=symbol_method_index)
            symbol['returnDeclarationKind'] = return_declaration.get(base_type(symbol.get('returnType', {})), '')
            field_name = symbol['canonicalName'].rsplit('::', 1)[-1]
            symbol['runtimeFieldAccessors'] = [entry for prefix in ('Get', 'Set')
                for owner in sorted(field_accessor_owners(symbol, symbol_method_index))
                for entry in runtime_field_methods.get((owner, prefix + field_name), {}).values()]
        classify_args = (exceptions, runtime_types, value_owners, available_equality_types, runtime_methods,
                         owned_value_types, native_object_types, native_array_types, report_configured_modules,
                         runtime_methods_by_owner)
        classify_options = dict(extended_signatures=extended_signatures)
        disposition, reason = classify(symbol, *classify_args, **classify_options)
        if disposition not in {'reflected', 'excluded'} and (audit := native_audits.get(identity(symbol))) \
                and engine_version in audit.get('engineVersions', []) and not (
                    disposition == 'direct' and additive_native_audit(audit)):
            shape = object_pointer_shape(symbol.get('returnType', {}))
            definitions = object_definitions.get(shape[0], ()) if shape else ()
            probe = dict(symbol, nativeSignatureAudit=audit)
            if len(definitions) == 1:
                _, header = next(iter(definitions))
                probe.update(returnReflectionKind='UCLASS', returnHeaderPath=header)
            names = {fact.get('name') for fact in (audit.get('pointee', {}), audit.get('referent', {}))}
            if symbol.get('owner') and not symbol.get('static'):
                names.add(symbol['owner'])
            probe['nativeSignatureStructs'] = {name: next(iter(locations))[1] for name in names
                if len(locations := audited_struct_definitions.get(name, ())) == 1}
            if audit.get('result') == 'native-shared-owner':
                name = audit['pointee']['name']
                if name in probe['nativeSignatureStructs']:
                    probe['nativeSignatureSharedStruct'] = dict(name=name, header=probe['nativeSignatureStructs'][name])
            audited_disposition, audited_reason = classify(probe, *classify_args, **classify_options)
            if audited_reason == NATIVE_SIGNATURE_REASON:
                symbol['nativeSignature'] = native_signature_plan(probe, audit, runtime_types, native_object_types)
                result = symbol['nativeSignature'].get('result', {})
                if result.get('abi') == 'gc-object':
                    symbol['returnReflectionKind'] = probe['returnReflectionKind']
                    symbol['returnHeaderPath'] = probe['returnHeaderPath']
                disposition, reason = audited_disposition, audited_reason
            elif audited_reason == 'exact-native-signature-contract-unproven':
                disposition, reason = audited_disposition, audited_reason
        if center_extents_alias_adapter(symbol, symbols, runtime_types):
            disposition, reason = 'curated', 'audited-center-extents-alias-out-adapter'
        if disposition == 'direct' and extended_signatures:
            if reason == KNOWN_VALUE_REFERENCE_REASON:
                symbol['nativeSignature'] = known_value_reference_plan(
                    symbol, runtime_types, owned_value_types, native_object_types, native_array_types)
            elif (reason == 'registered-object-native-virtual-call' and symbol.get('access') == 'public'
                    and not object_native_virtual_call(symbol, runtime_types, owned_value_types, native_object_types)):
                # Only the extended table accepts it: emitted into the new shard family.
                symbol['nativeVirtualExtended'] = dict(arguments=known_value_reference_arguments(
                    symbol, runtime_types, owned_value_types, native_object_types, native_array_types) or {})
        rows.append(dict(symbol, id=identity(symbol), family=family(symbol), disposition=disposition, reason=reason,
                         firstBlocker=first_blocker(symbol, disposition, reason, runtime_types),
                         ownerDeclarationKind=owner_kinds.get(symbol.get('owner'), ''),
                         ownerReflectionKind=owner_reflection.get(symbol.get('owner'), ''),
                         ownerDefaultConstructible=symbol.get('owner') in default_constructible_owners,
                         returnDeclarationKind=return_declaration.get(base_type(symbol.get('returnType', {})), ''),
                         returnReflectionKind=symbol.get('returnReflectionKind', return_reflection.get(base_type(symbol.get('returnType', {})), '')),
                         returnHeaderPath=symbol.get('returnHeaderPath', return_headers.get(base_type(symbol.get('returnType', {})), '')),
                         taxonomy=taxonomy(symbol), sourceReflectionKind=source_reflection_kind,
                         rawCountedPublic=raw_counted_public, countedPublic=raw_counted_public and not exclusion,
                         countingExclusion=exclusion,
                         configuredDirect=symbol['canonicalName'] in methods[symbol['declaringModule']],
                         reflectedRegistered=symbol.get('reflectionPath') in reflected_paths))
    # Include earlier generated routes in the same producer, even when its
    # runtime catalog was captured with module mode Off.
    row_method_index = field_accessor_method_index(rows, inheritance_edges)
    for row in rows:
        if row.get('reflectionKind') == 'UPROPERTY' and row.get('reason') == 'registered-value-scalar-field':
            row['fieldAccessorMethods'] = field_accessor_methods(row, method_index=row_method_index)
            if not row['fieldAccessorMethods']:
                row.update(disposition='excluded', reason='existing-native-field-accessor-names', firstBlocker=None)
    modules = []
    for module in ir['modules']:

        all_rows = [s for s in rows if s['declaringModule'] == module]
        forward = lambda s: s['declarationKind'] in {'ClassDecl', 'StructDecl', 'EnumDecl', 'ClassTemplate', 'ClassTemplatePartialSpecialization'} and not s.get('definition')
        raw_public = [s for s in all_rows if s['rawCountedPublic']]
        raw_non_reflected = [s for s in raw_public if not s['sourceReflectionKind']]
        public = [s for s in all_rows if s['countedPublic']]
        non_reflected = [s for s in public if not s.get('reflectionKind')]
        blocked = [s for s in non_reflected if s['disposition'] in {'curated', 'unsupported'}]
        mode_groups = collections.defaultdict(list)
        mode_labels = {}
        for symbol in blocked:
            key, label = normalized_signature_mode(symbol, runtime_types)
            mode_groups[key].append(symbol)
            mode_labels[key] = label
        sorted_modes = sorted(mode_groups, key=lambda key: (-len(mode_groups[key]), mode_labels[key], key))
        top_modes = []
        cumulative = 0
        for rank, key in enumerate(sorted_modes[:50], 1):
            members = mode_groups[key]
            count = len(members)
            cumulative += count
            reasons = collections.Counter(s.get('firstBlocker') or s['reason'] for s in members)
            dispositions = collections.Counter(s['disposition'] for s in members)
            routes = [{'blocker': blocker, 'count': count_for_blocker,
                       'action': signature_mode_action(blocker, extended_signatures),
                       'dispositions': dict(collections.Counter(
                           s['disposition'] for s in members
                           if (s.get('firstBlocker') or s['reason']) == blocker)),
                       'plan': signature_mode_plan(blocker, extended_signatures)}
                      for blocker, count_for_blocker in reasons.most_common()]
            top_modes.append({
                'rank': rank,
                'signature': mode_labels[key],
                'mode': json.loads(key),
                'symbolCount': count,
                'share': count / len(blocked) if blocked else 0,
                'cumulativeShare': cumulative / len(blocked) if blocked else 0,
                'adaptCount': dispositions.get('curated', 0),
                'unsupportedCount': dispositions.get('unsupported', 0),
                'generatedGlueCount': sum(bool(s.get('generated')) for s in members),
                'authoredCount': sum(not s.get('generated') for s in members),
                'firstBlockers': dict(reasons),
                'routes': routes,
                'examples': sorted({s['canonicalName'] for s in members})[:2],
            })
        headers = [h for h in ir['headers'] if h['module'] == module]
        header_summary = header_collection_summary(headers)
        regular = [s for s in non_reflected if not s['templateDependent'] and not s['inline'] and s['family'] != 'operator']
        inherited_enum_members = [s for s in raw_non_reflected if s['reflectionKindInherited']]
        raw_direct = sum(s['disposition'] == 'direct' for s in raw_non_reflected)
        direct = sum(s['disposition'] == 'direct' for s in non_reflected)
        modules.append({'module': module,
            'linkUnavailable': sum(s.get('linkEvidence', {}).get('status') != 'exported' for s in non_reflected if s['kind'] in {'function', 'method'}),
            'linkUnavailableReasons': dict(collections.Counter(s.get('linkEvidence', {}).get('reason', 'module-link-proof-unavailable')
                for s in non_reflected if s['kind'] in {'function', 'method'} and s.get('linkEvidence', {}).get('status') != 'exported')),
            'headers': len(headers), 'collectedHeaders': sum(h['status'] == 'collected' for h in headers),
            'complete': all(h['status'] == 'collected' for h in headers), 'publicNonReflected': len(non_reflected),
            'headerCoverageComplete': all(h['status'] == 'collected' for h in headers),
            'skippedHeaders': header_summary['skippedHeaders'], 'skipReasons': header_summary['skipReasons'],
            'skippedHeaderDetails': [{'header': h['header'], 'reasonCode': h.get('skipReasonCode'),
                                      'reason': h.get('skipReason'),
                                      **({'includeChains': h['includeChains']} if 'includeChains' in h else {})}
                                     for h in headers if h.get('status') == 'skipped'],
            'rawPublicNonReflected': len(raw_non_reflected),
            'rawDirectSymbols': raw_direct,
            'rawDirectShare': raw_direct / len(raw_non_reflected) if raw_non_reflected else 0,
            'directSymbols': direct,
            'directShare': direct / len(non_reflected) if non_reflected else 0,
            'countingExclusions': dict(collections.Counter(s['countingExclusion'] for s in raw_non_reflected
                                                            if s['countingExclusion'])),
            'inheritedReflectedEnumMembers': len(inherited_enum_members),
            'byKind': dict(collections.Counter(s['declarationKind'] for s in non_reflected)),
            'regularByKind': dict(collections.Counter(s['declarationKind'] for s in regular)),
            'templates': sum(s['templateDependent'] for s in non_reflected), 'inline': sum(s['inline'] for s in non_reflected),
            'operators': sum(s['family'] == 'operator' for s in non_reflected),
            'classification': dict(collections.Counter(s['disposition'] for s in non_reflected)),
            'directCallables': sum(s['disposition'] == 'direct' and s['kind'] in {'function', 'method'} for s in non_reflected),
            'taxonomyCounts': dict(collections.Counter(tag for s in non_reflected for tag in s['taxonomy'])),
            'unsupportedReasons': dict(collections.Counter(s['reason'] for s in non_reflected if s['disposition'] == 'unsupported')),
            'curatedReasons': dict(collections.Counter(s['reason'] for s in non_reflected if s['disposition'] == 'curated')),
            'firstBlockers': dict(collections.Counter(s['firstBlocker'] for s in non_reflected if s['firstBlocker'])),
            'firstBlockersByDisposition': {
                disposition: dict(collections.Counter(s['firstBlocker'] for s in non_reflected
                    if s['disposition'] == disposition and s['firstBlocker']))
                for disposition in ('curated', 'unsupported')},
            'normalizedSignatureModes': {'blockedSymbols': len(blocked), 'modeCount': len(mode_groups),
                'topN': 50, 'topSymbolCount': cumulative, 'top50Coverage': cumulative / len(blocked) if blocked else 0,
                'topModes': top_modes},
            'nonPublicExcluded': sum(s['access'] != 'public' for s in all_rows),
            'nonPublicByAccess': dict(collections.Counter(s['access'] for s in all_rows if s['access'] != 'public')),
            'forwardDeclarationsExcluded': sum(forward(s) for s in all_rows),
            'generatedHeaderPublicDeclarations': sum(s.get('generated', False) for s in public),
            'configuredTemplateDirectEntries': len(methods[module]),
            'configuredDirectMethods': None,
            'runtimeDirectRegistered': None,
            'configuredDirectObserved': len({s['canonicalName'] for s in public if s['configuredDirect']}),
            'reflectedDeclarations': sum(bool(s.get('reflectionKind')) for s in public),
            'reflectedRegisteredLowerBound': sum(s['reflectedRegistered'] for s in public) if catalog else None,
            'reflectedRegistered': sum(s['reflectedRegistered'] for s in public) if catalog and all(
                bool(s.get('reflectionPath')) and s['reflectionPath'] in reflection_known_paths
                for s in public if s.get('reflectionKind')) else None})
    output = {'schemaVersion': 1, 'complete': ir['complete'], 'headerCollection': header_collection_summary(ir.get('headers', [])),
              **({k: ir[k] for k in ('collectionStatus', 'moduleCompleteness', 'notSelfContained', 'includeClosure', 'linkProof') if k in ir}),
              'engineProfile': ir['engineProfile'],
        'classifierSha256': launcher.digest_file(__file__),
        'exceptionsSha256': launcher.digest_file(args.exceptions) if args.exceptions else None,
        'configurationSha256': launcher.digest_file(args.config),
        'denominator': 'Unique module+canonical overload; public effective access; Public/Classes .h/.hpp expansion location; active UBT preprocessor branch; excludes forward-only types and recognized UHT glue; enum values inherit their owning UENUM reflectionKind; forward/definition merged.',
        'columns': 'Non-reflected totals include templates/inline/operators; separate columns overlap. regularByKind excludes all three. Constructors/destructors/fields/enums separate from CXXMethod.',
        'classificationMeaning': 'Source eligibility only; inline link closure, lifecycle and unknown ownership require adaptation/proof. No guessed DLL dependency claims.',
        'signatureModeNormalization': 'For curated/unsupported public non-reflected declarations, group by declaration/family, normalized return and parameter type shapes, static/const/virtual/final and template qualifiers. Primitive and types in the runtime type directory remain distinct; other F/U/E/I types collapse to struct/object/enum/interface families; template wrappers, pointers and references remain visible.',
        'runtimeCatalogSupplied': catalog is not None, 'runtimeTypeDirectory': runtime_directory,
        **({'extendedNativeSignatures': True} if extended_signatures else {}),
        'enabledBindingModules': sorted(enabled_binding_modules(args.config)),
        'nativeValueEqualityTypes': sorted(native_value_equality_types),
        'nativeEnumTypes': sorted(native_enum_types),
        'manualDefaultBindings': exceptions.get('manualDefaultBindings', {}),
        'modules': modules, 'symbols': rows, 'inheritanceEdges': ir.get('inheritanceEdges', [])}
    output['recordedHeaderFailures'] = [h for h in ir['headers'] if h.get('recordedHeaderFailure')]
    output['runtimeDirectEntryCounts'] = runtime_counts
    write(args.output, output)
    lines = ['# Module binding coverage', '', output['denominator'], '', output['columns'], '',
             'Runtime type directory: %d native type entries from snapshot `%s`.' % (
                 runtime_directory['nativeTypeEntries'], runtime_directory['snapshotId']), '',
             '## Counting correction', '',
             '| Module | Raw non-reflected | Raw direct | Raw direct share | Corrected non-reflected | Corrected direct | Corrected direct share | UHT glue excluded | UENUM members inherited |',
             '| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |']
    for m in modules:
        lines.append('| %s | %d | %d | %.2f%% | %d | %d | %.2f%% | %d | %d |' % (
            m['module'], m['rawPublicNonReflected'], m['rawDirectSymbols'], 100 * m['rawDirectShare'],
            m['publicNonReflected'], m['directSymbols'], 100 * m['directShare'],
            sum(m['countingExclusions'].values()), m['inheritedReflectedEnumMembers']))
    lines += ['', 'Counts are observed lower bounds when headers fail. Reflection declarations are candidates; registered coverage is unknown without the optional reflection catalog.', '',
             '| Module | Headers collected / skipped / total | Public non-reflected | Direct | Adapt | Unsupported | Templates | Inline | Operators | Config template entries | UHT | Reflection registered |',
             '| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |']
    for m in modules:
        c = m['classification']
        lines.append('| %s | %d / %d / %d | %d | %d | %d | %d | %d | %d | %d | %d | %d | %s |' %
             (m['module'], m['collectedHeaders'], m['skippedHeaders'], m['headers'], m['publicNonReflected'], c.get('direct', 0), c.get('curated', 0),
              c.get('unsupported', 0), m['templates'], m['inline'], m['operators'], m['configuredTemplateDirectEntries'], m['reflectedDeclarations'],
              str(m['reflectedRegistered']) if m['reflectedRegistered'] is not None else
              ('>=' + str(m['reflectedRegisteredLowerBound']) if m['reflectedRegisteredLowerBound'] is not None else 'unknown')))
    lines += ['', '## Header collection skips', '',
              '| Module | Skipped headers | Skip reason counts |', '| --- | ---: | --- |']
    for m in modules:
        if m['skippedHeaders']:
            reasons = ', '.join('%s: %d' % (reason, count) for reason, count in sorted(m['skipReasons'].items()))
            lines.append('| %s | %d | %s |' % (m['module'], m['skippedHeaders'], reasons))
    lines += ['', '## Recorded header failures', '', str(output.get('collectionStatus', '')), '']
    for h in output['recordedHeaderFailures']:
        lines += ['- ' + h['module'] + ': `' + h['header'] + '` — ' + h['failureReason'],
                  '```text', h['diagnostic'], json.dumps(h.get('includeChains', [])), '```']
    lines += ['', 'Direct counts callable candidates; enum width/value and type lifecycle proofs remain curated. Config template entries exclude the separate generated virtual-bridge route; total enabled/registered direct methods remain unknown.', '',
              '| Module | Regular classes | Regular structs | Regular free functions | Regular member functions |',
              '| --- | --- | --- | --- | --- |']
    for m in modules:
        counts = m['regularByKind']
        lines.append('| %s | %d | %d | %d | %d |' % (m['module'], counts.get('ClassDecl', 0), counts.get('StructDecl', 0),
                     counts.get('FunctionDecl', 0), counts.get('CXXMethod', 0)))
    blockers = collections.Counter()
    for m in modules:
        blockers.update(m['firstBlockers'])
    lines += ['', '## First blocker histogram', '',
              'Each public non-reflected adapted/unsupported declaration contributes exactly once. Percentages use that module\'s public non-reflected denominator. Signature/lifetime blockers precede inline link proof; rows describe work remaining, not safe emitter coverage.', '',
             '| First blocker | ' + ' | '.join(m['module'] + ' adapt / unsupported' for m in modules) + ' | Total |',
             '| --- | ' + ' | '.join('---:' for _ in modules) + ' | ---: |']
    for blocker, total in blockers.most_common():
        cells = []
        for module in modules:
            adapt_count = module['firstBlockersByDisposition']['curated'].get(blocker, 0)
            unsupported_count = module['firstBlockersByDisposition']['unsupported'].get(blocker, 0)
            adapt_total = module['classification'].get('curated', 0)
            unsupported_total = module['classification'].get('unsupported', 0)
            cells.append('%d (%.2f%%) / %d (%.2f%%)' % (
                adapt_count, 100 * adapt_count / adapt_total if adapt_total else 0,
                unsupported_count, 100 * unsupported_count / unsupported_total if unsupported_total else 0))
        lines.append('| ' + blocker + ' | ' + ' | '.join(cells) + ' | %d |' % total)
    lines += ['', '## Normalized signature modes', '',
              output['signatureModeNormalization'],
              'The table lists the 50 most frequent modes per module. Cumulative coverage is relative to that module’s curated plus unsupported corrected non-reflected declarations; recognized UHT glue is excluded and summarized in the count correction table.', '']
    for module in modules:
        modes = module['normalizedSignatureModes']
        lines += ['### %s — top 50 cover %d/%d blocked symbols (%.2f%%)' % (
                    module['module'], modes['topSymbolCount'], modes['blockedSymbols'], 100 * modes['top50Coverage']), '',
                  '| # | Adapt / unsupported | Module share | Cumulative | Authored / generated | Normalized signature mode | First blocker(s) | Mode disposition | Treatment | Example |',
                  '| ---: | ---: | ---: | ---: | ---: | --- | --- | --- | --- | --- |']
        for mode in modes['topModes']:
            blockers_text = '; '.join('%s: %d' % (name, count) for name, count in mode['firstBlockers'].items())
            actions_text = '; '.join('%s: %s' % (route['blocker'], route['action']) for route in mode['routes'])
            treatment = '; '.join(route['plan'] for route in mode['routes'])
            lines.append('| %d | %d / %d | %.2f%% | %.2f%% | %d / %d | `%s` | %s | %s | %s | `%s` |' % (
                mode['rank'], mode['adaptCount'], mode['unsupportedCount'], 100 * mode['share'],
                100 * mode['cumulativeShare'], mode['authoredCount'], mode['generatedGlueCount'],
                mode['signature'], blockers_text, actions_text, treatment, ', '.join(mode['examples'])))
    if runtime_counts:
        lines += ['', 'Runtime startup: %d native method entries (%d registered native sinks + %d submitted method descriptors + %d submitted virtual descriptors). Reflection/manual routes are excluded.' % (
            runtime_counts['totalNativeMethodEntries'], sum(runtime_counts['registeredNativeSinkByTargetModule'].values()),
            runtime_counts['submittedGeneratedMethods'], runtime_counts['submittedVirtualOverrides'])]
    pathlib.Path(args.summary).write_text('\n'.join(lines) + '\n', encoding='utf-8')
    print('\n'.join(lines))


def sample(args):
    report = read(args.report)
    groups = collections.defaultdict(list)
    for symbol in report['symbols']:
        if symbol['countedPublic']:
            for tag in symbol['taxonomy']:
                groups[(symbol['disposition'], tag)].append(symbol)
    rng = random.Random(args.seed)
    result = []
    for group, symbols in sorted(groups.items()):
        for symbol in rng.sample(sorted(symbols, key=identity), min(args.n, len(symbols))):
            result.append(dict({k: symbol.get(k) for k in ['id', 'family', 'disposition', 'reason', 'headerPath', 'line',
                                                      'declarationKind', 'reflectionPath', 'parameterSignature']}, group=list(group)))
    write(args.output, {'seed': args.seed, 'perDispositionAndFamily': args.n, 'samples': result})
    print('Sampled %d declarations in %d groups (seed=%d)' % (len(result), len(groups), args.seed))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    p = sub.add_parser('selection', help='resolve project INI selection into the bootstrap input contract')
    p.add_argument('--project-root', required=True, type=pathlib.Path)
    p.add_argument('--engine-root', required=True, type=pathlib.Path)
    p.add_argument('--output', required=True, type=pathlib.Path)
    p.set_defaults(run=lambda args: write(args.output, project_selection.load(args.project_root, args.engine_root, read)))
    p = sub.add_parser('discover')
    p.add_argument('--engine-root', required=True, type=pathlib.Path)
    p.add_argument('--plugin', type=pathlib.Path)
    p.add_argument('--output', required=True, type=pathlib.Path)
    p.set_defaults(run=lambda args: write(args.output, discover(args.engine_root, args.plugin)))
    p = sub.add_parser('prepare')
    for name in ['engine-root', 'project-root', 'output']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    inputs = p.add_mutually_exclusive_group()
    inputs.add_argument('--modules', nargs='+')
    inputs.add_argument('--plugin', type=pathlib.Path)
    p.add_argument('--inventory', type=pathlib.Path)
    p.add_argument('--selection-project', type=pathlib.Path,
                   help='project whose declared EngineModules extend the collector consumer dependency context')
    p.set_defaults(run=prepare)
    p = sub.add_parser('database')
    for name in ['engine-root', 'project-root', 'output-dir']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.add_argument('--target', choices=['AutoBindCoverageEditor', 'AutoBindCoverage'], default='AutoBindCoverageEditor')
    p.set_defaults(run=database)
    p = sub.add_parser('collect')
    p.add_argument('--project-root', type=pathlib.Path)
    for name in ['engine-root', 'inventory', 'compile-commands', 'helper', 'output-dir']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.add_argument('--engine-profile', required=True)
    p.add_argument('--tool-version', required=True)
    inputs = p.add_mutually_exclusive_group()
    inputs.add_argument('--modules', nargs='+')
    inputs.add_argument('--plugin', type=pathlib.Path)
    p.add_argument('--jobs', type=int, help='maximum workers (default: logical CPUs and available memory)')
    p.add_argument('--header-timeout', type=int, default=120)
    p.add_argument('--target', choices=['AutoBindCoverageEditor', 'AutoBindCoverage'], default='AutoBindCoverageEditor')
    p.add_argument('--candidate-report', type=pathlib.Path)
    p.add_argument('--export-cache', type=pathlib.Path)
    p.set_defaults(run=collect)
    p = sub.add_parser('availability')
    for name in ['report', 'editor-ir', 'game-ir', 'output']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.add_argument('--exclusions-output', type=pathlib.Path)
    p.add_argument('--plugin', type=pathlib.Path)
    p.set_defaults(run=target_availability)
    p = sub.add_parser('report')
    p.add_argument('--project-root', type=pathlib.Path)
    for name in ['ir', 'config', 'output', 'summary']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.add_argument('--runtime-type-catalog', required=True, type=pathlib.Path)
    p.add_argument('--engine-root', type=pathlib.Path)
    p.add_argument('--type-evidence-ir', action='append', type=pathlib.Path, default=[])
    p.add_argument('--exceptions', type=pathlib.Path, default=HERE / 'binding_exceptions.json')
    p.add_argument('--catalog', type=pathlib.Path)
    p.add_argument('--runtime-log', type=pathlib.Path)
    p.set_defaults(run=report)
    p = sub.add_parser('sample')
    for name in ['report', 'output']:
        p.add_argument('--' + name, required=True, type=pathlib.Path)
    p.add_argument('--n', type=int, default=3)
    p.add_argument('--seed', type=int, default=20261016)
    p.set_defaults(run=sample)
    args = parser.parse_args()
    if (getattr(args, 'jobs', None) is not None and args.jobs < 1) or getattr(args, 'header_timeout', 1) < 1 or getattr(args, 'n', 1) < 1:
        parser.error('jobs, header-timeout and n must be positive')
    return args.run(args) or 0


# SOLOAS-COMPAT-BEGIN(5.7) Collect the UE 5.7 consumer-only invoker in both targets [test: HeaderCollector.test_header_failures] [id: CS.Compatibility.AutoBind.ModuleCollect.OverrideVoidReturnInvoker]
ENGINE_HEADER_UNIT_CONSUMER_CANDIDATES.add('Engine/Source/Runtime/Engine/Public/OverrideVoidReturnInvoker.h')
# SOLOAS-COMPAT-END

if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print('module collector: ' + str(error), file=sys.stderr)
        raise SystemExit(1)
