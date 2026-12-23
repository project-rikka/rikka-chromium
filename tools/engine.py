#!/usr/bin/env python3
"""Fetches, builds and packs the pinned Chromium, split over jobs that share compiler caches."""

import argparse
import json
import os
import re
import shutil
import signal
import subprocess
import sys
import time
import zlib
from pathlib import Path

import overlay

REPOSITORY = Path(__file__).resolve().parent.parent
WORK = Path("/home/runner/engine")
SOURCE = WORK / "src"
DEPOT_TOOLS = WORK / "depot_tools"
UNGOOGLED = WORK / "ungoogled-chromium"
CACHE = WORK / "ccache"
# What links compile, which the workflows keep together with what ccache holds.
LINK_CACHE = CACHE / "thinlto"
BUILD = "out/engine"
TARGET = "chrome"
SHARDED_OBJECTS = SOURCE / BUILD / "sharded_objects.txt"

PIN = json.loads((REPOSITORY / "upstream.json").read_text())
UNUSED = json.loads((REPOSITORY / "unused.json").read_text())

CHROMIUM = "https://chromium.googlesource.com/chromium/src.git"
DEPOT_TOOLS_REPOSITORY = "https://chromium.googlesource.com/chromium/tools/depot_tools.git"
UNGOOGLED_REPOSITORY = "https://github.com/ungoogled-software/ungoogled-chromium.git"

GCLIENT = f"""solutions = [
  {{
    "name": "src",
    "url": "{CHROMIUM}",
    "managed": False,
    "custom_deps": {({f"src/{path}": None for path in UNUSED["dependencies"]})!r},
    "custom_vars": {{
      "checkout_configuration": "small",
      "checkout_pgo_profiles": True,
    }},
  }},
]
target_os = ["linux"]
target_cpu = ["x64"]
target_os_only = True
target_cpu_only = True
"""

STOP_GRACE_SECONDS = 120
TARGETS_PER_COMMAND = 8000


def run(*command, cwd=SOURCE, **options):
    print("+", *command, flush=True)
    environment = os.environ | {
        "PATH": f"{DEPOT_TOOLS}:{os.environ['PATH']}",
        "DEPOT_TOOLS_UPDATE": "0",
        "DEPOT_TOOLS_METRICS": "0",
    }
    return subprocess.run([str(part) for part in command], cwd=cwd, env=environment, check=True, **options)


def clone_pinned(name, repository, folder):
    version, commit = PIN[name]["version"], PIN[name]["commit"]
    run("git", "clone", "--depth=1", f"--branch={version}", repository, folder, cwd=WORK)
    cloned = run("git", "rev-parse", "HEAD", cwd=folder, stdout=subprocess.PIPE, text=True).stdout.strip()
    if cloned != commit:
        sys.exit(f"tag {version} of {name} is at {cloned}, not the pinned {commit}")


def fetch(_):
    WORK.mkdir(parents=True, exist_ok=True)
    run("git", "clone", "--depth=1", DEPOT_TOOLS_REPOSITORY, DEPOT_TOOLS, cwd=WORK)
    run(DEPOT_TOOLS / "ensure_bootstrap", cwd=WORK)
    clone_pinned("chromium", CHROMIUM, SOURCE)
    (WORK / ".gclient").write_text(GCLIENT)
    run("gclient", "sync", "--no-history", "--shallow", "--nohooks", "--jobs=8", cwd=WORK)
    run("gclient", "runhooks", cwd=WORK)
    # gclient leaves out only Git dependencies by name; packages and Chromium's own folders go afterwards.
    for path in UNUSED["dependencies"] + UNUSED["folders"]:
        unused = SOURCE / path
        if unused.is_symlink():
            unused.unlink()
        elif unused.exists():
            shutil.rmtree(unused)


def ungoogled():
    return overlay.Ungoogled(UNGOOGLED, REPOSITORY / "ungoogled.toml")


def configure(_):
    """Puts what Rikka changes over Chromium, in place of what an earlier call put there."""
    clone_pinned("ungoogled", UNGOOGLED_REPOSITORY, UNGOOGLED)
    overlay.lay(REPOSITORY, ungoogled(), SOURCE)
    build = SOURCE / BUILD
    build.mkdir(parents=True, exist_ok=True)
    LINK_CACHE.mkdir(parents=True, exist_ok=True)
    link_cache = build / "thinlto-cache"
    if not link_cache.is_symlink():
        link_cache.symlink_to(LINK_CACHE)
    shutil.copy(REPOSITORY / "args.gn", build / "args.gn")
    run("buildtools/linux64/gn", "gen", BUILD, "--fail-on-unused-args")


def pack_source(options):
    # CIPD installs packages as links from src into .cipd; posix keeps the sub-second times builds compare.
    trees = [name for name in ("src", ".cipd") if (WORK / name).exists()]
    run(
        "tar", "--create", "--format=posix", "--exclude=.git",
        "--use-compress-program=zstd -T0 -3", "--file", options.archive, *trees, cwd=WORK,
    )


def unpack_source(options):
    LINK_CACHE.mkdir(parents=True, exist_ok=True)
    run("tar", "--extract", "--use-compress-program=zstd -T0", "--file", options.archive, cwd=WORK)


def batches(targets):
    """Splits targets so that each part fits a command line."""
    return [targets[start:start + TARGETS_PER_COMMAND] for start in range(0, len(targets), TARGETS_PER_COMMAND)]


def ninja_tool(*arguments):
    command = ["third_party/ninja/ninja", "-C", BUILD, "-t", *arguments]
    listed = subprocess.run(command, cwd=SOURCE, check=True, stdout=subprocess.PIPE, text=True).stdout
    return [line.strip() for line in listed.splitlines()]


def prepare(_):
    """Builds all that compiles need first, such as generated code and its tools, and lists the objects left over."""
    objects = [path for path in ninja_tool("inputs", TARGET) if path.endswith(".o")]
    if not objects:
        sys.exit(f"{TARGET} has no objects")
    needed = {path for batch in batches(objects) for path in ninja_tool("inputs", *batch)}
    rules = (line.rsplit(": ", 1) for line in ninja_tool("targets", "all"))
    built = {path for path, rule in rules if rule != "phony"}
    sharded = sorted(set(objects) - needed)
    print(f"{len(objects)} objects: {len(sharded)} sharded, {len(objects) - len(sharded)} shared", flush=True)
    SHARDED_OBJECTS.write_text("\n".join(sharded))
    if any([build(batch) for batch in batches(sorted(needed & built))]):
        sys.exit("failed to build what the compiles share")


def objects_of(shard, shards):
    """The objects of one shard; hashing paths keeps an object on the shard whose cache holds it."""
    objects = SHARDED_OBJECTS.read_text().splitlines()
    chosen = [path for path in objects if zlib.crc32(path.encode()) % shards == shard]
    print(f"shard {shard} of {shards}: {len(chosen)} of {len(objects)} objects", flush=True)
    return chosen


def build(targets, minutes=None):
    """Builds the targets and returns the exit status, or None when the given minutes ran out."""
    # -k 0 goes on past failures, so that one run shows them all.
    options = ["ninja", "-offline", "-k", "0", "-C", BUILD]
    command = ["third_party/siso/cipd/siso", *options, *targets]
    print("+ siso", *options, f"({len(targets)} targets)", flush=True)
    started = time.monotonic()
    process = subprocess.Popen(command, cwd=SOURCE)
    try:
        return process.wait(None if minutes is None else minutes * 60)
    except subprocess.TimeoutExpired:
        process.send_signal(signal.SIGINT)
        try:
            process.wait(STOP_GRACE_SECONDS)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait()
        print(f"stopped after {minutes} minutes", flush=True)
        return None
    finally:
        print(f"built for {(time.monotonic() - started) / 60:.1f} minutes", flush=True)
        subprocess.run(["ccache", "--show-stats", "--verbose"], check=False)


def compile_shard(options):
    status = build(objects_of(options.shard, options.shards), options.minutes)
    if status is None:
        print("::warning::the shard ran out of time; the link job compiles what is left")
    sys.exit(status)


def check(_):
    """Compiles Rikka's own files and the Chromium files that patches change, without linking anything."""
    patched = {
        Path(path).with_suffix("")
        for patch in overlay.patches(REPOSITORY, ungoogled()) for path in patch.paths() if path.endswith(".cc")
    }
    wanted = []
    for line in ninja_tool("targets", "all"):
        output = line.rsplit(": ", 1)[0]
        if match := re.fullmatch(r"obj/(.+)\.o", output):
            # An object lies in the folder of its source, or in one below it that its target is named after.
            path = Path(match[1])
            if path.parts[0] == "rikka" or path in patched or path.parent.parent / path.name in patched:
                wanted.append(output)
    sys.exit(build(wanted))


def link(_):
    sys.exit(build([TARGET]))


# What only the build and Chromium's own tests need beside the program.
UNSHIPPED = {"angledata", "gen", "pyproto", "libVkICD_mock_icd.so"}


def pack(options):
    listed = run(
        "buildtools/linux64/gn", "desc", BUILD, f"//chrome:{TARGET}", "runtime_deps",
        stdout=subprocess.PIPE, text=True,
    ).stdout.splitlines()
    root = SOURCE / BUILD
    tree = WORK / "package" / "rikka-chromium"
    for entry in sorted(set(listed)):
        origin = (root / entry).resolve()
        if not origin.is_relative_to(root) or not origin.exists():
            continue
        name = origin.relative_to(root)
        if name.parts[0] in UNSHIPPED:
            continue
        destination = tree / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        if origin.is_dir():
            shutil.copytree(origin, destination, dirs_exist_ok=True)
        else:
            shutil.copy2(origin, destination)
    run("cargo", "build", "--release", "--locked", cwd=REPOSITORY / "blocking")
    shutil.copy2(REPOSITORY / "blocking" / "target" / "release" / "librikka_blocking.so", tree)
    shutil.copytree(REPOSITORY / "rikka" / "protocol", tree / "protocol", ignore=shutil.ignore_patterns("BUILD.gn"))
    for path in sorted(tree.rglob("*")):
        if path.is_file() and path.open("rb").read(4) == b"\x7fELF":
            run("third_party/llvm-build/Release+Asserts/bin/llvm-strip", "--strip-unneeded", path)
            # The host's distribution brings these.
            run("third_party/llvm-build/Release+Asserts/bin/llvm-readelf", "--needed-libs", path)
    run(
        "tar", "--create", "--sort=name", "--owner=0", "--group=0", "--numeric-owner", "--mtime=@0",
        "--use-compress-program=zstd -T0 -19", "--file", options.archive, tree.name, cwd=tree.parent,
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(required=True)

    def command(name, action):
        added = commands.add_parser(name)
        added.set_defaults(action=action)
        return added

    command("fetch", fetch)
    command("configure", configure)
    command("prepare", prepare)
    command("pack-source", pack_source).add_argument("archive", type=Path)
    command("unpack-source", unpack_source).add_argument("archive", type=Path)
    shard = command("compile", compile_shard)
    shard.add_argument("--shard", type=int, required=True)
    shard.add_argument("--shards", type=int, required=True)
    shard.add_argument("--minutes", type=int, required=True)
    command("check", check)
    command("link", link)
    command("pack", pack).add_argument("archive", type=Path)

    options = parser.parse_args()
    options.action(options)


if __name__ == "__main__":
    main()
