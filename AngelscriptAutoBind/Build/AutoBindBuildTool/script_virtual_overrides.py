# SPDX-License-Identifier: MPL-2.0
"""Generate pure native-virtual dispatch adapters from an explicit project contract.

The bounded declaration collector supports ordinary, non-template C++ virtual
prototypes. Unknown declarations and unsupported ABI shapes fail closed; UBT is
also required to compile every generated override against the actual headers.
"""
import argparse
import configparser
from concurrent.futures import ThreadPoolExecutor
import gzip
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import sys

SECTION = 'AngelscriptAutoBind.ScriptVirtualOverrides'
MODULE = 'AngelscriptScriptVirtuals'
CONFIG = 'Config/AngelscriptAutoBind/ScriptVirtualOverrides.ini'
FIELDS = ('NativeClass', 'NativeType', 'Interfaces', 'Headers', 'Virtuals', 'Plugins')
IDENTIFIER = re.compile(r'^[A-Za-z_][A-Za-z0-9_]*$')
TOKENS = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[A-Za-z_][A-Za-z0-9_]*|::|&&|\.\.\.|[^\s]', re.S)


def cpp_tokens(text):
    text = re.sub(r'(?m)^\s*#.*$', '', text)
    return [t for t in TOKENS.findall(text) if not t.startswith(('//', '/*', '"', "'"))]


def paired(tokens, start, opening='(', closing=')'):
    depth = 0
    for i in range(start, len(tokens)):
        if tokens[i] == opening: depth += 1
        if tokens[i] == closing:
            depth -= 1
            if not depth: return i
    raise ValueError('script-virtual-unsupported: unbalanced native declaration')


def split(tokens, delimiter=','):
    parts, start, depth = [], 0, 0
    for i, token in enumerate(tokens):
        if token in ('(', '<', '['): depth += 1
        if token in (')', '>', ']'): depth -= 1
        if token == delimiter and depth == 0:
            parts.append(tokens[start:i]); start = i + 1
    return parts + [tokens[start:]] if tokens else []


def spelling(tokens):
    return ' '.join(tokens).replace(' *', '*').replace(' &', '&').replace(' :: ', '::')


def collect_header(text, header):
    """Collect class bases/access and virtual prototypes, never guess a signature."""
    tokens = cpp_tokens(text)
    classes = {}
    i = 0
    while i < len(tokens):
        if tokens[i] not in ('class', 'struct') or (i and tokens[i-1] in ('<', ',', 'enum')):
            i += 1; continue
        start = i
        j = i + 1
        while j < len(tokens) and tokens[j] not in ('{', ';', '>', ')'): j += 1
        if j == len(tokens) or tokens[j] != '{': i = j + 1; continue
        end = paired(tokens, j, '{', '}')
        prefix = tokens[start+1:j]
        colon = prefix.index(':') if ':' in prefix else len(prefix)
        names = [t for t in prefix[:colon] if IDENTIFIER.fullmatch(t) and not t.endswith('_API') and t != 'final']
        if len(names) != 1: i = end + 1; continue
        name = names[0]
        bases = [t for t in prefix[colon+1:] if t not in ('public', 'protected', 'private', 'virtual', ',')]
        if any(not IDENTIFIER.fullmatch(t) for t in bases): bases = ['<unsupported>']
        record = dict(name=name, bases=bases, final='final' in prefix, header=header, methods=[])
        access = 'public' if tokens[start] == 'struct' else 'private'
        k, begin = j+1, j+1
        while k < end:
            if tokens[k] in ('public', 'protected', 'private') and tokens[k+1:k+2] == [':']:
                access = tokens[k]; k += 2; begin = k; continue
            if tokens[k] not in (';', '{'): k += 1; continue
            declaration = tokens[begin:k]
            # Strip UHT/annotation macros before the actual method declaration.
            while declaration and (declaration[0] in ('GENERATED_BODY', 'UFUNCTION', 'UE_DEPRECATED') or declaration[0].endswith('_API')):
                if len(declaration)>1 and declaration[1]=='(':
                    declaration=declaration[paired(declaration,1)+1:]
                else: declaration=declaration[1:]
            if '(' in declaration and ('virtual' in declaration or 'override' in declaration):
                op = declaration.index('('); cl = paired(declaration, op)
                method = declaration[op-1] if op else ''
                before = [t for t in declaration[:op-1] if t != 'virtual' and t != 'UE_API' and not t.endswith('_API')]
                after = declaration[cl+1:]
                parameters = []
                for part in split(declaration[op+1:cl]):
                    if '=' in part: part=part[:part.index('=')]
                    if part == ['void']: continue
                    if part and IDENTIFIER.fullmatch(part[-1]) and len(part)>1: part=part[:-1]
                    parameters.append(spelling(part))
                record['methods'].append(dict(name=method, result=spelling(before), parameters=parameters,
                    const='const' in after, access=access, final='final' in after,
                    pure='PURE_VIRTUAL' in after or '=' in after, unsupported=[t for t in after if t not in ('const','override','final')],
                    header=header, owner=name))
            if tokens[k] == '{': k = paired(tokens,k,'{','}')
            k += 1; begin = k
        classes[name] = record
        i = end+1
    return classes


def read_config(project, *, allow_batch=False):
    path = project / CONFIG
    if not path.is_file(): return []
    parser = configparser.ConfigParser(interpolation=None, strict=True)
    parser.optionxform = str
    parser.read_string(path.read_text(encoding='utf-8-sig'))
    is_batch = SECTION in parser and parser[SECTION].get('SchemaVersion') == '2'
    if is_batch and not allow_batch:
        raise ValueError('script-virtual-batch-config: batch source generation requires project refresh/configure')
    fields = {'SchemaVersion', 'Adapters', 'Batches'} if is_batch else {'SchemaVersion', 'Adapters'}
    if parser.defaults() or SECTION not in parser or set(parser[SECTION]) != fields or parser[SECTION]['SchemaVersion'] not in ('1', '2'):
        raise ValueError('script-virtual-config: expected SchemaVersion=1 and Adapters')
    ids = [s.strip() for s in parser[SECTION]['Adapters'].split(',') if s.strip()]
    if len(ids) != len(set(ids)) or any(not IDENTIFIER.fullmatch(s) for s in ids):
        raise ValueError('script-virtual-config: invalid or duplicate adapter identifier')
    batches = [s.strip() for s in parser[SECTION].get('Batches', '').split(',') if s.strip()]
    if set(parser.sections()) != {SECTION, *(SECTION+'.'+s for s in ids), *(SECTION+'.Batch.'+s for s in batches)}:
        raise ValueError('script-virtual-config: unknown or unlisted adapter section')
    result = []
    identities = set()
    for name in ids:
        section=parser[SECTION+'.'+name]
        if set(section) != set(FIELDS): raise ValueError('script-virtual-config: '+name+' requires '+', '.join(FIELDS))
        item=dict(section); item['id']=name
        item['interfaces']=sorted(s.strip() for s in item['Interfaces'].split(',') if s.strip())
        if len(item['interfaces']) != len(set(item['interfaces'])): raise ValueError('script-virtual-config: duplicate interface')
        for path_name in [item['NativeClass'], *item['interfaces']]:
            if not re.fullmatch(r'/Script/[A-Za-z_][A-Za-z0-9_]*\.[A-Za-z_][A-Za-z0-9_]*',path_name):
                raise ValueError('script-virtual-config: expected exact reflected class/interface path')
        if not IDENTIFIER.fullmatch(item['NativeType']): raise ValueError('script-virtual-config: invalid NativeType')
        if item['NativeType'][1:] != item['NativeClass'].split('.')[-1]: raise ValueError('script-virtual-config: NativeType differs from NativeClass')
        identity=(item['NativeClass'],tuple(item['interfaces']))
        if identity in identities: raise ValueError('script-virtual-config: duplicate native/interface set')
        identities.add(identity)
        item['configuration']=''.join(key+'='+section[key]+'\n' for key in FIELDS)
        item['headers']=json.loads(item['Headers'])
        item['virtuals']=json.loads(item['Virtuals'])
        if not item['virtuals'] or not all(isinstance(v,str) for v in item['virtuals']): raise ValueError('script-virtual-config: Virtuals must list exact qualified signatures')
        result.append(item)
    return result


def signature(method):
    return method['result']+' '+method['owner']+'::'+method['name']+'('+', '.join(method['parameters'])+')'+(' const' if method['const'] else '')


def as_type(native, result=False):
    if native in ('void','bool','FName','FGameplayTag') and (result or native not in ('void','bool')): return native
    if not result and re.fullmatch(r'[UA][A-Za-z0-9_]+\*',native): return native[:-1]
    raise ValueError('script-virtual-unsupported-type: '+native+'; supported arguments: UObject pointers, FName/FGameplayTag by value; returns: void/bool/FName/FGameplayTag; references are unsupported')


def game_link_type(project, engine, target):
    """Recognize simple target rules; unfamiliar C# must retain modular checks."""
    if not re.fullmatch(r'[A-Za-z_][A-Za-z0-9_]*', target): return None
    path = project / 'Source' / (target + '.Target.cs')
    rules = engine / 'Engine/Source/Programs/UnrealBuildTool/Configuration/Rules/TargetRules.cs'
    # SOLOAS-COMPAT-BEGIN(5.7) Read the former UBT rules location [test: AutoBindBuildTool.test_project_bindings] [id: CS.Compatibility.AutoBind.ScriptVirtualOverrides.TargetRulesPath]
    if not rules.is_file():
        rules = engine / 'Engine/Source/Programs/UnrealBuildTool/Configuration/TargetRules.cs'
    # SOLOAS-COMPAT-END
    try:
        text = path.read_text(encoding='utf-8-sig')
        default = rules.read_text(encoding='utf-8-sig')
    except OSError:
        return None
    text = re.sub(r'//[^\n]*|/\*.*?\*/', '', text, flags=re.S)
    if not re.search(r'\bclass\s+' + re.escape(target) + r'Target\s*:\s*TargetRules\b', text): return None
    code = re.sub(r'(?m)^\s*#.*$', '', text)
    if re.search(r'\b(?:if|else|switch|for|foreach|while|do|try|catch|bShouldCompileAsDLL)\b', code): return None
    calls = re.findall(r'\b([A-Za-z_]\w*)\s*\(', re.sub(r'"(?:\\.|[^"\\])*"', '""', text))
    if any(call not in (target + 'Target', 'base', 'Add', 'AddRange') for call in calls): return None
    if re.search(r'(?<!ExtraModuleNames\.)\bAdd(?:Range)?\s*\(', code): return None
    depth = 0
    for line in text.splitlines():
        if re.match(r'\s*#\s*(?:if|ifdef|ifndef)\b', line): depth += 1
        elif re.match(r'\s*#\s*endif\b', line): depth -= 1
        elif depth and re.search(r'\b(?:Type|LinkType)\s*=', line): return None
        if depth < 0: return None
    if depth: return None
    types = re.findall(r'\bType\s*=\s*TargetType\.(\w+)\s*;', text)
    if types != ['Game'] or len(re.findall(r'\bType\s*=', text)) != 1: return None
    link_assignments = re.findall(r'\bLinkType\s*=\s*TargetLinkType\.(Monolithic|Modular|Default)\s*;', text)
    if len(re.findall(r'\bLinkType\b', text)) != len(link_assignments) or len(link_assignments) > 1: return None
    if link_assignments and link_assignments[0] != 'Default': return link_assignments[0]
    if re.search(r'get\s*=>\s*\(LinkTypePrivate\s*!=\s*TargetLinkType\.Default\)\s*\?\s*LinkTypePrivate\s*:\s*\(\(Type\s*==\s*global::UnrealBuildTool\.TargetType\.Editor\)\s*\?\s*TargetLinkType\.Modular\s*:\s*TargetLinkType\.Monolithic\)', default):
        return 'Monolithic'
    return None


def batch_inventory(ir, modules, base=None, link_type=None):
    """Inventory eligible slots from a complete collector IR; no code is emitted here."""
    if (ir.get('complete') is not True or not isinstance(ir.get('symbols'), list)
            or not isinstance(ir.get('inheritanceEdges'), list)):
        raise ValueError('script-virtual-batch: complete collector IR required')
    if not modules or not set(modules) <= set(ir.get('modules', [])):
        raise ValueError('script-virtual-batch: module selection is empty or incomplete')
    if (ir.get('collectionScope') != 'full-public-headers'
            or any(ir.get('moduleCompleteness', {}).get(module) is not True for module in modules)):
        raise ValueError('script-virtual-batch: selected modules need complete public-header collection')
    symbols = ir['symbols']
    types, facets = {}, {}
    for symbol in symbols:
        if symbol.get('kind') != 'type' or not symbol.get('definition'): continue
        name = symbol['canonicalName']
        if name in types and any(types[name].get(k) != symbol.get(k) for k in ('usr', 'declaringModule', 'headerPath', 'reflectionPath')):
            raise ValueError('script-virtual-batch: conflicting native type identity: ' + name)
        types[name] = symbol
    for facet in ir.get('typeFacets', []):
        if not facet.get('definition'): continue
        name = facet['canonicalName']
        if name in facets and any(facets[name].get(k) != facet.get(k) for k in
                                  ('usr', 'declaringModule', 'headerPath', 'virtualScanCompleteKnown', 'virtualScanComplete')):
            raise ValueError('script-virtual-batch: conflicting virtual scan identity: ' + name)
        facets[name] = facet
    parents = {}
    for edge in ir.get('inheritanceEdges', []):
        parents.setdefault(edge['derivedCanonicalName'], []).append(edge)
    methods, declarations = {}, {}
    for symbol in symbols:
        if symbol.get('kind') == 'method':
            declarations.setdefault(symbol.get('owner'), []).append(symbol)
            if symbol.get('virtual'):
                methods.setdefault(symbol.get('owner'), []).append(symbol)

    def ancestry(name):
        visited, missing, stack = set(), set(), [name]
        while stack:
            current = stack.pop()
            if current in visited:
                continue
            visited.add(current)
            if current not in types:
                missing.add(current)
                continue
            for edge in parents.get(current, []):
                if not edge.get('resolvedKnown') or not edge.get('resolved') or edge.get('templateDependent'):
                    missing.add(edge.get('baseCanonicalName', '<unknown>'))
                else:
                    stack.append(edge['baseCanonicalName'])
        return visited, sorted(missing)

    def reason(symbol):
        if symbol.get('reflectionKind') == 'UFUNCTION': return 'reflected-ufunction'
        if symbol.get('finalDetection') != 'cxx-final-attr': return 'final-status-unknown'
        if symbol.get('final'): return 'final'
        if symbol.get('pureVirtualKnown') is not True: return 'pure-status-unknown'
        if symbol.get('pureVirtual'): return 'pure-virtual'
        if symbol.get('templateDependent') or symbol.get('templateInstantiated'): return 'template'
        if symbol.get('deleted') or symbol.get('variadic'): return 'deleted-or-variadic'
        if symbol.get('refQualifier') != 0 or symbol.get('exceptionSpecification') != 0:
            return 'unsupported-or-unknown-qualifier'
        if symbol.get('access') not in ('public', 'protected'): return 'private-base-implementation-inaccessible'
        try:
            spelling = lambda t: re.sub(r'\s*\*\s*', '*', t.get('sourceSpelling', ''))
            as_type(spelling(symbol['returnType']), True)
            for p in symbol.get('parameters', []): as_type(spelling(p['type']))
        except (KeyError, ValueError):
            return 'unsupported-abi'
        return ''

    def derives(child, ancestor):
        pending, seen = [child], set()
        while pending:
            current = pending.pop()
            if current == ancestor: return True
            if current in seen: continue
            seen.add(current)
            pending.extend(edge['baseCanonicalName'] for edge in parents.get(current, [])
                           if edge.get('resolvedKnown') and edge.get('resolved') and not edge.get('templateDependent'))
        return False

    def linkable(symbol):
        owner = types.get(symbol.get('owner'), {})
        return (link_type == 'Monolithic' or symbol.get('inline') is True or symbol.get('dllLinkage') is True or symbol.get('exported') is True
                or owner.get('dllLinkage') is True or owner.get('exported') is True)

    def closure_reason(name, slots):
        own = declarations.get(name, [])
        constructors = [s for s in own if s.get('declarationKind') == 'Constructor']
        def params(s):
            return [p.get('type', {}).get('canonicalName', '') for p in s.get('parameters', [])]
        initializers = [s for s in constructors if len(params(s)) == 1 and 'FObjectInitializer' in params(s)[0]]
        defaults = [s for s in constructors if not params(s)]
        helper = [s for s in constructors if len(params(s)) == 1 and 'FVTableHelper' in params(s)[0]]
        destructors = [s for s in own if s.get('declarationKind') == 'Destructor']
        for label, group in (('constructor', initializers or defaults), ('vtable-constructor', helper), ('destructor', destructors)):
            if (len(group) != 1 or group[0].get('access') not in ('public', 'protected')
                    or not linkable(group[0])):
                return label + '-not-linkable: ' + name
        groups = {}
        for s in slots:
            if s.get('declarationKind') == 'Destructor': continue
            key = (s['canonicalName'].rsplit('::', 1)[-1], s.get('parameterSignature', ''))
            groups.setdefault(key, []).append(s)
        for group in groups.values():
            winners = [s for s in group if all(derives(s['owner'], other['owner']) for other in group)]
            if len(winners) != 1: return 'vtable-slot-ambiguous: ' + group[0]['canonicalName']
            if not linkable(winners[0]): return 'vtable-slot-not-linkable: ' + winners[0]['canonicalName']
        return ''

    rows = []
    for name, cls in sorted(types.items()):
        if cls.get('reflectionKind') != 'UCLASS' or cls.get('declaringModule') not in modules:
            continue
        if 'batchSelectedTypes' in ir and name not in ir['batchSelectedTypes']:
            continue
        ancestors, missing = ancestry(name)
        if base and base not in ancestors: continue
        incomplete_scan = any(not facets.get(owner, {}).get('virtualScanCompleteKnown')
                              or not facets.get(owner, {}).get('virtualScanComplete') for owner in ancestors if owner in types)
        module_type = ir.get('moduleSelection', {}).get('effectiveModuleTypes', {}).get(cls['declaringModule'])
        class_reason = ('module-target-unknown' if not module_type
                        else 'module-not-runtime' if module_type not in ('Runtime', 'RuntimeNoCommandlet', 'RuntimeAndProgram')
                        else 'virtual-scan-unknown' if incomplete_scan
                        else 'final-status-unknown' if cls.get('finalDetection') != 'cxx-final-attr'
                        else 'final-class' if cls.get('final') else 'incomplete-inheritance' if missing else '')
        slots = [s for owner in sorted(ancestors) for s in methods.get(owner, [])]
        if not class_reason:
            class_reason = closure_reason(name, slots)
        groups = {}
        for symbol in slots:
            groups.setdefault(symbol['canonicalName'].rsplit('::', 1)[-1], []).append(symbol)
        results = []
        for symbol in sorted(slots, key=lambda s: (s['canonicalName'], s.get('parameterSignature', ''))):
            method_name = symbol['canonicalName'].rsplit('::', 1)[-1]
            group = groups[method_name]
            signatures = {item.get('parameterSignature', '') for item in group}
            winners = [item for item in group if all(derives(item['owner'], other['owner']) for other in group)]
            if len(signatures) > 1:
                why = 'overload-unsupported'
            elif len(winners) != 1:
                why = 'ambiguous-inherited-slot'
            elif symbol is not winners[0]:
                results.append(dict(method=symbol['canonicalName'], signature=symbol.get('parameterSignature', ''),
                                    status='shadowed', reason='represented-by-derived-slot'))
                continue
            else:
                why = ('final-inherited-slot' if any(item.get('final') for item in group) else '') or reason(symbol) or class_reason
            results.append(dict(method=symbol['canonicalName'], signature=symbol.get('parameterSignature', ''),
                                status='rejected' if why else 'eligible', reason=why))
        rows.append(dict(nativeType=name, nativeClass=cls.get('reflectionPath', ''), module=cls['declaringModule'],
                         status='rejected' if class_reason else 'eligible', reason=class_reason,
                         missingBases=missing, methods=results))
    return rows


def batch_scopes(project, ir, descriptors):
    """Read batch inventory scopes; production expansion remains a separate gate."""
    parser = configparser.ConfigParser(interpolation=None, strict=True)
    parser.optionxform = str
    parser.read_string((project / CONFIG).read_text(encoding='utf-8-sig'))
    if (parser.defaults() or SECTION not in parser or set(parser[SECTION]) != {'SchemaVersion', 'Adapters', 'Batches'}
            or parser[SECTION]['SchemaVersion'] != '2'):
        raise ValueError('script-virtual-batch-config: expected schema 2, Adapters and Batches')
    adapters = [x.strip() for x in parser[SECTION]['Adapters'].split(',') if x.strip()]
    batches = [x.strip() for x in parser[SECTION]['Batches'].split(',') if x.strip()]
    if (not batches or len(set(adapters)) != len(adapters) or len(set(batches)) != len(batches)
            or any(not IDENTIFIER.fullmatch(x) for x in adapters + batches)):
        raise ValueError('script-virtual-batch-config: invalid or duplicate scope')
    expected = {SECTION, *(SECTION+'.'+x for x in adapters), *(SECTION+'.Batch.'+x for x in batches)}
    if set(parser.sections()) != expected:
        raise ValueError('script-virtual-batch-config: unknown or missing section')
    plugins = {}
    for path in descriptors:
        data = json.loads(path.read_text(encoding='utf-8-sig'))
        if path.stem in plugins: raise ValueError('script-virtual-batch-config: duplicate plugin descriptor')
        plugins[path.stem] = [m['Name'] for m in data.get('Modules', [])]
    scopes = []
    for name in batches:
        section = parser[SECTION+'.Batch.'+name]
        if set(section) != {'Mode', 'Names', 'Base', 'Limit'}:
            raise ValueError('script-virtual-batch-config: scope requires Mode, Names, Base and Limit')
        names = json.loads(section['Names'])
        if not isinstance(names, list) or any(not isinstance(n, str) or not IDENTIFIER.fullmatch(n) for n in names) or len(set(names)) != len(names):
            raise ValueError('script-virtual-batch-config: Names must be unique identifiers')
        mode = section['Mode']
        skipped_modules = []
        if mode == 'SelectedPlugins':
            if names: raise ValueError('script-virtual-batch-config: SelectedPlugins requires empty Names')
            if not plugins: raise ValueError('script-virtual-batch-config: selected plugin descriptors missing')
            selected = set(ir.get('moduleSelection', {}).get('selectedModules', []))
            modules = sorted({module for values in plugins.values() for module in values if module in selected})
        elif mode == 'Modules':
            modules = names
            if set(modules) - set(ir.get('modules', [])):
                raise ValueError('script-virtual-batch-config: explicit module absent from collector IR')
        elif mode == 'Plugins':
            if not names or any(n not in plugins for n in names):
                raise ValueError('script-virtual-batch-config: plugin descriptor missing')
            declared = {m for plugin in names for m in plugins[plugin]}
            selected = set(ir.get('moduleSelection', {}).get('selectedModules', []))
            modules = sorted(declared & selected)
            skipped_modules = sorted(declared - selected)
            if set(modules) - set(ir.get('modules', [])):
                raise ValueError('script-virtual-batch-config: plugin module absent from collector IR')
            if not modules:
                raise ValueError('script-virtual-batch-config: plugin has no selected modules')
        else:
            raise ValueError('script-virtual-batch-config: unknown Mode')
        base = section['Base'].strip()
        if not re.fullmatch(r'[1-9][0-9]*', section['Limit']):
            raise ValueError('script-virtual-batch-config: Limit must be a positive integer')
        if base and not IDENTIFIER.fullmatch(base): raise ValueError('script-virtual-batch-config: invalid Base')
        if base and not any(s.get('kind') == 'type' and s.get('canonicalName') == base for s in ir['symbols']):
            raise ValueError('script-virtual-batch-config: base absent from collector IR')
        scopes.append(dict(name=name, modules=modules, skippedModules=skipped_modules, base=base or None, limit=int(section['Limit'])))
    return scopes


def verify_inventory_headers(ir, modules, project, engine):
    """Match each selected collected header to the collector's source digest."""
    counts = {name: 0 for name in modules}
    for header in ir.get('headers', []):
        module = header.get('module')
        if module not in counts or header.get('status') != 'collected': continue
        name = header.get('header', '')
        relative = PurePosixPath(name)
        if not name or relative.is_absolute() or '..' in relative.parts or str(relative) != name or '\\' in name:
            raise ValueError('script-virtual-batch: unsafe header path')
        root = engine if name.startswith('Engine/') else project
        path = root.joinpath(*relative.parts)
        if not path.resolve().is_relative_to(root.resolve()):
            raise ValueError('script-virtual-batch: header escapes source root')
        expected = header.get('includedHeadersSha256', {}).get(name)
        if not isinstance(expected, str) or not re.fullmatch(r'[0-9a-f]{64}', expected):
            raise ValueError('script-virtual-batch: header digest unavailable: ' + name)
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError('script-virtual-batch: header digest mismatch: ' + name)
        counts[module] += 1
    if any(not count for count in counts.values()):
        raise ValueError('script-virtual-batch: selected module has no verified headers')
    return counts


def verify_inventory_closure(ir, modules, project, engine):
    """Authenticate the collector's complete include closure before source emission."""
    expected = {}
    for header in ir.get('headers', []):
        if header.get('module') not in modules or header.get('status') != 'collected': continue
        includes = header.get('includedHeadersSha256')
        if not isinstance(includes, dict) or not includes:
            raise ValueError('script-virtual-batch: transitive header digests unavailable')
        for name, sha in includes.items():
            relative = PurePosixPath(name)
            if (not name or relative.is_absolute() or '..' in relative.parts or str(relative) != name
                    or '\\' in name or not isinstance(sha, str) or not re.fullmatch(r'[0-9a-f]{64}', sha)):
                raise ValueError('script-virtual-batch: unsafe closure entry')
            if name in expected and expected[name] != sha:
                raise ValueError('script-virtual-batch: conflicting closure digest: ' + name)
            expected[name] = sha
    if not expected: raise ValueError('script-virtual-batch: empty include closure')
    def check(item):
        name, sha = item
        root = engine if name.startswith('Engine/') else project
        path = root.joinpath(*PurePosixPath(name).parts)
        if not path.resolve().is_relative_to(root.resolve()) or not path.is_file(): return name
        return None if hashlib.sha256(path.read_bytes()).hexdigest() == sha else name
    # Independent file digests are parallel; ordered map gives deterministic errors.
    with ThreadPoolExecutor(max_workers=min(32, (os.cpu_count() or 1) + 4)) as pool:
        failures = [name for name in pool.map(check, sorted(expected.items())) if name]
    if failures: raise ValueError('script-virtual-batch: include closure mismatch: ' + failures[0])
    return len(expected)


def collect_batch_ancestors(ir, engine, database, helper, output, tool_version, modules, jobs):
    """Collect missing ancestor declarations from already-observed include headers."""
    import module_collect as collector
    result = dict(ir, headers=list(ir['headers']), symbols=list(ir['symbols']),
                  inheritanceEdges=list(ir.get('inheritanceEdges', [])), typeFacets=list(ir.get('typeFacets', [])))
    result['batchSelectedTypes'] = sorted(s['canonicalName'] for s in ir['symbols']
        if s.get('kind') == 'type' and s.get('definition') and s.get('reflectionKind') == 'UCLASS'
        and s.get('declaringModule') in modules)
    attempted, session = set(), collector.launcher.CollectionSession()
    output.mkdir(parents=True, exist_ok=True)
    while True:
        definitions = {s['canonicalName'] for s in result['symbols'] if s.get('kind') == 'type' and s.get('definition')}
        facets = {s['canonicalName'] for s in result['typeFacets'] if s.get('definition')
                  and s.get('virtualScanCompleteKnown') and s.get('virtualScanComplete')}
        edges = {}
        for edge in result['inheritanceEdges']:
            edges.setdefault(edge['derivedCanonicalName'], []).append(edge['baseCanonicalName'])
        missing, pending, seen = set(), list(result['batchSelectedTypes']), set()
        while pending:
            name = pending.pop()
            if name in seen: continue
            seen.add(name)
            if name not in definitions or name not in facets:
                missing.add(name)
            pending.extend(edges.get(name, []))
        if not missing: break
        candidates = [c for c in collector.definition_supporting_headers(engine, missing, result['headers'], jobs=jobs)
                      if c['header'] not in attempted]
        if not candidates: break
        attempted.update(c['header'] for c in candidates)
        def collect(candidate):
            header = candidate['header']
            witness = next(h for h in result['headers'] if h.get('status') == 'collected'
                           and (h['header'] == header or header in h.get('includedHeaders', [])))
            context = witness.get('batchConsumerModule', witness['module'])
            selector = collector.command_for(database, context, ir['target'])
            destination = output / (hashlib.sha256(header.encode()).hexdigest()[:20] + '.json')
            command = [sys.executable, str(collector.HERE / 'launcher.py'), '--compile-commands', str(database),
                '--tu-selector', selector, '--header', str(engine/header), '--header-root', str(engine),
                '--module', context, '--declaring-module', candidate['module'], '--engine-profile', ir['engineProfile'],
                '--target', ir['target'], '--platform', 'Win64', '--config', 'Development',
                '--engine-provenance', ir['engineProfile'], '--ubt-provenance', 'GenerateClangDatabase-consumer-v1',
                '--tool-version', tool_version, '--helper', str(helper), '--output', str(destination), '--timeout', '120']
            completed = session.run(command)
            if completed.returncode:
                raise ValueError('script-virtual-batch: ancestor collection failed: '+header)
            document = collector.read(destination)
            record = dict(module=candidate['module'], header=header, status='collected',
                batchSupport=True, batchConsumerModule=context, contract=document['contract'],
                includedHeaders=document.get('includedHeaders', []),
                includedHeadersSha256=document.get('includedHeadersSha256', {}))
            return (record, document['symbols'], document.get('inheritanceEdges', []), document.get('typeFacets', []))
        with ThreadPoolExecutor(max_workers=collector.launcher.collection_jobs(jobs)) as pool:
            collected = list(pool.map(collect, candidates))
        for header, symbols, inherited, facets in collected:
            result['headers'].append(header)
            merged = {collector.identity(value): value for value in result['symbols']}
            for value in symbols:
                key = collector.identity(value)
                if key in merged and any(merged[key].get(fact) != value.get(fact) for fact in ('parameterSignature', 'access')):
                    raise ValueError('script-virtual-batch: conflicting ancestor declaration: '+key)
                merged[key] = value
            result['symbols'] = [merged[key] for key in sorted(merged)]
            for key, values in (('inheritanceEdges', inherited), ('typeFacets', facets)):
                result[key].extend(value for value in values if value not in result[key])
    return result


def contract(project, engine, adapters, slot_rejections=None):
    inputs={}
    for item in adapters:
        classes={}
        includes={}
        modules=set()
        for header in item['headers']:
            if set(header) != {'root','path','include','module'} or header['root'] not in ('project','engine'):
                raise ValueError('script-virtual-config: Headers require root/path/include/module')
            for key in ('path','include'):
                value=header[key]; path=PurePosixPath(value)
                if path.is_absolute() or '..' in path.parts or str(path)!=value or not re.fullmatch(r'[A-Za-z0-9_./-]+',value):
                    raise ValueError('script-virtual-config: unsafe header '+key)
            if not IDENTIFIER.fullmatch(header['module']): raise ValueError('script-virtual-config: invalid module')
            root=project if header['root']=='project' else engine
            path=root/header['path']; data=path.read_bytes()
            inputs[(header['root'],header['path'])]=dict(root=header['root'],path=header['path'],sha256=hashlib.sha256(data).hexdigest())
            observed=collect_header(data.decode('utf-8-sig'),header)
            for name,record in observed.items():
                if name in classes: raise ValueError('script-virtual-unsupported: duplicate native definition '+name)
                classes[name]=record; includes[name]=header['include']
            modules.add(header['module'])
        roots=[item['NativeType'],*['I'+path.split('.')[-1] for path in item['interfaces']]]
        reachable=set()
        def visit(name):
            if name in reachable:return
            if name not in classes: raise ValueError('script-virtual-native-declaration-missing: include the declaration header for '+name)
            reachable.add(name)
            if classes[name]['final']: raise ValueError('script-virtual-final-class: '+name)
            for base in classes[name]['bases']:
                if base in classes or (base not in ('UObject','UInterface') and base.startswith(('U','A'))):visit(base)
        visit(roots[0])
        native_owners=set(reachable)
        for root in roots[1:]:visit(root)
        methods=[]
        for requested in item['virtuals']:
            try:
                matches=[m for name in reachable for m in classes[name]['methods'] if re.sub(r'\s+','',signature(m))==re.sub(r'\s+','',requested)]
                if len(matches)!=1: raise ValueError('script-virtual-signature-missing-or-ambiguous: '+requested)
                method=dict(matches[0])
                if method['access'] not in ('public','protected'):raise ValueError('script-virtual-private: base implementation cannot be called: '+requested)
                if method['final']:raise ValueError('script-virtual-final: '+requested)
                if method['pure']:raise ValueError('script-virtual-pure: '+requested)
                if method['unsupported']:raise ValueError('script-virtual-unsupported-qualifier: '+requested+' '+str(method['unsupported']))
                method['asReturn']=as_type(method['result'],True)
                method['asParameters']=[as_type(p) for p in method['parameters']]
                if any(m['name']==method['name'] for m in methods):raise ValueError('script-virtual-overload-unsupported: '+method['name'])
                # Any derived declaration with the same slot must agree; no bypass of final.
                for name in reachable:
                    for other in classes[name]['methods']:
                        if other['name']==method['name'] and other['parameters']==method['parameters'] and other['const']==method['const'] and other['final']:
                            raise ValueError('script-virtual-final: '+signature(other))
                methods.append(method)
            except ValueError as error:
                if slot_rejections is None: raise
                slot_rejections[requested] = str(error)
        item.update(methods=methods,nativeOwners=sorted(native_owners),extraInterfaces=[i for i in item['interfaces'] if 'I'+i.split('.')[-1] not in native_owners],includes=sorted(set(h['include'] for h in item['headers'])),modules=sorted(modules),cpp=item['NativeType'][0]+'ASAB'+item['id']+'Shim')
    return list(inputs.values())


def is_batch(adapter):
    return adapter['configuration'].startswith('BATCH-SHA1:')


def override_slots(adapters, *, batch=False):
    """Slots the verified adapters override, as plain JSON-able records.

    The runtime skips an override whose slot is already a script-visible native
    method with the same name, parameter types and constness (return type and
    declaring class are not part of that identity). Slots of explicitly configured
    adapters (batch=False) are kept free of native call bindings, see
    plugin_coverage.script_virtual_slot_exclusions. Batch slots (batch=True) are
    only reported when a call binding shadows them.
    Adapters must have been through contract() so that `methods` and `nativeOwners`
    (the native class chain read from their headers) are present.
    """
    slots = {(adapter['NativeType'], method['name'], tuple(re.sub(r'\s+', '', p) for p in method['parameters']),
              bool(method['const']), tuple(adapter['nativeOwners']))
             for adapter in adapters if is_batch(adapter) == batch for method in adapter['methods']}
    return [dict(nativeType=native, name=name, parameters=list(parameters), const=const, owners=list(owners))
            for native, name, parameters, const, owners in sorted(slots)]


def batch_candidates(project, engine, ir, game_ir, scopes, module_plugins, configuration, game_link_type=None):
    """Create fail-closed exact adapters from fully authenticated batch inputs."""
    import module_collect as collector
    import project_selection as selection
    owners = selection.HeaderOwners(project, engine, collector.read)
    modules = sorted({module for scope in scopes for module in scope['modules']})
    if not ir.get('engineProfile') or ir.get('engineProfile') != game_ir.get('engineProfile'):
        raise ValueError('script-virtual-batch: Editor and Game profiles differ')
    module_types = ir.get('moduleSelection', {}).get('effectiveModuleTypes', {})
    game_modules = [name for name in modules if module_types.get(name) in ('Runtime', 'RuntimeNoCommandlet', 'RuntimeAndProgram')]
    helper_digests = set()
    for source, required_modules, target in ((ir, modules, 'AutoBindCoverageEditor'),
                                             (game_ir, game_modules, 'AutoBindCoverage')):
        if source.get('complete') is not True or source.get('collectionScope') != 'full-public-headers':
            raise ValueError('script-virtual-batch: complete Editor and Game inputs required')
        if source.get('target') != target:
            raise ValueError('script-virtual-batch: collector target differs from lane')
        if required_modules:
            if any(source.get('moduleCompleteness', {}).get(name) is not True for name in required_modules):
                raise ValueError('script-virtual-batch: selected target modules are incomplete')
            verify_inventory_headers(source, required_modules, project, engine)
            verify_inventory_closure(source, required_modules, project, engine)
            for header in source.get('headers', []):
                if (header.get('module') not in required_modules and not header.get('batchSupport')) or header.get('status') != 'collected': continue
                proof = header.get('contract', {})
                helper = proof.get('toolSha256', '')
                if (proof.get('digestVerification') != 'launcher-verified-v1'
                        or proof.get('engineProfile') != source['engineProfile'] or proof.get('target') != target
                        or proof.get('targetModule') != header.get('batchConsumerModule', header['module'])
                        or proof.get('declaringModule') != header['module']
                        or proof.get('headerPath') != header.get('header')
                        or proof.get('inputDigest') != header.get('includedHeadersSha256', {}).get(header.get('header'))
                        or not re.fullmatch(r'[0-9a-f]{64}', helper)):
                    raise ValueError('script-virtual-batch: collector header contract is not authenticated')
                helper_digests.add(helper)
    if len(helper_digests) != 1:
        raise ValueError('script-virtual-batch: Editor and Game helper identities differ')
    types = {s['canonicalName']: s for s in ir['symbols'] if s.get('kind') == 'type' and s.get('definition')}
    symbols = {(s['canonicalName'], s.get('parameterSignature', '')): s for s in ir['symbols'] if s.get('kind') == 'method'}
    game_types = {s['canonicalName']: s for s in game_ir['symbols'] if s.get('kind') == 'type' and s.get('definition')}
    game_symbols = {(s['canonicalName'], s.get('parameterSignature', '')): s for s in game_ir['symbols'] if s.get('kind') == 'method'}
    edges, edge_records, game_edge_records = {}, {}, {}
    for edge in ir['inheritanceEdges']:
        edges.setdefault(edge['derivedCanonicalName'], []).append(edge['baseCanonicalName'])
        edge_records.setdefault(edge['derivedCanonicalName'], []).append(edge)
    for edge in game_ir['inheritanceEdges']:
        game_edge_records.setdefault(edge['derivedCanonicalName'], []).append(edge)
    adapters, report, identities = [], [], set()
    def reject(row, reason):
        row.update(status='rejected', reason=reason)
        for method in row['methods']:
            if method['status'] == 'eligible': method.update(status='rejected', reason=reason)
    for scope in scopes:
        scope_start = len(adapters)
        scope_game_modules = [name for name in scope['modules'] if name in game_modules]
        game_rows = ({row['nativeType']: row for row in batch_inventory(game_ir, scope_game_modules, scope['base'], game_link_type)}
                     if scope_game_modules else {})
        for row in batch_inventory(ir, scope['modules'], scope['base']):
            row = dict(scope=scope['name'], **row)
            report.append(row)
            selected = [m for m in row['methods'] if m['status'] == 'eligible']
            if row['reason']: continue
            if not selected:
                row.update(status='rejected', reason='no-supported-virtuals'); continue
            ancestors, stack = set(), [row['nativeType']]
            while stack:
                name = stack.pop()
                if name in ancestors: continue
                ancestors.add(name)
                stack.extend(edges.get(name, []))
            try:
                game_row = game_rows.get(row['nativeType'])
                if row['nativeType'] not in game_types or not game_row or game_row['reason']:
                    detail = game_row['reason'] if game_row else row['nativeType']
                    raise ValueError('game-class-unavailable: '+detail)
                # Check the whole effective closure in both targets: a pure slot
                # present in just one target still makes the adapter abstract.
                for lane_row, lane_symbols in ((row, symbols), (game_row, game_symbols)):
                    inherited = [lane_symbols[(entry['method'], entry['signature'])]
                                 for entry in lane_row['methods'] if entry['status'] != 'shadowed']
                    if any(s.get('pureVirtualKnown') is not True for s in inherited):
                        raise ValueError('pure-status-unknown')
                    if any(s.get('pureVirtual') for s in inherited):
                        raise ValueError('abstract-slot-unresolved')
                def inheritance(index):
                    relevant, pending, visited = [], [row['nativeType']], set()
                    while pending:
                        current = pending.pop()
                        if current in visited: continue
                        visited.add(current)
                        for edge in index.get(current, []):
                            relevant.append(tuple(edge.get(key) for key in ('derivedCanonicalName', 'baseCanonicalName',
                                'access', 'virtual', 'virtualKnown', 'resolved', 'resolvedKnown', 'templateDependent')))
                            pending.append(edge['baseCanonicalName'])
                    return sorted(relevant)
                if (game_row['nativeClass'] != row['nativeClass']
                        or inheritance(edge_records) != inheritance(game_edge_records)):
                    raise ValueError('game-virtual-closure-differs: '+row['nativeType'])
                game_methods = {(m['method'], m['signature']): m for m in game_row['methods']}
                def common_slot(method):
                    key = (method['method'], method['signature'])
                    if game_methods.get(key, {}).get('status') != 'eligible': return False
                    source, counterpart = symbols[key], game_symbols[key]
                    return (all(source.get(k) == counterpart.get(k) for k in
                                ('access', 'final', 'pureVirtual', 'pureVirtualKnown', 'refQualifier',
                                 'exceptionSpecification', 'templateDependent', 'templateInstantiated',
                                 'deleted', 'variadic', 'reflectionKind', 'constMethod', 'returnType'))
                            and [p['type'] for p in source.get('parameters', [])]
                            == [p['type'] for p in counterpart.get('parameters', [])])
                selected = [m for m in selected if common_slot(m)]
                for method in row['methods']:
                    if method['status'] == 'eligible' and method not in selected:
                        method.update(status='rejected', reason='game-slot-unavailable-or-ineligible')
                if not selected:
                    raise ValueError('no-common-supported-virtuals')
                headers, interfaces, plugins, dependencies = [], [], set(), {}
                for name in sorted(ancestors):
                    native = types[name]
                    path = native['headerPath']
                    game_native = game_types.get(name)
                    if not game_native or any(native.get(k) != game_native.get(k) for k in ('usr', 'declaringModule', 'headerPath')):
                        raise ValueError('game-ancestor-unavailable-or-different: '+name)
                    marker = '/Public/' if '/Public/' in path else '/Classes/' if '/Classes/' in path else None
                    module = native['declaringModule']
                    root_name = 'engine' if path.startswith('Engine/') else 'project'
                    fact = owners.owner(path, root=root_name, target='Game')
                    if not fact or fact['module'] != module or selection.dependency_unavailable(fact, 'Game'):
                        raise ValueError('dependency-unavailable: '+path)
                    if fact.get('plugin'):
                        if module in module_plugins and module_plugins[module] != fact['plugin']:
                            raise ValueError('plugin-dependency-ambiguous: '+module)
                        plugins.add(fact['plugin'])
                    for key in ('rule', 'descriptor'):
                        if key in fact:
                            dependencies[(root_name, fact[key])] = dict(root=root_name, path=fact[key], sha256=fact[key+'Sha256'])
                    if marker:
                        include = path.split(marker, 1)[1]
                    elif path.startswith('Engine/Source/'):
                        include = path[len('Engine/Source/'):]
                    else:
                        raise ValueError('non-public-header: '+path)
                    headers.append(dict(root=root_name, path=path, include=include, module=module))
                    if name.startswith('I'):
                        reflected = types.get('U'+name[1:], {})
                        if reflected.get('reflectionKind') == 'UINTERFACE' and reflected.get('reflectionPath'):
                            interfaces.append(reflected['reflectionPath'])
                headers = [json.loads(s) for s in sorted({json.dumps(h, sort_keys=True) for h in headers})]
                interfaces.sort()
                native_class = row['nativeClass']
                identity = (native_class, tuple(interfaces))
                if (not re.fullmatch(r'/Script/[A-Za-z_][A-Za-z0-9_]*\.[A-Za-z_][A-Za-z0-9_]*', native_class)
                        or row['nativeType'][1:] != native_class.split('.')[-1] or identity in identities):
                    raise ValueError('native-identity-missing-or-duplicate')
                virtuals, slots_by_signature = [], {}
                for selected_method in selected:
                    s = symbols[(selected_method['method'], selected_method['signature'])]
                    spell = lambda t: re.sub(r'\s*\*\s*', '*', t['sourceSpelling'])
                    unproven = None
                    for parameter in s.get('parameters', []):
                        native = spell(parameter['type'])
                        if native.endswith('*'):
                            parameter_type = native[:-1]
                            if (types.get(parameter_type, {}).get('reflectionKind') != 'UCLASS'
                                    or game_types.get(parameter_type, {}).get('reflectionKind') != 'UCLASS'):
                                unproven = native; break
                    if unproven:
                        selected_method.update(status='rejected', reason='object-parameter-identity-unproven: '+unproven)
                        continue
                    requested = (spell(s['returnType'])+' '+s['canonicalName']+'('
                                    +', '.join(spell(p['type']) for p in s.get('parameters', []))+')'
                                    +(' const' if s.get('constMethod') else ''))
                    virtuals.append(requested)
                    slots_by_signature[requested] = selected_method
                item = dict(id='Batch'+hashlib.sha256((native_class+'|'+','.join(interfaces)).encode()).hexdigest()[:16],
                    NativeClass=native_class, NativeType=row['nativeType'], Interfaces=','.join(interfaces),
                    Headers=json.dumps(headers, separators=(',', ':')), Virtuals=json.dumps(virtuals, separators=(',', ':')),
                    Plugins=','.join(sorted(plugins)), interfaces=interfaces, headers=headers, virtuals=virtuals,
                    configuration='BATCH-SHA1:'+hashlib.sha1(configuration.encode('utf-8')).hexdigest(),
                    dependencyInputs=list(dependencies.values()))
                slot_rejections = {}
                contract(project, engine, [item], slot_rejections)
                for requested, reason in slot_rejections.items():
                    slots_by_signature[requested].update(status='rejected', reason='declaration-unverified: '+reason)
                item['virtuals'] = [v for v in virtuals if v not in slot_rejections]
                item['Virtuals'] = json.dumps(item['virtuals'], separators=(',', ':'))
                if not item['virtuals']:
                    raise ValueError('no-declaration-verified-virtuals')
                identities.add(identity)
                adapters.append(item)
                row.update(status='selected', reason='')
            except (KeyError, OSError, ValueError) as error:
                reject(row, 'declaration-unverified: '+str(error))
        if len(adapters) - scope_start > scope['limit']:
            raise ValueError('script-virtual-batch: scope '+scope['name']+' exceeds Limit; narrow the scope')
    return adapters, report


def quoted(text): return json.dumps(text,ensure_ascii=True)


def render_files(project, engine, adapters=None, batch_report=None, batch_scopes=None):
    if adapters is None: adapters=read_config(project)
    if not adapters:return {},None
    inputs=contract(project,engine,adapters)
    seen = {(item['root'], item['path']) for item in inputs}
    for adapter in adapters:
        for item in adapter.get('dependencyInputs', []):
            if (item['root'], item['path']) not in seen:
                inputs.append(item); seen.add((item['root'], item['path']))
    files={}
    registration=[]
    for adapter in adapters:
        cpp=adapter['cpp']; base=adapter['NativeType']; stem=cpp[1:]
        array='Methods'+adapter['id']; binding='BindNativeCalls'+adapter['id']
        header=['#pragma once',*['#include "'+h+'"' for h in adapter['includes']], '#include "'+stem+'.generated.h"',
            'UCLASS(BlueprintType, Blueprintable, HideDropdown)',
            'class '+MODULE.upper()+'_API '+cpp+' : public '+base+''.join(', public I'+i.split('.')[-1] for i in adapter['extraInterfaces']),
            '{', '    GENERATED_BODY()', 'public:']
        source=['#include "'+stem+'.h"','#include "ScriptVirtuals.h"','#include "AngelscriptBinds.h"','using namespace SoloASCoreExtensions::ScriptVirtuals;', 'namespace {']
        entries=[]; bindings=[]; implementations=[]
        for index,m in enumerate(adapter['methods']):
            name=m['name']; result=m['result']; suffix=' const' if m['const'] else ''
            params=', '.join(t+' Arg'+str(i) for i,t in enumerate(m['parameters']))
            args=', '.join('Arg'+str(i) for i in range(len(m['parameters'])))
            as_params=', '.join(t+' Arg'+str(i) for i,t in enumerate(m['asParameters']))
            decl=m['asReturn']+' '+name+'('+', '.join(m['asParameters'])+')'+suffix
            full_decl=m['asReturn']+' '+name+'('+as_params+')'+suffix
            fallback=(base if m['owner'] in adapter['nativeOwners'] else m['owner'])+'::'+name+'('+args+')'
            returns='return ' if result!='void' else ''
            header+=['    '+result+' Native'+name+'('+params+')'+suffix+' { '+returns+fallback+'; }', '    '+result+' '+name+'('+params+')'+suffix+' override;']
            alias=m['asReturn']+' __SoloASSuper_'+name+'('+as_params+')'+suffix
            bindings+=['    Class.Method('+quoted(alias)+', AS_CALLER(&'+cpp+'::Native'+name+'), '+('Protected' if m['access']=='protected' else 'FAngelscriptType::FBindParams()')+');']
            fallback_source=('protected ' if m['access']=='protected' else '')+full_decl+' __generated { '+returns+'__SoloASSuper_'+name+'('+args+'); }'
            entries+=['    {TEXT('+quoted(m['owner']+'::'+name)+'), '+quoted(decl)+', TEXT('+quoted(fallback_source)+')},']
            impl=[result+' '+cpp+'::'+name+'('+params+')'+suffix,'{']
            impl+=['    if (!IsInGameThread()) '+('return '+fallback+';' if result!='void' else '{ '+fallback+'; return; }')]
            if result!='void':impl+=['    '+result+' Value{};']
            arguments='{}'
            if m['parameters']:
                impl+=['    const FArgument Arguments[] = {'+', '.join('{'+('' if p.endswith('*') else '&')+'Arg'+str(i)+'}' for i,p in enumerate(m['parameters']))+'};'];arguments='Arguments'
            impl+=['    const EResult Result = TryInvoke('+('const_cast<'+cpp+'*>(this)' if m['const'] else 'this')+', '+array+'['+str(index)+'].QualifiedName, '+array+'['+str(index)+'].Declaration, '+arguments+(', &Value' if result!='void' else '')+');']
            impl+=['    '+('return Result == EResult::Succeeded ? Value : '+fallback+';' if result!='void' else 'if (Result != EResult::Succeeded) '+fallback+';'),'}']
            implementations+=impl
        header+=['};']
        source+=['const FMethod '+array+'[] = {',*entries,'};', 'AS_FORCE_LINK const FAngelscriptBinds::FBind '+binding+'(FAngelscriptBinds::EOrder::Late, [] {','    auto Class = FAngelscriptBinds::ExistingClass('+quoted(cpp)+');','    FAngelscriptType::FBindParams Protected; Protected.bProtected = true;',*bindings,'});','}',
            MODULE.upper()+'_API void Register'+adapter['id']+'Adapter() {',
            '    const UClass* Interfaces[] = {'+', '.join('U'+p.split('.')[-1]+'::StaticClass()' for p in adapter['interfaces'])+'};' if adapter['interfaces'] else '',
            '    RegisterAdapter(TEXT('+quoted(adapter['id'])+'), '+base+'::StaticClass(), '+cpp+'::StaticClass(), '+('Interfaces' if adapter['interfaces'] else '{}')+', '+array+', TEXT('+quoted(adapter['configuration'])+'));','}',*implementations]
        files['Source/'+MODULE+'/Public/'+stem+'.h']='\n'.join(header)+'\n'
        files['Source/'+MODULE+'/Private/'+stem+'.cpp']='\n'.join(source)+'\n'
        registration.append(adapter)
    startup=['#include "Modules/ModuleManager.h"','#include "ScriptVirtuals.h"',*['#include "'+a['cpp'][1:]+'.h"' for a in adapters],*['void Register'+a['id']+'Adapter();' for a in adapters],
        'class FScriptVirtualAdapters : public IModuleInterface {', '    void StartupModule() override { FModuleManager::LoadModuleChecked<IModuleInterface>(TEXT("SoloASCoreExtensions")); '+''.join('Register'+a['id']+'Adapter(); ' for a in adapters)+'}',
        '    void ShutdownModule() override { '+''.join('SoloASCoreExtensions::ScriptVirtuals::UnregisterAdapter('+a['cpp']+'::StaticClass()); ' for a in adapters)+'}', '};','IMPLEMENT_MODULE(FScriptVirtualAdapters, '+MODULE+')']
    files['Source/'+MODULE+'/Private/ScriptVirtualAdapters.cpp']='\n'.join(startup)+'\n'
    modules=sorted({m for a in adapters for m in a['modules']})
    plugins=sorted({p.strip() for a in adapters for p in a['Plugins'].split(',') if p.strip()}
                   - {'Angelscript', 'SoloASCoreExtensions'})
    if any(not IDENTIFIER.fullmatch(p) for p in plugins):raise ValueError('script-virtual-config: invalid Plugins entry')
    files[MODULE+'.uplugin']=json.dumps(dict(FileVersion=3,Version=1,VersionName='1',AutoBindOwnership='script-virtual-adapters-v1',FriendlyName='AutoBind Script Virtual Adapters',EnabledByDefault=True,CanContainContent=False,
        Plugins=[dict(Name=n,Enabled=True) for n in ['Angelscript','SoloASCoreExtensions',*plugins]],Modules=[dict(Name=MODULE,Type='Runtime',LoadingPhase='Default')]),indent=2)+'\n'
    files['Source/'+MODULE+'/'+MODULE+'.Build.cs']='''using UnrealBuildTool;
public class AngelscriptScriptVirtuals : ModuleRules {
    public AngelscriptScriptVirtuals(ReadOnlyTargetRules Target) : base(Target) {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", '''+', '.join(quoted(m) for m in modules if m not in ('Core','CoreUObject','Engine'))+''' });
        PrivateDependencyModuleNames.AddRange(new[] { "AngelscriptCode", "SoloASCoreExtensions" });
    }
}
'''
    files={p:'// Generated by AngelscriptAutoBind.\n'+t if not p.endswith(('.json','.uplugin')) else t for p,t in files.items()}
    manifest=dict(schemaVersion=1,configurationSha256=hashlib.sha256((project/CONFIG).read_bytes()).hexdigest(),inputs=inputs,
        adapters=[dict(id=a['id'],nativeClass=a['NativeClass'],nativeType=a['NativeType'],interfaces=a['interfaces'],methods=[dict(signature=signature(m),access=m['access']) for m in a['methods']],excludedSlots=override_slots([a])) for a in adapters],
        files={p:hashlib.sha256(t.encode()).hexdigest() for p,t in sorted(files.items())})
    if batch_report is not None:
        manifest['batchInventory'] = [dict(row, status='generated-source' if row['status']=='selected' else row['status']) for row in batch_report]
        manifest['batchScopes'] = batch_scopes
        manifest['batchEstimate'] = dict(batchAdapters=sum(row['status']=='selected' for row in batch_report),
            totalAdapters=len(adapters), translationUnits=sum(path.endswith('.cpp') for path in files), compileTimeSeconds=None,
            compileTimeReason='No matched no-shim and shim build measurements are available.')
    files['ScriptVirtualOverrides.manifest.json']=json.dumps(manifest,indent=2)+'\n'
    return files,manifest


def render(project, engine):
    files,manifest=render_files(project,engine)
    plugin=project/'Plugins'/MODULE
    old_path=plugin/'ScriptVirtualOverrides.manifest.json'
    old=json.loads(old_path.read_text()) if old_path.is_file() else {}
    for path,expected in old.get('files',{}).items():
        target=plugin/path
        if not target.is_file() or hashlib.sha256(target.read_bytes()).hexdigest()!=expected:
            raise ValueError('script-virtual-generated-file-edited: '+path)
    for path in old.get('files',{}).keys()-files.keys(): (plugin/path).unlink()
    for path,text in files.items():
        target=plugin/path;target.parent.mkdir(parents=True,exist_ok=True)
        if not target.is_file() or target.read_text()!=text:target.write_text(text,encoding='utf-8',newline='\n')
    return manifest


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project-root',type=Path,required=True)
    parser.add_argument('--engine-root',type=Path,required=True)
    parser.add_argument('--inventory-ir',type=Path,help='Inspect a collected module IR without writing generated sources')
    parser.add_argument('--modules',help='Comma-separated selected modules for inventory')
    parser.add_argument('--base',help='Limit inventory to a native base and its known descendants')
    parser.add_argument('--batch-config',action='store_true',help='Read schema-2 batch scopes for inventory')
    parser.add_argument('--plugin-descriptor',type=Path,action='append',default=[])
    args=parser.parse_args()
    if args.inventory_ir:
        if bool(args.modules) == args.batch_config: parser.error('choose --modules or --batch-config with --inventory-ir')
        if args.batch_config and args.base: parser.error('--base belongs in each batch configuration section')
        opener = gzip.open if args.inventory_ir.suffix == '.gz' else open
        with opener(args.inventory_ir, 'rt', encoding='utf-8-sig') as stream:
            inventory = json.load(stream)
        scopes = (batch_scopes(args.project_root, inventory, args.plugin_descriptor) if args.batch_config
                  else [dict(name='CommandLine', modules=[name.strip() for name in args.modules.split(',') if name.strip()], base=args.base)])
        rows = []
        verified = verify_inventory_headers(inventory, sorted({m for s in scopes for m in s['modules']}), args.project_root, args.engine_root)
        for scope in scopes:
            rows.extend(dict(scope=scope['name'], **row) for row in batch_inventory(inventory, scope['modules'], scope['base']))
        print(json.dumps(dict(schemaVersion=1, engineProfile=inventory.get('engineProfile'), scopes=scopes,
                              sourceTrust='direct-headers-only; transitive closure and generated source unverified',
                              headerMatches=verified, classes=rows), sort_keys=True))
    else:
        if args.modules or args.base or args.batch_config or args.plugin_descriptor: parser.error('inventory options require --inventory-ir')
        print(json.dumps(render(args.project_root,args.engine_root),sort_keys=True))
