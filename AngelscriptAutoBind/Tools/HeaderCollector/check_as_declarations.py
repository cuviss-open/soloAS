#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Offline conservative AS registration preflight (no VM execution or UE needed).

Examples and input contract: check_as_declarations.md. Exit 1 means findings;
exit 2 means invalid input. Unknown type/capability facts are findings, never PASS.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from collections import Counter, defaultdict
import gzip
import hashlib
import json
import os
from pathlib import Path
import re

ORDERS = {'Early': -100, 'Normal': 0, 'Late': 100}
SCALARS = set('void bool int int8 int16 int32 int64 uint uint8 uint16 uint32 uint64 float float32 float64 double ? auto'.split())
NUMERIC = SCALARS - {'void', 'bool', '?', 'auto'}
TEMPLATES = {'TArray': 1, 'TMap': 2, 'TSet': 1, 'TOptional': 1, 'TSubclassOf': 1, 'TSoftObjectPtr': 1, 'TSoftClassPtr': 1, 'TWeakObjectPtr': 1}
CONTAINERS = {'TArray', 'TMap', 'TSet', 'TOptional'}
POINTER_TEMPLATES = {'TSharedPtr', 'TWeakPtr', 'TUniquePtr', 'TRawPtr'}
IDENT = r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*'
STRING = r'"((?:[^"\\]|\\.)*)"'


def location(path):
    path = Path(path).resolve()
    try:
        return path.relative_to(Path.cwd().resolve()).as_posix()
    except ValueError:
        digest = hashlib.sha256(path.read_bytes()).hexdigest()[:12]
        return 'external/' + digest + '/' + path.name


def load(path):
    raw = Path(path).read_bytes()
    return json.loads(gzip.decompress(raw) if str(path).endswith('.gz') else raw.decode('utf-8-sig'))


def split_top(text, separator=','):
    result, start, stack, quote, escape = [], 0, [], '', False
    for i, c in enumerate(text):
        if quote:
            if escape:
                escape = False
            elif c == '\\':
                escape = True
            elif c == quote:
                quote = ''
        elif c in '\"\'':
            quote = c
        elif c in '<([{':
            stack.append(c)
        elif c in '>)]}':
            if not stack or '<([{'.index(stack.pop()) != '>)]}'.index(c):
                raise ValueError('unbalanced declaration delimiters')
        elif c == separator and not stack:
            result.append(text[start:i].strip())
            start = i + 1
    if stack or quote:
        raise ValueError('unbalanced declaration delimiters')
    return result + [text[start:].strip()]


def base(text):
    text = re.sub(r'\b(const|in|out|inout|if_handle_then_const)\b', '', text)
    return re.sub(r'\s+', '', text).replace('&', '').replace('@', '')


def parameter(text):
    parts = split_top(text, '=')
    shape = parts[0]
    # A trailing identifier after a type/ref qualifier is a parameter name.
    name = re.search(r'(?<=[\s&@])([A-Za-z_]\w*)\s*$', shape)
    if name and name[1] not in {'in', 'out', 'inout', 'const', 'if_handle_then_const'} and base(shape[:name.start()]):
        shape = shape[:name.start()]
    return base(shape), len(parts) > 1


def function(decl):
    # Attribute suffixes and default expressions remain inside the parameter list.
    match = re.fullmatch(r'(.+?)\s+(' + IDENT + r')\((.*)\)\s*(const)?\s*(?:no_discard|property|explicit)?\s*', decl)
    if not match:
        raise ValueError('unsupported function declaration grammar')
    result, name, arguments, const = match.groups()
    params = [parameter(p) for p in split_top(arguments)] if arguments.strip() else []
    return dict(result=base(result), name=name, params=[p[0] for p in params],
                required=sum(not p[1] for p in params), const=bool(const))


def source_events(path):
    """Read emitted literal calls, not arbitrary C++. Reject unrecognized inputs.

    Files are scanned concurrently; global event replay is serial because FBind
    ordering and template first-instantiation state are shared.
    """
    text = Path(path).read_text(encoding='utf-8-sig')
    events, order, namespace, owner, callback = [], None, '', '', ''
    file_location = location(path)
    # Generated bindings use separate scopes for each owner and literal names.
    for line_no, line in enumerate(text.splitlines(), 1):
        found = re.search(r'\bFBind\s+(\w+)\(', line)
        if found:
            callback, order, namespace, owner = found[1], None, '', ''
        stage = re.search(r'EOrder::(Early|Normal|Late)(?:\s*([+-])\s*(\d+))?', line)
        if stage and callback:
            order = ORDERS[stage[1]] + (int((stage[2] or '+') + (stage[3] or '0')))
        if order is None:
            continue
        common = dict(file=file_location, line=line_no, order=order, callback=callback)
        ns = re.search(r'FNamespace\s+(\w+)\(' + STRING + r'\)', line)
        if ns:
            events.append(dict(common, kind='namespace', name=ns[2]))
            if ns[1] in {'Scope', 'Global'}:
                namespace, owner = ns[2], ''
        alias = re.search(r'RegisterAlias\(TEXT\(' + STRING + r'\)', line)
        if alias:
            events.append(dict(common, kind='alias', name=alias[1]))
        declare = re.search(r'AutoBindDeclarePlain<(.+), (true|false), (true|false), (true|false)>\(' + STRING, line)
        if declare:
            name = (namespace + '::' if namespace else '') + declare[5]
            events.append(dict(common, kind='type', name=name, metadata=name,
                               capabilities=[v == 'true' for v in declare.groups()[1:4]]))
        life = re.search(r'AutoBindPlainLifecycle<(.+), (true|false), (true|false), (true|false)>\(' + STRING, line)
        if life:
            events.append(dict(common, kind='lifecycle', name=(namespace + '::' if namespace else '') + life[5]))
        existing = re.search(r'ExistingClass\(' + STRING + r'\)', line)
        if existing:
            owner = (namespace + '::' if namespace else '') + existing[1]
        ctor = re.search(r'AutoBindPlainConstructor<.*>\(' + STRING + r',\s*' + STRING, line)
        member = re.search(r'\.(Property|Method|Constructor)\(' + STRING, line)
        glob = re.search(r'BindGlobalFunction\(' + STRING, line)
        if ctor or member or glob:
            kind = 'global' if glob else ('property' if member and member[1] == 'Property' else 'method')
            declaration = glob[1] if glob else (ctor[2] if ctor else member[2])
            event_owner = (namespace + '::' if namespace else '') + ctor[1] if ctor else owner
            events.append(dict(common, kind=kind, declaration=declaration, owner=event_owner,
                               namespace=namespace, identity_guard='AutoBindHas' in text[max(0, text.find(line)-1000):text.find(line)]))
    if not events:
        raise ValueError(str(path) + ': no supported generated literal registrations found')
    return events


def log_events(path):
    """Import only failed Register operands; diagnostic text is deliberately ignored."""
    events = []
    file_location = location(path)
    pattern = re.compile(r"Failed in call to function '(Register\w+)' with (.*?) \(Code:")
    for number, line in enumerate(Path(path).read_text(errors='replace').splitlines(), 1):
        match = pattern.search(line)
        if not match:
            continue
        operands = re.findall(r"'([^']*)'", match[2])
        api = match[1]
        if api not in {'RegisterObjectProperty', 'RegisterObjectMethod', 'RegisterGlobalFunction'}:
            raise ValueError('unsupported failed registration: ' + api)
        events.append(dict(kind={'RegisterObjectProperty': 'property', 'RegisterObjectMethod': 'method',
                                 'RegisterGlobalFunction': 'global'}[api], declaration=operands[-1],
                           owner=operands[0] if len(operands) > 1 else '', namespace='',
                           order=100 if api == 'RegisterGlobalFunction' else (-97 if api == 'RegisterObjectProperty' else 20100),
                           file=file_location, line=number))
    if not events:
        raise ValueError('no failed Register operands found')
    return events


def catalog_state(doc):
    types, namespaces, functions = {}, {''}, defaultdict(list)
    for item in doc.get('symbols', []):
        if not item.get('available', True):
            continue
        kind = item.get('kind')
        ns, name = item.get('namespace', ''), item.get('name', '')
        namespaces.add(ns)
        if kind in {'type', 'enum'}:
            full = (ns + '::' if ns else '') + name
            types[full] = dict(order=-1000, arity=item.get('scriptTemplateArity', 0))
        elif kind in {'global_function', 'method'}:
            try:
                f = function(item['declaration'])
            except ValueError:
                continue
            key = (item.get('owner', '') if kind == 'method' else '', f['name'].rsplit('::', 1)[-1] if kind == 'method' else f['name'])
            functions[key].append((f, None))
    return types, namespaces, functions


def check(events, catalog=None):
    types, namespaces, functions = catalog_state(catalog or {})
    for name in SCALARS:
        types[name] = dict(order=-1000, arity=0)
    # These are Runtime built-in templates; availability still comes from the
    # supplied catalog where present. No arbitrary C++ template is admitted.
    for name, arity in TEMPLATES.items():
        types.setdefault(name, dict(order=-1000, arity=arity))
    aliases, life, instantiated, findings = set(), set(), set(), []
    counts = Counter()

    def issue(e, category, detail, severity='error'):
        if category.endswith('unproven') or category == 'type-not-visible':
            severity = 'unknown'
        findings.append(dict(file=e['file'], line=e['line'], declaration=e.get('declaration', e.get('name', '')),
                             owner=e.get('owner', ''), order=e['order'], category=category, detail=detail, severity=severity))

    def usage(name, e, subtype=False):
        name = base(name)
        template = re.fullmatch(r'(' + IDENT + r')<(.*)>', name)
        if template:
            family, args = template[1], split_top(template[2])
            info = types.get(family)
            if not info or not info.get('arity') or info['order'] > e['order']:
                return 'template-family-unregistered', family + ' is not a registered AS template'
            if family in POINTER_TEMPLATES:
                return 'template-callback-unproven', family + ' native pointer adapter availability/callback is not proven by catalog arity'
            if len(args) != info['arity']:
                return 'template-arity', family + ' expects ' + str(info['arity']) + ' subtypes'
            if family == 'TSubclassOf' and e['order'] < 90:
                instantiated.add(name)
                return 'template-registration-too-early', name + ' instantiated before Late-10 implicit UClass constructor'
            for arg in args:
                failure = usage(arg, e, family in CONTAINERS)
                if failure:
                    return failure
            return None
        info = types.get(name)
        if info is None or info['order'] > e['order']:
            return 'type-not-visible', name + ' has no visible AS type evidence at this registration stage'
        if subtype and info.get('metadata') and '::' in name and name.rsplit('::', 1)[1] not in aliases:
            return 'template-subtype-identity', name + ' metadata short-name lookup has no alias'
        if subtype and 'capabilities' in info:
            if not all(info['capabilities']) or name not in life:
                return 'template-subtype-lifecycle', name + ' default/copy/assign not ready'
        elif subtype and name not in SCALARS:
            return 'template-subtype-capability-unproven', name + ' catalog does not prove template callback capabilities'
        return None

    # Stable ordering retains manifest/source order for equal priorities. Runtime
    # cross-TU equal-priority order is not guaranteed: results carry that limit.
    helpers = []
    for e in events:
        if e['kind'] == 'type' and e.get('metadata') and all(e.get('capabilities', [False])) and e['order'] < 100:
            name = e['name']
            for prefix, argument in [('__Evt_PushArgument__', 'const ' + name + '& if_handle_then_const'),
                                     ('__Evt_PushArgumentRef__', name + '&')]:
                helpers.append(dict(e, kind='global', order=100, owner='', namespace='',
                                    declaration='void ' + prefix + name + '(' + argument + ' Value)',
                                    synthetic='Runtime Bind_BlueprintEvent'))
    for e in sorted(events + helpers, key=lambda x: x['order']):
        counts[e['kind']] += 1
        kind = e['kind']
        if kind == 'namespace':
            ns = e['name']
            namespaces.update('::'.join(ns.split('::')[:i]) for i in range(1, len(ns.split('::')) + 1))
            namespaces.add(ns)
            continue
        if kind == 'alias':
            aliases.add(e['name'])
            continue
        if kind == 'type':
            types[e['name']] = dict(types.get(e['name'], {}), **e)
            continue
        if kind == 'lifecycle':
            life.add(e['name'])
            continue
        if kind == 'call':
            candidates = functions.get((e.get('owner', ''), e['name']), [])
            actual = e['arguments']
            viable = []
            for f, _ in candidates:
                if f['required'] <= len(actual) <= len(f['params']):
                    score = []
                    for a, p in zip(actual, f['params']):
                        if a == p:
                            score.append(0)
                        elif a in NUMERIC and p in NUMERIC:
                            score.append(1)
                        elif a == 'UClass' and p.startswith('TSubclassOf<') and p not in instantiated:
                            score.append(1)
                        else:
                            break
                    else:
                        viable.append(score)
            best = [s for s in viable if not any(all(a <= b for a,b in zip(t,s)) and t != s for t in viable)]
            if len(best) != 1:
                issue(e, 'call-no-match' if not best else 'call-ambiguous', str(actual) + ': ' + str(len(best)) + ' best candidates')
            continue
        decl = e['declaration']
        try:
            if kind == 'property':
                match = re.fullmatch(r'(.+)\s+([A-Za-z_]\w*)', decl)
                if not match:
                    raise ValueError('unsupported property grammar')
                shapes, f = [base(match[1])], None
            else:
                f = function(decl)
                full_name = f['name']
                ns = full_name.rpartition('::')[0] or e.get('namespace', '')
                if kind == 'global' and ns not in namespaces:
                    issue(e, 'function-namespace-missing', ns + ' does not exist')
                    continue
                shapes = [f['result'], *f['params']]
            failures = [usage(t, e) for t in shapes]
            failure = next((v for v in failures if v), None)
            if failure:
                issue(e, *failure)
                continue
            if f:
                name = f['name']
                if kind == 'method':
                    name = name.rsplit('::', 1)[-1]
                elif '::' not in name and e.get('namespace'):
                    name = e['namespace'] + '::' + name
                key = (e.get('owner', '') if kind == 'method' else '', name)
                for other, origin in functions[key]:
                    if f['const'] != other['const']:
                        continue
                    low, high = max(f['required'], other['required']), min(len(f['params']), len(other['params']))
                    if low > high:
                        continue
                    same = f['params'] == other['params']
                    if same and e.get('identity_guard') and f['result'] == other['result']:
                        continue
                    overlap = f['params'][:low] == other['params'][:low]
                    numeric = all(a == b or a in NUMERIC and b in NUMERIC for a,b in zip(f['params'][:low], other['params'][:low]))
                    if overlap or numeric:
                        category = 'overload-duplicate' if same else ('overload-default-ambiguity' if overlap else 'overload-numeric-risk')
                        issue(e, category, 'candidate conflicts with ' + (str(origin['file']) + ':' + str(origin['line']) if origin else 'existing catalog') + ': ' + str(other['params']),
                              'warning' if category == 'overload-numeric-risk' else 'error')
                functions[key].append((f, e))
        except ValueError as error:
            issue(e, 'declaration-grammar', str(error))
    return dict(mode='static-conservative', events=dict(sorted(counts.items())), findings=findings,
                categories=dict(sorted(Counter(f['category'] for f in findings).items())),
                limitations=['No VM or native template callbacks executed.',
                             'Conditional generated registrations are checked as potentially active.',
                             'Catalog is a snapshot, not a complete registration timeline or capability proof.',
                             'Equal-priority cross-TU order and arbitrary user-defined conversions are not proven.'])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cpp', action='append', type=Path, default=[])
    parser.add_argument('--manifest', type=Path, help='JSON events with explicit order/type/capability facts')
    parser.add_argument('--failed-log', type=Path, help='blind replay of Register operands only; NOT a clean-input coverage test')
    parser.add_argument('--catalog', type=Path, help='existing native catalog JSON or JSON.gz')
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    if not (args.cpp or args.manifest or args.failed_log):
        parser.error('provide --cpp, --manifest or --failed-log')
    paths = args.cpp + [p for p in [args.manifest, args.failed_log, args.catalog] if p]
    try:
        # Independent source reads/parses run concurrently; map preserves order.
        with ThreadPoolExecutor(max_workers=min(len(args.cpp) or 1, os.cpu_count() or 1)) as pool:
            events = [e for batch in pool.map(source_events, args.cpp) for e in batch]
        if args.manifest:
            events += load(args.manifest)['events']
        if args.failed_log:
            events += log_events(args.failed_log)
        result = check(events, load(args.catalog) if args.catalog else None)
        result['inputs'] = [dict(path=location(p), sha256=hashlib.sha256(p.read_bytes()).hexdigest()) for p in paths]
        result['failed_log_operand_replay'] = bool(args.failed_log)
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n')
        print(json.dumps(dict(output=str(args.output), events=result['events'], findings=len(result['findings']), categories=result['categories'])))
        return 1 if result['findings'] else 0
    except (ValueError, KeyError, OSError) as error:
        parser.exit(2, str(error) + '\n')


if __name__ == '__main__':
    raise SystemExit(main())
