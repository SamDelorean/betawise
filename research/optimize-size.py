"""Try per-object GCC flags without replacing any installed build outputs."""

import argparse
from concurrent.futures import ThreadPoolExecutor
from itertools import combinations
import os
from pathlib import Path
import shlex
import subprocess
from tempfile import TemporaryDirectory


ROOT = Path(__file__).resolve().parents[1]
# Toggle each policy from the production build. Applets already disable
# loop invariant motion, so also try restoring it for individual objects.
FLAGS = ("-fno-inline-functions-called-once", "-fno-tree-loop-optimize",
         "-fmove-loop-invariants")
TRIALS = [flags for count in range(1, len(FLAGS) + 1)
          for flags in combinations(FLAGS, count)]


def Recipes(directory):
    # Use current generated headers and sources, including each port's defines.
    # Only replay individual tool invocations, never the surrounding shell.
    env = os.environ.copy()
    for key in ("MAKEFLAGS", "MFLAGS", "MAKEOVERRIDES"):
        env.pop(key, None)
    env["BETAWISE_FONTS_READY"] = "1"
    plan = subprocess.check_output(["make", "-Bn", "V=1", "all"],
                                   cwd=directory, env=env, text=True)
    for line in plan.replace("\\\n", " ").splitlines():
        tool = line.split(" ", 1)[0]
        if tool.endswith(("-gcc", "-ld", "-ar", "-objcopy")):
            yield shlex.split(line.partition(" || ")[0])


def Output(command):
    return command[command.index("-o") + 1]


def Run(directory, command):
    subprocess.run(command, cwd=directory, check=True, capture_output=True,
                   text=True)


def LargestFrame(obj):
    # Individual GCC estimates only. Inlining can also change the call graph.
    frames = []
    for line in obj.with_suffix(".su").read_text().splitlines():
        _, size, kind = line.split("\t")
        if kind == "dynamic":
            return "unbounded"
        frames.append(int(size))
    return str(max(frames, default=0))


class Image:
    def __init__(self, directory, link, recipes):
        self.directory = directory
        self.link = link
        self.path = directory / Path(Output(link)).with_suffix(".OS3KApp")
        self.compiles = {}
        self.rename = {}
        self.archive = None
        self.members = []
        for command in recipes:
            if command[0].endswith("-ar") and command[2] in link:
                self.archive = command[:3]
                self.members = command[3:]
            if command[0].endswith("-gcc") and "-c" in command:
                if any(arg.endswith(".c") for arg in command):
                    self.compiles[Output(command)] = command
            if command[0].endswith("-objcopy") and "--redefine-sym" in command:
                self.rename[command[-1]] = command
        self.objcopy = link[0][:-2] + "objcopy"

    def Link(self, work, replacements, fast=False):
        command = [replacements.get(arg, arg) for arg in self.link]
        if self.archive and replacements.keys() & set(self.members):
            library = work / "trial.a"
            library.unlink(missing_ok=True)
            Run(self.directory, [*self.archive[:2], library,
                                 *(replacements.get(arg, arg) for arg in self.members)])
            command[command.index(self.archive[2])] = library
        if fast:
            # Skip expensive OS3K relaxation only for ranking candidates.
            command.remove("--os3k")
        elf = work / "trial.elf"
        binary = work / "trial.bin"
        command[command.index("-o") + 1] = elf
        if self.archive and not replacements:
            command.append(f"-Map={work / 'trial.map'}")
        Run(self.directory, command)
        Run(self.directory, [self.objcopy, "-O", "binary", elf, binary])
        return binary

    def Compile(self, obj, flags, output):
        command = self.compiles[obj].copy()
        for option in ("-MF", "-MT"):
            if option in command:
                index = command.index(option)
                del command[index:index + 2]
        command = [arg for arg in command if arg not in ("-MD", "-MMD", "-MP")]
        command[command.index("-o") + 1] = output
        Run(self.directory, [*command, "-fstack-usage", *flags])
        if obj in self.rename:
            Run(self.directory, [*self.rename[obj][:-1], output])

    def Choose(self, work, obj, baseline):
        best = baseline
        choice = None
        failures = []
        seen = {(self.directory / obj).read_bytes()}
        for index, flags in enumerate(TRIALS):
            folder = work / str(index)
            folder.mkdir(parents=True)
            output = folder / Path(obj).name
            try:
                self.Compile(obj, flags, output)
                data = output.read_bytes()
                if data in seen:
                    continue
                seen.add(data)
                # A full MicroPython archive per object quickly fills tmpfs.
                with TemporaryDirectory(dir=work) as scratch:
                    binary = self.Link(Path(scratch), {obj: output}, fast=True)
                    size = binary.stat().st_size
            except subprocess.CalledProcessError as error:
                failures.append((flags, error.stderr.strip()))
                continue
            if size < best:
                best = size
                choice = (output, flags)
        if choice:
            original = work / Path(obj).name
            self.Compile(obj, (), original)
            if original.read_bytes() != (self.directory / obj).read_bytes():
                raise RuntimeError(f"Compile replay mismatch for {obj}")
            choice = (*choice, LargestFrame(original), LargestFrame(choice[0]))
        return obj, choice, failures

    def Measure(self, pool):
        with TemporaryDirectory(prefix="os3k-size-") as temporary:
            work = Path(temporary)
            original = self.path.read_bytes()
            if self.Link(work, {}).read_bytes() != original:
                raise RuntimeError(f"Baseline mismatch for {self.path}")
            baseline = self.Link(work, {}, fast=True).stat().st_size
            inputs = list(self.link)
            if self.archive:
                # Only members pulled in by the baseline can save space alone.
                included = (work / "trial.map").read_text().split("\n\n")[1]
                inputs.extend(obj for obj in self.members
                              if f"({Path(obj).name})" in included)
            objects = [obj for obj in inputs if obj in self.compiles]
            if not objects:
                raise RuntimeError(f"No compile recipes for {self.path}")
            print(f"Testing {self.path.relative_to(ROOT)} ({len(objects)} objects)", flush=True)
            tasks = [pool.submit(self.Choose, work / str(i), obj, baseline)
                     for i, obj in enumerate(objects)]
            choices = {}
            failures = 0
            for task in tasks:
                obj, choice, errors = task.result()
                if choice:
                    choices[obj] = choice
                if errors:
                    failures += len(errors)
                    for flags, message in errors:
                        reason = next((line for line in message.splitlines()
                                       if "error:" in line), message[-250:])
                        print(f"  Failed {obj} {' '.join(flags)}: {reason}")
            selected = {obj: data[0] for obj, data in choices.items()}
            size = self.Link(work, selected).stat().st_size if selected else len(original)
            if size < len(original):
                for obj, (_, flags, before, after) in choices.items():
                    print(f"  {obj} {' '.join(flags)}  # largest frame {before} -> {after}")
            saved = max(0, len(original) - size)
            print(f"{self.path.relative_to(ROOT)} {len(original)} -> "
                  f"{len(original) - saved}, saved {saved}, "
                  f"{len(objects)} objects, {failures} failed trials", flush=True)
            return saved


def Main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=min(4, os.cpu_count() or 1))
    parser.add_argument("applets", nargs="*", help="directory names or fonts")
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    available = subprocess.check_output(
        ["make", "-s", "--no-print-directory", "-C", "applets", "applet-names"],
        cwd=ROOT, text=True).split() + ["fonts"]
    for name in args.applets:
        if name not in available:
            parser.error(f"unknown applet {name}, choose from {', '.join(available)}")
    total = 0
    with ThreadPoolExecutor(args.jobs) as pool:
        for name in args.applets or available:
            directory = ROOT / "fonts" if name == "fonts" else ROOT / "applets" / name
            recipes = list(Recipes(directory))
            links = [cmd for cmd in recipes if cmd[0].endswith("-ld") and "--os3k" in cmd]
            if not links:
                raise RuntimeError(f"No applet link recipes for {name}")
            for link in links:
                total += Image(directory, link, recipes).Measure(pool)
    print(f"Total saved across images (including alternatives): {total} bytes")


if __name__ == "__main__":
    try:
        Main()
    except subprocess.CalledProcessError as error:
        print(error.stderr)
        raise
