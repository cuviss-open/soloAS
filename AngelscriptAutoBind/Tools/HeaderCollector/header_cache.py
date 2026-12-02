# SPDX-License-Identifier: MPL-2.0
"""Private, content-validated single-header receipts. Physical roots stay distinct."""
import concurrent.futures
import contextlib
import hashlib
import json
import os
import pathlib
import tempfile


def sha(path):
    return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()


def token(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(',', ':')).encode()).hexdigest()


def default_root():
    # Outside project Intermediate, including consumer projects reset by runners.
    if os.environ.get('SOLOAS_AUTOBIND_HEADER_CACHE'):
        return pathlib.Path(os.environ['SOLOAS_AUTOBIND_HEADER_CACHE'])
    base = os.environ.get('LOCALAPPDATA') or os.environ.get('XDG_CACHE_HOME') or str(pathlib.Path.home() / '.cache')
    return pathlib.Path(base) / 'Cuviss' / 'AutoBind' / 'HeaderCache-v1'


def search_roots(arguments, header, cwd):
    roots = {str(pathlib.Path(header).parent), str(cwd)}
    options = ('-isystem', '-iquote', '-idirafter', '-imsvc', '/imsvc', '-I', '-resource-dir')
    index = 0
    while index < len(arguments):
        arg = arguments[index]
        for option in options:
            if arg == option:
                index += 1
                roots.add(arguments[index])
                break
            if arg.startswith(option):
                roots.add(arg[len(option):])
                break
        index += 1
    return sorted(set(str(pathlib.Path(p).resolve()) for p in roots))


def directory_membership(root):
    if not os.path.isdir(root):
        return None
    names = []
    # os.walk already returns strings. Construct relative names once per directory
    # rather than allocating/resolving a Path for every SDK/engine entry.
    for directory, dirs, files in os.walk(root, followlinks=True):
        prefix = os.path.relpath(directory, root)
        names.extend(dirs + files if prefix == os.curdir else
                     [os.path.join(prefix, name) for name in dirs + files])
    return token(sorted(names))


def membership(roots, scan=directory_membership):
    # Names, including missing search directories, detect newly shadowing headers
    # and __has_include changes. No mtime participates in validation.
    # Overlapping search directories need only one traversal.
    parts = {root: pathlib.Path(os.path.normcase(root)).parts for root in set(roots)}
    minimal = []
    selected = set()
    for root in sorted(parts, key=lambda p: (len(parts[p]), p)):
        components = parts[root]
        if not any(components[:i] in selected for i in range(1, len(components) + 1)):
            minimal.append(root)
            selected.add(components)
    with concurrent.futures.ThreadPoolExecutor() as pool:
        return dict(pool.map(lambda root: (root, scan(root)), minimal))


@contextlib.contextmanager
def receipt_lock(path):
    # Windows replacement fails while another process has the destination open.
    # OS locks serialize receipt reads/publication and are released on process exit.
    path.parent.mkdir(parents=True, exist_ok=True)
    fd = os.open(str(path) + '.lock', os.O_RDWR | os.O_CREAT, 0o600)
    try:
        if os.name == 'nt':
            import msvcrt
            msvcrt.locking(fd, msvcrt.LK_LOCK, 1)
        else:
            import fcntl
            fcntl.flock(fd, fcntl.LOCK_EX)
        try:
            yield
        finally:
            if os.name == 'nt':
                os.lseek(fd, 0, os.SEEK_SET)
                msvcrt.locking(fd, msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(fd, fcntl.LOCK_UN)
    finally:
        os.close(fd)


class HeaderCache:
    def __init__(self, root, identity, roots, session=None):
        self.root = pathlib.Path(root)
        self.identity = identity
        self.roots = roots
        self.digest = session.digest if session else sha
        self.scan = session.directory_membership if session else directory_membership
        self.path = self.root / (token(identity) + '.json')

    def load(self):
        try:
            if not self.path.is_file():
                return None
            with receipt_lock(self.path):
                receipt = json.loads(self.path.read_text(encoding='utf-8'))
            if receipt['identity'] != self.identity or receipt['membership'] != membership(receipt['roots'], self.scan):
                return None
            with concurrent.futures.ThreadPoolExecutor() as pool:
                actual = dict(pool.map(lambda p: (p, self.digest(p)), receipt['dependencies']))
            if actual != receipt['dependencies'] or token(receipt['payload']) != receipt['payloadSha256']:
                return None
            return receipt['payload']
        except (OSError, ValueError, KeyError, TypeError):
            return None

    def store(self, payload, dependencies):
        paths = sorted(set(str(pathlib.Path(p).absolute()) for p in dependencies))
        # Dependency parents also cover implicit SDK/resource search locations.
        roots = sorted(set(self.roots + [str(pathlib.Path(p).parent) for p in paths]))
        with concurrent.futures.ThreadPoolExecutor() as pool:
            digests = dict(pool.map(lambda p: (p, self.digest(p)), paths))
        receipt = dict(identity=self.identity, roots=roots, membership=membership(roots, self.scan),
                       dependencies=digests, payload=payload, payloadSha256=token(payload))
        self.root.mkdir(parents=True, exist_ok=True)
        fd, temporary = tempfile.mkstemp(dir=self.root, suffix='.tmp')
        try:
            with os.fdopen(fd, 'w', encoding='utf-8') as stream:
                json.dump(receipt, stream, separators=(',', ':'))
            with receipt_lock(self.path):
                os.replace(temporary, self.path)
        finally:
            pathlib.Path(temporary).unlink(missing_ok=True)
