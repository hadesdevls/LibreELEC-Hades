#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Schedule independent host test groups. Print the queue by default, prepare a plan or run it on request."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shlex
import stat
import subprocess
import sys
from threading import Event, Lock
import time

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("partition_logs", HERE / "lib/partition_logs.py")
logs = importlib.util.module_from_spec(spec)
spec.loader.exec_module(logs)
require = logs.require
_progress_lock = Lock()


def progress(*fields):
    # Worker threads can otherwise interleave even the words of a single line.
    with _progress_lock:
        print(time.strftime("%FT%TZ", time.gmtime()), *fields, flush=True)


def project(order, costs, lanes):
    """Predict only the effect of order with all past costs held fixed."""
    finish = [0] * lanes
    for task in order:
        lane = min(range(lanes), key=finish.__getitem__)
        finish[lane] += costs[task]
    return finish


def order_queue(costs, lanes):
    # Launch the heaviest tasks first. A few later swaps avoid leaving two
    # long tasks on one lane. Never wait for a particular lane to be free.
    require(1 <= lanes <= 4, "invalid lane count")
    order = sorted(costs, key=lambda key: (-costs[key], key))
    score = max(project(order, costs, lanes))
    for _ in range(len(order)):
        best = order
        for i in range(lanes, len(order)):
            for j in range(i + 1, len(order)):
                candidate = order.copy()
                candidate[i], candidate[j] = candidate[j], candidate[i]
                estimate = max(project(candidate, costs, lanes))
                if estimate < score:
                    best, score = candidate, estimate
        if best is order:
            break
        order = best
    return order


def inventory_digest(inventory):
    # Preserve stage and case order. Formatting the JSON differently is harmless.
    data = json.dumps(inventory, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    return hashlib.sha256(data).hexdigest()


def prepare(inventory, catalogue, source, costs, workers, split_cache=False):
    tasks = logs.partition(inventory, split_cache)
    require(set(inventory) == catalogue, "prepare needs the full group catalogue")
    require(isinstance(costs, dict) and tasks.keys() == costs.keys(), "expected seconds for each task")
    require(all(type(t) is int and t > 0 for t in costs.values()), "expected positive whole seconds")
    require(1 <= workers <= 4, "invalid lane count")
    # Keep ties stable across cost files and make the projection with the same order as dispatch.
    seconds = {task: costs[task] for task in tasks}
    lanes = [[] for _ in range(workers)]
    finish = [0] * workers
    for task in order_queue(seconds, workers):
        lane = min(range(workers), key=finish.__getitem__)
        finish[lane] += seconds[task]
        lanes[lane].append({"task": task, "count": sum(map(len, tasks[task].values())),
                            "historical_s": seconds[task]})
    result = {"source": source, "inventory_sha256": inventory_digest(inventory), "outside": [], "lanes": lanes}
    if split_cache:
        result["split_cache"] = True
    return result


def queue(plan, inventory, catalogue, workers=4):
    if "inventory_sha256" in plan:
        require(plan["inventory_sha256"] == inventory_digest(inventory), "inventory changed since preparation")
    split_cache = plan.get("split_cache", False)
    require(type(split_cache) is bool, "invalid split flag")
    require(not split_cache or "inventory_sha256" in plan, "cache split needs a prepared inventory")
    tasks = logs.partition(inventory, split_cache)
    require(set(inventory) <= catalogue, "unknown group")
    require(sorted(catalogue-set(inventory)) == sorted(plan["outside"]), "unexplained missing groups")
    times = {}
    for lane in plan["lanes"]:
        for row in lane:
            task = row["task"]
            if task in ("kodi-host", "boot"):
                task += ".core"
            require(task in tasks and task not in times, "unknown or repeated task")
            require(sum(map(len, tasks[task].values())) == row["count"], "changed task size")
            seconds = row["historical_s"]
            require(type(seconds) is int and seconds > 0, "invalid duration")
            times[task] = seconds
    require(times.keys() == tasks.keys(), "missing task")
    require(len(plan["source"]) == 2 and all(re.fullmatch(r"[a-f0-9]{40}", v) for v in plan["source"]),
            "two full commit IDs required")
    for group, stages in inventory.items():
        check_stages(group, stages)
    return order_queue(times, workers)


def runner_path(group):
    matches = list(HERE.glob(f"*/run-{group}.sh"))
    require(len(matches) == 1, "missing or ambiguous runner: " + group)
    script = matches[0]
    require(not script.is_symlink() and script.resolve().parent.parent == HERE, "unexpected runner path")
    return script


def check_stages(group, expected):
    """Check the runner's declarations as data, without starting a shell."""
    script = runner_path(group)
    init, entries, stages, functions = [], [], [], []
    for line in script.read_text().splitlines():
        # Runners declare their list inline or append literal names to STAGES.
        # Reject new forms explicitly instead of guessing which tests would run.
        if line.startswith("stage_"):
            match = re.match(r"^stage_([A-Za-z0-9_+-]+)\s*\(\s*\)", line)
            if match:
                functions.append(match[1])
        if not re.match(r"^(?:rg_init\s|rg_(?:parts_)?main\s|STAGES=)", line):
            continue
        words = shlex.split(line, comments=True)
        if words[0] == "rg_init":
            init.append(words[1:])
        elif words[0].startswith("STAGES="):
            names = words[0].removeprefix("STAGES=").split()
            require(len(words) == 1 and names and not entries, f"invalid STAGES in {script.name}")
            if stages:
                require(names.pop(0) == "$STAGES" and names, f"expected STAGES append in {script.name}")
            stages.extend(names)
        else:
            parts = {"boot": ["wake", "flash"], "kodi-host": ["audio", "mode48"]}.get(group)
            prefix = ["rg_parts_main", *parts] if parts else ["rg_main"]
            require(words[:-2] == prefix and words[-1] == "$@", f"unexpected runner arguments in {script.name}")
            names = stages if words[-2] == "$STAGES" else words[-2].split()
            entries.append(names)
    require(init == [[group]] and len(entries) == 1, f"unexpected runner declaration in {script.name}")
    require(entries[0] == list(expected), f"stage inventory or order changed in {group}")
    require(sorted(functions) == sorted(expected), f"missing, extra or duplicate stage function in {group}")


def command(task, split_cache=False):
    group, _, part = task.partition(".")
    script = runner_path(group)
    require(task != "kodi-host.cache" or split_cache, "no cache worker in this plan")
    if task == "kodi-host.core" and split_cache:
        return [str(script), "part", "core", "--separate-cache"]
    return [str(script)] + (["part", part] if part else ["all"])


def limits(slots, jobs, available, cores):
    require(1 <= slots <= 4 and 1 <= jobs <= 8, "invalid parallelism")
    require(slots*jobs <= cores, "insufficient logical CPUs")
    require(available >= (slots * 6 + 3) * 1024**2, "insufficient available memory")


def launch(root, task, args, jobs):
    folder = root / task
    folder.mkdir(mode=0o700)
    env = os.environ.copy()
    env.update(REGRESS_WORK=str(folder), REGRESS_JOBS=str(jobs), REGRESS_DIAG_JOBS=str(jobs))
    if task in ("boot.wake", "boot.flash"):
        env.update(REGRESS_BOOT_JOBS=str(jobs), REGRESS_BOOT_LOGS=str(folder/"mutations"))
    # Concurrent FEL frames and software GPU buffers can keep more than 5 GiB resident.
    # Leave a reclaim margin below the same hard ceiling for these two workers.
    high = "5888M" if task in ("fel", "dvbridge-render") else "5G"
    progress("start", task)
    start = time.monotonic()
    with (folder / "out").open("xb") as f:
        result = subprocess.run(
            ["systemd-run", "--user", "--scope", "-q", "-p", f"MemoryHigh={high}",
             "-p", "MemoryMax=6G", "-p", "MemorySwapMax=0",
             "-p", f"CPUQuota={jobs * 100}%", "nice", "-n", "19", "bash", str(HERE/"lib/part_meter.sh"), *args],
            env=env, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT, check=False)
    seconds = time.monotonic() - start
    (folder/"time").write_text(f"wall={seconds:.3f} exit={result.returncode}\n")
    (folder/"status").write_text(str(result.returncode)+"\n")
    progress("done", task, result.returncode, round(seconds, 2))
    logs.accounting(folder, jobs)


class CapacityGate:
    """Admit new workers only while the selected run has a live capacity observer."""

    def __init__(self, path, root):
        self.path = path.absolute()
        self.work = str(root)
        self.boot = Path("/proc/sys/kernel/random/boot_id").read_text().strip()
        self.pid = self.epoch = None
        self.admitted = 0
        self.failed = False
        self.lock = Lock()

    def read(self):
        require(self.path.resolve(strict=True) == self.path, "unexpected capacity file path")
        fd = os.open(self.path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as stream:
            st = os.fstat(fd)
            require(stat.S_ISREG(st.st_mode) and st.st_uid == os.getuid() and
                    stat.S_IMODE(st.st_mode) == 0o600 and 0 < st.st_size <= 1024, "unsafe capacity file")
            data = json.loads(stream.read(1025), object_pairs_hook=logs.unique)
        require(isinstance(data, dict) and data["work"] == self.work and data["boot"] == self.boot,
                "wrong capacity session")
        pid, stamp, ttl = data["pid"], data["stamp"], data["ttl"]
        require(type(pid) is int and 1 < pid <= 4194304 and (self.pid is None or self.pid == pid)
                and Path(f"/proc/{pid}").stat().st_uid == os.getuid(), "capacity observer changed")
        now = time.clock_gettime(time.CLOCK_BOOTTIME)
        require(type(ttl) is int and 1 <= ttl <= 90 and type(stamp) in (int, float) and
                0 <= stamp <= now and now - stamp < ttl and (self.epoch is None or stamp >= self.epoch),
                "stale capacity data")
        require(data["state"] in ("ready", "hold"), "capacity observer stopped admission")
        self.pid = pid
        if self.epoch != stamp:
            self.epoch, self.admitted = stamp, 0
        return data["state"]

    def wait(self, reserve=True, timeout=180, stop=None):
        # Serialize admission, never the workers. Account for jobs launched since the last sample.
        with self.lock:
            require(not self.failed, "capacity check already failed")
            self.failed = True
            end = time.monotonic() + timeout
            waiting = False
            while True:
                if stop is not None and stop.is_set():
                    return
                state = self.read()
                if state == "ready" and (not reserve or available_kib() >= (3 + 6*(self.admitted + 1))*1024**2):
                    if reserve:
                        self.admitted += 1
                    if waiting:
                        progress("capacity available")
                    self.failed = False
                    return
                if not waiting:
                    progress("waiting for capacity")
                    waiting = True
                require(time.monotonic() < end, "capacity hold timed out")
                if stop is None:
                    time.sleep(1)
                else:
                    stop.wait(1)


def available_kib():
    return next(int(v.split()[1]) for v in Path("/proc/meminfo").read_text().splitlines()
                if v.startswith("MemAvailable:"))


def dispatch(root, cmds, slots, jobs, capacity_file=None, verify=None):
    limits(slots, jobs, available_kib(), len(os.sched_getaffinity(0)))
    require(not root.exists() and not root.with_name(root.name+"-checked").exists(), "use a new directory")
    gate = CapacityGate(capacity_file, root) if capacity_file is not None else None
    if gate:
        gate.wait(reserve=False)

    # A thread claims only one task at a time. A failed worker closes admission
    # before returning to the pool, even if a peer is waiting for capacity.
    stop = Event()
    claim = Lock()
    pending = iter(cmds.items())

    def worker():
        while True:
            with claim:
                if stop.is_set():
                    return
                item = next(pending, None)
                if item is None:
                    return
            task, args = item
            try:
                if gate:
                    gate.wait(stop=stop)
                if stop.is_set():
                    return
                launch(root, task, args, jobs)
                if verify is not None:
                    verify(task)
            except Exception as exc:
                stop.set()
                progress("failed", task, str(exc))
                raise

    root.mkdir(mode=0o700)
    with ThreadPoolExecutor(max_workers=slots) as pool:
        workers = [pool.submit(worker) for _ in range(min(slots, len(cmds)))]
        for result in as_completed(workers):
            result.result()
    if gate:
        gate.read()


def enable_reuse():
    # Each stage owns a fresh directory. Never reuse an executable or a verdict.
    for name in ("AUDIO_CCACHE", "AUDIO_PIPELINE", "MODE48_CCACHE", "JOBS_CCACHE", "FILE_CCACHE",
                 "DCE_CCACHE", "LINUX_SUBSET", "LINUX_PARALLEL", "NV_TREE"):
        os.environ["REGRESS_" + name] = "1"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("plan", type=Path)
    parser.add_argument("inventory", type=Path)
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--run", type=Path, metavar="NEW_DIRECTORY")
    action.add_argument("--prepare", nargs=3, metavar=("LE_SHA", "KODI_SHA", "SECONDS_JSON"),
                        help="write a new plan for all groups using a JSON map of task names to seconds")
    parser.add_argument("--split-cache", action="store_true",
                        help="prepare a separate worker for the Kodi file cache stage")
    parser.add_argument("--lanes", type=int, default=4)
    parser.add_argument("--capacity-file", type=Path, help="require fresh admission data for this run")
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--reuse-builds", action="store_true",
                        help="reuse identical compiler inputs within one stage and overlap independent work")
    opts = parser.parse_args()
    require(1 <= opts.jobs <= 8, "invalid job count")
    require(opts.capacity_file is None or opts.run is not None, "--capacity-file requires --run")
    require(not opts.split_cache or opts.prepare, "--split-cache is only for --prepare")
    inventory = logs.load(opts.inventory)
    catalogue = re.findall(r'^REGRESS_GROUPS=.*?"([^"]+)"', (HERE/"run-regress.sh").read_text(), re.M)
    require(len(catalogue) == 1, "runner catalogue missing")
    groups = catalogue[0].split()
    require(len(groups) == len(set(groups)), "duplicate group in runner catalogue")
    if opts.prepare:
        costs = logs.load(Path(opts.prepare[2]))
        plan = prepare(inventory, set(groups), opts.prepare[:2], costs, opts.lanes, opts.split_cache)
    else:
        plan = logs.load(opts.plan)
    order = queue(plan, inventory, set(groups), opts.lanes)
    split_cache = plan.get("split_cache", False)
    cmds = {task: command(task, split_cache) for task in order}
    if opts.prepare:
        with opts.plan.open("x", encoding="utf-8") as output:
            json.dump(plan, output, indent=2)
            output.write("\n")
    print("Outside this batch:", ", ".join(plan["outside"]) or "none")
    print("Initial queue:", " ".join(order))
    if opts.reuse_builds:
        print("Private build reuse within this run enabled")
    if opts.run is None:
        return
    for kind, revision in zip(("LE", "KODI"), plan["source"]):
        repo = os.environ["REGRESS_"+kind+"_GIT"]
        ref = os.environ["REGRESS_"+kind+"_REF"]
        require(ref == revision and subprocess.check_output(
            ["git", "-C", repo, "rev-parse", "--verify", ref+"^{commit}"], text=True).strip() == revision,
            "unverified checkout for " + kind)
    if opts.reuse_builds:
        enable_reuse()
    os.umask(0o077)
    root = opts.run.resolve()
    stages = logs.partition(inventory, split_cache)

    def verify(task):
        # Catch a bad inventory or verdict before starting more work. The
        # complete report still checks every file and the combined coverage.
        logs.read_worker(root / task, task, stages[task], plan["source"])

    dispatch(root, cmds, opts.lanes, opts.jobs, opts.capacity_file, verify)
    logs.report(root, inventory, plan["source"], split_cache=split_cache)
    print("Verified the selected batch only.")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError, AttributeError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Partitioned run failed: {exc}")
