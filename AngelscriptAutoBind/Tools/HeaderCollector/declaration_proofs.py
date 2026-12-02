# SPDX-License-Identifier: MPL-2.0
"""Recover native declaration evidence from authenticated header bytes."""
import pathlib
import re

import launcher
import project_selection

VALUE_OPERATOR_NAMES = {'operator==': 'opEquals', 'operator+': 'opAdd', 'operator-': 'opSub',
                        'operator*': 'opMul', 'operator/': 'opDiv', 'operator%': 'opMod',
                        'operator&': 'opAnd', 'operator|': 'opOr', 'operator^': 'opXor'}


def prove_value_constructor_declarations(ir, engine_root, project_root=None):
    """Recover missing default/deprecation facts from the exact collected header bytes.

    Old IR does not contain default arguments. Only a literal declaration at its
    recorded location, with the same parameter types/names, earns source proof.
    Macro-generated or otherwise unparsed declarations remain ineligible.
    """
    headers = {(h.get('module'), h.get('header')): h for h in ir.get('headers', [])
               if h.get('status') == 'collected'}
    cache = {}
    for symbol in ir['symbols']:
        constructor = symbol.get('declarationKind') == 'Constructor'
        operator = symbol.get('canonicalName', '').rsplit('::', 1)[-1] in VALUE_OPERATOR_NAMES
        if not constructor and not operator:
            continue
        proof_key = 'constructorDeclarationProof' if constructor else 'operatorDeclarationProof'
        symbol.pop(proof_key, None)
        relative = pathlib.PurePosixPath(symbol.get('headerPath', ''))
        if relative.is_absolute() or '..' in relative.parts:
            raise ValueError('invalid constructor header path')
        key = (symbol['declaringModule'], str(relative))
        header = headers.get(key, {})
        contract = header.get('contract', {})
        if contract.get('digestVerification') != 'launcher-verified-v1':
            continue
        if key not in cache:
            path = project_selection.source_path(engine_root, project_root, str(relative))
            sha = launcher.digest_file(path)
            if sha != contract.get('inputDigest'):
                raise ValueError('constructor header differs from native input: ' + str(relative))
            text = path.read_text(encoding='utf-8-sig')
            # Preserve source locations while hiding comments and quoted strings.
            masked = re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"',
                            lambda m: re.sub(r'[^\n]', ' ', m[0]), text, flags=re.S)
            offsets = [0]
            for source_line in masked.splitlines(keepends=True):
                offsets.append(offsets[-1] + len(source_line))
            cache[key] = (masked, offsets, sha)
        masked, offsets, sha = cache[key]
        line, column = symbol.get('line', 0), symbol.get('column', 0)
        if not 1 <= line < len(offsets) or column < 1:
            continue
        offset = offsets[line - 1] + column - 1
        short = symbol['owner'].rsplit('::', 1)[-1] if constructor else symbol['canonicalName'].rsplit('::', 1)[-1]
        match = re.compile(re.escape(short) + r'\s*\(([^(){}]*)\)', re.S).match(masked, offset)
        if not match:
            continue
        raw = match[1]
        # Defaults and attribute macros are deliberately not interpreted.
        prefix = masked[max(masked.rfind(';', 0, offset), masked.rfind('}', 0, offset),
                            masked.rfind('{', 0, offset)) + 1:offset]
        if '=' in raw or 'deprecated' in prefix.lower() or symbol.get('deprecated'):
            continue
        actual = [re.sub(r'\s+', '', p) for p in raw.split(',') if p.strip()]
        expected = [re.sub(r'\s+', '', p['type'].get('sourceSpelling', p['type']['canonicalName'])
                           + ' ' + p.get('name', '')) for p in symbol.get('parameters', [])]
        if actual != expected:
            continue
        symbol[proof_key] = {'headerSha256': sha, 'noDefaultArguments': True,
                             'notDeprecated': True}
