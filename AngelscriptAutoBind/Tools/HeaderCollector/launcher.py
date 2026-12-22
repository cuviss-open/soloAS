#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Verify a HeaderCollector invocation and atomically publish its contract."""
import argparse
import concurrent.futures
import hashlib
import json
import os
import pathlib
import subprocess
import tempfile
import re
import threading
import ctypes
import time

import project_selection
import header_cache


MAX_RESPONSE_DEPTH = 32
MAX_RESPONSE_FILES = 1024
MAX_RESPONSE_BYTES = 16 * 1024 * 1024
MAX_ARGUMENTS = 200000
SEARCH_ENVIRONMENT = (
    'INCLUDE', 'CL', '_CL_', 'CPATH', 'C_INCLUDE_PATH', 'CPLUS_INCLUDE_PATH', 'OBJC_INCLUDE_PATH',
    'OBJCPLUS_INCLUDE_PATH', 'SDKROOT', 'DEVELOPER_DIR', 'MACOSX_DEPLOYMENT_TARGET',
    'VCINSTALLDIR', 'VCToolsInstallDir', 'VSINSTALLDIR', 'VisualStudioVersion',
    'WindowsSdkDir', 'WindowsSDKVersion', 'UniversalCRTSdkDir', 'UCRTVersion',
    'VSCMD_ARG_TGT_ARCH', 'ProgramFiles', 'ProgramFiles(x86)', 'SystemRoot',
    'PATH', 'COMPILER_PATH', 'GCC_EXEC_PREFIX',
)


def digest_file(path):
    value = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            value.update(chunk)
    return value.hexdigest()


def available_memory():
    """Available physical memory on the host that runs the native parser."""
    if os.name == 'nt':
        class MemoryStatus(ctypes.Structure):
            _fields_ = [('length', ctypes.c_ulong), ('load', ctypes.c_ulong)] + [
                (name, ctypes.c_ulonglong) for name in (
                    'totalPhysical', 'availablePhysical', 'totalPage', 'availablePage',
                    'totalVirtual', 'availableVirtual', 'extendedVirtual')]
        status = MemoryStatus()
        status.length = ctypes.sizeof(status)
        if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
            raise OSError('cannot query available physical memory')
        return status.availablePhysical
    if pathlib.Path('/proc/meminfo').is_file():
        values = dict(line.split(':', 1) for line in pathlib.Path('/proc/meminfo').read_text().splitlines())
        return int(values['MemAvailable'].split()[0]) * 1024
    # macOS exposes free/inactive/speculative pages through vm_stat.
    result = subprocess.run(['vm_stat'], check=True, capture_output=True, text=True)
    page_size = int(re.search(r'page size of (\d+) bytes', result.stdout).group(1))
    pages = dict(re.findall(r'^(Pages [^:]+):\s+(\d+)\.', result.stdout, re.M))
    return page_size * sum(int(pages[name]) for name in ('Pages free', 'Pages inactive', 'Pages speculative'))


def collection_jobs(limit=None):
    if limit is not None and limit < 1:
        raise ValueError('--jobs must be positive')
    # Budget 512 MiB per process (about twice the measured UE header peak),
    # leaving 25% of available physical memory for the editor/OS.
    memory_slots = max(1, available_memory() * 3 // 4 // (512 * 1024 ** 2))
    # The Editor and Game collectors share the compiler capacity granted to
    # their UE job, just like UBT; semantic probes must not oversubscribe it.
    budget = int(os.environ.get('SOLOAS_UBT_MAX_ACTIONS_BUDGET', '0'))
    cpu_slots = min(os.cpu_count() or 1, budget) if budget > 0 else (os.cpu_count() or 1)
    # A semantic worker retains and instantiates a full owner TU. Keep the
                                                                          
    default_slots = max(1, (os.cpu_count() or 1) // 2)
    return max(1, min(cpu_slots, memory_slots, limit or default_slots))


def _cpu_times():
    if os.name == 'nt':
        class FileTime(ctypes.Structure):
            _fields_ = [('low', ctypes.c_ulong), ('high', ctypes.c_ulong)]
        idle, kernel, user = FileTime(), FileTime(), FileTime()
        if not ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user)):
            raise OSError('cannot query system CPU times')
        def value(item):
            return (item.high << 32) | item.low
        return value(idle), value(kernel) + value(user)
    fields = pathlib.Path('/proc/stat').read_text().splitlines()[0].split()
    values = [int(value) for value in fields[1:]]
    return values[3] + values[4], sum(values[:8])


class _ProcessMemoryCounters(ctypes.Structure):
    _fields_ = [('cb', ctypes.c_uint32), ('faults', ctypes.c_uint32)] + [
        (name, ctypes.c_size_t) for name in ('peak', 'current', 'quota_peak_paged', 'quota_paged',
         'quota_peak_nonpaged', 'quota_nonpaged', 'pagefile', 'peak_pagefile')]


def _windows_peak_rss(handle):
    counters = _ProcessMemoryCounters()
    counters.cb = ctypes.sizeof(counters)
    function = ctypes.windll.psapi.GetProcessMemoryInfo
    # The function object is shared across threads; its pointer type must be
    # the same class for every call, including the parent-process measurement.
    function.argtypes = [ctypes.c_void_p, ctypes.POINTER(_ProcessMemoryCounters), ctypes.c_uint32]
    return counters.peak if function(handle, ctypes.byref(counters), counters.cb) else 0


def _child_peak_rss(process):
    if os.name == 'nt':
        return _windows_peak_rss(process._handle)
    try:
        lines = pathlib.Path('/proc/%d/status' % process.pid).read_text().splitlines()
        return next((int(line.split()[1]) * 1024 for line in lines if line.startswith('VmHWM:')), 0)
    except FileNotFoundError:
        return 0


class ParserAdmission:
    """Bound running native parsers using observed RSS and whole-machine CPU load."""
    def __init__(self, limit):
        self.limit = limit
        self.active = 0
        self.peak = 0
        self.processes = {}
        self.peak_live = 0
        self.condition = threading.Condition()
        self.cpu_times = _cpu_times()
        self.cpu_at = time.monotonic()
        # Wait for a real interval before admitting the first parser.
        self.cpu_load = 1.0

    def _cpu_usage(self):
        now = time.monotonic()
        if now - self.cpu_at >= 1:
            idle, total = _cpu_times()
            previous_idle, previous_total = self.cpu_times
            if total > previous_total:
                self.cpu_load = 1 - (idle - previous_idle) / (total - previous_total)
            self.cpu_times, self.cpu_at = (idle, total), now
        return self.cpu_load

    def __enter__(self):
        with self.condition:
            while True:
                # One parser supplies the initial measurement; all subsequent
                # admissions require 60% of currently available memory to cover it.
                memory_ok = (self.active == 0 if not self.peak else
                             available_memory() * 3 // 5 >= self.peak * (self.active + 1))
                if self.active < self.limit and memory_ok and self._cpu_usage() < 0.85:
                    self.active += 1
                    return self
                self.condition.wait(timeout=1)

    def __exit__(self, *unused):
        with self.condition:
            self.active -= 1
            self.condition.notify_all()

    def observe(self, peak):
        if peak:
            with self.condition:
                if peak > self.peak:
                    self.peak = peak
                    print('Header parser observed worker peak RSS: %d bytes' % peak, flush=True)
                self.condition.notify_all()

    def started(self, process):
        with self.condition:
            self.processes[process.pid] = process
            live = sum(child.poll() is None for child in self.processes.values())
            if live > self.peak_live:
                self.peak_live = live
                print('Header parser observed concurrent live workers: %d' % live, flush=True)

    def finished(self, process):
        with self.condition:
            self.processes.pop(process.pid, None)


class CollectionSession:
    """Reuse immutable collection inputs across headers; discard after each sweep."""
    def __init__(self, resource_gate=None):
        self._lock = threading.Lock()
        self._digests = {}
        self._commands = {}
        self._search_lists = {}
        self._directories = {}
        self.resource_gate = resource_gate
        self.cache_hits = 0
        self.cache_misses = 0
        self.cache_bypasses = 0

    def record_cache(self, cache, cached):
        with self._lock:
            if cache is None:
                self.cache_bypasses += 1
            elif cached is None:
                self.cache_misses += 1
            else:
                self.cache_hits += 1

    def digest(self, path):
        key = str(pathlib.Path(path).absolute())
        # Single flight per file avoids repeated reads without serializing the
        # entire SDK closure behind the largest file's disk read.
        with self._lock:
            owner = key not in self._digests
            if owner:
                self._digests[key] = concurrent.futures.Future()
            result = self._digests[key]
        if owner:
            try:
                result.set_result(digest_file(path))
            except BaseException as error:
                result.set_exception(error)
                raise
        return result.result()

    def directory_membership(self, root):
        # Inputs stay immutable for one sweep, as with command/content digests.
        # Single flight per root retains parallel scans of independent roots.
        with self._lock:
            owner = root not in self._directories
            if owner:
                self._directories[root] = concurrent.futures.Future()
            result = self._directories[root]
        if owner:
            try:
                result.set_result(header_cache.directory_membership(root))
            except BaseException as error:
                result.set_exception(error)
                raise
        return result.result()

    def command(self, database, selector):
        key = (str(database), selector)
        with self._lock:
            if key not in self._commands:
                self._commands[key] = _load_command(database, selector)
            return self._commands[key]

    def search_list(self, identity, probe):
        # Same command waits for its first probe, but unrelated commands do
        # not hold the session lock while running their native parser.
        with self._lock:
            owner = identity not in self._search_lists
            if owner:
                self._search_lists[identity] = concurrent.futures.Future()
            result = self._search_lists[identity]
        if owner:
            try:
                result.set_result(probe())
            except BaseException as error:
                result.set_exception(error)
                raise
        return result.result()

    def run(self, command, **kwargs):
        try:
            args = argument_parser().parse_args(command[2:])
            collect_header(args, self)
            return subprocess.CompletedProcess(command, 0, '', '')
        except subprocess.TimeoutExpired:
            return subprocess.CompletedProcess(command, 124, '', 'header collector launcher: header-parse-timeout\n')
        except subprocess.CalledProcessError as error:
            return subprocess.CompletedProcess(command, error.returncode if os.name == 'nt' else error.returncode % 256, error.stdout or '',
                (error.stderr or '') + 'header collector launcher: helper exited with status %d\n' % error.returncode)
        except (OSError, ValueError) as error:
            return subprocess.CompletedProcess(command, 1, '', 'header collector launcher: %s\n' % error)


def portable(value):
    return value.replace("\\", "/")


def _slash_compiler_switch(value):
    """Recognize clang-cl's slash switches without treating slash paths as flags."""
    if not value.startswith("/") or value.startswith("//"):
        return False
    spelling = portable(value[1:])
    if not spelling or "/" in spelling:
        return False
    return spelling.startswith((
        "I", "FI", "D", "U", "std:", "EH", "Zc:", "MD", "MT", "LD", "W", "w", "wd", "we", "wo",
        "O", "G", "GR", "GS", "GF", "Gy", "Gw", "fp:", "permissive", "volatile:", "sourceDependencies",
        "errorReport:", "clang:", "imsvc", "nologo", "Oi", "Ob", "Brepro", "Ox", "Ot", "Z7", "Zo",
        "c", "P", "EP", "showIncludes", "bigobj", "utf-8", "analyze", "favor:", "arch:", "Tc", "Tp",
        "Fo", "Fe", "Fd", "Fa", "Fp",
    ))


def absolute_text(value):
    # A clang-cl switch also starts with '/', but a switch does not contain a
    # path separator after its leading slash.  Keep this deliberately lexical:
    # the same predicate is implemented by the C++ helper and by the semantic
    # evidence builder below.  A leading backslash is a Windows root-relative
    # path even though portable() would otherwise turn it into a slash switch.
    if value.startswith(("\\", "//")):
        return True
    value = portable(value)
    if len(value) > 2 and value[1] == ":" and value[0].isalpha():
        return True
    # Do not mistake clang-cl switches such as /nologo, /std:c++20, /EHsc,
    # or /Zc:__cplusplus for POSIX paths.  Unknown slash-leading spellings
    # remain paths, so a one-component path such as /tmp is also protected.
    return value == "/" or (value.startswith("/") and not _slash_compiler_switch(value))


def _windows_path_to_local(value):
    """Translate a Windows path for a native Windows or WSL Python process."""
    value = value.strip().strip('"').strip("'")
    normalized = portable(value)
    if len(normalized) > 2 and normalized[1] == ":" and normalized[0].isalpha():
        if os.name == "nt":
            return pathlib.Path(normalized)
        return pathlib.Path("/mnt") / normalized[0].lower() / normalized[3:].lstrip("/")
    return pathlib.Path(normalized)


def _path_for(value, base_directory):
    path = _windows_path_to_local(value)
    if not path.is_absolute():
        path = pathlib.Path(base_directory) / path
    return path


def _path_identity(path):
    # Keep this lexical: resolving every include argument performs a costly
    # metadata round trip on WSL-mounted Windows volumes.  A symlink cycle is
    # still bounded by MAX_RESPONSE_DEPTH, while ordinary response cycles are
    # rejected exactly by this normalized identity.
    return portable(os.path.normpath(str(path.absolute()))).casefold()


def _split_windows_command_line(text):
    """Parse the CommandLineToArgvW quoting rules without host dependencies."""
    result = []
    current = []
    quoted = False
    index = 0
    length = len(text)
    while index < length:
        char = text[index]
        if char in " \t\r\n" and not quoted:
            if current:
                result.append("".join(current))
                current = []
            index += 1
            continue
        if char == "\\":
            start = index
            while index < length and text[index] == "\\":
                index += 1
            count = index - start
            if index < length and text[index] == '"':
                current.extend("\\" * (count // 2))
                if count % 2:
                    current.append('"')
                    index += 1
                elif quoted and index + 1 < length and text[index + 1] == '"':
                    current.append('"')
                    index += 2
                else:
                    quoted = not quoted
                    index += 1
                continue
            current.extend("\\" * count)
            continue
        if char == '"':
            if quoted and index + 1 < length and text[index + 1] == '"':
                current.append('"')
                index += 2
            else:
                quoted = not quoted
                index += 1
            continue
        current.append(char)
        index += 1
    if current:
        result.append("".join(current))
    return result


def _split_command_line(text):
    # Compile databases emitted by UBT are Windows command lines even when
    # this launcher is run from WSL.  The parser also handles ordinary POSIX
    # commands and retains backslashes in Windows paths.
    return _split_windows_command_line(text)


def _response_tokens(path, state):
    if state["files"] >= MAX_RESPONSE_FILES:
        raise ValueError("response-file count exceeds limit")
    try:
        size = path.stat().st_size
    except OSError as error:
        raise ValueError("response file is unavailable: %s" % path) from error
    if size > MAX_RESPONSE_BYTES:
        raise ValueError("response file exceeds size limit: %s" % path)
    try:
        contents = path.read_text(encoding="utf-8")
    except (OSError, UnicodeError) as error:
        raise ValueError("response file cannot be read: %s" % path) from error
    state["files"] += 1
    state["bytes"] += size
    if state["bytes"] > MAX_RESPONSE_BYTES:
        raise ValueError("expanded response files exceed size limit")
    return _split_command_line(contents.lstrip("\ufeff"))


def _expand_response_files(arguments, base_directory):
    state = {"files": 0, "bytes": 0, "stack": set()}

    def expand(items, current_directory, depth):
        if depth > MAX_RESPONSE_DEPTH:
            raise ValueError("response-file nesting exceeds limit")
        expanded = []
        for item in items:
            if item.startswith("@") and len(item) > 1:
                response_path = _path_for(item[1:], current_directory)
                identity = _path_identity(response_path)
                if identity in state["stack"]:
                    raise ValueError("response-file cycle detected: %s" % response_path)
                if not response_path.is_file():
                    raise ValueError("response file does not exist: %s" % response_path)
                state["stack"].add(identity)
                try:
                    expanded.extend(expand(_response_tokens(response_path, state), response_path.parent, depth + 1))
                finally:
                    state["stack"].remove(identity)
            else:
                expanded.append(item)
            if len(expanded) > MAX_ARGUMENTS:
                raise ValueError("expanded compile command exceeds argument limit")
        return expanded

    return expand(list(arguments), pathlib.Path(base_directory), 0)


def _same_path(left, right, base_directory):
    left_path = _path_for(left, base_directory)
    right_path = _path_for(right, base_directory)
    return _path_identity(left_path) == _path_identity(right_path)


def _normalise_path_argument(value, base_directory):
    """Make include/forced-include paths usable by libclang from any cwd."""
    path = _windows_path_to_local(value)
    if not path.is_absolute():
        path = pathlib.Path(base_directory) / path
    return portable(str(path.absolute()))


def _clean_compile_arguments(arguments, source_file, base_directory):
    pair_output = {
        "-o", "-MF", "-MT", "-MQ", "-dependency-file", "-serialize-diagnostics",
        "/sourceDependencies", "/sourceDependencies:", "/experimental:log", "/Fo", "/Fe", "/Fd", "/Fa", "/Fp", "/Fi",
    }
    joined_output = ("-o", "-MF", "-MT", "-MQ", "-dependency-file", "-serialize-diagnostics",
                     "/Fo", "/Fe", "/Fd", "/Fa", "/Fp", "/Fi")
    path_pair = {"-I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include", "/I", "/FI"}
    compiler_name = portable(arguments[0]).rsplit("/", 1)[-1].casefold()
    cleaned = ["--driver-mode=cl"] if compiler_name in {"clang-cl", "clang-cl.exe", "cl", "cl.exe"} else []
    # Match the native Windows compiler's accepted constexpr extension when
    # parsing engine headers, regardless of the compiler named by UBT's database.
    cleaned.append("-Wno-invalid-constexpr")
    removed = []
    index = 1  # argv[0] is the compiler executable
    while index < len(arguments):
        item = arguments[index]
        if item in {"-Xclang", "-vctoolsdir"}:
            if index + 1 >= len(arguments):
                raise ValueError("paired compile-only option is missing its argument: %s" % item)
            removed.extend(arguments[index:index + 2])
            index += 2
            continue
        # UBT uses this MSVC-only switch to match Clang's native delayed
        # virtual-method instantiation; passing it to Clang looks like an input.
        if (item in {"/nologo", "/Oi", "/Gw", "/Gy", "/Ob2", "/Brepro", "/Ox", "/Ot", "/GF",
                     "/Z7", "-Z7", "/MD", "/Zo", "/Zc:inline", "/dximplicitlyinstantiatevirtualfunction-", "-fstandalone-debug",
                     "-fno-eliminate-unused-debug-types", "-fno-delete-null-pointer-checks",
                     "-fno-temp-file", "-fms-hotpatch", "-Gy", "-msse4.2", "-mwaitpkg"}
                or item.startswith(("-W", "/W", "/w", "-fdiagnostics-", "/errorReport:", "/fp:"))):
            removed.append(item)
            index += 1
            continue
        # Normalize clang-cl spellings that the helper's portable evidence
        # writer otherwise mistakes for absolute paths.  The actual parse
        # semantics are retained by the equivalent clang spellings.
        if item == "/I":
            item = "-I"
        elif item.startswith("/I") and not item.startswith("/include"):
            item = "-I" + item[2:]
        if item == "/D":
            item = "-D"
        elif item.startswith("/D"):
            item = "-D" + item[2:]
        if item == "/FI":
            item = "/FI"
        elif item.startswith("/FI"):
            cleaned.extend(("/FI", _normalise_path_argument(item[3:], base_directory)))
            index += 1
            continue
        # Handle the longer PCH option before any generic -include prefix.
        # Its established contract is a split option/value pair, and every
        # other spelling is rejected rather than being reinterpreted as a
        # normal forced include.
        if item.startswith("-include-pch"):
            if item == "-include-pch":
                if index + 1 >= len(arguments):
                    raise ValueError("-include-pch is missing its path")
                include_value = arguments[index + 1].strip().strip('"').strip("'")
                if (not include_value or include_value.startswith(("-", "="))
                        or (include_value.startswith("/") and not absolute_text(include_value))):
                    raise ValueError("-include-pch path is missing or looks like an option")
                cleaned.extend(("-include-pch", _normalise_path_argument(include_value, base_directory)))
                index += 2
                continue
            if item.startswith("-include-pch="):
                include_value = item[len("-include-pch="):].strip().strip('"').strip("'")
                if (not include_value or include_value.startswith(("-", "="))
                        or (include_value.startswith("/") and not absolute_text(include_value))):
                    raise ValueError("-include-pch path is missing or looks like an option")
                cleaned.extend(("-include-pch", _normalise_path_argument(include_value, base_directory)))
                index += 1
                continue
            raise ValueError("unsupported -include-pch spelling: %s" % item)
        # Clang accepts both joined spellings of -include.  Keep the option
        # identity and delimiter while normalising only its path payload;
        # an empty or switch-looking payload is ambiguous and is rejected.
        if (item.startswith("-include=")
                or (item.startswith("-include") and not item.startswith("-include-pch")
                    and len(item) > len("-include"))):
            include_value = item[len("-include"):]
            delimiter = ""
            if include_value.startswith("="):
                delimiter = "="
                include_value = include_value[1:]
            if not include_value or include_value.startswith(("-", "/")) and not absolute_text(include_value):
                raise ValueError("joined -include path is empty or ambiguous: %s" % item)
            cleaned.append("-include" + delimiter + _normalise_path_argument(include_value, base_directory))
            index += 1
            continue
        if item == "/imsvc":
            item = "-imsvc"
        elif item.startswith("/imsvc"):
            cleaned.extend(("-imsvc", _normalise_path_argument(item[len("/imsvc"):], base_directory)))
            index += 1
            continue
        for joined_option in ("-resource-dir=", "-include-pch=", "-fmodule-file="):
            if item.startswith(joined_option) and absolute_text(item[len(joined_option):].strip('"')):
                cleaned.extend((joined_option[:-1], _normalise_path_argument(item[len(joined_option):], base_directory)))
                index += 1
                break
        else:
            joined_option = None
        if joined_option is not None:
            continue
        if item in pair_output:
            if index + 1 >= len(arguments):
                raise ValueError("output option is missing its argument: %s" % item)
            removed.extend(arguments[index:index + 2])
            index += 2
            continue
        if item in {"-c", "/c", "-M", "-MM", "-MD", "-MMD", "-MP", "-MG", "-MJ", "-MV", "/showIncludes"}:
            removed.append(item)
            index += 1
            continue
        if (item.startswith("/clang:-M") or item.startswith("-fdep-file=")
                or item.startswith("/sourceDependencies:")):
            removed.append(item)
            index += 1
            continue
        if any(item.startswith(prefix) and len(item) > len(prefix) for prefix in joined_output):
            removed.append(item)
            index += 1
            continue
        if item in path_pair:
            if index + 1 >= len(arguments):
                raise ValueError("path option is missing its argument: %s" % item)
            cleaned.extend((item, _normalise_path_argument(arguments[index + 1], base_directory)))
            index += 2
            continue
        path_prefix = next((prefix for prefix in path_pair if item.startswith(prefix) and len(item) > len(prefix)), None)
        if path_prefix is not None:
            cleaned.append(item[:len(path_prefix)] + _normalise_path_argument(item[len(path_prefix):], base_directory))
            index += 1
            continue
        if _same_path(item, source_file, base_directory):
            removed.append(item)
            index += 1
            continue
        cleaned.append(portable(item))
        index += 1
    if not cleaned:
        raise ValueError("compile command has no header-parse arguments after cleaning")
    return cleaned, removed


def _canonical_argument(value):
    value = portable(value)
    for prefix in ("-resource-dir=", "-include-pch=", "-fmodule-file="):
        if value.startswith(prefix) and absolute_text(value[len(prefix):].strip('"')):
            return prefix + "<path>"
    for prefix in ("-I", "/I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include", "/FI"):
        if value.startswith(prefix) and len(value) > len(prefix):
            suffix = value[len(prefix):]
            delimiter = ""
            if prefix == "-include" and suffix.startswith("="):
                delimiter = "="
                suffix = suffix[1:]
            if absolute_text(suffix):
                return prefix + delimiter + "<path>"
    # Joined output and forced include options can carry quoted paths.
    match = re.match(r"^(/(?:Fo|Fe|Fd|Fa|Fp|Fi|FI|clang:-MF)|-(?:MF|o))(.+)$", value)
    if match and absolute_text(match.group(2).strip('"')):
        return match.group(1) + "<path>"
    equals = value.find("=")
    if equals >= 0 and absolute_text(value[equals + 1:].strip('"')):
        return value[:equals + 1] + "<path>"
    if absolute_text(value):
        return "<path>"
    return value


def redacted_argument(value):
    return _canonical_argument(value)


def _load_command(database, selector):
    with open(database, encoding="utf-8") as stream:
        entries = json.load(stream)
    if not isinstance(entries, list):
        raise ValueError("compile database must be an array")
    root = pathlib.Path(database).resolve().parent
    matches = []
    wanted = portable(selector)
    if wanted.startswith("./"):
        wanted = wanted[2:]
    for entry in entries:
        if not isinstance(entry, dict) or not isinstance(entry.get("file"), str):
            continue
        filename = portable(entry["file"])
        entry_directory = _path_for(str(entry.get("directory", "")), root)
        candidates = {filename}
        entry_file = _path_for(filename, entry_directory)
        candidates.add(portable(str(entry_file)))
        try:
            candidates.add(portable(str(entry_file.resolve(strict=False).relative_to(root))))
        except ValueError:
            pass
        selector_matches = wanted in candidates
        if not selector_matches and absolute_text(wanted):
            selector_matches = _path_identity(_path_for(wanted, root)) == _path_identity(entry_file)
        if not selector_matches and not absolute_text(wanted):
            try:
                selector_matches = wanted == portable(str(entry_file.resolve(strict=False).relative_to(entry_directory.resolve(strict=False))))
            except ValueError:
                pass
        if selector_matches:
            matches.append(entry)
    if len(matches) != 1:
        raise ValueError("compilation unit selector matched %d entries, expected exactly one" % len(matches))
    entry = matches[0]
    if isinstance(entry.get("arguments"), list) and all(isinstance(x, str) for x in entry["arguments"]):
        arguments = list(entry["arguments"])
    elif isinstance(entry.get("command"), str):
        arguments = _split_command_line(entry["command"])
    else:
        raise ValueError("compile entry must contain arguments or command")
    if not arguments:
        raise ValueError("compile command is empty")
    directory = _path_for(str(entry.get("directory", "")), root)
    expanded = _expand_response_files(arguments, directory)
    cleaned, removed = _clean_compile_arguments(expanded, entry["file"], directory)
    record = {"directory": portable(str(directory)), "file": portable(entry["file"]),
              "expandedArguments": [portable(x) for x in expanded],
              "arguments": [portable(x) for x in cleaned],
              "removedArguments": [portable(x) for x in removed]}
    canonical = json.dumps({key: [_canonical_argument(x) for x in value] if isinstance(value, list)
                            else _canonical_argument(value) for key, value in record.items()},
                           ensure_ascii=True, separators=(",", ":"), sort_keys=True)
    # Keep the raw normalized record transient: it differentiates two real
    # SDK/include roots, while only the portable token and digest cross the
    # helper/persistence boundary.  The record is never written to JSON.
    digest_record = json.dumps(record, ensure_ascii=True, separators=(",", ":"), sort_keys=True)
    return cleaned, canonical, directory, digest_record


def load_command(database, selector):
    """Return the cleaned arguments and canonical evidence for one TU."""
    arguments, canonical, _, _ = _load_command(database, selector)
    return arguments, canonical


def _is_windows_executable(path):
    try:
        with open(path, "rb") as stream:
            return stream.read(2) == b"MZ"
    except OSError:
        return False


def _cache_frontend_present(windows_helper, library_digests):
    if windows_helper:
        return any(pathlib.Path(p).name.casefold() == 'libclang.dll' for p in library_digests)
    return bool(library_digests)


def _host_path(path, windows_helper=False):
    """Convert a WSL mount path only at the Windows-process boundary."""
    value = portable(str(path))
    if not windows_helper or os.name == "nt":
        return value
    match = re.match(r"^/mnt/([a-zA-Z])(?:/(.*))?$", value)
    if match:
        return match.group(1).upper() + ":/" + (match.group(2) or "")
    return value


def _host_argument(value, windows_helper=False):
    if not windows_helper or os.name == "nt":
        return value
    # Cleaned arguments contain absolute include paths as standalone values,
    # but also permit clang's --opt=<absolute-path> spelling.
    if re.match(r"^/mnt/[a-zA-Z](?:/|$)", value):
        return _host_path(value, True)
    return re.sub(r"(?<=[=:])(/mnt/[a-zA-Z](?:/[^\s\"']*)?)", lambda match: _host_path(match.group(1), True), value)


def _collector_absolute(value):
    return absolute_text(value)


def _collector_portable_argument(value):
    if _collector_absolute(value):
        return "<path>"
    for prefix in ("-I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include"):
        if value.startswith(prefix) and len(value) > len(prefix):
            suffix = value[len(prefix):]
            delimiter = ""
            if prefix == "-include" and suffix.startswith("="):
                delimiter = "="
                suffix = suffix[1:]
            if _collector_absolute(suffix):
                return prefix + delimiter + "<path>"
    equals = value.find("=")
    if equals >= 0 and _collector_absolute(value[equals + 1:]):
        return value[:equals + 1] + "<path>"
    return value


def _expected_semantic_evidence(arguments):
    compile_arguments = [_collector_portable_argument(item) for item in arguments]
    include_paths = []
    defines = []
    include_options = {"-I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include", "/FI", "/imsvc"}
    for index, item in enumerate(arguments):
        if item in include_options and index + 1 < len(arguments):
            include_paths.append("<path>" if _collector_absolute(arguments[index + 1]) else arguments[index + 1])
        else:
            joined_include = next((option for option in ("-I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include", "/FI", "/imsvc")
                                   if item.startswith(option) and len(item) > len(option)
                                   and not (option == "-include" and item.startswith("-include-pch"))), None)
            if joined_include is not None:
                include_value = item[len(joined_include):]
                if joined_include == "-include" and include_value.startswith("="):
                    include_value = include_value[1:]
                include_paths.append("<path>" if _collector_absolute(include_value) else include_value)
                continue
        if item == "-D" and index + 1 < len(arguments):
            defines.append(_collector_portable_argument(arguments[index + 1]))
        elif item.startswith("-D"):
            defines.append(_collector_portable_argument(item[2:]))
    semantics = []
    include_options = {"-I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include", "/FI", "/imsvc"}
    language_prefixes = ("-std=", "-x", "/std:")
    warning_prefixes = ("-W", "/W", "/wd", "/we", "/wo", "/w")
    index = 0
    while index < len(arguments):
        item = arguments[index]
        joined_include = next((option for option in ("-I", "-isystem", "-iquote", "-idirafter", "-imsvc", "-include", "/FI", "/imsvc")
                              if item.startswith(option) and len(item) > len(option)
                              and not (option == "-include" and item.startswith("-include-pch"))), None)
        if item in include_options:
            semantics.append("include-paths")
            if index + 1 < len(arguments):
                semantics.append("include-paths")
                index += 2
                continue
        elif joined_include is not None:
            semantics.append("include-paths")
        elif any(item.startswith(prefix) for prefix in language_prefixes):
            semantics.append("language")
        elif item in {"-D", "/D"}:
            semantics.append("defines")
            if index + 1 < len(arguments):
                semantics.append("defines")
                index += 2
                continue
        elif item.startswith(("-D", "/D")):
            semantics.append("defines")
        elif any(item.startswith(prefix) for prefix in warning_prefixes):
            semantics.append("warning-policy")
        elif item == "--driver-mode=cl" or item.startswith(("-f", "/clang:")):
            semantics.append("language")
        else:
            semantics.append("frontend")
        index += 1
    if not semantics or len(semantics) != len(arguments):
        raise ValueError("compile argument semantic categories are incomplete")
    return compile_arguments, include_paths, defines, semantics


def redact(value):
    if isinstance(value, dict):
        reflection_path = value.get('reflectionPath', '')
        if reflection_path and not re.fullmatch(r'/Script/[A-Za-z_][A-Za-z_0-9]*\.[A-Za-z_][A-Za-z_0-9]*(?::[A-Za-z_][A-Za-z_0-9]*)?', reflection_path):
            raise ValueError('invalid header reflection path')
        return {key: item if (key == "usr" or key.endswith("Usr") or key == 'reflectionPath') else redact(item)
                for key, item in value.items()}
    if isinstance(value, list):
        return [redact(item) for item in value]
    if isinstance(value, str):
        return _canonical_argument(value)
    return value


def require(contract, key, expected):
    if contract.get(key) != expected:
        raise ValueError("helper contract mismatch for %s" % key)


def _portable_relative_path(value):
    if not isinstance(value, str) or not value or value.startswith(("/", "\\")) or ":" in value or "\\" in value:
        return False
    parts = value.split("/")
    return all(part not in ("", ".", "..") for part in parts)


def _portable_identity(value):
    if (not isinstance(value, str) or not value or "\\" in value or "\n" in value or "\r" in value
            or any(ord(char) < 0x20 for char in value)):
        return False
    if value.startswith(("/", "//")):
        return False
    # C++ USRs legitimately contain a colon (for example c:@S@Type); only
    # reject a drive-qualified path, where the colon is followed by a slash.
    return not (len(value) > 2 and value[1] == ":" and value[0].isalpha()
                and value[2] in "/\\")


def _frame(value):
    return "%d#%s" % (len(value), value)


def _inheritance_edge_key(edge):
    return "".join(_frame(value) for value in (
        edge["targetModule"], edge["declaringModule"], edge["derivedOwnerModule"],
        edge["derivedCanonicalName"], edge["baseCanonicalName"]))


def _validate_inheritance_edges(document, contract):
    edges = document.get("inheritanceEdges")
    if not isinstance(edges, list):
        raise ValueError("helper output has no inheritanceEdges array")
    checked = []
    access_values = {"public", "protected", "private", "none"}
    for edge in edges:
        if not isinstance(edge, dict):
            raise ValueError("inheritanceEdges contains a non-object")
        string_fields = ("targetModule", "declaringModule", "derivedOwnerModule", "derivedCanonicalName", "baseCanonicalName", "headerPath")
        if any(not isinstance(edge.get(field), str) or not edge[field] for field in string_fields):
            raise ValueError("inheritance edge identity or headerPath is invalid")
        for field in ("derivedUsr", "baseUsr"):
            if not isinstance(edge.get(field), str):
                raise ValueError("inheritance edge USR is not a string")
            if edge[field] and not _portable_identity(edge[field]):
                raise ValueError("inheritance edge USR is not portable")
        if edge["derivedOwnerModule"] != edge["declaringModule"]:
            raise ValueError("inheritance edge derived owner does not match declaring module")
        if not isinstance(edge.get("baseOwnerKnown"), bool):
            raise ValueError("inheritance edge baseOwnerKnown is not boolean")
        if not isinstance(edge.get("baseOwnerModule"), str):
            raise ValueError("inheritance edge baseOwnerModule is not a string")
        if edge["baseOwnerKnown"] and not _portable_identity(edge["baseOwnerModule"]):
            raise ValueError("known inheritance edge base owner is invalid")
        if not edge["baseOwnerKnown"] and edge["baseOwnerModule"]:
            raise ValueError("unknown inheritance edge base owner must be empty")
        if edge["targetModule"] != contract.get("targetModule") or edge["declaringModule"] != contract.get("declaringModule"):
            raise ValueError("inheritance edge module provenance does not match contract")
        if edge["headerPath"] != contract.get("headerPath") or not _portable_relative_path(edge["headerPath"]):
            raise ValueError("inheritance edge headerPath does not match portable contract headerPath")
        if not _portable_identity(edge["derivedCanonicalName"]) or not _portable_identity(edge["baseCanonicalName"]):
            raise ValueError("inheritance edge canonical identity is not portable")
        for field in ("line", "column"):
            if not isinstance(edge.get(field), int) or isinstance(edge[field], bool) or edge[field] <= 0:
                raise ValueError("inheritance edge location is not a positive integer")
        if edge.get("access") not in access_values:
            raise ValueError("inheritance edge access is invalid")
        for field in ("virtual", "virtualKnown", "templateDependent", "templateDependentKnown", "resolved", "resolvedKnown"):
            if not isinstance(edge.get(field), bool):
                raise ValueError("inheritance edge %s is not boolean" % field)
        if edge["virtual"] and not edge["virtualKnown"]:
            raise ValueError("inheritance edge virtual=true requires virtualKnown")
        if edge["templateDependent"] and not edge["templateDependentKnown"]:
            raise ValueError("inheritance edge templateDependent=true requires templateDependentKnown")
        if edge["resolved"] and not edge["resolvedKnown"]:
            raise ValueError("resolved inheritance edge requires resolvedKnown")
        if edge["resolved"] and edge["templateDependent"]:
            raise ValueError("resolved inheritance edge cannot be template-dependent")
        checked.append(edge)
    checked.sort(key=lambda edge: (_inheritance_edge_key(edge), edge["headerPath"], edge["line"], edge["column"]))
    merged = []
    seen_keys = set()
    for edge in checked:
        key = _inheritance_edge_key(edge)
        if key in seen_keys:
            existing = merged[-1]
            for field in ("headerPath", "access", "virtual", "virtualKnown",
                          "templateDependent", "templateDependentKnown"):
                if existing[field] != edge[field]:
                    raise ValueError("conflicting inheritance edge fact: %s" % field)
            if (existing["resolvedKnown"] and edge["resolvedKnown"]
                    and existing["resolved"] != edge["resolved"]):
                raise ValueError("conflicting inheritance edge fact: resolved")
            if existing["derivedUsr"] and edge["derivedUsr"] and existing["derivedUsr"] != edge["derivedUsr"]:
                raise ValueError("conflicting inheritance edge derived USR")
            if existing["baseUsr"] and edge["baseUsr"] and existing["baseUsr"] != edge["baseUsr"]:
                raise ValueError("conflicting inheritance edge base USR")
            if (existing["baseOwnerKnown"] and edge["baseOwnerKnown"]
                    and existing["baseOwnerModule"] != edge["baseOwnerModule"]):
                raise ValueError("conflicting inheritance edge base owner")
            if not existing["derivedUsr"]: existing["derivedUsr"] = edge["derivedUsr"]
            if not existing["baseUsr"]: existing["baseUsr"] = edge["baseUsr"]
            if not existing["baseOwnerKnown"] and edge["baseOwnerKnown"]:
                existing["baseOwnerKnown"] = True
                existing["baseOwnerModule"] = edge["baseOwnerModule"]
            if not existing["resolvedKnown"] and edge["resolvedKnown"]:
                existing["resolvedKnown"] = True
                existing["resolved"] = edge["resolved"]
            if (edge["line"], edge["column"]) < (existing["line"], existing["column"]):
                existing["line"], existing["column"] = edge["line"], edge["column"]
            continue
        seen_keys.add(key)
        merged.append(edge)
    document["inheritanceEdges"] = merged


def _type_facet_key(facet):
    return "".join(_frame(value) for value in (
        facet["targetModule"], facet["declaringModule"], facet["ownerModule"], facet["canonicalName"]))


def _validate_type_facets(document, contract):
    facets = document.get("typeFacets")
    if not isinstance(facets, list):
        raise ValueError("helper output has no typeFacets array")
    checked = []
    for facet in facets:
        if not isinstance(facet, dict):
            raise ValueError("typeFacets contains a non-object")
        fields = ("targetModule", "declaringModule", "ownerModule", "canonicalName", "headerPath")
        if any(not isinstance(facet.get(field), str) or not facet[field] for field in fields):
            raise ValueError("type facet identity or headerPath is invalid")
        if not isinstance(facet.get("usr"), str) or (facet["usr"] and not _portable_identity(facet["usr"])):
            raise ValueError("type facet USR is not portable")
        if facet["targetModule"] != contract.get("targetModule") or facet["declaringModule"] != contract.get("declaringModule"):
            raise ValueError("type facet module provenance does not match contract")
        if facet["ownerModule"] != facet["declaringModule"] or not _portable_identity(facet["ownerModule"]):
            raise ValueError("type facet owner module is invalid")
        if facet["headerPath"] != contract.get("headerPath") or not _portable_relative_path(facet["headerPath"]):
            raise ValueError("type facet headerPath does not match portable contract headerPath")
        if not _portable_identity(facet["canonicalName"]):
            raise ValueError("type facet canonical identity is not portable")
        bool_fields = ("definition", "definitionKnown", "virtualScanComplete", "virtualScanCompleteKnown",
                       "directVirtualMethods", "directVirtualMethodsKnown", "slicingRisk", "slicingRiskKnown")
        for field in bool_fields:
            if not isinstance(facet.get(field), bool):
                raise ValueError("type facet %s is not boolean" % field)
        if facet["definition"] and not facet["definitionKnown"]:
            raise ValueError("type facet definition=true requires definitionKnown")
        if not facet["definition"] and any(facet[field] for field in (
                "virtualScanComplete", "virtualScanCompleteKnown",
                "directVirtualMethods", "directVirtualMethodsKnown",
                "slicingRisk", "slicingRiskKnown")):
            raise ValueError("type facet non-definition cannot carry scan facts")
        if facet["definition"] and facet["virtualScanComplete"] and not facet["virtualScanCompleteKnown"]:
            raise ValueError("type facet complete=true requires scan knownness")
        if facet["definition"] and facet["directVirtualMethods"] and not facet["directVirtualMethodsKnown"]:
            raise ValueError("type facet direct virtual=true requires knownness")
        if facet["definition"] and facet["slicingRisk"] and not facet["slicingRiskKnown"]:
            raise ValueError("type facet slicingRisk=true requires knownness")
        if facet["definition"] and facet["virtualScanCompleteKnown"] and not facet["directVirtualMethodsKnown"]:
            raise ValueError("type facet complete scan must report direct virtual knownness")
        checked.append(facet)
    checked.sort(key=lambda facet: _type_facet_key(facet))
    merged = []
    previous = None
    for facet in checked:
        key = _type_facet_key(facet)
        if key == previous:
            existing = merged[-1]
            if existing["usr"] and facet["usr"] and existing["usr"] != facet["usr"]:
                raise ValueError("conflicting type facet USR")
            existing_forward = existing["definitionKnown"] and not existing["definition"]
            facet_forward = facet["definitionKnown"] and not facet["definition"]
            if existing_forward and facet["definitionKnown"] and facet["definition"]:
                existing["definition"] = True
            for value_field, known_field in (("definition", "definitionKnown"),
                                              ("virtualScanComplete", "virtualScanCompleteKnown"),
                                              ("directVirtualMethods", "directVirtualMethodsKnown"),
                                              ("slicingRisk", "slicingRiskKnown")):
                definition_enrichment = value_field == "definition" and existing[known_field] and facet[known_field]
                if (existing[known_field] and facet[known_field] and existing[value_field] != facet[value_field]
                        and not definition_enrichment and not existing_forward and not facet_forward):
                    raise ValueError("conflicting type facet known fact: %s" % value_field)
                if value_field != "definition" and (existing_forward or facet_forward) and facet["definition"] and facet[known_field]:
                    existing[known_field] = True
                    existing[value_field] = facet[value_field]
                    continue
                if not existing[known_field] and facet[known_field]:
                    existing[known_field] = True
                    existing[value_field] = facet[value_field]
            if not existing["usr"]: existing["usr"] = facet["usr"]
            continue
        previous = key
        merged.append(facet)
    document["typeFacets"] = merged


def dynamic_script_projection(symbol, runtime_types, accessor=None):
    """Use the static emitter's declaration mapping for the Editor execution backend."""
    import generate_tests as emitter
    scope = emitter.symbol_scope(symbol)
    name = symbol['canonicalName'].rsplit('::', 1)[-1]
    if symbol['kind'] == 'data-member':
        if accessor not in {'get', 'set'}:
            raise ValueError('dynamic-field-accessor-missing')
        result = emitter.script_type(symbol['returnType'], scope, runtime_types)
        setter = accessor == 'set'
        method_name = ('Set' if setter else 'Get') + name
        return dict(owner=symbol['owner'], namespace='', name=method_name, accessor=accessor,
                    nativeFieldName=name, fieldType=result,
                    declaration=('void ' + method_name + '(' + result + ' Input)' if setter
                                 else result + ' ' + method_name + '() const'),
                    returnType='void' if setter else result,
                    parameterTypes=[result] if setter else [], parameterNames=['Input'] if setter else [],
                    const=not setter)
    method = symbol['kind'] == 'method' and not symbol.get('static')
    namespace = (symbol.get('namespace') or symbol['canonicalName'].rpartition('::')[0]
                 if symbol['kind'] == 'function' else symbol.get('owner', '') if not method else '')
    parameters = [emitter.script_type(p['type'], scope, runtime_types) for p in symbol['parameters']]
    # Match the static emitter, including parameter names (required for implicit UObject handles).
    parameter_names = [p.get('name') or 'Arg' + str(i) for i, p in enumerate(symbol['parameters'])]
    result = emitter.script_return_type(symbol, scope, runtime_types)
    declaration = result + ' ' + name + '(' + ', '.join(
        t + ' ' + n for t, n in zip(parameters, parameter_names)) + ')'
    if method and symbol.get('constMethod'):
        declaration += ' const'
    return dict(owner=symbol['owner'] if method else '', namespace=namespace,
                declaration=declaration, returnType=result, parameterTypes=parameters,
                name=name, parameterNames=parameter_names, const=bool(method and symbol.get('constMethod')))


def argument_parser():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("compile-commands", "tu-selector", "header", "header-root", "module",
                 "declaring-module", "engine-profile", "target", "platform", "config",
                 "engine-provenance", "ubt-provenance", "tool-version", "helper", "output"):
        parser.add_argument("--" + flag, required=True)
    parser.add_argument("--header-cache", help="Private content cache directory (default: user local cache)")
    parser.add_argument("--project-root")
    parser.add_argument("--failure-output")
    parser.add_argument("--reflected-types-only", action="store_true")
    parser.add_argument("--timeout", type=int, default=120)

    return parser


def main():
    collect_header(argument_parser().parse_args())


def _run_sampled(command, cwd, timeout, gate):
    process = subprocess.Popen(command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    deadline = time.monotonic() + timeout
    peak = 0
    try:
        gate.started(process)
        while True:
            peak = max(peak, _child_peak_rss(process))
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise subprocess.TimeoutExpired(command, timeout)
            try:
                stdout, stderr = process.communicate(timeout=min(0.25, remaining))
                peak = max(peak, _child_peak_rss(process))
                break
            except subprocess.TimeoutExpired:
                continue
    except BaseException:
        if process.poll() is None:
            process.kill()
            process.communicate()
        raise
    finally:
        gate.finished(process)
        gate.observe(peak)
    if process.returncode:
        raise subprocess.CalledProcessError(process.returncode, command, stdout, stderr)
    return stderr


def _write_compile_args(path, arguments, windows_helper):
    with open(path, 'wb') as stream:
        for item in arguments:
            encoded = _host_argument(item, windows_helper).encode('utf-8')
            if not encoded or b'\0' in encoded:
                raise ValueError('compile argument is empty or contains NUL')
            stream.write(encoded + b'\0')


def _probe_search_list(command_for, arguments, output_directory, cwd, timeout, windows_helper, gate):
    try:
        with tempfile.TemporaryDirectory(prefix='header-search-', dir=output_directory) as directory:
            root = pathlib.Path(directory)
            args_file = root / 'compile.args'
            _write_compile_args(args_file, [*arguments, '-v'], windows_helper)
            result = root / 'result.json'
            # Keep the complete command, including forced includes: their cost
            # remains, but the target header itself must not be parsed here.
            empty_header = root / 'probe.h'
            empty_header.write_bytes(b'')
            command = command_for(result, args_file, root / 'failure.json', empty_header, root)
            if gate:
                stderr = _run_sampled(command, cwd, timeout, gate)
            else:
                stderr = subprocess.run(command, check=True, cwd=cwd, timeout=timeout,
                                        capture_output=True, text=True).stderr
            if not result.is_file() or (root / 'failure.json').exists():
                return None
        search = header_cache.reported_search_list(stderr)
        # A quote section can depend on the main file directory; an empty
        # header elsewhere cannot witness the target's search order safely.
        if search and all(kind == 'angle' for kind, _ in search):
            roots = []
            for _, path in search:
                if windows_helper and os.name != 'nt':
                    # Do not mistake a PE-relative or UNC path for a WSL directory.
                    if not re.match(r'^[A-Za-z]:[/\\]', path):
                        return None
                    local = _windows_path_to_local(path)
                else:
                    local = pathlib.Path(cwd) / path
                if not local.is_dir():
                    return None
                roots.append(str(local))
            return search, roots
    except (OSError, ValueError, subprocess.SubprocessError):
        # A failed optional probe never publishes output or a failure receipt.
        pass
    return None


def public_consumer_arguments(arguments, directory, engine_root, project_root):
    """Drop parser-only include roots; refuse opaque PCH/module or forced input."""
    options = ('-isystem', '-iquote', '-idirafter', '-imsvc', '/imsvc', '-I')
    private = {'internal', 'private'}
    def restricted(path):
        return any(part.casefold() in private for part in path.parts)
    # UBT's generated definitions are required, but a forced C++ header is not
    # proof of a self-contained public consumer. Validate the file, not its name alone.
    def definitions_only(path):
        path = _path_for(path, directory)
        if not path.name.startswith('Definitions.') or path.suffix != '.h' or 'Intermediate' not in path.parts:
            return False
        try:
            text = re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(encoding='utf-8-sig'), flags=re.S)
        except (OSError, UnicodeError):
            return False
        return all(re.fullmatch(r'\s*(?:#\s*(?:define|undef|ifndef|ifdef|if|elif|else|endif)\b[^\\]*|#\s*pragma\s+once)?\s*', line)
                   for line in text.splitlines())

    result = []
    index = 0
    while index < len(arguments):
        arg = arguments[index]
        index += 1
        if arg in {'-D', '/D', '-U', '/U'}:
            result.extend((arg, arguments[index]))
            index += 1
            continue
        # UBT's clang-cl Editor action disables FP contraction. This switch
        # cannot change header search or inject input; other /clang: payloads
        # still fail closed rather than bypassing the include-root filtering.
        if arg != '/clang:-ffp-contract=off' and arg.startswith((
                '-include-pch', '/Yu', '/Yc', '-fmodules', '-fmodule-', '-ivfsoverlay', '/clang:', '-Wp,')):
            return None
        if arg.startswith(('-include', '/FI', '-imacros')):
            option = next(o for o in ('-include', '/FI', '-imacros') if arg.startswith(o))
            split = arg == option
            value = arguments[index] if split else arg[len(option):].lstrip('=')
            index += split
            if option == '-imacros' or not definitions_only(value):
                return None
            result.extend((arg, value) if split else (arg,))
            continue
        option = next((o for o in options if arg.startswith(o)), None)
        if option:
            split = arg == option
            value = arguments[index] if split else arg[len(option):]
            index += split
            path = _path_for(value, directory)
            # Public/Classes and Engine/Source include spellings remain available.
            # Remove every Internal/Private search root, including junction targets.
            if restricted(path) or restricted(path.resolve()):
                continue
        result.extend((arg, value) if option and split else (arg,))
    for key in ('INCLUDE', 'CPATH', 'CPLUS_INCLUDE_PATH', 'C_INCLUDE_PATH'):
        separator = ';' if os.name == 'nt' else os.pathsep
        for value in os.environ.get(key, '').split(separator):
            if not value:
                continue
            path = _path_for(value, directory).resolve()
            if restricted(path) or any(path.is_relative_to(root) for root in (engine_root, project_root) if root is not None):
                return None  # The engine/project search path must come from UBT.
    return result


def _collect_public_probe(document, root, include, arguments, command_for, args_file,
                          directory, cwd, timeout, windows_helper, digest, engine, project, gate):
    with tempfile.TemporaryDirectory(dir=directory) as temporary:
        result = pathlib.Path(temporary) / 'public-includes.json'
        _write_compile_args(args_file, arguments, windows_helper)
        command = command_for(result, args_file, result.with_suffix('.failure.json')) + ['--public-probe-include', include]
        try:
            if gate:
                _run_sampled(command, str(cwd), timeout, gate)
            else:
                subprocess.run(command, check=True, cwd=str(cwd), timeout=timeout, capture_output=True)
        except (OSError, subprocess.SubprocessError):
            return None
        with result.open(encoding='utf-8') as stream:
            probe = json.load(stream)
    # Check every full chain against the original target observation and hash
    # its actual files. Opaque/out-of-root intermediate parents cannot attest.
    observed = document['includedHeadersSha256']
    chains = {}
    for chain in probe['chains']:
        if (not isinstance(chain, list) or len(chain) < 2 or chain[0] != root
                or not all(isinstance(h, str) and h in observed for h in chain)
                or len(set(chain)) != len(chain)):
            continue
        if all(digest(project_selection.source_path(engine, project, h)) == observed[h] for h in chain):
            chains[chain[-1]] = chain
    if chains:
        document['publicIncludeChains'] = chains
    return [str(_windows_path_to_local(path)) for path in probe['cacheDependencies']]


def collect_header(args, session=None):
    digest = session.digest if session else digest_file
    load = session.command if session else _load_command
    cwd = pathlib.Path.cwd()
    database = _path_for(args.compile_commands, cwd)
    header = _path_for(args.header, cwd).resolve()
    header_root = _path_for(args.header_root, cwd).resolve()
    project_root = (_path_for(args.project_root, cwd).resolve() if getattr(args, 'project_root', None) else None)
    helper = _path_for(args.helper, cwd).resolve()
    if not header.is_file() or not helper.is_file():
        raise ValueError("header and helper must be files")
    arguments, command_record, compile_directory, digest_record = load(database, args.tu_selector)
    input_digest = digest(header)
    tool_digest = digest(helper)
    command_digest = hashlib.sha256(digest_record.encode("utf-8")).hexdigest()
    command_token = "ubt-command-v1-" + command_digest
    (expected_compile_arguments, expected_include_paths, expected_defines,
     expected_semantics) = _expected_semantic_evidence(arguments)
    output = _path_for(args.output, cwd)
    output.parent.mkdir(parents=True, exist_ok=True)
    failure_output = pathlib.Path(args.failure_output) if args.failure_output else output.with_suffix(".failure.json")
    failure_output.parent.mkdir(parents=True, exist_ok=True)
    failure_output.unlink(missing_ok=True)
    # Semantic probes live in the system temporary directory. Their quoted
    # CoreMinimal prefix must also retain an absent-file lookup receipt.
    proof_prefixes = {pathlib.Path(p) / 'CoreMinimal.h' for p in
        [tempfile.gettempdir()] + [os.environ[k] for k in ('TMP', 'TEMP', 'TMPDIR') if os.environ.get(k)]}
    windows_helper = _is_windows_executable(helper)
    gate = session.resource_gate if session else None

    def command_for(destination, args_file, failure, parse_header=header, parse_root=header_root):
        # Only arguments consumed by a PE helper use Windows path spelling.
        command = [str(helper), '--header', _host_path(parse_header, windows_helper),
                   '--header-root', _host_path(parse_root, windows_helper),
                   '--output', _host_path(destination, windows_helper), '--module', args.module,
                   '--declaring-module', args.declaring_module, '--engine-profile', args.engine_profile,
                   '--target', args.target, '--platform', args.platform, '--config', args.config,
                   '--engine-provenance', args.engine_provenance, '--ubt-provenance', args.ubt_provenance,
                   '--input-digest', input_digest, '--tool-version', args.tool_version, '--tool-sha256', tool_digest,
                   '--compile-command', command_token, '--compile-command-digest', command_digest, '--compile-match-count', '1',
                   '--compile-args-file', _host_path(args_file, windows_helper),
                   '--failure-output', _host_path(failure, windows_helper)]
        if getattr(args, 'reflected_types_only', False):
            command += ['--reflected-types-only']
        if project_root is not None:
            command += ['--project-root', _host_path(project_root, windows_helper)]
        return command

    cache_identity = dict(schema=1, header=str(header), headerSha256=input_digest,
        headerRoot=str(header_root), projectRoot=str(project_root), command=digest_record,
        engineVersion=digest(header_root / 'Engine/Build/Build.version')
            if (header_root / 'Engine/Build/Build.version').is_file() else None,
        # Emission-only changes must not cold-miss the C++ header parse cache.
        # Keep all other collector inputs in the identity, including future tools.
        helper=tool_digest, collector={p.name: digest(p) for pattern in ('*.py', 'main.cpp', 'CMakeLists.txt')
            for p in pathlib.Path(__file__).parent.glob(pattern) if p.name != 'generate_tests.py'},
        libraries={str(p): digest(p) for pattern in ('*.dll', '*.so*', '*.dylib')
                   for p in helper.parent.glob(pattern)},
        context={k: getattr(args, k, None) for k in ('module', 'declaring_module', 'engine_profile',
            'target', 'platform', 'config', 'engine_provenance', 'ubt_provenance', 'tool_version', 'reflected_types_only')},
        proofPrefixes={str(p): digest(p) if p.is_file() else None for p in proof_prefixes},
        environment={k: os.environ.get(k) for k in SEARCH_ENVIRONMENT})
    # Libclang inclusion traversal omits PCH dependencies; an unrelated
    # adjacent DLL also cannot certify the frontend of a PE helper.
    cache = None
    if (_cache_frontend_present(windows_helper, cache_identity['libraries'])
            and not any(a.startswith('-include-pch') for a in arguments)):
        search = None
        explicit = '/X' in arguments or '-nostdinc' in arguments
        if not explicit:
            def probe():
                return _probe_search_list(command_for, arguments, output.parent, str(compile_directory),
                                          args.timeout, windows_helper, gate)

            probe_identity = header_cache.token([str(helper), tool_digest, cache_identity['libraries'],
                command_digest, cache_identity['environment'], args.tool_version,
                getattr(args, 'reflected_types_only', False)])
            search = session.search_list(probe_identity, probe) if session else probe()
        if explicit or search:
            roots = header_cache.search_roots(arguments, header, compile_directory)
            if search:
                cache_identity['reportedSearch'], reported_roots = search
                roots.extend(reported_roots)
            cache = header_cache.HeaderCache(getattr(args, 'header_cache', None) or header_cache.default_root(),
                                             cache_identity, roots, session)
    cached = cache.load() if cache else None
    if session:
        session.record_cache(cache, cached)
    if cached is not None:
        fd, cached_temporary = tempfile.mkstemp(dir=output.parent, suffix='.tmp')
        try:
            with os.fdopen(fd, 'w', encoding='utf-8') as stream:
                json.dump(cached, stream, ensure_ascii=True, separators=(',', ':'))
                stream.write('\n')
            os.replace(cached_temporary, output)
        finally:
            pathlib.Path(cached_temporary).unlink(missing_ok=True)
        return
    fd, temporary = tempfile.mkstemp(prefix=output.name + ".", suffix=".tmp", dir=output.parent)
    os.close(fd)
    args_fd, args_temporary = tempfile.mkstemp(prefix=output.name + ".", suffix=".args", dir=output.parent)
    os.close(args_fd)
    try:
        _write_compile_args(args_temporary, arguments, windows_helper)
        command = command_for(temporary, args_temporary, failure_output)
        try:
            if gate:
                _run_sampled(command, str(compile_directory), args.timeout, gate)
            else:
                subprocess.run(command, check=True, cwd=str(compile_directory), timeout=args.timeout, capture_output=session is not None, text=True)
        except subprocess.CalledProcessError as error:
            # Preserve the native status across host exit-code truncation. Loader
            # errors are infrastructure failures; only execution crashes isolate.
            native_status = error.returncode & 0xffffffff
            if error.returncode in {-4, -6, -7, -8, -11} or native_status in {
                    0xc0000005, 0xc00000fd, 0xc0000409, 0x40000015}:
                failure_output.write_text(json.dumps(dict(schemaVersion=1,
                    helperStatus=error.returncode, helperCrash=True)) + "\n", encoding="utf-8")
            raise

        with open(temporary, encoding="utf-8") as stream:
            document = json.load(stream)
        cache_dependencies = document.pop("cacheDependencies", None)
        contract = document.get("contract")
        if not isinstance(contract, dict):
            raise ValueError("helper output has no contract")
        for key, expected in (("frontendVersion", "header-libclang-v1"), ("toolVersion", args.tool_version),
                              ("inputDigest", input_digest), ("toolSha256", tool_digest),
                              ("compileCommand", command_token),
                              ("compileCommandDigest", command_digest), ("compileCommandMatchCount", 1),
                              ("compileArgumentCount", len(arguments)),
                              ("headerPath", portable(os.path.relpath(header, project_root if project_root and header.is_relative_to(project_root) else header_root))),
                              ("targetModule", args.module), ("declaringModule", args.declaring_module),
                              ("engineProfile", args.engine_profile), ("target", args.target),
                              ("platform", args.platform), ("config", args.config),
                              ("engineProvenance", args.engine_provenance), ("ubtProvenance", args.ubt_provenance)):
            require(contract, key, expected)
        require(contract, "compileArguments", expected_compile_arguments)
        semantic_categories = contract.get("compileArgumentSemantics")
        if (not isinstance(semantic_categories, list) or not semantic_categories
                or any(not isinstance(item, str) or not item for item in semantic_categories)):
            raise ValueError("helper contract compileArgumentSemantics must be a non-empty string array")
        require(contract, "compileArgumentSemantics", expected_semantics)
        require(contract, "includePaths", expected_include_paths)
        require(contract, "defines", expected_defines)
        require(contract, "includePathCount", len(expected_include_paths))
        require(contract, "defineCount", len(expected_defines))
        require(contract, "compileArgumentCount", len(expected_compile_arguments))
        if not isinstance(document.get("symbols"), list):
            raise ValueError("helper output has no symbols array")
        if 'includedHeaders' in document:
            included = document['includedHeaders']
            if not isinstance(included, list) or any(not isinstance(h, str) or not h
                    or absolute_text(h) or '..' in pathlib.PurePosixPath(h).parts or '\\' in h for h in included):
                raise ValueError('invalid collector included header paths')
            document['includedHeadersSha256'] = {h: digest(project_selection.source_path(header_root, project_root, h)) for h in included}
        if 'publicIncludeChains' in document:
            raise ValueError('public include evidence must come from the separate consumer probe')
        restricted = [h for h in document.get('includedHeaders', []) if h != contract['headerPath']
                      and {'private', 'internal'}.intersection(p.casefold() for p in pathlib.PurePosixPath(h).parts)]
        root = contract['headerPath']
        root_parts = pathlib.PurePosixPath(root).parts
        marker = next((part for part in ('Public', 'Classes') if part in root_parts), None)
        # This is additive: probe only the Engine public roots affected by the
        # restricted includes. Older helpers/IR still take the original route.
        if restricted and root_parts[:2] == ('Engine', 'Source') and marker and not (
                {'private', 'internal'}.intersection(part.casefold() for part in root_parts)):
            def public_arguments():
                try:
                    return public_consumer_arguments(arguments, compile_directory, header_root, project_root)
                except (OSError, RuntimeError):
                    return None

            context = ('public-consumer', command_digest, header_root, project_root)
            safe = session.search_list(context, public_arguments) if session else public_arguments()
            if safe is not None:
                probe_deps = _collect_public_probe(document, root, '/'.join(root_parts[root_parts.index(marker) + 1:]),
                    safe, command_for, args_temporary, output.parent, compile_directory, args.timeout,
                    windows_helper, digest, header_root, project_root, gate)
                if probe_deps is not None:
                    cache_dependencies = [*cache_dependencies, *probe_deps] if cache_dependencies else None
                else:
                    # A failed probe has no negative-cache credit; its missing
                    # input might become reachable without changing this IR.
                    cache_dependencies = None
        _validate_inheritance_edges(document, contract)
        _validate_type_facets(document, contract)
        if contract.get("digestVerification") != "external-required":
            raise ValueError("helper did not declare external-required verification")
        document = redact(document)
        document["contract"]["digestVerification"] = "launcher-verified-v1"
        document["contract"]["inputDigest"] = input_digest
        document["contract"]["toolSha256"] = tool_digest
        document["contract"]["compileCommandDigest"] = command_digest
        document["contract"]["compileCommand"] = command_token
        with open(temporary, "w", encoding="utf-8") as stream:
            json.dump(document, stream, ensure_ascii=True, separators=(",", ":"))
            stream.write("\n")
        os.replace(temporary, output)
        if cache and cache_dependencies:
            try:
                cache.store(document, [str(_windows_path_to_local(p)) for p in cache_dependencies] + [str(header)])
            except OSError:
                # Unreadable or cyclic search trees cannot certify a cache
                # entry. The already validated IR is still usable.
                pass
    finally:
        try:
            os.unlink(temporary)
        except FileNotFoundError:
            pass
        try:
            os.unlink(args_temporary)
        except FileNotFoundError:
            pass


if __name__ == "__main__":
    try:
        main()
    except subprocess.TimeoutExpired:
        print("header collector launcher: header-parse-timeout", file=__import__("sys").stderr)
        raise SystemExit(124)
    except subprocess.CalledProcessError as error:
        print("header collector launcher: helper exited with status %d" % error.returncode, file=__import__("sys").stderr)
        raise SystemExit(error.returncode)
    except (OSError, ValueError, json.JSONDecodeError, subprocess.CalledProcessError) as error:
        print("header collector launcher: %s" % error, file=__import__("sys").stderr)
        raise SystemExit(1)
