#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise host test scheduling without starting a build."""
import importlib.util
from pathlib import Path
from tempfile import TemporaryDirectory
from threading import Event
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("partitions", Path(__file__).resolve().parents[1] / "run_partitions.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)
logs = runner.logs


class TestStageInventory(unittest.TestCase):
    def test_runner_declarations(self):
        with TemporaryDirectory() as directory:
            script = Path(directory) / "run-example.sh"
            with patch.object(runner, "runner_path", return_value=script):
                names = {"a": ["example/x"], "b": ["example/y"]}
                direct = ('rg_init example\nstage_a() { :; }\nstage_b() { :; }\n'
                          'rg_main "a b" "$@"\n')
                built = direct.replace('rg_main "a b"', 'STAGES="a"\nSTAGES="$STAGES b" # more\nrg_main "$STAGES"')
                for text in (direct, built):
                    script.write_text(text)
                    runner.check_stages("example", names)
                for text in (direct.replace("a b", "b a"), direct.replace("a b", "a"),
                             direct.replace("a b", "a b c"), direct.replace("stage_b()", "stage_a()"),
                             direct + "stage_c() { :; }\n", direct.replace("rg_init example", "rg_init other"),
                             direct.replace("rg_main", "rg_parts_main wake flash"), direct + direct,
                             built.replace("$STAGES b", "b"), built.replace("$STAGES b", "$STAGES $more")):
                    with self.subTest(text=text):
                        script.write_text(text)
                        with self.assertRaises(ValueError):
                            runner.check_stages("example", names)


class TestDispatch(unittest.TestCase):
    def setUp(self):
        work = TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.root = Path(work.name) / "batch"
        self.calls = []
        self.tasks = dict(first=[], second=[], third=[])
        for obj, key, value in ((runner, "available_kib", 32 * 1024**2),
                                (runner.os, "sched_getaffinity", {0, 1}),
                                (runner, "progress", None)):
            mock = patch.object(obj, key, return_value=value)
            mock.start()
            self.addCleanup(mock.stop)

    def run_workers(self, fn, slots=1, **kwargs):
        def launch(root, name, args, jobs):
            self.calls.append(name)
            fn(name)

        with patch.object(runner, "launch", launch):
            runner.dispatch(self.root, self.tasks, slots, 1, **kwargs)

    def test_first_failure_closes_admission(self):
        def fail(name):
            raise ValueError("worker exit")

        with self.assertRaisesRegex(ValueError, "worker exit"):
            self.run_workers(fail)
        self.assertEqual(self.calls, ["first"])

    def test_validate_before_launching_next_task(self):
        stages = {"open": ["first/one"]}
        revisions = ["a" * 40, "b" * 40]

        def incomplete(name):
            folder = self.root / name / name / "logs"
            folder.mkdir(parents=True)
            (folder / "run.log").write_text(
                f"run-first.sh all, 2026-01-01T00:00:00Z; LibreELEC {revisions[0]} {revisions[0]}; "
                f"Kodi {revisions[1]} {revisions[1]}\nREGRESS-STAGE open START\n")

        def check(name):
            logs.read_worker(self.root / name, name, stages, revisions)

        with self.assertRaisesRegex(ValueError, "case inventory"):
            self.run_workers(incomplete, verify=check)
        self.assertEqual(self.calls, ["first"])

    def test_active_workers_finish(self):
        started, failed, finished = Event(), Event(), Event()

        def progress(kind, *args):
            if kind == "failed":
                failed.set()

        def work(name):
            if name == "first":
                started.set()
                self.assertTrue(failed.wait(5))
                finished.set()
            else:
                self.assertTrue(started.wait(5))
                raise OSError("write error")

        with patch.object(runner, "progress", progress), self.assertRaisesRegex(OSError, "write error"):
            self.run_workers(work, 2)
        self.assertCountEqual(self.calls, ["first", "second"])
        self.assertTrue(finished.is_set())

    def test_waiting_worker_withdraws(self):
        waiting = Event()
        reads = iter(("ready", "ready", "hold"))

        def read(_gate):
            state = next(reads)
            if state == "hold":
                waiting.set()
            return state

        def work(name):
            self.assertTrue(waiting.wait(5))
            raise ValueError("worker exit")

        with patch.object(runner.CapacityGate, "read", read), self.assertRaisesRegex(ValueError, "worker exit"):
            self.run_workers(work, 2, capacity_file=self.root.parent / "capacity")
        self.assertEqual(len(self.calls), 1)

    def test_success_completes_every_task(self):
        checked = []
        self.run_workers(lambda _: None, slots=2, verify=checked.append)
        self.assertCountEqual(self.calls, self.tasks.keys())
        self.assertCountEqual(checked, self.tasks.keys())

    def test_accounting(self):
        self.root.mkdir()
        files = {"status": "0\n", "memory.peak": "1234", "memory.swap.peak": "0",
                 "memory.high": str(5 * 1024**3), "memory.max": str(6 * 1024**3),
                 "memory.swap.max": "0", "memory.events": "oom 0\noom_kill 0\nmax 0\n",
                 "cpu.stat": "usage_usec 1\n", "cpu.max": "200000 100000"}
        for name, value in files.items():
            (self.root / name).write_text(value)
        logs.accounting(self.root, 2)
        for name, bad in (("status", "1\n"), ("memory.peak", "0"), ("memory.peak", str(6 * 1024**3 + 1)),
                          ("memory.high", "1"), ("memory.max", "max"), ("memory.swap.max", "1"),
                          ("memory.swap.peak", "1"), ("memory.events", "oom 0\noom_kill 0\nmax 1\n"),
                          ("cpu.stat", "usage_usec 0"), ("cpu.max", "max 100000"),
                          ("cpu.max", "100000 100000"), ("cpu.max", "0 0")):
            with self.subTest(name=name, value=bad):
                (self.root / name).write_text(bad)
                with self.assertRaises(ValueError):
                    logs.accounting(self.root, 2)
                (self.root / name).write_text(files[name])


if __name__ == "__main__":
    unittest.main()
