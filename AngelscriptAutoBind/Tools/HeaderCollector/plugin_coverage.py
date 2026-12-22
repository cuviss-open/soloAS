#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Join plugin HeaderCollector declarations with conservative native registration evidence.

Standard library only. Source routes are conditional static routes, never runtime
activation. Unparsed expressions and missing observations deliberately remain unknown.
"""
import argparse
import collections
import gzip
import hashlib
import json
import pathlib
import re
import subprocess
import sys

import module_collect as collector

FORWARD_KINDS = {'ClassDecl', 'StructDecl', 'EnumDecl', 'ClassTemplate', 'ClassTemplatePartialSpecialization'}
STATUSES = ('bound', 'handleable', 'needs-adaptation', 'not-exported', 'unsupported', 'unknown')
SCRIPT_VIRTUAL_SLOT_REASON = 'script-virtual-override-slot'
SCRIPT_VIRTUAL_SHADOW_REASON = 'script-virtual-override-shadowed-by-call-binding'

SOURCES = ('autobind_generated', 'manual', 'runtime_reflection', 'runtime_native_type', 'runtime_native_property')


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def normalize(value):
    return re.sub(r'\s+', '', value)


def parameter_type(value):
    # Top-level cv on a by-value parameter is absent from the C++ function type.
    if '*' not in value and '&' not in value:
        value = re.sub(r'\b(?:const|volatile)\b', '', value)
    return normalize(value)


def split_cpp(text):
    """Split a comma list, preserving nested template/function arguments."""
    result, start, stack = [], 0, []
    for i, c in enumerate(text):
        if c in '<([{':
            stack.append(c)
        elif c in '>)]}' and stack:
            stack.pop()
        elif c == ',' and not stack:
            result.append(text[start:i].strip())
            start = i + 1
    if text[start:].strip():
        result.append(text[start:].strip())
    return result


def balanced_end(text, start):
    """Find the closing brace/parenthesis, ignoring strings and comments."""
    opening, closing = text[start], {'(': ')', '{': '}', '[': ']'}[text[start]]
    depth, i = 1, start + 1
    while i < len(text):
        if text[i] in '\"\'':
            quote = text[i]
            i += 1
            while i < len(text):
                if text[i] == '\\':
                    i += 2
                elif text[i] == quote:
                    i += 1
                    break
                else:
                    i += 1
            continue
        if text.startswith('//', i):
            end = text.find('\n', i)
            i = len(text) if end < 0 else end + 1
            continue
        if text.startswith('/*', i):
            end = text.find('*/', i + 2)
            i = len(text) if end < 0 else end + 2
            continue
        if text[i] == opening:
            depth += 1
        elif text[i] == closing:
            depth -= 1
            if not depth:
                return i
        i += 1
    raise ValueError('unclosed registration expression')


def strip_comments(text):
    return re.sub(r'("(?:\\.|[^"\\])*")|//[^\n]*|/\*[\s\S]*?\*/',
                  lambda m: m.group(1) or '\n' * m.group(0).count('\n'), text)


def mask_literals(text):
    # Preserve offsets and line numbers while excluding non-code call lookalikes.
    return re.sub(r'"(?:\\.|[^"\\])*"',
                  lambda m: re.sub(r'[^\n]', ' ', m.group(0)), text)


def native_signature(symbol):
    returns = symbol.get('returnType', {}).get('canonicalName', '')
    params = ','.join(p['type']['canonicalName'] for p in symbol.get('parameters', []))
    return returns + '(' + params + ')' + (' const' if symbol.get('constMethod') else '')


def public_surface(symbol):
    return (symbol.get('access') == 'public'
            and not (symbol.get('declarationKind') in FORWARD_KINDS and not symbol.get('definition'))
            and not collector.uht_glue_reason(symbol))


def engine_root_from_descriptor(descriptor):
    for parent in pathlib.Path(descriptor).resolve().parents:
        if parent.name == 'Plugins' and parent.parent.name == 'Engine':
            return parent.parent.parent
    return None


def report_glue_reason(symbol, engine_roots, location_counts, source_cache):
    """Identify non-API generated declarations from their producer macro, not symbol names."""
    if symbol.get('generated'):
        return 'generated-declaration'
    if symbol.get('reflectionKind'):
        return None
    location = (symbol.get('headerPath'), symbol.get('line'), symbol.get('column'))
    if not symbol.get('headerPath') or not isinstance(symbol.get('line'), int) or location_counts[location] < 2:
        return None
    header = pathlib.PurePosixPath(symbol['headerPath'])
    if header.is_absolute() or '..' in header.parts:
        return None
    cache_key = symbol['headerPath']
    if cache_key not in source_cache:
        source_cache[cache_key] = None
        for root in engine_roots:
            path = root.joinpath(*header.parts)
            try:
                lines = path.read_text(encoding='utf-8', errors='replace').splitlines()
            except OSError:
                continue
            source_cache[cache_key] = lines
            break
    lines = source_cache[cache_key]
    if lines is None or symbol['line'] > len(lines):
        return None
    source_line = lines[symbol['line'] - 1]
    match = re.match(r'\s*([A-Z][A-Z0-9_]*)\s*\(', source_line)
    if not match:
        return None
    macro = match[1]
    # UHT class-body macros emit the class-cast-flags thunk at this signature.
    if (macro.startswith('GENERATED_') and symbol.get('kind') == 'method'
            and symbol.get('declarationKind') == 'CXXMethod' and symbol.get('static')
            and not symbol.get('parameters')
            and symbol.get('returnType', {}).get('canonicalName') == 'EClassCastFlags'):
        return 'uht-generated-macro'
    if macro.startswith('DECLARE_') and 'STAT' in macro:
        return 'macro-expanded-stat'
    return None


def exact_match(symbols, owner, name, params, const, returns=None, value_locals=False):
    """CV and every native parameter must agree. Never join on name alone."""
    result = []
    for symbol in symbols:
        if symbol['canonicalName'] != (owner + '::' if owner else '') + name:
            continue
        if bool(symbol.get('constMethod')) != const:
            continue
        native_params = symbol.get('parameters', [])
        if len(native_params) != len(params) or any(
                not any(parameter_type(actual) == parameter_type(native) or
                        (value_locals and not any(c in actual for c in '*&')
                         and re.fullmatch(r'const\s+(.+?)\s*&', native.strip())
                         and parameter_type(actual) == parameter_type(re.fullmatch(r'const\s+(.+?)\s*&', native.strip())[1]))
                        for native in (p['type']['canonicalName'], p['type'].get('sourceSpelling', p['type']['canonicalName'])))
                for p, actual in zip(native_params, params)):
            continue
        # Both spellings come from this declaration's real clang IR. This admits
        # int32/uint64 aliases without assuming platform-specific long widths.
        result_type = symbol.get('returnType', {})
        if returns is not None and normalize(returns) not in {
                normalize(result_type.get('canonicalName', '')),
                normalize(result_type.get('sourceSpelling', result_type.get('canonicalName', '')))}:
            continue
        result.append(symbol)
    return result


def pointer_shape(shape):
    match = re.fullmatch(r'\s*(.*?)\s*\(\s*([\w:]+)::\s*\*\s*\)\s*\((.*?)\)\s*(const)?\s*', shape, re.S)
    if match:
        returns, owner, params, const = match.groups()
        return owner, split_cpp(params), bool(const), returns
    match = re.fullmatch(r'\s*(.*?)\s*\(\s*\*\s*\)\s*\((.*?)\)\s*', shape, re.S)
    if match:
        return '', split_cpp(match[2]), False, match[1]
    return None


def registration_target(expression, prefix, symbols):
    static_field = re.fullmatch(
        r'\s*"([^"\\]+)\s+Get([A-Za-z_]\w*)\(\)"\s*,\s*\+\s*\[\s*\]\s*\(\s*\)\s*'
        r'->\s*([^{}]+?)\s*\{\s*return\s+([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)::([A-Za-z_]\w*)\s*;\s*\}\s*',
        expression, re.S)
    if static_field:
        script_type, accessor_name, native_type, owner, name = static_field.groups()
        if accessor_name != name:
            return [], 'static-field-name-mismatch'
        from generate_tests import script_type as script_field_type
        candidates = []
        for symbol in symbols:
            value = symbol.get('returnType', {})
            if (symbol.get('kind') != 'data-member' or symbol.get('declarationKind') != 'VarDecl'
                    or not symbol.get('static') or symbol.get('access') != 'public'
                    or symbol.get('canonicalName') != owner + '::' + name or symbol.get('owner') != owner
                    or symbol.get('reflectionKind') or value.get('pointer') or value.get('reference')
                    or any(flag in value.get('canonicalName', '') for flag in ('volatile', '*', '&'))
                    or any(symbol.get(flag) for flag in ('bitField', 'generated', 'deleted',
                                                         'templateDependent', 'templateInstantiated'))):
                continue
            native = {parameter_type(value.get('canonicalName', '')),
                      parameter_type(value.get('sourceSpelling', value.get('canonicalName', '')))}
            try:
                mapped = script_field_type(value, owner, {collector.base_type(value)})
            except ValueError:
                continue
            if parameter_type(native_type) in native and script_type == mapped:
                candidates.append(symbol)
        return candidates, 'static-field-read'
    # Explicit native pointer casts emitted by emit-direct. Resolve the nearest
    # preceding alias because each generated registration reuses the alias name.
    cast = re.search(r'static_cast<([^<>]+)>\s*\(\s*&((?:[\w:]+::)?operator(?:==|[+*/%&|^\-])|[\w:]+)\s*\)', expression)
    if cast:
        shape = cast[1]
        aliases = list(re.finditer(r'using\s+' + re.escape(shape) + r'\s*=\s*([^;]+);', prefix + expression[:cast.start()]))
        if aliases:
            shape = aliases[-1][1]
        parsed = pointer_shape(shape)
        if parsed:
            owner, params, const, returns = parsed
            qualified = cast[2]
            name = qualified.rsplit('::', 1)[-1]
            if not owner:
                owner = qualified.rsplit('::', 1)[0] if '::' in qualified else ''
            elif qualified != owner + '::' + name:
                return [], 'pointer-owner-mismatch'
            return exact_match(symbols, owner, name, params, const, returns), 'direct'
    macro = re.search(r'\b(?:METHODPR_NOJIT|METHODPR_TRIVIAL|METHODPR)\s*\(', expression)
    if macro:
        start = expression.index('(', macro.start())
        parts = split_cpp(expression[start + 1:balanced_end(expression, start)])
        if len(parts) == 4:
            returns, owner, name, signature = parts
            match = re.fullmatch(r'\((.*?)\)\s*(const)?', signature, re.S)
            if match:
                return exact_match(symbols, owner, name, split_cpp(match[1]), bool(match[2]), returns), 'adapted'
    trivial = re.search(r'\bMETHOD_TRIVIAL\s*\(', expression)
    if trivial:
        start = expression.index('(', trivial.start())
        parts = split_cpp(expression[start + 1:balanced_end(expression, start)])
        declaration = re.match(r'\s*"([^"\\]*)"\s*,', expression)
        if (len(parts) != 2 or not declaration
                or expression[declaration.end():trivial.start()].strip()
                or expression[balanced_end(expression, start) + 1:].strip()
                or not all(re.fullmatch(r'[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*', p) for p in parts)
                or re.search(r'\bnamespace\b', prefix)):
            return [], 'method-trivial-owner-or-declaration-unresolved'
        owner, name = parts
        # &Cls::Name has no cast: an AS declaration cannot disambiguate C++ overloads.
        named = [s for s in symbols if s['canonicalName'] == owner + '::' + name]
        if len(named) != 1:
            return [], 'method-trivial-native-overload-unresolved'
        decl = re.fullmatch(r'(.+?)\s+' + re.escape(name) + r'\((.*?)\)\s*(const)?', declaration[1])
        if not decl:
            return [], 'method-trivial-as-signature-mismatch'
        params = split_cpp(decl[2])
        native_params = named[0].get('parameters', [])
        if len(params) != len(native_params):
            return [], 'method-trivial-as-signature-mismatch'
        for i, (actual, native) in enumerate(zip(params, native_params)):
            spellings = {parameter_type(native['type']['canonicalName']),
                         parameter_type(native['type'].get('sourceSpelling', native['type']['canonicalName']))}
            if parameter_type(actual) not in spellings:
                typed = re.fullmatch(r'(.+?[\s*&])([A-Za-z_]\w*)', actual)
                if not typed or parameter_type(typed[1]) not in spellings:
                    return [], 'method-trivial-as-signature-mismatch'
                params[i] = typed[1].strip()
        return exact_match(symbols, owner, name, params, bool(decl[3]), decl[1]), 'method-trivial'
    # A typed receiver plus typed lambda arguments determine the native overload.
    # Accept named arguments and same-type const value copies of const references.
    # Arbitrary expressions remain unknown. The return may be adapted.
    lam = re.search(r'\[\s*\]\s*\((.*?)\)\s*(?:->[^{}]+)?\{', expression, re.S)
    if lam:
        declarations = split_cpp(lam[1])
        typed = []
        for declaration in declarations:
            match = re.fullmatch(r'(.+?)[\s*&]*\b(\w+)\s*', declaration)
            if not match:
                return [], 'unparsed-lambda-parameter'
            name = match[2]
            typed.append((declaration[:declaration.rfind(name)].strip(), name))
        if not typed:
            return [], 'lambda-without-native-receiver'
        # Hidden-friend operators must use ADL; their name cannot be addressed.
        operator_start = expression.index('{', lam.start())
        operator_body = expression[operator_start + 1:balanced_end(expression, operator_start)]
        binary = re.fullmatch(r'\s*return\s+(\w+)\s*(==|[+*/%&|^\-])\s*(\w+)\s*;\s*', operator_body)
        if binary and len(typed) == 2 and [binary[1], binary[3]] == [p[1] for p in typed]:
            explicit = re.search(r'->\s*([\w:]+)\s*\{', expression[lam.start():operator_start + 1])
            namespaces = {s['canonicalName'].rpartition('::')[0] for s in symbols
                          if s.get('declarationKind') == 'FunctionDecl'
                          and s['canonicalName'].rsplit('::', 1)[-1] == 'operator' + binary[2]}
            candidates = [s for namespace in namespaces for s in exact_match(symbols, namespace,
                'operator' + binary[2], [p[0] for p in typed], False, explicit[1] if explicit else None)]
            owner = collector.base_type({'canonicalName': typed[0][0]})
            candidates += exact_match(symbols, owner, 'operator' + binary[2],
                                      [typed[1][0]], True, explicit[1] if explicit else None)
            return candidates if len(candidates) == 1 else [], 'native-value-operator'
        # Audited static factory: one owned argument, one qualified return call.
        static_body_start = expression.index('{', lam.start())
        static_body = expression[static_body_start + 1:balanced_end(expression, static_body_start)]
        static_call = re.fullmatch(r'\s*return\s+([\w:]+)::(\w+)\(\s*(\w+)\s*\)\s*;\s*', static_body)
        explicit_return = re.search(r'->\s*([\w:]+)\s*\{', expression[lam.start():static_body_start + 1])
        if static_call and explicit_return and len(typed) == 1:
            owner, name, argument = static_call.groups()
            value_type, local = typed[0]
            if argument != local or any(c in value_type for c in '*&'):
                return [], 'static-factory-input-not-owned'
            candidates = exact_match(symbols, owner, name, [value_type], False,
                                     explicit_return[1], value_locals=True)
            candidates = [candidate for candidate in candidates
                          if collector.gas_owned_query_factory(candidate,
                              {owner, parameter_type(value_type)}, {owner, parameter_type(value_type)})]
            return candidates, 'owned-static-factory'
        # Placement constructors use the same typed lambda convention as Runtime.
        ctor_body = re.fullmatch(r'\s*new\s*\(\s*(\w+)\s*\)\s*([\w:]+)\s*\(([^()]*)\)\s*;\s*', static_body)
        if ctor_body:
            address, owner, arguments = ctor_body.groups()
            if typed[0][1] != address or parameter_type(typed[0][0]) != parameter_type(owner + '*'):
                return [], 'constructor-address-mismatch'
            if split_cpp(arguments) != [name for _, name in typed[1:]]:
                return [], 'constructor-argument-expression'
            candidates = exact_match(symbols, owner, owner.rsplit('::', 1)[-1],
                                     [type_ for type_, _ in typed[1:]], False, 'void')
            candidates = [s for s in candidates if s.get('declarationKind') == 'Constructor']
            declaration = re.match(r'\s*"([^"\\]*)"', expression)
            if not declaration or len(candidates) != 1:
                return [], 'constructor-native-overload-unresolved'
            declared = re.fullmatch(r'void\s+f\((.*)\)', declaration[1], re.S)
            parts = split_cpp(declared[1]) if declared else []
            # Validate AS types/directions too; a mislabeled lambda is not exposure.
            for actual, (native_type, _) in zip(parts, typed[1:]):
                if re.search(r'&\s*(?:out|inout)\b', actual):
                    return [], 'constructor-as-direction-mismatch'
                actual = actual.split('=')[0].strip()
                actual = re.sub(r'\s+\w+$', '', actual)
                actual = re.sub(r'&(in|out|inout)\b', '&', actual)
                normalized = parameter_type(actual).replace('float32', 'float').replace('int32', 'int')
                expected = parameter_type(native_type).replace('float32', 'float').replace('int32', 'int')
                object_input = re.fullmatch(r'(?:const)?[UA]\w+\*', expected)
                if normalized != expected and not (object_input and normalized.removeprefix('const') == expected.removeprefix('const').rstrip('*')):
                    return [], 'constructor-as-signature-mismatch'
            if len(parts) != len(typed) - 1:
                return [], 'constructor-as-signature-mismatch'
            return candidates, 'placement-constructor'
        receiver_type, receiver = typed[0]
        owner = re.sub(r'\bconst\b|[&*\s]', '', receiver_type)
        const = bool(re.search(r'\bconst\b', receiver_type))
        body_start = expression.index('{', lam.start())
        body = expression[body_start + 1:balanced_end(expression, body_start)]
        body = mask_literals(body)
        # A literal pointer-to-member joins the same exact FieldDecl as the old dot form.
        body = re.sub(r'\b' + re.escape(receiver) + r'\s*(?:\.|->)\*\s*\(\s*&\s*'
                      + re.escape(owner) + r'::(\w+)\s*\)',
                      lambda match: receiver + '.' + match[1], body)
        # Typed field accessors join the real FieldDecl, never an offset.
        field_read = re.fullmatch(r'\s*return\s+' + re.escape(receiver) + r'\.\s*(\w+)\s*;\s*', body)
        field_write = re.fullmatch(r'\s*' + re.escape(receiver) + r'\.\s*(\w+)\s*=\s*(\w+)\s*;\s*', body)
        if field_read or field_write:
            name = (field_read or field_write)[1]
            declaration = re.match(r'\s*"((?:\\.|[^"\\])*)"', expression)[1]
            candidates = [symbol for symbol in symbols
                          if symbol.get('kind') == 'data-member' and symbol.get('declarationKind') == 'FieldDecl'
                          and symbol.get('owner') == owner and symbol.get('canonicalName') == owner + '::' + name
                          and symbol.get('access') == 'public' and not symbol.get('bitField')
                          and not symbol.get('static')
                          and (not symbol.get('reflectionKind') or symbol.get('reflectionKind') == 'UPROPERTY'
                               and collector.reflected_field_access(symbol) is not None)
                          and not any(symbol.get(f) for f in ('generated', 'deleted', 'templateDependent', 'templateInstantiated'))]
            matched = []
            for symbol in candidates:
                value = symbol.get('returnType', {})
                native = {parameter_type(value.get('canonicalName', '')),
                          parameter_type(value.get('sourceSpelling', value.get('canonicalName', '')))}
                if (value.get('pointer') or value.get('reference')
                        or 'volatile' in value.get('canonicalName', '')):
                    continue
                object_receiver = ('*' in receiver_type and '&' not in receiver_type
                                    and any(s.get('kind') == 'type' and s.get('definition')
                                            and s.get('canonicalName') == owner and s.get('reflectionKind') == 'UCLASS'
                                            for s in symbols))
                valid_receiver = ('&' in receiver_type and '*' not in receiver_type) or object_receiver
                if field_read:
                    explicit = re.search(r'->\s*([^{}]+)\{', expression[lam.start():body_start + 1])
                    valid = (const and len(typed) == 1 and valid_receiver
                             and explicit and parameter_type(explicit[1]) in native
                             and re.fullmatch(r'\S+\s+Get' + re.escape(name) + r'\(\)\s+const', declaration))
                else:
                    valid = (not const and len(typed) == 2 and valid_receiver
                             and collector.reflected_field_access(symbol) != 'readonly'
                             and field_write[2] == typed[1][1] and not any(c in typed[1][0] for c in '*&')
                             and parameter_type(typed[1][0]) in native and not value.get('const')
                             and not value.get('canonicalName', '').startswith('const ')
                             and re.fullmatch(r'void\s+Set' + re.escape(name) + r'\(\S+\s+Input\)', declaration))
                if valid:
                    matched.append(symbol)
            return matched, 'scalar-field-read' if field_read else 'scalar-field-write'
        calls = list(re.finditer(r'\b' + re.escape(receiver) + r'\s*(?:->|\.)\s*(\w+)\s*\(([^()]*)\)', body))
        if len(calls) != 1:
            return [], 'lambda-native-call-not-unique'
        call = calls[0]
        argument_types = dict((name, type_) for type_, name in typed[1:])
        lambda_arguments = argument_types.copy()
        # A const owned copy preserves the native const-reference parameter type.
        # Casts, helper calls, mutable locals and chained copies remain unknown.
        for copy in re.finditer(r'\bconst\s+([\w:]+)\s+(\w+)\s*\(\s*(\w+)\s*\)\s*;', body[:call.start()]):
            value_type, local, source = copy.groups()
            original = lambda_arguments.get(source, '')
            if (re.fullmatch(r'const\s+' + re.escape(value_type) + r'\s*&', original)
                    and local not in argument_types
                    and '}' not in body[copy.end():call.start()]
                    and len(re.findall(r'\b' + re.escape(local) + r'\b', body[:call.start()])) == 1):
                argument_types[local] = original
        arguments = split_cpp(call[2])
        if any(arg not in argument_types for arg in arguments):
            return [], 'lambda-native-argument-expression'
        return exact_match(symbols, owner, call[1], [argument_types[arg] for arg in arguments], const, value_locals=True), 'adapted'
    return [], 'unparsed-registration-pattern'


def planned_source_routes(raw, path, source, root, symbols):
    """Credit exact identities only when the embedded plan and typed body agree."""
    match = re.search(r'R"ABPLAN\((.*?)\)ABPLAN"', raw, re.DOTALL)
    if not match:
        return [], [], []
    plan = json.loads(match[1])
    expected_digest = plan.pop('digest', '')
    actual_digest = hashlib.sha256(json.dumps(plan, sort_keys=True, separators=(',', ':')).encode()).hexdigest()
    if expected_digest != actual_digest or plan.get('schema') != 1:
        raise ValueError('invalid embedded binding plan digest: ' + str(path))
    header = path.parent.parent / 'Public/AngelscriptAutoBindOwnedCalls.h'
    if not header.is_file():
        return [], [dict(reason='planned-typed-header-missing', file=str(header))], []
    body = header.read_text()
    native = {collector.identity(s): s for s in symbols}
    found, rejected = [], []
    for entry in plan.get('entries', []):
        identity = entry.get('id', '')
        symbol = native.get(identity)
        key = hashlib.sha256(identity.encode()).hexdigest()[:16]
        owner, name, input_type = entry.get('owner'), entry.get('name'), entry.get('input')
        wrapper = ('inline bool Call_' + key + '(const ' + owner + '* Value, ' + input_type
                   + ' Input) {\n    return Value->' + name + '(Input);\n}')
        registration = '.Method(Declaration, &AutoBindOwnedCalls::Call_' + key + ');'
        index = ('{"' + key + '", "' + entry['module'] + '", "' + owner + '", "' + name
                 + '", "' + input_type + '", "' + entry['declaration'] + '", &Lifecycle_' + key
                 + ', &Register_' + key + '}')
        signature = 'bool ' + name + '(' + input_type + ' Input) const'
        # Keep the type comparison in the same normalizer used by the native joins.
        matches = (symbol and symbol.get('canonicalName') == owner + '::' + name
                   and symbol.get('declaringModule') == entry['module'] and symbol.get('constMethod')
                   and normalize(symbol.get('returnType', {}).get('canonicalName', '')) == 'bool'
                   and [parameter_type(p.get('type', {}).get('canonicalName', '')) for p in symbol.get('parameters', [])]
                       == [parameter_type('const ' + input_type + '&')])
        if (not matches or entry.get('key') != key or entry.get('declaration') != signature
                or entry.get('semantics') != 'owning-input-copy' or wrapper not in body
                or registration not in raw or index not in raw):
            rejected.append(dict(reason='planned-typed-materialization-mismatch', nativeDeclarationId=identity,
                                 file=path.relative_to(source).as_posix()))
            continue
        found.append((identity, dict(source='autobind_generated', producerModule='AngelscriptAutoBindGenerated',
            mode='planned-owning-input', nativeRoute='adapted', returnAdapted=False,
            file=path.relative_to(source).as_posix(), line=raw.count('\n', 0, match.start()) + 1,
            root=str(root), asDeclaration=entry['declaration'], nativeOwner=owner,
            nativeSignature=native_signature(symbol), planDigest=expected_digest,
            observation='static-plan-and-typed-materialization; build-guard-and-activation-unverified')))
    return found, rejected, [dict(root=str(root), file=header.relative_to(source).as_posix(), sha256=digest(header))]



def enum_source_routes(text, symbols):
    """Join executable scoped Enum/value assignments, never canonical comments."""
    text = strip_comments(text)
    found = []
    code = mask_literals(text)
    for bind in re.finditer(r'FAngelscriptBinds::FBind\s+\w+\s*\(', text):
        if not code[bind.start():bind.start() + 1].strip():
            continue
        start = text.index('(', bind.start())
        body = text[start:balanced_end(text, start)]
        declarations = list(re.finditer(r'auto\s+(\w+)\s*=\s*FAngelscriptBinds::Enum\("(\w+)"\)\s*;', body))
        scopes = list(re.finditer(r'FAngelscriptBinds::FNamespace\s+\w+\("([\w:]*)"\)\s*;', body))
        if len(declarations) != 1 or len(scopes) != 1 or scopes[0].start() > declarations[0].start():
            continue
        body_code = mask_literals(body)
        if any(not body_code[m.start():m.start() + 1].strip() for m in declarations + scopes):
            continue
        variable, short = declarations[0].groups()
        name = (scopes[0][1] + '::' if scopes[0][1] else '') + short
        candidates = [s for s in symbols if s.get('declarationKind') == 'EnumDecl'
                      and s.get('definition') and s['canonicalName'] == name and public_surface(s)]
        if len(candidates) != 1:
            continue
        enum = candidates[0]
        matches = []
        assignments = list(re.finditer(r'\b' + re.escape(variable)
            + r'\["(\w+)"\]\s*=\s*static_cast<int32>\(([\w:]+)\)\s*;', body))
        for assignment in assignments:
            if not body_code[assignment.start():assignment.start() + 1].strip():
                continue
            value_name, native = assignment.groups()
            values = [s for s in symbols if s.get('declarationKind') == 'EnumConstantDecl'
                      and s.get('owner') == name and s['canonicalName'] == native
                      and native == name + '::' + value_name and public_surface(s)
                      and s['declaringModule'] == enum['declaringModule']]
            if len(values) == 1:
                matches.append(values[0])
        expected = {collector.identity(s) for s in symbols if s.get('declarationKind') == 'EnumConstantDecl'
                    and s.get('owner') == name and s['declaringModule'] == enum['declaringModule'] and public_surface(s)}
        if not expected or len(matches) != len(assignments) or len(matches) != len(expected) or {collector.identity(v) for v in matches} != expected:
            continue
        found += [(native, start, name) for native in [enum] + matches]
    return found


def source_routes(roots, symbols, inheritance_edges=()):
    routes, unresolved, inputs = collections.defaultdict(list), [], []
    for root in roots:
        source = root / 'Source' if (root / 'Source').is_dir() else root
        for path in sorted([*source.rglob('*.cpp'), *(root / 'Build/AutoBindBuildTool/ProjectTemplates/Manual').rglob('*.cpp.in')]):
            template = path.name.endswith('.cpp.in')
            relative = path.relative_to(root if template else source)
            if 'Tests' in relative.parts:
                continue
            raw = path.read_text(encoding='utf-8-sig', errors='replace')
            text = strip_comments(raw)
            generated = raw.startswith('// Generated by HeaderCollector generate_tests.py ')
            producer = 'AngelscriptProjectBindings' if template else (relative.parts[0] if len(relative.parts) > 1 else source.name)
            for parent in path.parents:
                if parent != source and source not in parent.parents:
                    break
                builds = list(parent.glob('*.Build.cs'))
                if len(builds) == 1:
                    producer = builds[0].name.removesuffix('.Build.cs')
                    break
            planned, plan_rejected, plan_inputs = planned_source_routes(raw, path, source, root, symbols)
            for identity, evidence in planned:
                routes[identity].append(evidence)
            unresolved += plan_rejected
            inputs += plan_inputs
            if planned or plan_rejected:
                inputs.append({'root': str(root), 'file': relative.as_posix(), 'sha256': digest(path)})
            if generated:
                enums = enum_source_routes(text, symbols)
                for native, start, name in enums:
                    routes[collector.identity(native)].append({
                        'source': 'autobind_generated', 'producerModule': producer,
                        'mode': 'enum-registration', 'nativeRoute': 'enum',
                        'file': relative.as_posix(), 'line': text.count('\n', 0, start) + 1,
                        'root': str(root), 'nativeOwner': native.get('owner', ''),
                        'asDeclaration': name, 'nativeSignature': native_signature(native),
                        'observation': 'static-enum-registration-expression; build-guard-and-activation-unverified'})
                if enums:
                    inputs.append({'root': str(root), 'file': relative.as_posix(), 'sha256': digest(path)})
            code = mask_literals(text)
            file_matches = list(re.finditer(r'(?:\.Method|\.Constructor|::BindGlobalFunction)\s*\(\s*"(?:\\.|[^"\\])*"\s*,', text))
            if not file_matches:
                continue
            inputs.append({'root': str(root), 'file': relative.as_posix(), 'sha256': digest(path)})
            for match in file_matches:
                if not code[match.start():match.start() + 1].strip():
                    continue
                start = text.index('(', match.start())
                end = balanced_end(text, start)
                expression = text[start + 1:end]
                candidates, mode = registration_target(expression, text[:start], symbols)
                if mode == 'placement-constructor' and len(candidates) == 1:
                    # A valid placement body attached to another script class is not exposure.
                    before = text[:match.start()]
                    owner_match = re.search(r'FAngelscriptBinds::ExistingClass\("([\w:]+)"\)\s*$', before)
                    variable = re.search(r'(\w+)\s*$', before)
                    if not owner_match and variable:
                        assignments = list(re.finditer(r'\b' + re.escape(variable[1])
                            + r'\s*=\s*FAngelscriptBinds::ExistingClass\("([\w:]+)"\)', before))
                        owner_match = assignments[-1] if assignments else None
                    if (not text[match.start():start].startswith('.Constructor')
                            or not owner_match or owner_match[1] != candidates[0]['owner']):
                        candidates, mode = [], 'constructor-registration-owner-mismatch'
                if mode == 'owned-static-factory' and len(candidates) == 1:
                    native = candidates[0]
                    namespaces = list(re.finditer(r'FAngelscriptBinds::FNamespace\s+\w+\("([\w:]+)"\)', text[:start]))
                    declaration = re.match(r'\s*"((?:\\.|[^"\\])*)"', expression)[1]
                    expected = (native['returnType']['canonicalName'] + ' '
                                + native['canonicalName'].rsplit('::', 1)[-1]
                                + '(FGameplayTagContainer InTags)')
                    if (not namespaces or namespaces[-1][1] != native['owner'] or declaration != expected):
                        candidates, mode = [], 'static-factory-namespace-or-signature-mismatch'
                if mode == 'static-field-read' and len(candidates) == 1:
                    before = text[:match.start()]
                    scope = re.search(r'FAngelscriptBinds::FNamespace\s+\w+\("([\w:]+)"\)\s*;\s*'
                                      r'(?:const\s+int32\s+\w+\s*=\s*)?FAngelscriptBinds\s*$', before)
                    if (not text[match.start():start].startswith('::BindGlobalFunction')
                            or not scope or scope[1] != candidates[0]['owner']):
                        candidates, mode = [], 'static-field-namespace-or-registration-mismatch'
                evidence = {'source': 'autobind_generated' if generated else 'manual',
                            'producerModule': producer, 'mode': mode,
                            'file': relative.as_posix(), 'line': text.count('\n', 0, start) + 1,
                            'observation': 'static-registration-expression; build-guard-and-activation-unverified',
                            'root': str(root)}
                if len(candidates) == 1:
                    native = candidates[0]
                    lambda_return = re.search(r'\]\s*\([^)]*\)\s*->\s*([^{}]+)\{', expression)
                    projected_return = bool(lambda_return and parameter_type(lambda_return[1]) not in {
                        parameter_type(native.get('returnType', {}).get('canonicalName', '')),
                        parameter_type(native.get('returnType', {}).get('sourceSpelling', ''))})
                    evidence['asDeclaration'] = re.match(r'\s*"((?:\\.|[^"\\])*)"', expression)[1]
                    evidence['nativeOwner'] = native.get('owner', '')
                    evidence['nativeSignature'] = native_signature(native)
                    if mode == 'static-field-read':
                        evidence['fieldAccess'] = 'readonly'
                    evidence['returnAdapted'] = projected_return
                    evidence['nativeRoute'] = 'direct' if not re.search(r'\[\s*\]\s*\(', expression) and native.get('exported') and not native.get('inline') and not projected_return else 'adapted'
                    routes[collector.identity(candidates[0])].append(evidence)
                else:
                    unresolved.append(dict(evidence, reason='ambiguous-native-overload' if candidates else ('native-declaration-not-in-collected-ir' if mode in {'direct', 'adapted'} else mode),
                                           expression=expression[:600]))
    by_id = {collector.identity(symbol): symbol for symbol in symbols}
    for identity in list(routes):
        entries = routes[identity]
        field_entries = [entry for entry in entries if entry.get('mode') in {'scalar-field-read', 'scalar-field-write'}]
        if not field_entries:
            continue
        value = by_id[identity].get('returnType', {})
        readonly = (value.get('const') or value.get('canonicalName', '').startswith('const ')
                    or collector.reflected_field_access(by_id[identity]) == 'readonly')
        required = {'scalar-field-read' if side == 'get' else 'scalar-field-write'
                    for side in collector.field_accessor_methods(by_id[identity], symbols, inheritance_edges)}
        complete = required <= {entry['mode'] for entry in field_entries}
        for entry in field_entries:
            entry['fieldAccess'] = 'readonly' if readonly else 'readwrite'
            if not complete:
                unresolved.append(dict(entry, reason='scalar-field-access-incomplete', nativeDeclarationId=identity))
        if not complete:
            routes[identity] = [entry for entry in entries if entry not in field_entries]
    return routes, unresolved, inputs


def reflection_wrappers(roots, symbols):
    """Index only typed UFUNCTION ScriptMixin single-return forwarders.

    This is source attribution, not a replacement C++ parser. Unsupported bodies
    and ambiguous overloads remain unknown, even with a registered catalog entry.
    """
    wrappers, inputs = collections.defaultdict(list), []
    for root in roots:
        source = root / 'Source' if (root / 'Source').is_dir() else root
        for path in sorted([*source.rglob('*.h'), *(root / 'Build/AutoBindBuildTool/ProjectTemplates/Manual').rglob('*.h.in')]):
            template = path.name.endswith('.h.in')
            relative = path.relative_to(root if template else source)
            if 'Tests' in relative.parts or path.name.endswith('.generated.h'):
                continue
            module = 'AngelscriptProjectBindings' if template else None
            for parent in path.parents:
                if parent != source and source not in parent.parents:
                    break
                builds = list(parent.glob('*.Build.cs'))
                if len(builds) == 1:
                    module = builds[0].name.removesuffix('.Build.cs')
                    break
            if not module:
                continue
            text = strip_comments(path.read_text(encoding='utf-8-sig', errors='replace').replace('{{MODULE_API}}', 'ANGELSCRIPTPROJECTBINDINGS_API'))
            code = mask_literals(text)
            used = False
            for cls in re.finditer(r'\bUCLASS\s*\(', code):
                start = code.index('(', cls.start())
                end = balanced_end(text, start)
                mixin = re.search(r'\bScriptMixin\s*=\s*"([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)"', text[start:end])
                declaration = re.match(r'\s*class\s+(?:\w+_API\s+)?(U\w+)\s*:\s*public\s+UObject\s*\{', code[end + 1:])
                if not mixin or not declaration:
                    continue
                class_name = declaration[1]
                body_start = end + 1 + declaration.end() - 1
                body_end = balanced_end(text, body_start)
                for fn in re.finditer(r'\bUFUNCTION\s*\(', code[body_start + 1:body_end]):
                    fn_start = body_start + 1 + fn.start()
                    meta_start = code.index('(', fn_start)
                    meta_end = balanced_end(text, meta_start)
                    signature = re.match(r'\s*static\s+([\w:<>*&\s]+?)\s+(\w+)\s*\(', code[meta_end + 1:])
                    if not signature:
                        continue
                    params_start = meta_end + 1 + signature.end() - 1
                    params_end = balanced_end(text, params_start)
                    body = re.match(r'\s*\{', code[params_end + 1:])
                    if not body:
                        continue
                    opening = params_end + 1 + body.end() - 1
                    closing = balanced_end(text, opening)
                    if closing > body_end:
                        continue
                    typed = []
                    for param in split_cpp(text[params_start + 1:params_end]):
                        parsed = re.fullmatch(r'(.+?[\s*&])([A-Za-z_]\w*)', param.strip())
                        if not parsed or '=' in param:
                            break
                        typed.append((parsed[1].strip(), parsed[2]))
                    else:
                        if not typed:
                            continue
                        receiver_type, receiver = typed[0]
                        receiver_shape = re.fullmatch(r'(const\s+)?([A-Za-z_]\w*(?:::[A-Za-z_]\w*)*)\s*([*&]?)', receiver_type)
                        if not receiver_shape or receiver_shape[2] != mixin[1]:
                            continue
                        owner, indirect = receiver_shape[2], receiver_shape[3]
                        separator = r'->' if indirect == '*' else r'\.'
                        forward = re.fullmatch(r'\s*return\s+' + re.escape(receiver) + r'\s*' + separator
                                               + r'\s*(operator\s*==|[A-Za-z_]\w*)\s*\(([^()]*)\)\s*;\s*',
                                               text[opening + 1:closing])
                        reason = None
                        candidates = []
                        name = re.sub(r'\s+', '', forward[1]) if forward else ''
                        if re.search(r'\bnamespace\b', code[:cls.start()]):
                            reason = 'wrapper-namespace-context-unresolved'
                        elif not forward:
                            reason = 'non-transparent-wrapper-body'
                        elif split_cpp(forward[2]) != [n for _, n in typed[1:]]:
                            reason = 'wrapper-argument-order-or-transform'
                        elif re.search(r'\b(?:ScriptName|ScriptMethod|ScriptOperator)\b', text[meta_start:meta_end]):
                            reason = 'wrapper-script-name-override'
                        else:
                            params = [t for t, _ in typed[1:]]
                            const = bool(receiver_shape[1])
                            candidates = exact_match(symbols, owner, name, params, const)
                            # A non-const lvalue also calls a const-only member. Do
                            # not fall back when a non-const overload exists.
                            if not const and not candidates and indirect == '&':
                                candidates = exact_match(symbols, owner, name, params, True)
                            candidates = [c for c in candidates if c in exact_match(
                                symbols, owner, name, params, bool(c.get('constMethod')), signature[1].strip())]
                            if indirect != '*':
                                # A named reference argument can also match a
                                # by-value overload; do not infer overload ranking.
                                alternatives = []
                                for c in symbols:
                                    if c.get('canonicalName') != owner + '::' + name or bool(c.get('constMethod')) != (bool(candidates[0].get('constMethod')) if candidates else const):
                                        continue
                                    native_params = c.get('parameters', [])
                                    if len(native_params) == len(params) and all(
                                            parameter_type(actual) == parameter_type(n['type']['canonicalName'])
                                            or ('&' in actual and '*' not in actual and parameter_type(
                                                re.sub(r'\bconst\b|&', '', actual)) == parameter_type(n['type']['canonicalName']))
                                            for actual, n in zip(params, native_params)):
                                        alternatives.append(c)
                                if len(alternatives) > 1:
                                    candidates, reason = [], 'ambiguous-native-overload'
                                elif any(c.get('virtual') for c in symbols if c.get('owner') == owner):
                                    candidates, reason = [], 'virtual-owner-lifetime'
                                elif not indirect and any(not c.get('constMethod') for c in candidates):
                                    candidates, reason = [], 'value-receiver-mutation'
                                else:
                                    candidates = [c for c in candidates if c.get('access') == 'public'
                                                  and not c.get('static') and not c.get('deleted')
                                                  and not c.get('templateDependent')]
                            if not reason and len(candidates) != 1:
                                reason = 'ambiguous-native-overload' if candidates else 'no-exact-native-signature'
                        # Retain failed attribution with the exact wrapper path;
                        # catalog observations remain unknown and explain why.
                        path_key = '/Script/' + module + '.' + class_name[1:] + ':' + signature[2]
                        evidence = {
                            'source': 'manual', 'producerModule': module, 'mode': 'adapted',
                            'registrationMechanism': 'reflection-wrapper', 'nativeRoute': 'adapted',
                            'root': str(root), 'file': relative.as_posix(),
                            'line': text.count('\n', 0, fn_start) + 1,
                            'nativeOwner': owner, 'nativeName': name}
                        if indirect != '*':
                            evidence['scriptName'] = signature[2].removeprefix('BP_')
                        if reason:
                            evidence['unresolvedReason'] = reason
                        wrappers[path_key].append((candidates, evidence))
                        used = True
            if used:
                inputs.append({'root': str(root), 'file': relative.as_posix(), 'sha256': digest(path)})
    return wrappers, inputs


def catalog_routes(path, symbols, catalog_pin, expected_pin, wrappers=None, existing_routes=None):
    if not path:
        return {}, {'supplied': False, 'activeCredit': False}
    if path.suffix == '.gz':
        with gzip.open(path, 'rt', encoding='utf-8-sig') as handle:
            catalog = json.load(handle)
    else:
        catalog = collector.read(path)
    snapshot = catalog.get('current', catalog)
    catalog_sha = digest(path)
    active = bool(catalog_pin and expected_pin and catalog_pin == expected_pin)
    result, exact_observations, unresolved = collections.defaultdict(list), 0, 0
    wrapper_reasons = collections.Counter()
    identities = {collector.identity(s): s for s in symbols}
    reflection_paths = collections.defaultdict(dict)
    for symbol in symbols:
        if symbol.get('reflectionKind') in {'UFUNCTION', 'UCLASS', 'UINTERFACE', 'USTRUCT', 'UPROPERTY'} and symbol.get('reflectionPath'):
            reflection_paths[symbol['reflectionPath']][collector.identity(symbol)] = symbol
    catalog_symbols = snapshot.get('symbols', [])
    api_fallback_routes, api_fallback_entries, api_fallback_targets = collections.defaultdict(list), set(), set()
    if catalog.get('schema') == 'angelscript-auto-bind-provider-metadata-v1' and active:
        api_entries, api_interface_entries = collections.defaultdict(list), collections.defaultdict(list)
        for index, entry in enumerate(catalog_symbols):
            producer = entry.get('source_module', '')
            if entry.get('origin') != 'cpp' or entry.get('available') is not True or not producer:
                continue
            if entry.get('nativeReflectionPath'):
                if entry.get('kind') == 'method' and producer == 'AngelscriptCode':
                    api_interface_entries[(entry.get('owner', ''), entry.get('name', ''))].append(
                        (index, entry, producer, 'runtime_reflection'))
                continue
            if producer == 'AngelscriptCode':
                source = 'runtime_reflection'
            elif producer.endswith('Manual') or producer == 'AngelscriptAutoBindRuntime':
                source = 'manual'
            else:
                continue
            api_entries[(entry.get('kind'), entry.get('owner', ''), entry.get('name', ''))].append(
                (index, entry, producer, source))
        native_enums, native_properties = collections.defaultdict(list), collections.defaultdict(list)
        for native in symbols:
            if (native.get('kind') == 'type' and native.get('declarationKind') == 'EnumDecl'
                    and native.get('reflectionKind') == 'UENUM' and native.get('definition')):
                native_enums[native['canonicalName']].append(native)
            if (native.get('kind') == 'data-member' and native.get('declarationKind') == 'FieldDecl'
                    and native.get('reflectionKind') == 'UPROPERTY'):
                native_properties[(native.get('owner', ''), native['canonicalName'].rsplit('::', 1)[-1])].append(native)

        def join_api_entries(native, entries, mechanism, expected_per_producer=1):
            by_producer = collections.defaultdict(list)
            for candidate in entries:
                by_producer[candidate[2]].append(candidate)
            native_id = collector.identity(native)
            joined = False
            for producer, candidates in by_producer.items():
                if len(candidates) != expected_per_producer:
                    continue
                source = candidates[0][3]
                evidence = {
                    'source': source, 'producerModule': producer,
                    'mode': 'reflection' if source == 'runtime_reflection' else 'adapted',
                    'registrationMechanism': mechanism,
                    'nativeRoute': 'reflection' if source == 'runtime_reflection' else 'manual',
                    'observation': 'pinned-api-catalog-exact-owner-name',
                    'snapshotId': snapshot.get('snapshot_id'), 'catalogSha256': catalog_sha,
                    'nativeReflectionPath': native.get('reflectionPath'),
                    'nativeSignature': native_signature(native),
                    'catalogEntryIds': sorted(candidate[1].get('id', '') for candidate in candidates)}
                if evidence not in api_fallback_routes[native_id]:
                    api_fallback_routes[native_id].append(evidence)
                api_fallback_entries.update(candidate[0] for candidate in candidates)
                joined = True
            if joined:
                api_fallback_targets.add(native_id)
            return joined

        def interface_method_matches(native, entry):
            declaration = re.fullmatch(
                r'\s*(.+?)\s+([\w:]+)::(~?\w+)\s*\((.*)\)\s*(const)?\s*',
                entry.get('declaration', ''))
            if not declaration:
                return False
            return_type, owner, name, params, const = declaration.groups()
            reflection_path = re.fullmatch(r'/Script/([^.:]+)\.([^.:]+):([^:]+)',
                                           entry.get('nativeReflectionPath', ''))
            def reflected_owner(value):
                return value[1:] if len(value) > 1 and value[0] in 'UAIF' and value[1].isupper() else value
            native_return = native.get('returnType', {})
            if (not reflection_path or reflection_path[1] != native.get('declaringModule')
                    or reflection_path[2] != reflected_owner(owner)
                    or reflection_path[3] != name or name != entry.get('name')
                    or reflected_owner(entry.get('owner', '')) != reflection_path[2]
                    or reflected_owner(native.get('owner', '')) != reflection_path[2]
                    or bool(const) != bool(native.get('constMethod'))
                    or normalize(return_type) not in {
                        normalize(native_return.get('canonicalName', '')),
                        normalize(native_return.get('sourceSpelling', native_return.get('canonicalName', '')))}):
                return False
            native_params = native.get('parameters', [])
            actual_params = split_cpp(params)
            return len(actual_params) == len(native_params) and all(
                parameter_type(actual) in {
                    parameter_type(param['type']['canonicalName']),
                    parameter_type(param['type'].get('sourceSpelling', param['type']['canonicalName']))}
                for actual, param in zip(actual_params, native_params))

        def join_interface_method(native, candidate):
            index, entry, producer, source = candidate
            native_id = collector.identity(native)
            evidence = {
                'source': source, 'producerModule': producer, 'mode': 'reflection',
                'registrationMechanism': 'uinterface-owner-path-alias',
                'nativeRoute': 'reflection', 'observation': 'pinned-api-catalog-exact-interface-signature',
                'snapshotId': snapshot.get('snapshot_id'), 'catalogSha256': catalog_sha,
                'nativeReflectionPath': entry.get('nativeReflectionPath'),
                'nativeSignature': native_signature(native), 'catalogEntryIds': [entry.get('id', '')]}
            api_fallback_routes[native_id].append(evidence)
            api_fallback_entries.add(index)
            api_fallback_targets.add(native_id)

        routed = existing_routes or {}
        for native in symbols:
            native_id = collector.identity(native)
            if routed.get(native_id) or not public_surface(native):
                continue
            if not native.get('reflectionPath'):
                if (native.get('kind') == 'method' and native.get('declarationKind') == 'CXXMethod'
                        and native.get('reflectionKind') == 'UFUNCTION' and native.get('owner', '').startswith('I')):
                    owner = 'U' + native['owner'][1:]
                    name = native['canonicalName'].rsplit('::', 1)[-1]
                    matches = [candidate for candidate in api_interface_entries.get((owner, name), [])
                               if interface_method_matches(native, candidate[1])]
                    if len(matches) == 1:
                        join_interface_method(native, matches[0])
                continue
            if native.get('kind') == 'type' and native.get('declarationKind') == 'EnumDecl' \
                    and native.get('reflectionKind') == 'UENUM' and native.get('definition'):
                if len(native_enums[native['canonicalName']]) != 1:
                    continue
                join_api_entries(native, api_entries.get(('enum', '', native['canonicalName']), []),
                                 'runtime-enum-catalog')
                continue
            if native.get('kind') != 'data-member' or native.get('declarationKind') != 'FieldDecl' \
                    or native.get('reflectionKind') != 'UPROPERTY':
                continue
            owner = native.get('owner', '')
            name = native['canonicalName'].rsplit('::', 1)[-1]
            if len(native_properties[(owner, name)]) != 1:
                continue
            if join_api_entries(native, api_entries.get(('property', owner, name), []),
                                 'runtime-property-catalog'):
                continue
            getters = api_entries.get(('method', owner, 'Get' + name), [])
            setters = api_entries.get(('method', owner, 'Set' + name), [])
            getter_modules = collections.defaultdict(list)
            setter_modules = collections.defaultdict(list)
            for candidate in getters:
                getter_modules[candidate[2]].append(candidate)
            for candidate in setters:
                setter_modules[candidate[2]].append(candidate)
            for producer in getter_modules.keys() & setter_modules.keys():
                if (not producer.endswith('Manual') and producer != 'AngelscriptAutoBindRuntime'
                        and not native.get('bitField')):
                    continue
                if len(getter_modules[producer]) != 1 or len(setter_modules[producer]) != 1:
                    continue
                join_api_entries(native, getter_modules[producer] + setter_modules[producer],
                                 'generated-property-get-set', expected_per_producer=2)

    for index, entry in enumerate(catalog_symbols):
        if index in api_fallback_entries:
            continue
        # Existing API catalogs without exact native identity are observations,
        # not an invitation to guess overloads from AS names or wrapper types.
        reflection_path = entry.get('nativeReflectionPath')
        if entry.get('registrationSource') == 'runtime-native-property' and not reflection_path:
            unresolved += 1
            continue
        native_id = entry.get('nativeDeclarationId')
        candidates = list(reflection_paths.get(reflection_path, {}).values()) if reflection_path else (
            [identities[native_id]] if native_id in identities else [])
        # A wrapper path is resolved only against that exact source UFUNCTION,
        # never by falling back to a catalog AS name or nativeDeclarationId.
        wrapper = (wrappers or {}).get(reflection_path, []) if reflection_path and not candidates else []
        if wrapper:
            if len(wrapper) != 1 or len(wrapper[0][0]) != 1:
                unresolved += 1
                wrapper_reasons[wrapper[0][1].get('unresolvedReason', 'ambiguous-wrapper-path')] += 1
                continue
            native, evidence = wrapper[0][0][0], wrapper[0][1]
            if (entry.get('declaringModule') != evidence['producerModule']
                    or entry.get('nativeReflectionKind', 'UFUNCTION') != 'UFUNCTION'
                    or entry.get('kind') != 'method'
                    or entry.get('owner') != evidence['nativeOwner']
                    or entry.get('name') != evidence.get('scriptName', evidence['nativeName'])
                    or ('scriptName' in evidence and entry.get('namespace', '') != '')):
                unresolved += 1
                continue
            if active and entry.get('registered') is True and entry.get('registrationSource') == 'reflection':
                route = dict(evidence, nativeReflectionPath=reflection_path,
                             nativeSignature=native_signature(native), observation='registered-wrapper-metadata-with-static-forwarder',
                             snapshotId=snapshot.get('snapshot_id'), catalogSha256=digest(path))
                if route not in result[collector.identity(native)]:
                    result[collector.identity(native)].append(route)
            continue
        if reflection_path:
            match = re.fullmatch(r'/Script/([^.:]+)\.[^:]+(?::[^:]+)?', reflection_path)
            if not match or not entry.get('declaringModule') or any(
                    s['declaringModule'] != entry['declaringModule'] or s['declaringModule'] != match[1]
                    for s in candidates):
                candidates = []
        if not reflection_path and not candidates and all(k in entry for k in ('nativeOwner', 'nativeName', 'nativeSignature', 'declaringModule')):
            candidates = [s for s in symbols if s['declaringModule'] == entry['declaringModule']
                          and s.get('owner', '') == entry['nativeOwner']
                          and s['canonicalName'].rsplit('::', 1)[-1] == entry['nativeName']
                          and normalize(native_signature(s)) == normalize(entry['nativeSignature'])]
        if len(candidates) != 1:
            unresolved += 1
            continue
        if reflection_path:
            native = candidates[0]
            reflection_kind = native.get('reflectionKind')
            if reflection_kind == 'UFUNCTION':
                if ':' not in reflection_path or entry.get('nativeReflectionKind', 'UFUNCTION') != 'UFUNCTION':
                    unresolved += 1
                    continue
            elif reflection_kind == 'UPROPERTY':
                if (':' not in reflection_path or entry.get('kind') != 'property'
                        or entry.get('nativeReflectionKind') != 'UPROPERTY'
                        or native.get('kind') != 'data-member' or native.get('declarationKind') != 'FieldDecl'):
                    unresolved += 1
                    continue
            elif (':' in reflection_path or entry.get('kind') != 'type'
                  or native.get('kind') != 'type' or not native.get('definition')
                  or entry.get('nativeReflectionKind') != reflection_kind
                  or native.get('declarationKind') != ('StructDecl' if reflection_kind == 'USTRUCT' else 'ClassDecl')):
                unresolved += 1
                continue
        native_type = entry.get('kind') == 'type'
        native_property = entry.get('kind') == 'property'
        origin_unresolved = native_type or native_property
        expected_source = 'runtime-native-type' if native_type else ('runtime-native-property' if native_property else 'reflection')
        if entry.get('registered') is not True or entry.get('registrationSource') != expected_source:
            continue
        exact_observations += 1
        if active:
            evidence = {
                'source': 'runtime_native_type' if native_type else ('runtime_native_property' if native_property else 'runtime_reflection'), 'producerModule': entry.get('producerModule', entry.get('source_module')),
                'mode': 'origin-unresolved' if origin_unresolved else 'reflection', 'observation': 'runtime-active-metadata',
                'snapshotId': snapshot.get('snapshot_id'), 'catalogSha256': catalog_sha,
                'nativeReflectionPath': reflection_path,
                'nativeSignature': native_signature(candidates[0])}
            routes = result[collector.identity(candidates[0])]
            if evidence not in routes:
                routes.append(evidence)
    for native_id, evidence in api_fallback_routes.items():
        for route in evidence:
            if route not in result[native_id]:
                result[native_id].append(route)
    exact_observations += len(api_fallback_targets)
    return result, {'supplied': True, 'sha256': catalog_sha, 'snapshotId': snapshot.get('snapshot_id'),
                    'catalogPin': catalog_pin, 'expectedRuntimePin': expected_pin, 'activeCredit': active,
                    'exactReflectedObservations': exact_observations, 'unjoinedEntries': unresolved,
                    'unresolvedWrapperReasons': dict(sorted(wrapper_reasons.items())),
                    'limitation': 'Credit requires matching active pins, exact native reflection identity, a unique enum/property owner-name API-catalog identity, or an exact UInterface owner/signature API-catalog identity; legacy native type/property registration origin remains unresolved.'}


def git_pin(root):
    top = subprocess.run(['git', '-C', str(root), 'rev-parse', '--show-toplevel'], capture_output=True, text=True)
    if top.returncode or pathlib.Path(top.stdout.strip()).resolve() != root.resolve():
        return None
    result = subprocess.run(['git', '-C', str(root), 'rev-parse', 'HEAD'], capture_output=True, text=True)
    return result.stdout.strip() if result.returncode == 0 else None


def script_virtual_slot_matches(symbols, edges, slots):
    """Map identities of method declarations that would shadow a script virtual override slot to slot indices.

    The runtime skips an override when the adapter's native class or one of its
    ancestors already has a script method with the slot's name, parameter types and
    constness (return type and declaring class do not matter). Classes below the
    adapter's class cannot shadow its override and are not matched. The chain is the
    collected inheritance plus the adapter's own `owners` (read from its headers), so
    a class missing from the collected edges cannot hide a declaration.
    """
    bases = collections.defaultdict(set)
    for edge in edges:
        if edge.get('derivedCanonicalName') and edge.get('baseCanonicalName'):
            bases[edge['derivedCanonicalName']].add(edge['baseCanonicalName'])
    chains = {}
    def chain(name):
        if name not in chains:
            seen, pending = set(), [name]
            while pending:
                current = pending.pop()
                if current not in seen:
                    seen.add(current)
                    pending.extend(bases.get(current, ()))
            chains[name] = seen
        return chains[name]
    def key(name, parameters, const):
        return name, tuple(parameter_type(p) for p in parameters), bool(const)
    by_key = collections.defaultdict(list)
    for index, slot in enumerate(slots):
        by_key[key(slot['name'], slot['parameters'], slot['const'])].append(
            (index, chain(slot['nativeType']) | set(slot.get('owners', ()))))
    names = {slot['name'] for slot in slots}
    result = {}
    for symbol in symbols:
        name = symbol.get('canonicalName', '').rpartition('::')[2]
        if symbol.get('kind') != 'method' or symbol.get('static') or name not in names:
            continue
        parameters = [(p.get('type', {}).get('sourceSpelling') or p.get('type', {}).get('canonicalName', ''))
                      for p in symbol.get('parameters', [])]
        matched = [index for index, owners in by_key.get(key(name, parameters, symbol.get('constMethod')), ())
                   if symbol.get('owner') in owners]
        if matched:
            result[collector.identity(symbol)] = matched
    return result


def script_virtual_slot_exclusions(symbols, edges, slots):
    """Identities of method declarations that must get no native call binding for these slots."""
    return set(script_virtual_slot_matches(symbols, edges, slots))


def script_virtual_slot_text(slot):
    return '%s::%s(%s)%s' % (slot['nativeType'], slot['name'], ', '.join(slot['parameters']),
                             ' const' if slot['const'] else '')


def declaration_status(symbol, sources, capabilities, script_virtual_slot=False):
    """Eligibility is independent of exact registration and runtime activation."""
    if sources:
        return 'bound', 'exact-native-registration-route', None
    if script_virtual_slot:
        # A project script override owns this slot; native call bindings are withheld on purpose.
        return 'unsupported', SCRIPT_VIRTUAL_SLOT_REASON, 'excluded'
    # Older/test IR may omit classifier facts. Never invent those facts.
    required = ('access', 'templateDependent', 'exported', 'inline', 'virtual',
                'kind', 'static', 'owner', 'returnType', 'parameters')
    if any(key not in symbol for key in required):
        return 'unknown', 'classifier-facts-incomplete', None
    disposition, reason = collector.classify(symbol, {}, **capabilities)
    if disposition == 'direct':
        return 'handleable', reason, disposition
    if disposition == 'curated':
        return 'needs-adaptation', reason, disposition
    if disposition == 'unsupported' and reason == 'abi-not-exported':
        return 'not-exported', reason, disposition
    # This finite policy comes from actual classifier denials, never arbitrary
    # unresolved registration reasons or a missing type/route.
    if disposition == 'unsupported' and reason in {
            'private-access', 'protected-access', 'deleted-declaration',
            'template-not-instantiated', 'variadic-abi'}:
        return 'unsupported', reason, disposition
    return 'unknown', reason, disposition


def status_counts(rows):
    return {status: sum(row['status'] == status for row in rows) for status in STATUSES}


def ir_target(ir):
    targets = {h.get('contract', {}).get('target') for h in ir.get('headers', [])}
    targets.discard(None)
    targets.discard('')
    if ir.get('target'):
        targets.add(ir['target'])
    if len(targets) > 1:
        raise ValueError('IR contains conflicting target contracts: ' + ', '.join(sorted(targets)))
    return next(iter(targets), 'UNKNOWN')


def build_report(descriptors, ir_paths, source_roots, catalog=None, catalog_pin=None, expected_runtime_pin=None, *, _target_reports=True,
                 script_virtual_slots=(), extended_signatures=True):
    """extended_signatures is the project's bBindExtendedNativeSignatures: it selects the classifier table the generator used."""
    engine_roots = tuple(root for root in (engine_root_from_descriptor(path) for path in descriptors) if root)
    for root in source_roots:
        if not root.is_dir():
            raise ValueError('source root does not exist: ' + str(root))
        if not any(path.is_file() for suffix in ('*.h', '*.cpp') for path in root.rglob(suffix)):
            raise ValueError('source root contains no .h or .cpp inputs: ' + str(root))
    symbols, ir_inputs, headers = {}, [], []
    inheritance_edges = []
    module_complete = collections.defaultdict(list)
    target_paths = collections.defaultdict(list)
    for path in ir_paths:
        ir = collector.read(path)
        header_collection = collector.header_collection_summary(ir.get('headers', []))
        inheritance_edges.extend(edge for edge in ir.get('inheritanceEdges', []) if edge not in inheritance_edges)
        target_paths[ir_target(ir)].append(path)
        ir_inputs.append({'path': str(path), 'sha256': digest(path), 'complete': ir.get('complete') is True,
                          'headerCollection': header_collection,
                          'target': ir_target(ir), 'engineProfile': ir.get('engineProfile'), 'headerScope': ir.get('headerScope'),
                          'compileDatabaseSha256': ir.get('compileDatabaseSha256'),
                          'headers': [{k: h.get(k) for k in ('module', 'header', 'status')} |
                                      {'contract': {k: h.get('contract', {}).get(k) for k in
                                                    ('target', 'platform', 'config', 'inputDigest', 'toolSha256', 'digestVerification')}}
                                     for h in ir.get('headers', [])]})
        for module in ir.get('modules', []):
            module_complete[module].append(ir.get('moduleCompleteness', {}).get(module, ir.get('complete') is True))
        headers.extend(ir.get('headers', []))
        for symbol in ir['symbols']:
            key = collector.identity(symbol)
            if key in symbols and symbols[key] != symbol:
                # Same declaration may occur in multiple collection contexts;
                # only identity-affecting disagreements are fatal.
                if native_signature(symbols[key]) != native_signature(symbol):
                    raise ValueError('conflicting native declaration: ' + key)
            symbols[key] = symbol
    values = list(symbols.values())
    location_counts = collections.Counter((s.get('headerPath'), s.get('line'), s.get('column')) for s in values)
    source_cache = {}
    reflected_enums = {s['canonicalName'] for s in values if s.get('declarationKind') == 'EnumDecl' and s.get('reflectionKind')}
    routes, unresolved, source_inputs = source_routes(source_roots, values, inheritance_edges)
    wrappers, wrapper_inputs = reflection_wrappers(source_roots, values)
    source_inputs.extend(wrapper_inputs)
    dynamic, runtime = catalog_routes(catalog, values, catalog_pin, expected_runtime_pin, wrappers, routes)
    for key, evidence in dynamic.items():
        routes[key].extend(evidence)
    runtime_types, directory = set(), {}
    type_catalog_reason = 'runtime-type-catalog-not-pin-verified'
    if catalog and catalog_pin and catalog_pin == expected_runtime_pin:
        try:
            runtime_types, directory = collector.runtime_type_directory(catalog)
            type_catalog_reason = 'pin-verified-runtime-type-directory'
        except ValueError as error:
            type_catalog_reason = str(error)
    definitions = {s['canonicalName']: s for s in values
                   if s.get('kind') == 'type' and s.get('definition')}
    value_owners = {name for name, s in definitions.items() if s.get('declarationKind') == 'StructDecl'}
    owned_types = {name for name in value_owners if definitions[name].get('reflectionKind') == 'USTRUCT'}
    equality_types = set(directory.get('equalityTypeNames', []))
    for symbol in values:
        if symbol['canonicalName'].endswith('::operator=='):
            if symbol.get('owner'):
                equality_types.add(symbol['owner'])
    capabilities = dict(runtime_types=runtime_types, value_owners=value_owners,
                        native_object_types=set(directory.get('nativeObjectTypeNames', [])),
                        equality_types=equality_types, owned_value_types=owned_types,
                        runtime_methods=[entry for key, entries in directory.items()
                                         if key.endswith('Methods') or key == 'nativeProperties'
                                         for entry in entries],
                        extended_signatures=extended_signatures)
    slot_excluded = script_virtual_slot_exclusions(values, inheritance_edges, script_virtual_slots) if script_virtual_slots else set()
    plugins, owners = [], {}
    for descriptor in descriptors:
        info = collector.read(descriptor)
        modules = [m['Name'] for m in info.get('Modules', [])]
        for module in modules:
            if module in owners:
                raise ValueError('module belongs to multiple plugin descriptors: ' + module)
            owners[module] = descriptor.stem
        selected = [s for s in values if s['declaringModule'] in modules]
        rows = []
        for symbol in selected:
            key = collector.identity(symbol)
            evidence = routes.get(key, [])
            sources = sorted({e['source'] for e in evidence})
            reflected = bool(symbol.get('reflectionKind') or
                             (symbol.get('declarationKind') == 'EnumConstantDecl' and symbol.get('owner') in reflected_enums))
            reasons = []
            if symbol.get('access') != 'public':
                reasons.append(symbol.get('access', 'unknown') + '-access')
            if symbol.get('templateDependent'):
                reasons.append('template-not-instantiated')
            if symbol.get('deleted'):
                reasons.append('deleted-declaration')
            classified = dict(symbol)
            owner = definitions.get(symbol.get('owner'), {})
            classified['ownerDeclarationKind'] = owner.get('declarationKind', '')
            classified['ownerReflectionKind'] = owner.get('reflectionKind', '')
            if symbol.get('declarationKind') in {'FieldDecl', 'VarDecl'}:
                classified['returnDeclarationKind'] = definitions.get(collector.base_type(symbol.get('returnType', {})), {}).get('declarationKind', '')
            if symbol.get('declarationKind') == 'FieldDecl':
                classified['fieldAccessorMethods'] = collector.field_accessor_methods(classified, values, inheritance_edges)
            if reflected and not classified.get('reflectionKind'):
                classified['reflectionKind'] = 'inherited-enum-reflection'
            status, status_reason, disposition = declaration_status(classified, sources, capabilities, key in slot_excluded)
            legacy_public = public_surface(symbol)
            glue_reason = report_glue_reason(symbol, engine_roots, location_counts, source_cache) if legacy_public else None
            rows.append({'id': key, 'canonicalName': symbol['canonicalName'], 'nativeSignature': native_signature(symbol),
                         'kind': symbol.get('kind'), 'declarationKind': symbol.get('declarationKind'),
                         'headerPath': symbol.get('headerPath'), 'line': symbol.get('line'), 'declaringModule': symbol['declaringModule'],
                         'publicApi': legacy_public and not glue_reason, 'publicApiBeforeGlue': legacy_public,
                         'nonApiGlueReason': glue_reason, 'reflected': reflected,
                         'exported': symbol.get('exported'), 'inline': symbol.get('inline'),
                         'templateDependent': symbol.get('templateDependent'),
                         'sources': sources, 'routes': evidence,
                         'state': 'bound-route' if sources else 'UNKNOWN',
                         'status': status, 'statusReason': status_reason, 'classifierDisposition': disposition,
                         'unsupportedReasons': reasons})
        public = [r for r in rows if r['publicApi']]
        legacy_public = [r for r in rows if r['publicApiBeforeGlue']]
        glue = [r for r in legacy_public if r['nonApiGlueReason']]
        count = lambda predicate: sum(bool(predicate(r)) for r in public)
        bound = count(lambda r: r['sources'])
        complete = all(module_complete.get(m) and all(module_complete[m]) for m in modules)
        counts = {'allCollected': len(rows),
                  'allCollectedByKind': dict(collections.Counter(r['kind'] for r in rows)),
                  'allCollectedReflected': sum(r['reflected'] for r in rows),
                  'allCollectedNonReflected': sum(not r['reflected'] for r in rows),
                  'publicApi': len(public),
                  'publicApiBeforeGlue': len(legacy_public),
                  'nonApiGlue': len(glue),
                  'nonApiGlueCounts': dict(collections.Counter(r['nonApiGlueReason'] for r in glue)),
                  'publicByKind': dict(collections.Counter(r['kind'] for r in public)),
                  'reflected': count(lambda r: r['reflected']), 'nonReflected': count(lambda r: not r['reflected']),
                  'boundUnion': bound, 'bySource': {s: count(lambda r: s in r['sources']) for s in SOURCES},
                  'registeredOriginUnknown': count(lambda r: bool({'runtime_native_type', 'runtime_native_property'} & set(r['sources']))),
                  'sourceOverlap': count(lambda r: len(r['sources']) > 1),
                  'generatedDirect': count(lambda r: any(e['source'] == 'autobind_generated' and e.get('nativeRoute') == 'direct' for e in r['routes'])),
                  'generatedAdapted': count(lambda r: any(e['source'] == 'autobind_generated' and e.get('nativeRoute') == 'adapted' for e in r['routes'])),
                  'generatedExportedNonInline': count(lambda r: r['exported'] is True and not r['inline'] and 'autobind_generated' in r['sources']),
                  'unknown': count(lambda r: r['state'] == 'UNKNOWN'),
                  'nonReflectedUnknown': count(lambda r: not r['reflected'] and not r['sources']),
                  'reflectedWithoutExactRoute': count(lambda r: r['reflected'] and not r['sources']),
                  'explicitlyUnsupported': count(lambda r: r['status'] == 'unsupported'),
                  'statusCounts': status_counts(public),
                  'allCollectedStatusCounts': status_counts(rows),
                  'statusReasons': {status: dict(collections.Counter(r['statusReason'] for r in public
                                      if r['status'] == status)) for status in STATUSES},
                  'eligibilityBlockers': dict(collections.Counter(reason for r in public for reason in r['unsupportedReasons'])),
                  'unbound': None,
                  'runtimeReflectionExactCount': None,
                  'sourceCountMeaning': 'Observed exact-join lower bounds; runtime_native_type/runtime_native_property confirm registration with unresolved origin; runtime reflection zero does not establish absence.',
                  'privateOrProtectedCollected': sum(any(x.endswith('-access') for x in r['unsupportedReasons']) for r in rows),
                  'templateDependentCollected': sum(bool(r['templateDependent']) for r in rows),
                  'unexportedPublic': count(lambda r: r['exported'] is False)}
        plugins.append({'plugin': descriptor.stem, 'descriptorSha256': digest(descriptor), 'modules': modules,
                        'moduleTypes': {m['Name']: m.get('Type') for m in info.get('Modules', [])},
                        'collectedModules': sorted(set(s['declaringModule'] for s in selected)),
                        'missingModules': [m for m in modules if not module_complete.get(m)],
                        'denominatorComplete': bool(complete),
                        'moduleCompleteness': {m: bool(module_complete.get(m) and all(module_complete[m])) for m in modules},
                        'headerCollection': {m: collector.header_collection_summary(
                            [h for h in headers if h.get('module') == m]) for m in modules},
                        'observedCounts': counts,
                        'observedBoundShare': bound / len(public) if public else None,
                        'wholePluginCoverage': bound / len(public) if complete and public else None,
                        'shareMeaning': 'Exact joined public declarations / observed public declarations. Static routes may be guarded; missing routes remain unknown. A whole-plugin share requires every descriptor module collected completely.',
                        'declarations': rows})
    if _target_reports:
        for target, paths in sorted(target_paths.items()):
            target_report = build_report(descriptors, paths, source_roots, catalog, catalog_pin,
                                         expected_runtime_pin, _target_reports=False,
                                         script_virtual_slots=script_virtual_slots, extended_signatures=extended_signatures)
            for plugin, target_plugin in zip(plugins, target_report['plugins']):
                plugin.setdefault('targets', {})[target] = target_plugin
    return {'schemaVersion': 1, 'plugins': plugins, 'irInputs': ir_inputs,
            'toolSha256': digest(pathlib.Path(__file__)),
            'collectorSha256': digest(pathlib.Path(collector.__file__)),
            'sourceRoots': [{'path': str(root), 'gitPin': git_pin(root)} for root in source_roots],
            'sourceInputs': source_inputs, 'runtimeCatalog': runtime,
            'runtimeActivationComplete': False,
            'typeEligibilityEvidence': {'reason': type_catalog_reason, 'directorySha256': directory.get('fileSha256')},
            'unresolvedRegistrations': unresolved,
            'unresolvedRegistrationCounts': dict(collections.Counter(u['reason'] for u in unresolved)),
            'notes': ['All counts deduplicate native declaring-module + canonical overload identity.',
                      'Public API excludes forward-only declarations, recognized UHT glue, and the separately reported generated-glue bucket; the bucket is identified from generated declarations and exact source macro locations.',
                      'Reflected/non-reflected are mutually exclusive; binding sources may overlap. Generated direct means an exported non-inline native route without a detected return projection; adapted includes inline/unexported routes and typed return projections. Exported/inline remain independent source facets; none proves runtime activation.',
                      'No absent source pattern or missing catalog proves unbound. Eligibility blockers are source facts, not a product unsupported policy; status uses only classifier denials for explicit unsupported; the legacy UNKNOWN state still means no exact route.',
                      'Status is mutually exclusive: bound exact routes, handleable classifier eligibility (not emitter or activation proof), needs-adaptation curated rules, not-exported ABI denial, unsupported explicit source/ABI denial, unknown unresolved facts. Counts cover observed public declarations; allCollectedStatusCounts includes excluded/non-public declarations.',
                      'Target reports use only IR bearing that actual target contract. Missing target inputs are absent, never copied or inferred from another target. Legacy top-level plugin counts remain the cross-input native union.',
                      'IR pins/digests describe historical collection; source pins describe this scan. No current full-header byte equivalence is inferred.']}


def table(report):
    lines = ['Plugin | All collected | Public before glue | Non-API glue | Public | Reflected | Non-reflected | Bound route union | AutoBind | Gen direct | Gen adapted | Manual | Reflection producer lower bound | Native type origin unresolved | Native property origin unresolved | Overlap | UNKNOWN | Denominator complete',
             '--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---']
    for plugin in report['plugins']:
        c = plugin['observedCounts']
        lines.append(' | '.join(map(str, [plugin['plugin'], c['allCollected'], c['publicApiBeforeGlue'], c['nonApiGlue'], c['publicApi'], c['reflected'], c['nonReflected'], c['boundUnion'],
                                         c['bySource']['autobind_generated'], c['generatedDirect'], c['generatedAdapted'], c['bySource']['manual'], c['bySource']['runtime_reflection'], c['bySource']['runtime_native_type'], c['bySource']['runtime_native_property'],
                                         c['sourceOverlap'], c['unknown'], plugin['denominatorComplete']])))
    lines += ['', 'Counts are observed lower bounds. Static registration guards and runtime activation remain unverified; no missing route establishes unbound.',
              'Whole-plugin percentages are unknown when any descriptor module is missing or incomplete. Reflection zero means no accepted observations, not absence.']
    for plugin in report['plugins']:
        if plugin['missingModules']:
            lines.append(plugin['plugin'] + ' missing modules: ' + ', '.join(plugin['missingModules']))
    lines += ['', 'Plugin / target | Public | Bound | Handleable | Needs adaptation | Not exported | Unsupported | Unknown | Complete',
              '--- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---:']
    for plugin in report['plugins']:
        for target, entry in plugin.get('targets', {'UNKNOWN': plugin}).items():
            counts = entry['observedCounts']
            lines.append(' | '.join(map(str, [plugin['plugin'] + ' / ' + target, counts['publicApi']]
                                       + [counts['statusCounts'][status] for status in STATUSES]
                                       + [entry['denominatorComplete']])))
    lines += ['', 'Handleable means source eligibility only; emitter coverage and runtime activation are unverified. Legacy UNKNOWN counts declarations without an exact route, including eligible and blocked declarations.']
    if 'scriptVirtuals' in report:
        lines += ['', 'Script virtual adapters (generated source only; compilation and runtime unverified):']
        for adapter in report['scriptVirtuals']['generatedAdapters']:
            for method in adapter.get('methods', []):
                lines.append('- generated: ' + adapter['nativeClass'] + ' — ' + method['signature'])
        for cls in report['scriptVirtuals']['inventory']:
            if cls.get('reason'):
                lines.append('- class rejected: ' + cls['nativeType'] + ' (' + cls['reason'] + ')')
            for method in cls.get('methods', []):
                lines.append('- ' + method['status'] + ': ' + cls['nativeType'] + ' — ' + method['method']
                             + (' (' + method['reason'] + ')' if method.get('reason') else ''))
    return '\n'.join(lines) + '\n'


def script_virtual_report(manifest_path, inventory_path):
    """Report generated source separately from rejected batch inventory slots."""
    result = {'generatedAdapters': [], 'inventory': []}
    if manifest_path:
        manifest = collector.read(manifest_path)
        if (manifest.get('schemaVersion') != 1 or not isinstance(manifest.get('adapters'), list)
                or not isinstance(manifest.get('files'), dict) or not manifest['files']):
            raise ValueError('invalid script virtual manifest')
        for adapter in manifest['adapters']:
            if (not isinstance(adapter, dict) or not isinstance(adapter.get('nativeClass'), str)
                    or not isinstance(adapter.get('methods'), list)
                    or any(not isinstance(m, dict) or not isinstance(m.get('signature'), str) for m in adapter['methods'])):
                raise ValueError('invalid script virtual adapter')
        for relative, expected in manifest.get('files', {}).items():
            if not isinstance(relative, str) or not isinstance(expected, str):
                raise ValueError('invalid script virtual manifest file')
            path = pathlib.PurePosixPath(relative)
            if path.is_absolute() or '..' in path.parts or str(path) != relative:
                raise ValueError('unsafe script virtual manifest path')
            output = manifest_path.parent.joinpath(*path.parts)
            if not output.resolve().is_relative_to(manifest_path.parent.resolve()):
                raise ValueError('unsafe script virtual manifest path')
            if not output.is_file() or digest(output) != expected:
                raise ValueError('script virtual generated source differs from manifest: ' + relative)
        result['generatedAdapters'] = manifest['adapters']
        if isinstance(manifest.get('batchInventory'), list):
            result['inventory'] = manifest['batchInventory']
    if inventory_path:
        inventory = collector.read(inventory_path)
        if not isinstance(inventory.get('classes'), list):
            raise ValueError('invalid script virtual inventory')
        result['inventory'] = inventory['classes']
    for cls in result['inventory']:
        if (not isinstance(cls, dict) or not isinstance(cls.get('nativeType'), str)
                or not isinstance(cls.get('methods'), list)
                or any(not isinstance(m, dict) or not isinstance(m.get('method'), str)
                       or m.get('status') not in ('eligible', 'rejected', 'shadowed')
                       or not isinstance(m.get('reason'), str) for m in cls['methods'])):
            raise ValueError('invalid script virtual inventory class')
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--plugin', required=True, action='append', type=pathlib.Path, help='Real .uplugin descriptor; repeat for multiple plugins')
    parser.add_argument('--ir', action='append', type=pathlib.Path, default=[], help='Existing module-ir.json; repeat for multiple collections')
    parser.add_argument('--source-root', required=True, action='append', type=pathlib.Path, help='Plugin/repository containing real Source registrations')
    parser.add_argument('--catalog', type=pathlib.Path)
    parser.add_argument('--catalog-pin')
    parser.add_argument('--expected-runtime-pin')
    parser.add_argument('--config', type=pathlib.Path, help='Project Config/DefaultAngelscriptAutoBind.ini: its bBindExtendedNativeSignatures '
                        '(default True, as in generation) selects the classifier table; omitted means enabled')
    parser.add_argument('--script-virtual-manifest', type=pathlib.Path, help='Generated script virtual adapter manifest')
    parser.add_argument('--script-virtual-inventory', type=pathlib.Path, help='Batch virtual inventory with rejection reasons')
    parser.add_argument('--output', required=True, type=pathlib.Path)
    args = parser.parse_args(argv)
    if not args.ir:
        parser.error('No HeaderCollector IR supplied. See PluginCoverage.md for exact prepare/database/collect commands. Run module_collect.py prepare then collect with the real engine root, plugin module inventory, compile database and helper (see README.md); pass the resulting module-ir.json using --ir. This tool does not infer C++ declarations from tokens.')
    try:
        for root in args.source_root:
            if not root.is_dir():
                raise ValueError('source root does not exist: ' + str(root))
        script_virtuals = (script_virtual_report(args.script_virtual_manifest, args.script_virtual_inventory)
                           if args.script_virtual_manifest or args.script_virtual_inventory else None)
        slots = [slot for adapter in (script_virtuals or {}).get('generatedAdapters', []) for slot in adapter.get('excludedSlots', [])]
        report = build_report(args.plugin, args.ir, args.source_root, args.catalog, args.catalog_pin, args.expected_runtime_pin,
                              script_virtual_slots=slots,
                              extended_signatures=collector.extended_signatures_enabled(args.config) if args.config else True)
        if script_virtuals is not None:
            report['scriptVirtuals'] = script_virtuals
        collector.write(args.output, report)
        args.output.with_suffix('.md').write_text(table(report), encoding='utf-8')
        print(table(report), end='')
        print('JSON:', args.output)
        return 0
    except (OSError, ValueError, KeyError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    sys.exit(main())
