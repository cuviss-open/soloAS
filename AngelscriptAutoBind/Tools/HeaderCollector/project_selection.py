# SPDX-License-Identifier: MPL-2.0
"""Project selection schema shared by the collector and project-plugin bootstrap."""
import configparser
import io
import pathlib
import re
import hashlib
import json

def source_root_name(header):
    return 'engine' if pathlib.PurePosixPath(header).parts[:1] == ('Engine',) else 'project'


def source_path(engine, project, header):
    relative = pathlib.PurePosixPath(header)
    if relative.is_absolute() or '..' in relative.parts or '\\' in header or ':' in header:
        raise ValueError('invalid source header path: ' + header)
    base = project if project is not None and source_root_name(header) == 'project' else engine
    return pathlib.Path(base) / relative


SECTION = 'AngelscriptAutoBind.Project'
DEFAULT_BINDINGS_MODULE = 'AngelscriptProjectBindings'
RUNTIME_TYPES = {'Runtime', 'RuntimeNoCommandlet', 'RuntimeAndProgram'}
EDITOR_TYPES = {'Editor', 'EditorNoCommandlet', 'EditorAndProgram', 'UncookedOnly'}
DEVELOPER_TOOL_TYPES = {'DeveloperTool'}
MODULE_TYPES = RUNTIME_TYPES | EDITOR_TYPES | DEVELOPER_TOOL_TYPES
POLICIES = {'Runtime', 'RuntimeAndEditor'}
IDENTIFIER = re.compile(r'^[A-Za-z_][A-Za-z0-9_]*$')


def engine_core_preset(engine_root):
    """Return default-enabled engine plugins with runtime or editor modules."""
    from module_collect import read as read_descriptor
    root = pathlib.Path(engine_root) / 'Engine' / 'Plugins'
    result = []
    for path in root.rglob('*.uplugin'):
        if any(part.casefold() in {'marketplace', 'thirdparty', 'third-party'}
               for part in path.relative_to(root).parts[:-1]):
            continue
        descriptor = read_descriptor(path)
        if descriptor.get('EnabledByDefault') is True and any(
                module.get('Type') in RUNTIME_TYPES | EDITOR_TYPES
                for module in descriptor.get('Modules', [])):
            result.append(path.stem)
    return sorted(result, key=lambda name: (name.casefold(), name))


def generated_binding_modules(project=None, read_descriptor=None, module=DEFAULT_BINDINGS_MODULE):
    """Use the generator's module contract and owned descriptors, including custom names."""
    result = {module, module + 'Editor'}
    if project is not None:
        for path in (pathlib.Path(project) / 'Plugins').rglob('*.uplugin'):
            descriptor = read_descriptor(path)
            if descriptor.get('AutoBindOwnership') == 'project-bindings-v1':
                result.update(row['Name'] for row in descriptor.get('Modules', []))
    return frozenset(result)


def ini(text):
    parser = configparser.ConfigParser(interpolation=None, strict=True, inline_comment_prefixes=None)
    parser.optionxform = str
    try:
        parser.read_string(text)
    except configparser.Error as error:
        raise ValueError('invalid AutoBind INI: ' + str(error)) from error
    if parser.defaults():
        raise ValueError('AutoBind INI does not support DEFAULT keys')
    return parser


def project_ini(text):
    # UE owns redirect arrays; API tag arrays keep their existing parser.
    lines, ignored = [], False
    for line in text.splitlines():
        stripped = line.strip()
        if stripped.startswith('[') and stripped.endswith(']'):
            ignored = stripped[1:-1] in {'CoreRedirects', 'AngelscriptAutoBind.ApiTags'}
        if not ignored:
            lines.append(line)
    return ini('\n'.join(lines))


def names(value, label):
    result = [] if not value.strip() else [part.strip() for part in value.split(',')]
    if any(not IDENTIFIER.fullmatch(name) for name in result):
        raise ValueError('invalid ' + label + ' identifier')
    if len({name.casefold() for name in result}) != len(result):
        raise ValueError('duplicate ' + label)
    return result


def selection(text):
    """None means legacy mode; an explicit empty Plugins list selects no plugins."""
    config = project_ini(text)
    if SECTION not in config:
        return None
    section = config[SECTION]
    if set(section) - {'SchemaVersion', 'Plugins', 'TargetPolicy', 'EngineModules'} or not {'SchemaVersion', 'Plugins', 'TargetPolicy'} <= set(section):
        raise ValueError('project selection requires only SchemaVersion, Plugins, TargetPolicy and optional EngineModules')
    if section['SchemaVersion'] != '1':
        raise ValueError('unsupported project selection SchemaVersion; regenerate bindings')
    if section['TargetPolicy'] not in POLICIES:
        raise ValueError('invalid project TargetPolicy')
    return {'schemaVersion': 1, 'plugins': names(section['Plugins'], 'plugin'),
            'engineModules': names(section.get('EngineModules', ''), 'engine module'),
            'targetPolicy': section['TargetPolicy']}


def module_applicability(variants, plugin_restrictions, target, platform='Win64'):
    """Resolve descriptor alternatives for one context without guessing a type."""
    applicable, reasons = [], []
    for entry in variants:
        fact = {'type': entry['Type'], 'visibility': 'public',
                'restrictions': {k: v for k, v in entry.items() if k not in {'Name', 'Type'}},
                'pluginRestrictions': plugin_restrictions}
        reason = ('dependency-module-editor-only' if target in {'Game', 'Client', 'Server'} and entry['Type'] in DEVELOPER_TOOL_TYPES
                  else dependency_unavailable(fact, target, platform))
        if reason:
            reasons.append(reason)
        else:
            applicable.append(fact)
    unique = {json.dumps(f, sort_keys=True): f for f in applicable}
    applicable = [unique[k] for k in sorted(unique)]
    if len(applicable) > 1:
        matching = [f for f in applicable if f['type'] in (EDITOR_TYPES if target == 'Editor' else RUNTIME_TYPES)]
        if len(matching) == 1:
            applicable = matching
    if len(applicable) != 1:
        return None, ('descriptor-module-type-ambiguous' if applicable else
                      sorted(set(reasons))[0] if reasons else 'module-target-not-applicable')
    return applicable[0], None


def descriptor_module_variants(descriptor):
    result = {}
    entries = descriptor.get('Modules', [])
    if not isinstance(entries, list):
        raise ValueError('invalid descriptor Modules')
    for entry in entries:
        if not isinstance(entry, dict) or not isinstance(entry.get('Name'), str) or not IDENTIFIER.fullmatch(entry['Name']) \
                or not isinstance(entry.get('Type'), str) or not entry['Type']:
            raise ValueError('invalid descriptor module; requires a valid Name and Type: ' + str(entry))
        result.setdefault(entry['Name'], []).append(dict(entry))
    return result


def expand(text, descriptors, engine_modules=None):
    """descriptors maps exact plugin identifiers to parsed UE descriptors (not paths)."""
    chosen = selection(text)
    if chosen is None:
        return None
    modules = []
    exclusions = {}
    seen = set()
    for plugin in chosen['plugins']:
        if plugin not in descriptors:
            raise ValueError('unknown selected plugin: ' + plugin)
        descriptor = descriptors[plugin]
        restrictions = {k: descriptor[k] for k in ('SupportedTargetPlatforms', 'HasExplicitPlatforms') if k in descriptor}
        for name, variants in descriptor_module_variants(descriptor).items():
            if name.casefold() in seen:
                raise ValueError('duplicate module: ' + name)
            seen.add(name.casefold())
            fact, reason = module_applicability(variants, restrictions, 'Editor')
            if fact is None:
                fact, _ = module_applicability(variants, restrictions, 'Game')
            if fact is None:
                exclusions[name] = reason
            else:
                row = {'name': name, 'plugin': plugin, 'type': fact['type']}
                if len(variants) > 1 or any(set(v) - {'Name', 'Type'} for v in variants) or restrictions:
                    row.update(moduleVariants=variants, pluginRestrictions=restrictions)
                modules.append(row)
    for name in chosen['engineModules']:
        fact = (engine_modules or {}).get(name)
        if fact is None or fact.get('type') not in MODULE_TYPES:
            raise ValueError('missing engine module/type fact: ' + name)
        if name.casefold() in seen:
            raise ValueError('duplicate module: ' + name)
        seen.add(name.casefold())
        modules.append({'name': name, 'plugin': 'Engine', 'type': fact['type']})
    config = project_ini(text)
    by_name = {m['name']: m for m in modules}
    for section in config.sections():
        if section == 'AngelscriptAutoBind':
            for key, value in config[section].items():
                if key in {'bEnableAutoBind', 'bApiTiers', 'bBindExtendedNativeSignatures'}:
                    if value.lower() not in {'true', 'false'}:
                        raise ValueError('invalid global boolean: ' + key)
                elif key == 'GeneratedCommentTag':
                    if not value or any(token in value for token in ('\n', '\r', '/*', '*/', '//', '\\')):
                        raise ValueError('invalid GeneratedCommentTag')
                else:
                    raise ValueError('unknown global key: ' + key)
            continue
        if section == SECTION:
            continue
        if not section.startswith('AngelscriptAutoBind.'):
            raise ValueError('unknown project config section: ' + section)
        name = section[len('AngelscriptAutoBind.'):]
        if name not in by_name and name not in exclusions:
            if config.getboolean(section, "bEnabled", fallback=False) is False:
                continue
            raise ValueError("unknown project module: " + name)
        for key, value in config[section].items():
            if key in {'bEnabled', 'bEditorOnly'}:
                if value.lower() not in {'true', 'false'}:
                    raise ValueError('invalid module boolean: ' + name + '.' + key)
                if key == 'bEditorOnly' and name in by_name and (value.lower() == 'true') != (by_name[name]['type'] in EDITOR_TYPES):
                    raise ValueError('module target scope differs from descriptor: ' + name)
            elif key == 'Mode':
                if value.lower() not in {'off', 'direct', 'reflectedonly'}:
                    raise ValueError('invalid module Mode: ' + name)
            else:
                raise ValueError('unknown module key: ' + name + '.' + key)
    def enabled(name):
        section = 'AngelscriptAutoBind.' + name
        return (config.getboolean(section, 'bEnabled', fallback=False)
                and config.get(section, 'Mode', fallback='Off').lower() != 'off')

    # The runtime validates the original project config against a descriptor
    # catalog, including disabled sections; that catalog is not a collection plan.
    configuration = dict(plugins=chosen['plugins'], engineModules=chosen['engineModules'], modules=modules)
    modules = [module for module in modules if enabled(module['name'])]
    exclusions = {name: reason for name, reason in exclusions.items() if enabled(name)}
    active_plugins = {module['plugin'] for module in modules}
    return dict(chosen, plugins=[p for p in chosen['plugins'] if p in active_plugins],
                engineModules=[n for n in chosen['engineModules'] if n in {m['name'] for m in modules}],
                supportVersion=1, modules=modules, configuration=configuration,
                **({'moduleExclusions': exclusions} if exclusions else {}))


def module_list(contract):
    """Stable generated Config/AutoBindModules.ini; no user choices live here."""
    catalog = contract.get('configuration', contract)
    config = configparser.ConfigParser(interpolation=None)
    config.optionxform = str
    config['AutoBindProject'] = {'SchemaVersion': '1', 'SupportVersion': '1',
                               'Plugins': ','.join(catalog['plugins']),
                               'TargetPolicy': contract['targetPolicy']}
    if catalog.get('engineModules'):
        config['AutoBindProject']['EngineModules'] = ','.join(catalog['engineModules'])
    for module in catalog['modules']:
        config['AutoBindProjectModule.' + module['name']] = {'Plugin': module['plugin'], 'Type': module['type']}
    stream = io.StringIO()
    stream.write('; Generated by AngelscriptAutoBind; ownership=project-bindings-v1\n')
    config.write(stream, space_around_delimiters=False)
    return stream.getvalue()


def validate_module_list(text, contract):
    expected = ini(module_list(contract))
    actual = ini(text)
    if {s: dict(actual[s]) for s in actual} != {s: dict(expected[s]) for s in expected}:
        raise ValueError('generated module list differs from project selection/descriptors; regenerate bindings')


def engine_module_facts(engine_root, selected):
    """Locate engine-owned rules; plugin module names cannot impersonate these."""
    facts = {}
    for name in selected:
        candidates = [(family, pathlib.Path(engine_root) / 'Engine/Source' / family / name / (name + '.Build.cs'))
                      for family in ('Runtime', 'Editor')]
        matches = [(family, path) for family, path in candidates if path.is_file()]
        if len(matches) != 1:
            raise ValueError('expected one engine Runtime/Editor module rule: ' + name)
        family, path = matches[0]
        facts[name] = {'type': family, 'path': path.relative_to(engine_root).as_posix()}
    return facts


def load(project_root, engine_root, read_descriptor):
    """Read the project config and resolve selected engine/project plugin descriptors."""
    project_root, engine_root = pathlib.Path(project_root), pathlib.Path(engine_root)
    text = (project_root / 'Config/DefaultAngelscriptAutoBind.ini').read_text(encoding='utf-8-sig')
    chosen = selection(text)
    if chosen is None:
        return None
    descriptors = {}
    for name in chosen['plugins']:
        matches = [p for root in (project_root / 'Plugins', engine_root / 'Engine/Plugins')
                   for p in root.rglob(name + '.uplugin')]
        if len(matches) != 1:
            raise ValueError('expected one descriptor for selected plugin %s, found %d' % (name, len(matches)))
        descriptors[name] = read_descriptor(matches[0])
    return expand(text, descriptors, engine_module_facts(engine_root, chosen['engineModules']))


class HeaderOwners:
    """Resolve physical declaration/include owners without interpreting Build.cs."""

    def __init__(self, project, engine, read_descriptor):
        self.roots = {'project': pathlib.Path(project), 'engine': pathlib.Path(engine)}
        self.read_descriptor = read_descriptor
        self.cache = {}
        self.include_observations = {}

    def observed_includes(self, headers):
        key = id(headers)
        if key not in self.include_observations:
            index = {}
            for header, observation in headers.items():
                if observation.get('status') != 'collected':
                    continue
                for included in [header, *observation.get('includedHeaders', [])]:
                    parts = pathlib.PurePosixPath(included).parts
                    spellings = {included}
                    for marker in ('Public', 'Classes'):
                        if marker in parts:
                            spellings.add('/'.join(parts[parts.index(marker) + 1:]))
                    if included.startswith('Engine/Source/'):
                        spellings.add(included[len('Engine/Source/'):])
                    for spelling in spellings:
                        index.setdefault(spelling, {}).setdefault(included, observation)
            self.include_observations[key] = (headers, index)
        return self.include_observations[key][1]

    def owner(self, header, root=None, target='Editor', platform='Win64'):
        root = root or ('engine' if self.roots['project'] == self.roots['engine'] else source_root_name(header))
        key = (root, header, target, platform)
        if key in self.cache:
            return self.cache[key]
        relative = pathlib.PurePosixPath(header)
        if relative.is_absolute() or '..' in relative.parts or '\\' in header or ':' in header:
            raise ValueError('invalid dependency header path: ' + header)
        # Shader/data rules are not C++ declaration owners. UHT outputs also
        # inherit their source declaration's module rather than an Inc folder.
        if 'Source' not in relative.parts:
            self.cache[key] = None
            return None
        base = self.roots[root]
        path = base / header
        if not path.is_file():
            self.cache[key] = None
            return None
        for directory in path.parents:
            if directory == base or not directory.is_relative_to(base):
                break
            rules = list(directory.glob('*.[Bb][Uu][Ii][Ll][Dd].[Cc][Ss]'))
            if not rules:
                continue
            if len(rules) != 1:
                raise ValueError('ambiguous module rule owner: ' + header)
            rule = rules[0]
            name = rule.name[:-len('.Build.cs')]
            parts = path.relative_to(directory).parts
            restricted = any(part.casefold() in {'private', 'internal'} for part in parts)
            source_rooted = root == 'engine' and relative.parts[:2] == ('Engine', 'Source')
            # Engine/Source is an import root; observed headers can be reached
            # through it without a module Public/Classes directory.
            visibility = ('public' if not restricted and
                          (parts[0] in {'Public', 'Classes'} or source_rooted) else 'private')
            fact = {'module': name, 'root': root, 'rule': rule.relative_to(base).as_posix(),
                    'ruleSha256': hashlib.sha256(rule.read_bytes()).hexdigest(),
                    'headerSha256': hashlib.sha256(path.read_bytes()).hexdigest(),
                    'visibility': visibility, 'plugin': None, 'type': None}
            for parent in directory.parents:
                if parent == base or not parent.is_relative_to(base):
                    break
                if parent.name != 'Source':
                    continue
                descriptors = list(parent.parent.glob('*.uplugin'))
                if len(descriptors) > 1:
                    raise ValueError('ambiguous module plugin owner: ' + header)
                if descriptors:
                    descriptor = descriptors[0]
                    data = self.read_descriptor(descriptor)
                    entries = [m for m in data.get('Modules', []) if m.get('Name') == name]
                    if not entries:
                        raise ValueError('module absent from owning descriptor: ' + name)
                    restrictions = {k: data[k] for k in ('SupportedTargetPlatforms', 'HasExplicitPlatforms') if k in data}
                    effective, reason = module_applicability(entries, restrictions, target, platform)
                    if len(entries) > 1:
                        fact['moduleVariants'] = entries
                    fact.update(plugin=descriptor.stem, type=effective['type'] if effective else entries[0]['Type'],
                                descriptor=descriptor.relative_to(base).as_posix(),
                                descriptorSha256=hashlib.sha256(descriptor.read_bytes()).hexdigest(),
                                restrictions=(effective['restrictions'] if effective else
                                              {k: v for k, v in entries[0].items() if k not in {'Name', 'Type'}}))
                    fact['pluginRestrictions'] = {k: v for k, v in data.items()
                                                  if k in {'SupportedTargetPlatforms', 'HasExplicitPlatforms'}}
                break
            if fact['plugin'] is None:
                local = directory.relative_to(base).parts
                if local[:2] == ('Engine', 'Source') and len(local) > 2:
                    fact['type'] = {'Runtime': 'Runtime', 'Editor': 'Editor',
                                    'Developer': 'DeveloperTool'}.get(local[2], local[2])
                    if (name == 'Launch'
                            or (local[2] == 'Programs' and (directory / (name + '.Target.cs')).is_file())
                            or (local[2] == 'ThirdParty' and 'ModuleType.External' in rule.read_text(encoding='utf-8', errors='replace'))):
                        fact['linkable'] = False
            self.cache[key] = fact
            return fact
        self.cache[key] = None
        return None


def dependency_unavailable(fact, target, platform='Win64', configuration='Development'):
    if fact['visibility'] != 'public':
        return 'dependency-header-not-public'
    if fact.get('moduleVariants'):
        _, reason = module_applicability(fact['moduleVariants'], fact.get('pluginRestrictions', {}), target, platform)
        return reason
    if fact['type'] not in MODULE_TYPES:
        return 'dependency-module-type-unsupported'
    if target in {'Game', 'Client', 'Server'} and fact['type'] in EDITOR_TYPES:
        return 'dependency-module-editor-only'
    if (fact['type'] in DEVELOPER_TOOL_TYPES and target in {'Game', 'Client', 'Server'}
            and configuration == 'Shipping'):
        return 'dependency-module-developer-tools-disabled'
    restrictions = fact.get('restrictions', {})
    for prefix, value in [('Platform', platform), ('Target', target), ('TargetConfiguration', configuration)]:
        allowed = restrictions.get(prefix + 'AllowList')
        if allowed is not None and value not in allowed:
            return 'dependency-module-target-unavailable'
        if value in restrictions.get(prefix + 'DenyList', []):
            return 'dependency-module-target-unavailable'
    plugin = fact.get('pluginRestrictions', {})
    platforms = plugin.get('SupportedTargetPlatforms')
    if (platforms is not None and platform not in platforms) or (plugin.get('HasExplicitPlatforms') and not platforms):
        return 'dependency-plugin-platform-unavailable'
    return None


def link_dependency(fact):
    """Only directly usable native owners contribute generated module rules."""
    return fact.get('requirement') not in {'include-only', 'public-transitive'}


def binding_dependencies(symbol, headers, owners, target, support_includes=()):
    """Return the per-binding public-header and native declaration/link owners.

    `headers` contains actual libclang inclusion observations for this target,
    keyed by the collected header. No textual include or Build.cs parsing occurs.
    """
    binding = symbol['declaringModule'] + '|' + symbol['overloadKey']
    required = [symbol['headerPath']]
    required.extend(symbol[key] for key in ('returnHeaderPath', 'definitionIncludeHeader') if symbol.get(key))
    facts, seen = [], set()
    root_observation = headers.get(symbol['headerPath'], {})
    # A generated definition/helper include must have an observed, unique public
    # owner in this target, even when the original signature did not need it.
    include_index = owners.observed_includes(headers) if support_includes else {}
    for include in sorted(set(support_includes)):
        candidates = dict(include_index.get(include, {}))
        observed = {h: o for h, o in candidates.items()
                    if h in root_observation.get('includedHeaders', []) or h == symbol['headerPath']}
        if len(observed) == 1:
            candidates = observed
        if len(candidates) != 1:
            return [], {'binding': binding, 'target': target, 'header': include,
                        'reason': 'dependency-include-owner-ambiguous' if candidates else 'dependency-include-owner-unresolved'}
        header, observation = next(iter(candidates.items()))
        required.append(header)
        if headers.get(header, {}).get('status') != 'collected':
            headers = dict(headers, **{header: observation})
    # Closure proof is scoped to the actual public root, never to a full TU
    # borrowed as a fallback for a return/definition/helper header.
    proven = {}
    for header in dict.fromkeys(required):
        observation = headers.get(header, {})
        chains = observation.get('publicIncludeChains', {})
        if (observation.get('status') != 'collected' or not isinstance(chains, dict)
                or not isinstance(observation.get('includedHeadersSha256'), dict)
                or observation.get('contract', {}).get('headerPath') != header
                or observation.get('contract', {}).get('digestVerification') != 'launcher-verified-v1'):
            continue
        if not chains:
            continue
        observed = set(observation.get('includedHeaders', ()))
        for included, chain in chains.items():
            if (included in required or not isinstance(chain, list) or len(chain) < 2
                    or chain[0] != header or chain[-1] != included
                    or not all(isinstance(p, str) and p in observed for p in chain)
                    or len(set(chain)) != len(chain)):
                continue
            proven.setdefault(included, (chain, observation))
    for header in dict.fromkeys(required):
        observation = headers.get(header)
        if observation is None and header in root_observation.get('includedHeaders', []):
            observation = root_observation
        if observation is None or observation.get('status') != 'collected' or 'includedHeaders' not in observation:
            return [], {'binding': binding, 'target': target, 'header': header,
                        'reason': 'dependency-inclusions-not-collected'}
        for included in [header, *observation['includedHeaders']]:
            owner = owners.owner(included, target=target)
            if owner is None:
                if included == header or ('Source' in pathlib.PurePosixPath(included).parts
                                          and not included.endswith('.generated.h')):
                    return [], {'binding': binding, 'target': target, 'header': included,
                                'reason': 'dependency-include-owner-unresolved'}
                # System/UHT outputs inherit the enclosing declaration owner.
                continue
            expected = observation.get('includedHeadersSha256', {}).get(included)
            if expected != owner['headerSha256']:
                return [], {'binding': binding, 'target': target, 'header': included,
                            'reason': 'dependency-header-digest-unproved'}
            if (owner['visibility'] == 'private' and included in proven
                    and {'private', 'internal'}.intersection(p.casefold() for p in pathlib.PurePosixPath(included).parts)):
                chain, proof = proven[included]
                paths = proof['includedHeadersSha256']
                for path in chain:
                    ancestor = owners.owner(path, target=target)
                    if ancestor is None or paths.get(path) != ancestor['headerSha256']:
                        return [], {'binding': binding, 'target': target, 'header': path,
                                    'reason': 'dependency-include-owner-unresolved' if ancestor is None
                                    else 'dependency-header-digest-unproved'}
                    reason = dependency_unavailable(dict(ancestor, visibility='public'), target)
                    if path == chain[0] and ancestor['visibility'] != 'public':
                        reason = 'dependency-header-not-public'
                    if reason:
                        return [], {'binding': binding, 'target': target, 'header': path,
                                    'module': ancestor['module'], 'reason': reason}
                identity = ('public-transitive', included)
                # Keep the owner and bytes auditable, but never make this a
                # Build.cs dependency or a provider for a direct include.
                if identity not in seen:
                    seen.add(identity)
                    facts.append(dict(owner, binding=binding, header=included, target=target, symbol='',
                        requirement='public-transitive', publicIncludeRoot=chain[0]))
                continue
            # Enum registrations include the public enum header itself, which can
            # transitively include its own module's Engine/Source Internal headers.
            # Do not extend this exception to callable or value bindings.
            parts = pathlib.PurePosixPath(included).parts
            transitive_internal = (symbol.get('declarationKind') in {'EnumDecl', 'EnumConstantDecl'}
                                   and included not in required and owner['visibility'] == 'private'
                                   and parts[:2] == ('Engine', 'Source') and 'Internal' in parts
                                   and 'Private' not in parts and owner['module'] == symbol['declaringModule'])
            if transitive_internal:
                reason = dependency_unavailable(dict(owner, visibility='public'), target)
                if reason:
                    return [], {'binding': binding, 'target': target, 'header': included,
                                'module': owner['module'], 'reason': reason}
                continue
            include_only = owner.get('linkable') is False and included != symbol['headerPath']
            reason = (None if include_only and owner['visibility'] == 'public'
                      else 'dependency-module-not-linkable' if owner.get('linkable') is False
                      else dependency_unavailable(owner, target))
            if owner['visibility'] != 'public':
                reason = 'dependency-header-not-public'
            if reason:
                return [], {'binding': binding, 'target': target, 'header': included,
                            'module': owner['module'], 'reason': reason}
            identity = (owner['module'], included == symbol['headerPath'])
            if identity not in seen:
                seen.add(identity)
                facts.append(dict(owner, binding=binding, header=included, target=target,
                                  symbol=symbol['canonicalName'] if included == symbol['headerPath'] else '',
                                  requirement='include-only' if include_only else
                                  'link-owner' if included == symbol['headerPath'] else 'header-owner'))
    return facts, None
