# SPDX-License-Identifier: MPL-2.0
"""Serial and multi-process refresh output must have identical bytes."""
import pathlib
import contextlib
import ctypes
import gc
import io
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import weakref
from concurrent.futures import ThreadPoolExecutor
from types import SimpleNamespace
from unittest import mock

COLLECTOR = pathlib.Path(__file__).resolve().parents[2] / 'Tools/HeaderCollector'
sys.path.insert(0, str(COLLECTOR / 'tests'))
sys.path.insert(0, str(COLLECTOR))
import generate_tests as gt
import module_collect as mc
import test_module_applicability as emission_fixture
import test_plugin_entry as collection_fixture


class ParallelRefreshTests(unittest.TestCase):
    def test_emission_matches_serial_bytes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            report, args = emission_fixture.ProjectEnumTargetAvailabilityTests().emit_fixture(root)
            mc.write(args.report, report)
            outputs = []
            for jobs, available, expected in ((1, 1, 1), (4, 1, 1), (4, 10**15, 4)):
                args.jobs = jobs
                captured = io.StringIO()
                with mock.patch.object(mc.launcher, 'available_memory', return_value=available), \
                        contextlib.redirect_stdout(captured):
                    gt.emit_project(args)
                self.assertIn('Project emission workers: %d' % expected, captured.getvalue())
                if jobs > 1:
                    self.assertIn('Project emission sample worker peak RSS:', captured.getvalue())
                report_path = args.output_dir / 'binding-report.json'
                expected_report = root / 'expected-binding-report.json'
                mc.write(expected_report, mc.read(report_path))
                self.assertEqual(report_path.read_bytes(), expected_report.read_bytes())
                outputs.append({path.relative_to(args.output_dir).as_posix(): path.read_bytes()
                                for path in args.output_dir.rglob('*') if path.is_file()})
                shutil.rmtree(args.output_dir)
            self.assertTrue(any(path.endswith('.cpp') for path in outputs[0]))
            self.assertEqual(outputs[0], outputs[1])
            self.assertEqual(outputs[0], outputs[2])

    def test_enum_input_is_released_before_writing_binding_report(self):
        class TrackedReport(dict):
            pass
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            report, args = emission_fixture.ProjectEnumTargetAvailabilityTests().emit_fixture(root)
            mc.write(args.report, report)
            args.jobs = 1
            original_read, original_dump = mc.read, gt.json.dump
            references = []
            def read(path):
                value = original_read(path)
                if pathlib.Path(path) == args.enum_report:
                    value = TrackedReport(value)
                    references.append(weakref.ref(value))
                return value
            def dump(value, stream, *positional, **keyword):
                if str(getattr(stream, 'name', '')).endswith('binding-report.json'):
                    gc.collect()
                    self.assertEqual(len(references), 1)
                    self.assertIsNone(references[0](), 'enum input was retained while writing the large report')
                return original_dump(value, stream, *positional, **keyword)
            with mock.patch.object(mc, 'read', side_effect=read), mock.patch.object(gt.json, 'dump', side_effect=dump):
                gt.emit_project(args)

    def test_collection_matches_serial_bytes_across_multiple_shards(self):
        fixture = collection_fixture.PluginEntryTests('runTest')
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        public = fixture.plugin.parent / 'Source/Alpha/Public'
        for index in range(40):
            (public / ('Extra%02d.h' % index)).write_text('// fixture')
        fixture.inventory = mc.discover(fixture.root, fixture.plugin)
        mc.write(fixture.inventory_path, fixture.inventory)
        args = fixture.args(output_dir=fixture.root/'collected', compile_commands=fixture.root/'db.json',
            helper=fixture.root/'helper', engine_profile='fixture', tool_version='1', jobs=1,
            header_timeout=1, candidate_report=None)
        mc.write(args.compile_commands, [])

        def launch(command, **kwargs):
            header = pathlib.Path(command[command.index('--header') + 1]).relative_to(fixture.root).as_posix()
            output = pathlib.Path(command[command.index('--output') + 1])
            mc.write(output, {'contract': {}, 'symbols': [], 'inheritanceEdges': [
                {'declaringModule': 'Alpha', 'headerPath': header, 'base': 'FBase'}]})
            return subprocess.CompletedProcess(command, 0, '', '')

        with mock.patch.object(mc, 'command_for', return_value='consumer.cpp'), \
                mock.patch.object(mc.launcher.CollectionSession, 'run', side_effect=launch):
            results = []
            for jobs in (1, 4):
                args.jobs = jobs
                args.modules = None
                self.assertEqual(mc.collect(args), 0)
                results.append((args.output_dir/'module-ir.json').read_bytes())
        self.assertEqual(results[0], results[1])

    def test_two_collections_share_parser_limit(self):
        fixture = collection_fixture.PluginEntryTests('runTest')
        fixture.setUp()
        self.addCleanup(fixture.doCleanups)
        mc.write(fixture.inventory_path, fixture.inventory)
        common = dict(compile_commands=fixture.root/'db.json', helper=fixture.root/'helper',
            engine_profile='fixture', tool_version='1', jobs=4, header_timeout=1, candidate_report=None)
        mc.write(common['compile_commands'], [])
        class Slots:
            def __init__(self):
                self.semaphore = threading.BoundedSemaphore(2)
                self.local = threading.local()

            def __enter__(self):
                self.semaphore.acquire()
                self.local.held = getattr(self.local, 'held', 0) + 1

            def __exit__(self, *args):
                self.local.held -= 1
                self.semaphore.release()

        slots = Slots()
        lock = threading.Lock()
        active = peak = 0

        def launch(command, **kwargs):
            nonlocal active, peak
            with lock:
                active += 1
                peak = max(peak, active)
            time.sleep(0.02)
            output = pathlib.Path(command[command.index('--output') + 1])
            mc.write(output, {'contract': {}, 'symbols': [], 'inheritanceEdges': []})
            with lock:
                active -= 1
            return subprocess.CompletedProcess(command, 0, '', '')

        args = [fixture.args(output_dir=fixture.root/('lane' + str(i)), **common) for i in range(2)]
        for item in args:
            item.parse_slots = slots
            item.aggregate_jobs = 1
        aggregate = mc._aggregate_header_shard
        def aggregate_with_reservation(shard):
            self.assertGreater(getattr(slots.local, 'held', 0), 0)
            return aggregate(shard)
        with mock.patch.object(mc, 'command_for', return_value='consumer.cpp'), \
                mock.patch.object(mc.launcher.CollectionSession, 'run', side_effect=launch), \
                mock.patch.object(mc, '_aggregate_header_shard', side_effect=aggregate_with_reservation):
            with ThreadPoolExecutor(max_workers=2) as executor:
                self.assertEqual(list(executor.map(mc.collect, args)), [0, 0])
        self.assertEqual(peak, 2)
        self.assertEqual((args[0].output_dir/'module-ir.json').read_bytes(),
                         (args[1].output_dir/'module-ir.json').read_bytes())

    def test_parser_admission_uses_measured_memory_and_cpu(self):
        with mock.patch.object(mc.launcher, '_cpu_times', return_value=(0, 1)):
            gate = mc.launcher.ParserAdmission(4)
        admitted = threading.Event()
        def worker():
            with gate:
                admitted.set()
        with mock.patch.object(gate, '_cpu_usage', return_value=0.1), \
                mock.patch.object(mc.launcher, 'available_memory', return_value=500) as memory:
            with gate:
                thread = threading.Thread(target=worker)
                thread.start()
                self.assertFalse(admitted.wait(0.1), 'unmeasured workers must not fan out')
                gate.observe(250)
                self.assertFalse(admitted.wait(0.1), 'insufficient memory must defer admission')
                memory.return_value = 1000
                with gate.condition:
                    gate.condition.notify_all()
                self.assertTrue(admitted.wait(2), 'measured worker should permit available capacity')
            thread.join(2)
        admitted.clear()
        with mock.patch.object(gate, '_cpu_usage', return_value=0.9) as cpu, \
                mock.patch.object(mc.launcher, 'available_memory', return_value=1000):
            thread = threading.Thread(target=worker)
            thread.start()
            self.assertFalse(admitted.wait(0.1), 'CPU above 85% must defer admission')
            cpu.return_value = 0.1
            with gate.condition:
                gate.condition.notify_all()
            self.assertTrue(admitted.wait(2))
            thread.join(2)

    def test_native_worker_peak_is_measured(self):
        gate = mock.Mock()
        mc.launcher._run_sampled([sys.executable, '-c',
            'import time; x=bytearray(8*1024*1024); time.sleep(0.5)'], None, 5, gate)
        self.assertGreater(gate.observe.call_args.args[0], 0)
        with self.assertRaises(subprocess.TimeoutExpired):
            mc.launcher._run_sampled([sys.executable, '-c', 'import time; time.sleep(10)'], None, 0.2, gate)
        with self.assertRaises(subprocess.CalledProcessError) as failure:
            mc.launcher._run_sampled([sys.executable, '-c',
                'import sys; print("native failure", file=sys.stderr); sys.exit(7)'], None, 5, gate)
        self.assertEqual(failure.exception.returncode, 7)
        self.assertIn('native failure', failure.exception.stderr)

    def test_windows_peak_queries_share_pointer_type_across_threads(self):
        barrier = threading.Barrier(4)
        class GetMemoryInfo:
            def __call__(self, handle, pointer, size):
                barrier.wait(timeout=5)
                expected = self.argtypes[1]._type_
                if not isinstance(pointer._obj, expected):
                    raise ctypes.ArgumentError('concurrent memory counter type mismatch')
                pointer._obj.peak = 123456
                return 1
        class GetCurrentProcess:
            def __call__(self):
                return 1
        api = SimpleNamespace(psapi=SimpleNamespace(GetProcessMemoryInfo=GetMemoryInfo()),
                              kernel32=SimpleNamespace(GetCurrentProcess=GetCurrentProcess()))
        process = SimpleNamespace(_handle=1)
        with mock.patch.object(mc.launcher.os, 'name', 'nt'), \
                mock.patch.object(ctypes, 'windll', api, create=True):
            with ThreadPoolExecutor(max_workers=4) as executor:
                futures = [executor.submit(mc.launcher._child_peak_rss, process) for _ in range(3)]
                futures.append(executor.submit(gt._process_peak_rss))
                self.assertEqual([future.result(timeout=10) for future in futures], [123456] * 4)

    def test_parser_admission_can_exceed_two_workers(self):
        with mock.patch.object(mc.launcher, '_cpu_times', return_value=(0, 1)):
            gate = mc.launcher.ParserAdmission(4)
        gate.observe(100)
        active = 0
        lock = threading.Lock()
        ready = threading.Event()
        release = threading.Event()
        def worker():
            nonlocal active
            with gate:
                with lock:
                    active += 1
                    if active == 3:
                        ready.set()
                release.wait(5)
        with mock.patch.object(gate, '_cpu_usage', return_value=0.1), \
                mock.patch.object(mc.launcher, 'available_memory', return_value=2000):
            threads = [threading.Thread(target=worker) for _ in range(3)]
            for thread in threads:
                thread.start()
            try:
                self.assertTrue(ready.wait(3), 'available capacity should permit at least three parsers')
            finally:
                release.set()
                for thread in threads:
                    thread.join(3)

    def test_parser_live_count_excludes_finished_processes(self):
        with mock.patch.object(mc.launcher, '_cpu_times', return_value=(0, 1)):
            gate = mc.launcher.ParserAdmission(4)
        first = SimpleNamespace(pid=1, poll=mock.Mock(return_value=None))
        second = SimpleNamespace(pid=2, poll=mock.Mock(return_value=None))
        third = SimpleNamespace(pid=3, poll=mock.Mock(return_value=None))
        gate.started(first)
        gate.started(second)
        self.assertEqual(gate.peak_live, 2)
        first.poll.return_value = 0
        gate.started(third)
        self.assertEqual(gate.peak_live, 2)
        gate.finished(first)
        gate.finished(second)
        gate.finished(third)
        self.assertEqual(gate.processes, {})
