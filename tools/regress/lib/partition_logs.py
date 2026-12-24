#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Validate partial host runs against an ordered inventory. Never issue a release verdict."""
import argparse
import importlib.util
import json
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("regress_verdict", HERE / "regress_verdict.py")
standard = importlib.util.module_from_spec(spec)
spec.loader.exec_module(standard)


def require(test, reason):
    if not test:
        raise ValueError(reason)


def unique(pairs):
    obj = dict(pairs)
    require(len(obj) == len(pairs), "duplicate JSON key")
    return obj


def load(path):
    return json.loads(path.read_text(), object_pairs_hook=unique)


def partition(inventory, split_cache=False):
    require(isinstance(inventory, dict), "inventory must map groups to stages")
    for group, stages in inventory.items():
        require(isinstance(stages, dict), f"expected a stage map for {group}")
    special = {"kodi-host": ("audio", "mode48"), "boot": ("wake", "flash")}
    if split_cache:
        require("kodi-host" in inventory, "cache split requires kodi-host")
        special["kodi-host"] += ("cache",)
    sealed = ("sealinit", "sbrenew", "sbroll")
    if "boot" in inventory:
        require(tuple(s for s in inventory["boot"] if s in sealed) == sealed, "invalid boot stage list")
    tasks = {}
    all_ids = set()
    for group, stages in inventory.items():
        require(re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]*", group) and stages, "bad group")
        for name, ids in stages.items():
            require(re.fullmatch(r"[a-zA-Z0-9_+-]+", name) and isinstance(ids, list) and ids, "bad stage")
            for item in ids:
                require(isinstance(item, str) and item.startswith(group + "/") and item not in all_ids,
                        f"invalid or repeated case {item}")
                all_ids.add(item)
            task = group
            if group == "boot" and name in sealed:
                task += ".seal"
            elif group in special:
                task += "." + (name if name in special[group] else "core")
            tasks.setdefault(task, {})[name] = ids
    require(tasks, "empty batch")
    for group, names in special.items():
        if group in inventory:
            require(all(group+"."+part in tasks for part in ("core", *names)), "incomplete split for " + group)
    return tasks


def parse(text, task, stages, source, runner=None):
    """Retain every line, including failure details. Timing lines delimit whole stages."""
    group, _, part = task.partition(".")
    lines = text.splitlines(keepends=True)
    require(lines and text.endswith("\n"), f"empty or truncated log for {task}")
    name = runner or f"run-{group}.sh"
    mode = "part-" + part if part else "all"
    le, kodi = source
    require(all(re.fullmatch(r"[0-9a-f]{40}", sha) for sha in source), "invalid revisions")
    prefix = re.escape(f"{name} {mode}, ")
    suffix = re.escape(f"; LibreELEC {le} {le}; Kodi {kodi} {kodi}\n")
    require(re.fullmatch(prefix + r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ" + suffix, lines[0]),
            f"wrong runner or revisions for {task}")
    result = {}
    pos = 1
    for stage, ids in stages.items():
        first = pos
        require(pos < len(lines) and lines[pos] == f"REGRESS-STAGE {stage} START\n", f"missing {task}/{stage}")
        pos += 1
        found = []
        while pos < len(lines) and lines[pos] != f"REGRESS-STAGE {stage} END\n":
            line = lines[pos].removesuffix("\n")
            require(not line.startswith(("REGRESS-STAGE", "REGRESS-VERDICT", "REGRESS-DONE")),
                    f"unexpected marker in {stage}")
            if line.startswith("REGRESS-ITEM"):
                match = standard.ITEM.fullmatch(line)
                require(match, f"malformed case in {stage}")
                found.append(match[1])
            pos += 1
        require(found == ids, f"case inventory or order changed in {task}/{stage}")
        pos += 1
        require(pos < len(lines) and re.fullmatch(r"stage " + re.escape(stage) + r": \d+ s\n", lines[pos]),
                f"incomplete stage {task}/{stage}")
        pos += 1
        result[stage] = "".join(lines[first:pos])
    require(pos == len(lines), f"extra lines after {task}")
    return result


def assess(text, stages):
    ok, notes = standard.verdict(text.splitlines(), list(stages))
    return ok, "\n".join(notes) + "\n"


def merge(inventory, parts, split_cache=False):
    expected = partition(inventory, split_cache)
    require(set(expected) == set(parts), "task inventory changed")
    blocks = {g: {} for g in inventory}
    for task, part in parts.items():
        group = task.split(".")[0]
        require(list(part) == list(expected[task]), "stages missing or out of order")
        require(not blocks[group].keys() & part.keys(), "overlapping stages")
        blocks[group].update(part)
    return {group: "".join(blocks[group][s] for s in stages) for group, stages in inventory.items()}


def accounting(root, jobs=None):
    require((root / "status").read_text() == "0\n", f"worker exit: {root.name}")
    peak = int((root / "memory.peak").read_text())
    require(0 < peak <= 6 * 1024**3, f"invalid peak memory for {root.name}")
    if jobs is not None:
        quota, period = map(int, (root / "cpu.max").read_text().split())
        require(period > 0 and quota == jobs * period, f"wrong CPU quota for {root.name}")
        high = 5888 if root.name in ("fel", "dvbridge-render") else 5120
        for file, limit in (("memory.high", high * 1024**2), ("memory.max", 6 * 1024**3),
                            ("memory.swap.max", 0)):
            require(int((root / file).read_text()) == limit, f"wrong {file} for {root.name}")
    require(int((root / "memory.swap.peak").read_text()) == 0, "worker swapped")
    for file, keys in (("memory.events", ("oom", "oom_kill", "max")), ("cpu.stat", ("usage_usec",))):
        data = unique([line.split() for line in (root / file).read_text().splitlines()])
        for key in keys:
            require((int(data[key]) > 0) if key == "usage_usec" else (int(data[key]) == 0),
                    f"unexpected {key} in {root.name}")


def read_worker(root, task, stages, source, sample=False):
    group = task.split(".")[0]
    logs = root / group / "logs"
    text = (logs / "run.log").read_text()
    runner = "sample.sh" if sample and group == "kodi-host" else None
    chunk = parse(text, task, stages, source, runner)
    ok, verdict = assess(text, stages)
    require(ok and verdict == (logs / "verdict.txt").read_text(), f"mismatched or failed verdict: {task}")
    return chunk


def collect(folder, inventory, source, sample=False, split_cache=False):
    tasks = partition(inventory, split_cache)
    dirs = {p.name for p in folder.iterdir() if p.is_dir()}
    require(dirs == set(tasks), "missing or unexpected work directory")
    chunks = {}
    scopes = set()
    for task, stages in tasks.items():
        root = folder / task
        require(not root.is_symlink(), "worker directory is a link")
        accounting(root)
        scope = (root / "cgroup").read_text().strip()
        require(scope and scope not in scopes, "missing or reused cgroup")
        scopes.add(scope)
        chunks[task] = read_worker(root, task, stages, source, sample)
    merged = merge(inventory, chunks, split_cache)
    for group, text in merged.items():
        ok, verdict = assess(text, inventory[group])
        require(ok, verdict)
    return merged


def report(folder, inventory, source, sample=False, split_cache=False):
    merged = collect(folder, inventory, source, sample=sample, split_cache=split_cache)
    combined = folder.with_name(folder.name + "-checked")
    combined.mkdir(mode=0o700)
    index = {}
    for group, text in merged.items():
        stages = inventory[group]
        count = sum(map(len, stages.values()))
        index[group] = dict(stages=len(stages), cases=count)
        (combined / (group + ".log")).write_text(text)
        print(group, len(stages), "stages,", count, "cases")
    (combined / "coverage.json").write_text(json.dumps(dict(source=source, sample=sample, groups=index), indent=2) + "\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("commits", nargs=2)
    parser.add_argument("--split-cache", action="store_true")
    args = parser.parse_args()
    report(args.directory, load(args.inventory), args.commits, split_cache=args.split_cache)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError, AttributeError) as exc:
        sys.exit(f"Incomplete batch: {exc}")
