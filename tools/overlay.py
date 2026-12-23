"""Puts ungoogled-chromium's and Rikka's changes and Rikka's own code over Chromium's source."""

import filecmp
import json
import os
import shutil
import subprocess
import sys
import tempfile
import tomllib
from pathlib import Path
from typing import NamedTuple


class Patch(NamedTuple):
    file: Path
    untouched: tuple[str, ...] = ()

    def git_apply(self, *options, cwd):
        excluded = [f"--exclude={path}" for path in self.untouched]
        command = ["git", "apply", *options, *excluded, str(self.file)]
        # In a folder of a repository, git would skip what a patch changes outside of it.
        environment = os.environ | {"GIT_CEILING_DIRECTORIES": str(cwd.parent)}
        return subprocess.run(
            command, cwd=cwd, env=environment, check=True, stdout=subprocess.PIPE, text=True).stdout

    def paths(self):
        listed = self.git_apply("--numstat", "-z", cwd=self.file.parent)
        return [entry.split("\t", 2)[2] for entry in listed.split("\0") if entry]


class Ungoogled:
    """A checkout of ungoogled-chromium, and what ungoogled.toml takes from it."""

    def __init__(self, checkout, choice):
        self.checkout = checkout
        self.choice = tomllib.loads(choice.read_text())
        self.series = self.lines("patches/series")
        self.substituted = self.lines("domain_substitution.list")
        self.refuse_unknown([*self.choice["left_out"], *self.choice["extra"], *self.choice["untouched"]], self.series)
        self.refuse_unknown(self.choice["kept_domains"], self.substituted)

    def lines(self, name):
        return [line for line in (self.checkout / name).read_text().splitlines() if line.strip()]

    @staticmethod
    def refuse_unknown(names, known):
        if unknown := sorted(set(names) - set(known)):
            sys.exit(f"ungoogled.toml names what ungoogled-chromium no longer has: {', '.join(unknown)}")

    def patches(self):
        for name in self.series:
            taken = name in self.choice["extra"] if name.startswith("extra/") else name not in self.choice["left_out"]
            if taken:
                patch = Patch(self.checkout / "patches" / name, tuple(self.choice["untouched"].get(name, ())))
                self.refuse_unknown(patch.untouched, Patch(patch.file).paths())
                yield patch

    def substitutions(self):
        return [path for path in self.substituted if path not in self.choice["kept_domains"]]

    def substitute_domains(self, tree, paths):
        with tempfile.NamedTemporaryFile("w", suffix=".list") as files:
            files.write("\n".join(paths))
            files.flush()
            tool = [sys.executable, self.checkout / "utils" / "domain_substitution.py", "apply"]
            lists = ["--regex", self.checkout / "domain_regex.list", "--files", files.name]
            subprocess.run([*tool, *lists, tree], check=True)


class Overlay:
    """The files of a source tree that differ from Chromium's, which are kept beside them."""

    def __init__(self, source):
        self.source = source
        self.originals = source / "rikka_originals"
        self.record = source / "rikka_overlay.json"
        self.changed = set(json.loads(self.record.read_text())) if self.record.exists() else set()

    def original(self, path):
        return (self.originals if path in self.changed else self.source) / path

    def copy_original(self, path, tree):
        original = self.original(path)
        if original.is_file() and not original.is_symlink():
            copy(original, tree / path)

    def lay(self, tree):
        """Makes the source Chromium's own but for the files of the tree.

        A file is written only if its content changes, since builds go by the times of files.
        """
        laid = {str(path.relative_to(tree)) for path in tree.rglob("*") if path.is_file()}
        for path in sorted(laid):
            here = self.source / path
            if path not in self.changed and here.exists():
                copy(here, self.originals / path)
            if not here.exists() or not filecmp.cmp(tree / path, here, shallow=False):
                copy(tree / path, here)
        for path in sorted(self.changed - laid):
            original = self.originals / path
            if original.exists():
                copy(original, self.source / path)
                original.unlink()
            else:
                (self.source / path).unlink()
        self.record.write_text(json.dumps(sorted(laid)))


def copy(origin, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy(origin, destination)


def patches(repository, ungoogled):
    """All patches in the order they apply."""
    return [*ungoogled.patches(), *map(Patch, sorted((repository / "patches").glob("*.patch")))]


def lay(repository, ungoogled, source):
    overlay = Overlay(source)
    with tempfile.TemporaryDirectory(dir=source.parent) as folder:
        tree = Path(folder)
        chosen = patches(repository, ungoogled)
        substitutions = ungoogled.substitutions()
        for path in {path for patch in chosen for path in patch.paths()} | set(substitutions):
            overlay.copy_original(path, tree)
        for patch in chosen:
            print("+ patch", patch.file.name, flush=True)
            patch.git_apply("--whitespace=nowarn", cwd=tree)
        # Of the list, a checkout lacks what other platforms and tests need.
        ungoogled.substitute_domains(tree, [path for path in substitutions if (tree / path).exists()])
        shutil.copytree(repository / "rikka", tree / "rikka")
        overlay.lay(tree)
