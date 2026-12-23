#!/usr/bin/env python3
"""Pins the newest stable Chromium that ungoogled-chromium has patches for."""

import json
import re
import subprocess
import urllib.request
from pathlib import Path

PIN = Path(__file__).resolve().parent.parent / "upstream.json"
STABLE = (
    "https://versionhistory.googleapis.com/v1/chrome/platforms/linux/channels/stable/versions"
    "?pageSize=1&orderBy=version%20desc"
)
CHROMIUM = "https://chromium.googlesource.com/chromium/src.git"
UNGOOGLED = "https://github.com/ungoogled-software/ungoogled-chromium.git"


def numbers(version):
    return tuple(int(part) for part in re.split(r"[.-]", version))


def tags(repository, *patterns):
    """The commits of tags by name."""
    command = ["git", "ls-remote", "--tags", repository, *patterns]
    listed = subprocess.run(command, check=True, stdout=subprocess.PIPE, text=True).stdout
    # An annotated tag is followed by the commit it is about.
    return {
        name.removeprefix("refs/tags/").removesuffix("^{}"): commit
        for commit, name in (line.split("\t") for line in listed.splitlines())
    }


def main():
    with urllib.request.urlopen(STABLE, timeout=60) as answer:
        stable = json.load(answer)["versions"][0]["version"]
    releases = {
        name: commit for name, commit in tags(UNGOOGLED).items()
        if re.fullmatch(r"\d+(\.\d+){3}-\d+", name) and numbers(name)[:4] <= numbers(stable)
    }
    ungoogled = max(releases, key=numbers)
    # The patches fit all versions of a branch, so security fixes need not wait until they are released anew.
    same_branch = numbers(stable)[:3] == numbers(ungoogled)[:3]
    chromium = stable if same_branch else ungoogled.rpartition("-")[0]
    pin = {
        "chromium": {"version": chromium, "commit": tags(CHROMIUM, chromium, f"{chromium}^{{}}")[chromium]},
        "ungoogled": {"version": ungoogled, "commit": releases[ungoogled]},
    }
    PIN.write_text(json.dumps(pin, indent=2) + "\n")


if __name__ == "__main__":
    main()
