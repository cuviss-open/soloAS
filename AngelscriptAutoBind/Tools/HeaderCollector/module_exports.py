# SPDX-License-Identifier: MPL-2.0
"""Target-specific native evidence: Editor exports and monolithic Game definitions."""
import argparse
import concurrent.futures
import os
import hashlib
import json
import pathlib
import struct


def digest(data):
    return hashlib.sha256(data).hexdigest()


def pe_exported_names(data):
    """Read named PE exports without loading the module or invoking a toolchain."""
    if isinstance(data, (str, pathlib.Path)):
        data = pathlib.Path(data).read_bytes()
    def unpack(fmt, offset):
        if offset < 0 or offset + struct.calcsize(fmt) > len(data):
            raise ValueError('truncated PE export table')
        return struct.unpack_from(fmt, data, offset)
    if data[:2] != b'MZ':
        raise ValueError('invalid DOS signature')
    pe, = unpack('<I', 0x3c)
    if data[pe:pe + 4] != b'PE\0\0':
        raise ValueError('invalid PE signature')
    sections, = unpack('<H', pe + 6)
    optional_size, = unpack('<H', pe + 20)
    optional = pe + 24
    magic, = unpack('<H', optional)
    if magic not in (0x10b, 0x20b):
        raise ValueError('unsupported PE optional header')
    directory_offset = 96 if magic == 0x10b else 112
    if optional_size < directory_offset + 8:
        raise ValueError('PE has no export data directory')
    export_rva, export_size = unpack('<II', optional + directory_offset)
    section_table = optional + optional_size
    mapping = []
    for index in range(sections):
        offset = section_table + 40 * index
        virtual_size, address, raw_size, raw_offset = unpack('<IIII', offset + 8)
        mapping.append((address, raw_size, raw_offset))
    def at(rva, size=1):
        for address, raw_size, raw_offset in mapping:
            if address <= rva and rva + size <= address + raw_size:
                offset = raw_offset + rva - address
                if offset + size <= len(data):
                    return offset
        raise ValueError('PE RVA outside file-backed sections')
    if not export_rva or not export_size:
        return []
    export = at(export_rva, 40)
    count, = unpack('<I', export + 24)
    names_rva, = unpack('<I', export + 32)
    if count > 1000000:
        raise ValueError('PE export name limit exceeded')
    names = []
    array = at(names_rva, count * 4) if count else 0
    for index in range(count):
        rva, = unpack('<I', array + 4 * index)
        start = at(rva)
        end = data.find(b'\0', start, min(len(data), start + 65536))
        if end < 0:
            raise ValueError('unterminated PE export name')
        names.append(data[start:end].decode('ascii'))
    return sorted(set(names))


def import_library_has(data, name):
    return b'__imp_' + name.encode('ascii') + b'\0' in data


def module_binaries(engine_root, module, row, project_root=None):
    engine = pathlib.Path(project_root) if row.get('root') == 'project' and project_root is not None else pathlib.Path(engine_root)
    directory = pathlib.PurePosixPath(row.get('directory', ''))
    if directory.is_absolute() or '..' in directory.parts or '\\' in str(directory):
        raise ValueError('invalid module export owner directory')
    if 'Source' in directory.parts and row.get('plugin'):
        root = engine.joinpath(*directory.parts[:directory.parts.index('Source')])
    else:
        root = engine / 'Engine'
    return (root / 'Binaries/Win64' / ('UnrealEditor-' + module + '.dll'),
            root / 'Intermediate/Build/Win64/x64/UnrealEditor/Development' / module / ('UnrealEditor-' + module + '.lib'))


def ordered_export_snapshot(snapshot):
    keys = ('module', 'target', 'binary', 'importLibrary', 'binarySha256', 'importLibrarySha256',
            'engineVersionSha256', 'status', 'cacheKey', 'names', 'importNames')
    ordered = {key: snapshot[key] for key in keys if key in snapshot}
    ordered.update((key, value) for key, value in snapshot.items() if key not in ordered)
    return ordered


def cached_export_snapshot(engine_root, module, row, cache_root, project_root=None):
    engine = pathlib.Path(engine_root)
    binary, library = module_binaries(engine, module, row, project_root)
    source_root = pathlib.Path(project_root) if row.get('root') == 'project' and project_root is not None else engine
    metadata = {'module': module, 'target': 'Editor', 'binary': binary.relative_to(source_root).as_posix(),
                'importLibrary': library.relative_to(source_root).as_posix()}
    if row.get('root') == 'project':
        metadata['root'] = 'project'
    if not binary.is_file() or not library.is_file():
        return dict(metadata, status='unknown', reason='module-link-input-unavailable', names=[])
    data, imports = binary.read_bytes(), library.read_bytes()
    version = (engine/'Engine/Build/Build.version').read_bytes()
    metadata.update(binarySha256=digest(data), importLibrarySha256=digest(imports), engineVersionSha256=digest(version))
    cache_key = digest(json.dumps(metadata, sort_keys=True).encode())
    path = pathlib.Path(cache_root) / (module + '-Editor-' + cache_key + '.json')
    if path.is_file():
        result = json.loads(path.read_text())
        if result.get('cacheKey') == cache_key and all(result.get(k) == v for k, v in metadata.items()):
            return ordered_export_snapshot(result)
    try:
        names = pe_exported_names(data)
    except (ValueError, UnicodeError, struct.error) as error:
        return dict(metadata, status='unknown', reason='module-export-table-invalid', names=[])
    result = dict(metadata, status='observed', cacheKey=cache_key, names=names,
                  importNames=[name for name in names if import_library_has(imports, name)])
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(result, sort_keys=True) + '\n')
    return ordered_export_snapshot(result)


def coff_defined_names(path):
    """Read external definitions, excluding undefined references and static locals."""
    with pathlib.Path(path).open('rb') as stream:
        header = stream.read(56)
        big = header[:4] == b'\0\0\xff\xff' and struct.unpack_from('<H', header, 4)[0] >= 2
        if big:
            offset, count = struct.unpack_from('<II', header, 48)
            size = 20
        else:
            if len(header) < 20 or struct.unpack_from('<H', header)[0] not in (0x8664, 0xaa64, 0x14c):
                raise ValueError('unsupported Game COFF input: ' + str(path))
            offset, count = struct.unpack_from('<II', header, 8)
            size = 18
        if not offset or not count:
            return set()
        stream.seek(offset)
        table = stream.read(count * size)
        length = stream.read(4)
        if len(table) != count * size or len(length) != 4:
            raise ValueError('truncated COFF symbol table')
        length, = struct.unpack('<I', length)
        if length < 4:
            raise ValueError('invalid COFF string table length')
        strings = b'\0' * 4 + stream.read(length - 4)
        if len(strings) != length:
            raise ValueError('truncated COFF string table')
        names, index = set(), 0
        while index < count:
            row = table[index * size:(index + 1) * size]
            section = struct.unpack_from('<i' if big else '<h', row, 12)[0]
            storage, auxiliary = row[-2:]
            if storage == 2 and (section > 0 or section == -1):
                if row[:4] == b'\0' * 4:
                    start, = struct.unpack_from('<I', row, 4)
                    end = strings.find(b'\0', start)
                    if start < 4 or end < 0:
                        raise ValueError('invalid COFF symbol name')
                    name = strings[start:end]
                else:
                    name = row[:8].split(b'\0', 1)[0]
                names.add(name.decode('ascii'))
            index += 1 + auxiliary
        return names


def game_object_snapshot(engine_root, module, row, cache_root):
    # Installed monolithic Development Game consumes these UBT precompiled
    # objects, rather than the Editor DLL/import library pair.
    engine = pathlib.Path(engine_root)
    directory = pathlib.PurePosixPath(row.get('directory', ''))
    if directory.is_absolute() or '..' in directory.parts or '\\' in str(directory):
        raise ValueError('invalid Game module owner directory')
    if row.get('root') == 'project':
        return {}
    root = (engine.joinpath(*directory.parts[:directory.parts.index('Source')])
            if 'Source' in directory.parts and row.get('plugin') else engine / 'Engine')
    manifest = root / 'Intermediate/Build/Win64/x64/UnrealGame/Development' / module / (module + '.precompiled')
    metadata = dict(module=module, target='Game', scope='installed-precompiled-module',
                    manifest=manifest.relative_to(engine).as_posix())
    if not manifest.is_file():
        return dict(metadata, status='unknown', reason='game-precompiled-input-unavailable', names=[])
    raw = manifest.read_bytes()
    paths = [(manifest.parent / name).resolve() for name in json.loads(raw)['OutputFiles']]
    objects = [path for path in paths if path.suffix == '.obj']
    if not objects or any(not path.is_file() or not path.is_relative_to(engine.resolve()) for path in objects):
        return dict(metadata, status='unknown', reason='game-precompiled-input-unavailable', names=[])
    # Hash the actual link inputs; cached symbols never survive changed bytes.
    def fingerprint(path):
        with path.open('rb') as stream:
            return dict(path=path.relative_to(engine.resolve()).as_posix(), sha256=hashlib.file_digest(stream, 'sha256').hexdigest())
    metadata.update(manifestSha256=digest(raw), objects=[fingerprint(path) for path in objects])
    key = digest(json.dumps(metadata, sort_keys=True).encode())
    cache = pathlib.Path(cache_root) / (module + '-Game-' + key + '.json')
    if cache.is_file():
        return json.loads(cache.read_text())
    names = set()
    for path in objects:
        names.update(coff_defined_names(path))
    result = dict(metadata, status='observed', cacheKey=key, names=sorted(names))
    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(json.dumps(result, sort_keys=True) + '\n')
    return result


def symbol_link_evidence(symbol, snapshot, target='Editor'):
    evidence = {k: snapshot[k] for k in ('binary', 'binarySha256', 'importLibrary', 'importLibrarySha256') if k in snapshot}
    if target != 'Editor':
        header_definition = bool(symbol.get('definition') or symbol.get('definitionIncludeHeader'))
        header_inline = bool(symbol.get('inline'))
        if snapshot.get('scope') != 'installed-precompiled-module':
            return dict(evidence, headerDefinition=header_definition, headerInline=header_inline, status='unknown', reason='monolithic-game-lane-has-no-per-module-export-table')
        evidence = {k: snapshot[k] for k in ('module', 'target', 'scope', 'manifest', 'manifestSha256', 'cacheKey') if k in snapshot}
        evidence['headerDefinition'] = header_definition
        evidence['headerInline'] = header_inline
        name = symbol.get('mangledName')
        if snapshot.get('status') != 'observed' or not name:
            return dict(evidence, status='unknown', reason=snapshot.get('reason', 'native-mangled-name-unavailable'))
        return dict(evidence, status='defined' if name in snapshot['names'] else 'not-defined',
                    reason='game-precompiled-object-definition' if name in snapshot['names'] else 'game-symbol-not-defined',
                    definedName=name)
    name = symbol.get('mangledName')
    if not name:
        return dict(evidence, status='unknown', reason='native-mangled-name-unavailable')
    if snapshot.get('status') != 'observed':
        return dict(evidence, status='unknown', reason=snapshot.get('reason', 'module-link-input-unavailable'))
    if name not in snapshot['names']:
        return dict(evidence, status='not-exported', reason='symbol-not-exported-by-module', exportedName=name)
    if name not in snapshot['importNames']:
        return dict(evidence, status='not-linkable', reason='symbol-not-in-module-import-library', exportedName=name)
    return dict(evidence, status='exported', reason='module-export-and-import-library', exportedName=name)


def annotate_link_evidence(document, engine_root, inventory, cache_root, target=None, project_root=None):
    target = target or ('Game' if document.get('target') == 'AutoBindCoverage' else 'Editor')
    modules = sorted({s['declaringModule'] for s in document['symbols']})
    def snapshot(module):
        row = inventory['modules'].get(module, {})
        return (cached_export_snapshot(engine_root, module, row, cache_root, project_root) if target == 'Editor'
                else game_object_snapshot(engine_root, module, row, cache_root))
    with concurrent.futures.ThreadPoolExecutor(max_workers=min(len(modules) or 1, os.cpu_count() or 1)) as pool:
        snapshots = dict(zip(modules, pool.map(snapshot, modules)))
    for snapshot in snapshots.values():
        for key in ('names', 'importNames'):
            snapshot[key] = set(snapshot.get(key, []))
    import project_selection
    owners = project_selection.HeaderOwners(project_root or engine_root, engine_root,
        lambda path: json.loads(path.read_text(encoding='utf-8-sig')))
    reference_evidence = {}
    for symbol in document['symbols']:
        symbol['linkEvidence'] = symbol_link_evidence(symbol, snapshots[symbol['declaringModule']], target)
        for reference in symbol.get('variableReferences', []):
            key = (reference['headerPath'], reference['mangledName'])
            if key not in reference_evidence:
                owner = owners.owner(reference['headerPath']) if reference['headerPath'] else None
                if owner and owner['module'] not in snapshots:
                    row = dict(directory=str(pathlib.PurePosixPath(owner['rule']).parent),
                               root=owner['root'], plugin=owner.get('plugin'))
                    snapshot = (cached_export_snapshot(engine_root, owner['module'], row, cache_root, project_root)
                                if target == 'Editor' else game_object_snapshot(engine_root, owner['module'], row, cache_root))
                    for field in ('names', 'importNames'):
                        snapshot[field] = set(snapshot.get(field, []))
                    snapshots[owner['module']] = snapshot
                reference_evidence[key] = symbol_link_evidence(reference,
                    snapshots[owner['module']] if owner else {}, target)
            reference['linkEvidence'] = reference_evidence[key]
    document['linkProof'] = {'scheme': ('module-export-table-v1' if target == 'Editor' else 'game-precompiled-object-symbols-v1'), 'target': target,
        'engineVersion': json.loads((pathlib.Path(engine_root)/'Engine/Build/Build.version').read_text(encoding='utf-8-sig')),
        'modules': [{k: v for k, v in snapshots[m].items() if k not in {'names', 'importNames'}} | {'module': m}
                    for m in sorted(snapshots)]}
    return document['linkProof']


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('ir', 'inventory', 'engine-root', 'export-cache', 'output'):
        parser.add_argument('--' + name, required=True, type=pathlib.Path)
    args = parser.parse_args()
    document = json.loads(args.ir.read_text(encoding='utf-8-sig'))
    inventory = json.loads(args.inventory.read_text(encoding='utf-8-sig'))
    annotate_link_evidence(document, args.engine_root, inventory, args.export_cache)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(document, indent=2) + '\n')
