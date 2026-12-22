# SPDX-License-Identifier: MPL-2.0
"""Registration declarations captured by emitters and consumed by test plans."""
import json
import re
import module_collect as mc


def split_parameters(text):
    parts, start, depth = [], 0, 0
    for index, char in enumerate(text):
        depth += (char in '<([') - (char in '>)]')
        if char == ',' and not depth:
            parts.append(text[start:index].strip()); start = index + 1
    if text[start:].strip():
        parts.append(text[start:].strip())
    return parts


def type_fact(text, parameter=False):
    text = text.split('=', 1)[0].strip()
    if parameter:
        text = re.sub(r'\s+[A-Za-z_]\w*$', '', text)
    flags = 0
    if '&' in text:
        flags = 2 if '&out' in text else 3 if '&inout' in text else 1
        if text.startswith('const '):
            flags |= 4
            text = text.removeprefix('const ')
        text = re.sub(r'&(?:inout|in|out)?', '', text).strip()
    return {'type': text, 'flags': flags}


def declaration(symbol, signature, scope=None, kind=None, form='callable'):
    match = re.fullmatch(r'(.+?)\s+(\w+)\((.*)\)(\s+const)?', signature)
    if not match:
        raise ValueError('emitted script declaration is not understood: ' + signature)
    result, name, parameters, readonly = match.groups()
    returns = type_fact(result)
    expected = {'name': name, 'scope': symbol.get('owner', '') if scope is None else scope,
        'kind': symbol.get('family', mc.family(symbol)),
        'catalogKind': kind or 'method', 'returnType': returns['type'], 'returnFlags': returns['flags'],
        'parameters': [type_fact(p, True) for p in split_parameters(parameters)], 'readOnly': bool(readonly)}
    if plan := symbol.get('nativeSignature'):
        expected['exactNativeSignature'] = True
        result = plan.get('result', {})
        if result.get('abi') == 'gc-object':
            expected['returnObjectHandle'] = 'const' if result['readonly'] else 'mutable'
        elif result.get('abi') == 'stable-lvalue':
            # VM return references use asTM_INOUTREF, even when read-only.
            expected['returnFlags'] = 7 if result['readonly'] else 3
    if form == 'constructor':
        expected.update(engineNativeConstructor=True, catalogKind='behaviour')
    if symbol.get('reason') == 'registered-value-native-equality':
        expected['engineNativeEquality'] = True
    return {'id': mc.identity(symbol), 'expected': expected, 'form': form,
            'module': symbol['declaringModule'], 'targetAvailability': symbol.get('targetAvailability')}


def record_cpp_identity(identity, indent):
    return ['#if WITH_EDITOR', indent + 'AngelscriptAutoBind::RecordCppFunctionIdentity('
            'FAngelscriptBinds::GetPreviousBind(), TEXT(' + json.dumps(identity) + '));', '#endif']


def annotate_cpp_function(entry, symbol, lines):
    """Attach the emitter's exact native identity at the successful registration site."""
    if (entry['form'] != 'callable' or not symbol.get('overloadKey')
            or (symbol.get('refQualifier') or 0) > 0):
        return lines
    # Some fixtures only carry partial declaration facts. Never emit a guessed key.
    if symbol.get('declarationKind') not in {'CXXMethod', 'FunctionDecl', 'ConversionFunction', 'CXXConversion'}:
        return lines
    entry['cppFunctionId'] = entry['id']
    from plugin_coverage import balanced_end
    text = '\n'.join(lines)
    for match in reversed(list(re.finditer(r'\b(?:Method|BindGlobalFunction)\("', text))):
        end = balanced_end(text, match.end() - 2)
        if text[end + 1:end + 2] != ';':
            raise ValueError('generated registration is not a statement: ' + entry['id'])
        start = text.rfind('\n', 0, match.start()) + 1
        indent = re.match(r'\s*', text[start:]).group()
        text = text[:end + 2] + '\n' + '\n'.join(record_cpp_identity(entry['id'], indent)) + text[end + 2:]
    return text.splitlines()


def capture(symbol, lines):
    """Use the AS declaration literal rendered for this very native identity."""
    text = '\n'.join(lines)
    registrations = []
    for match in re.finditer(r'\b(?P<operation>Method|Constructor|BindGlobalFunction)\("(?P<signature>[^"\n]+)"', text):
        operation, signature = match['operation'], match['signature']
        scope = symbol['canonicalName'].rpartition('::')[0]
        if operation != 'BindGlobalFunction':
            prefix = text[:match.start()]
            receiver = re.search(r'ExistingClass\("([^"\n]+)"\)\s*\.\s*$', prefix)
            if receiver:
                scope = receiver[1]
            else:
                variable = re.search(r'(\w+)\s*\.\s*$', prefix)
                owners = re.findall(r'\b(?:auto|FAngelscriptBinds)\s+' + re.escape(variable[1])
                    + r'\s*=\s*FAngelscriptBinds::ExistingClass\("([^"\n]+)"\)', prefix) if variable else []
                if len(set(owners)) != 1:
                    raise ValueError('unresolved-emitted-registration-owner: ' + mc.identity(symbol))
                scope = owners[0]
        entry = (operation, scope, signature)
        if entry not in registrations:
            registrations.append(entry)
    if not registrations:
        return None
    protections = sorted(set(re.findall(
        r'RecordGeneratedBindingSkip\(TEXT\("(?:[^"\\]|\\.)*"\), TEXT\("([^"]+)"\)\)', text)))
    if symbol.get('reason') == 'registered-static-scalar-field':
        if any(operation != 'BindGlobalFunction' for operation, _, _ in registrations):
            raise ValueError('invalid-static-field-registration: ' + mc.identity(symbol))
        scope = registrations[0][1]
        if any(owner != scope for _, owner, _ in registrations):
            raise ValueError('ambiguous-registration-owner: ' + mc.identity(symbol))
        accessors = [declaration(symbol, signature, scope=scope, kind='global_function')['expected']
                     for _, _, signature in registrations]
        entry = {'id': mc.identity(symbol), 'module': symbol['declaringModule'],
                 'targetAvailability': symbol.get('targetAvailability'), 'form': 'static-field-accessors',
                 'expected': {'name': symbol['canonicalName'].rsplit('::', 1)[-1], 'scope': scope,
                              'catalogKind': 'static-field-accessors', 'accessors': accessors}}
        if protections:
            entry['conditional'] = protections
            entry['status'] = 'conditional'
        return entry
    if symbol.get('kind') == 'data-member':
        if len({owner for _, owner, _ in registrations}) != 1:
            raise ValueError('ambiguous-registration-owner: ' + mc.identity(symbol))
        signatures = [signature for _, _, signature in registrations]
        getters = [signature for signature in signatures if ' Get' in signature]
        entry = declaration(symbol, (getters or signatures)[0], scope=registrations[0][1], form='property-or-accessor')
        field = symbol['canonicalName'].rsplit('::', 1)[-1]
        entry['expected'].update(name=field, catalogKind='property-or-accessor', nativeFieldName=field,
            accessorNames=[re.fullmatch(r'.+?\s+(\w+)\(.*', signature)[1] for signature in signatures],
            nativeExposurePolicy='emitter-native-property-flags-and-metadata' if symbol.get('reflectionKind') == 'UPROPERTY' else '')
        if protections:
            entry['conditional'] = protections
            entry['status'] = 'conditional'
        return entry
    if len(registrations) != 1:
        raise ValueError('ambiguous-registration-signature: ' + mc.identity(symbol))
    operation, scope, signature = registrations[0]
    entry = declaration(symbol, signature, scope, 'global_function' if operation == 'BindGlobalFunction' else 'method',
                        'constructor' if operation == 'Constructor' else 'callable')
    if protections:
        entry['conditional'] = protections
        entry['status'] = 'conditional'
    return entry


def reject_case_insensitive_name_collisions(symbols):
    """Keep native overloads, but never emit competing AS name spellings."""
    deprecated = {mc.identity(s): {'symbol': mc.identity(s), 'type': s['canonicalName'],
        'reason': 'deprecated-native-declaration'} for s in symbols if s.get('deprecated') and s.get('disposition') == 'direct'}
    symbols = [s for s in symbols if mc.identity(s) not in deprecated]
    groups = {}
    for symbol in symbols:
        name = symbol['canonicalName'].rsplit('::', 1)[-1]
        scope = symbol.get('owner') or symbol['canonicalName'].rpartition('::')[0]
        kind = 'method' if symbol.get('kind') == 'method' and not symbol.get('static') else 'global_function'
        groups.setdefault((kind, scope, name.casefold()), []).append(symbol)
    rejected = dict(deprecated)
    for group in groups.values():
        spellings = {s['canonicalName'].rsplit('::', 1)[-1] for s in group}
        if len(spellings) < 2:
            continue
        candidates = sorted({mc.identity(symbol) for symbol in group})
        for symbol in group:
            rejected[mc.identity(symbol)] = {'symbol': mc.identity(symbol), 'type': symbol['canonicalName'],
                'reason': 'case-insensitive-name-collision-ambiguous', 'candidates': candidates}
    return [s for s in symbols if mc.identity(s) not in rejected], list(rejected.values())
