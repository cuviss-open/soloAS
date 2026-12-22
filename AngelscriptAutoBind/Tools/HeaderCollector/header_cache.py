# SPDX-License-Identifier: MPL-2.0
"""Private, content-validated single-header receipts. Physical roots stay distinct."""
import concurrent.futures
import contextlib
import hashlib
import json
import os
import pathlib
import stat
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


def reported_search_list(stderr):
    """Return the ordered (kind, path) list only if all complete blocks agree."""
    quote = '#include "..." search starts here:'
    angle = '#include <...> search starts here:'
    end = 'End of search list.'
    expected, paths, section = None, [], None
    for line in stderr.splitlines():
        value = line.strip()
        if value == quote and section is None:
            section = 'quote'
        elif value == angle and section in (None, 'quote'):
            section = 'angle'
        elif value == end:
            if section != 'angle' or not paths or expected not in (None, paths):
                return None
            expected, paths, section = paths, [], None
        elif value in (quote, angle):
            return None
        elif section is not None:
            if not line.startswith(' ') or not value or '(framework directory)' in value:
                return None
            paths.append([section, value])
    return expected if section is None else None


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
    # Keep the lookup path, including junctions/symlinks; resolving it would
    # bind a receipt to yesterday's target even if this path is retargeted.
    return sorted({str(pathlib.Path(cwd) / p) for p in roots})


def directory_membership(root):
    try:
        root_stat = os.stat(root)
    except (FileNotFoundError, NotADirectoryError):
        return None
    if not stat.S_ISDIR(root_stat.st_mode):
        return None

    entries = []
    # Include entry kind: replacing an empty directory with a same-named
    # header changes __has_include without changing any relative names.
    def visit(directory, prefix, ancestors):
        identity = os.stat(directory)
        key = (identity.st_dev, identity.st_ino) if identity.st_ino else os.path.realpath(directory)
        if key in ancestors:
            raise OSError('include search directory contains a link cycle')
        with os.scandir(directory) as children:
            subdirs = []
            for child in children:
                name = os.path.join(prefix, child.name)
                if child.is_dir():
                    kind = 'directory'
                    subdirs.append((child.path, name))
                elif child.is_file():
                    kind = 'file'
                else:
                    kind = 'other'
                # Junctions are not reported as symlinks by Windows Python.
                if child.is_symlink() or (os.name == 'nt' and kind == 'directory' and
                        child.stat(follow_symlinks=False).st_reparse_tag == stat.IO_REPARSE_TAG_MOUNT_POINT):
                    entries.append((name, kind, os.path.realpath(child.path)))
                else:
                    entries.append((name, kind))
        for path, name in subdirs:
            visit(path, name, ancestors | {key})

    visit(root, '', frozenset())
    return token([os.path.realpath(root), sorted(entries)])


def membership(roots, scan=directory_membership):
    # Names, including missing search directories, detect newly shadowing headers
    # and __has_include changes. No mtime participates in validation.
    # Overlapping search directories need only one traversal.
    parts = {root: pathlib.Path(os.path.normcase(root)).parts for root in set(roots)}
    minimal = []
    selected = set()
    for root in sorted(parts, key=lambda p: (len(parts[p]), p)):
        components = parts[root]
        if '..' in components:
            minimal.append(root)
        elif not any(components[:i] in selected for i in range(1, len(components) + 1)):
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

    def dependency_digests(self, paths):
        # Most dependency digests are already memoized in a sweep. Batch jobs
        # to avoid allocating and scheduling a Future for every include, while
        # keeping independent cold file reads parallel.
        paths = list(paths)
        def digest_batch(batch):
            return [(path, self.digest(path)) for path in batch]

        with concurrent.futures.ThreadPoolExecutor() as pool:
            batches = (paths[i:i + 32] for i in range(0, len(paths), 32))
            return dict(pair for batch in pool.map(digest_batch, batches) for pair in batch)

    def load(self):
        try:
            if not self.path.is_file():
                return None
            with receipt_lock(self.path):
                receipt = json.loads(self.path.read_text(encoding='utf-8'))
            if receipt['identity'] != self.identity or receipt['membership'] != membership(receipt['roots'], self.scan):
                return None
            actual = self.dependency_digests(receipt['dependencies'])
            if actual != receipt['dependencies'] or token(receipt['payload']) != receipt['payloadSha256']:
                return None
            return receipt['payload']
        except (OSError, ValueError, KeyError, TypeError):
            return None

    def store(self, payload, dependencies):
        paths = sorted(set(str(pathlib.Path(p).absolute()) for p in dependencies))
        # Quoted includes also search the parents of already opened headers.
        roots = sorted(set(self.roots + [str(pathlib.Path(p).parent) for p in paths]))
        digests = self.dependency_digests(paths)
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
