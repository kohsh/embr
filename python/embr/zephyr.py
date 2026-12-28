#!/usr/bin/env python3
"""What `embr::os` promises (src/os/contract/), in a Zephyr application on emulated boards.

Zephyr and what its build needs are in `.zephyr/`, or where EMBR_ZEPHYR_DIR says. --install puts
the versions below there, about 500 MB, and nothing anywhere else. The compiler, CMake, Ninja,
dtc and QEMU are this computer's. macOS and Linux.

  python3 python/embr/zephyr.py [--install] [--variant NAME]
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import signal
import subprocess
import sys
import threading
import venv
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from embr.workbench.tools import (  # noqa: E402
    IS_WINDOWS,
    build_child_env,
    configure,
    find_arm_toolchain,
    find_riscv_toolchain,
)

ROOT = Path(__file__).resolve().parents[2]
FOLDER = Path(os.environ.get("EMBR_ZEPHYR_DIR") or ROOT / ".zephyr").resolve()
APPLICATION = ROOT / "src/os/zephyr/tests/contract"
#: 4.4 is the last that GCC 13 builds, which is the Arm toolchain of Embr's other firmware.
VERSION = "4.4.3"
#: Zephyr's own west.yml names the versions of its modules.
REPOSITORIES = {
    "zephyr": ("https://github.com/zephyrproject-rtos/zephyr", "ccb1311ba005f33b66cba15da2a20c74a33feb07"),
    "modules/hal/cmsis_6": ("https://github.com/zephyrproject-rtos/CMSIS_6", "30a859f44ef8ab4dc8f84b03ed586fd16ccf9d74"),
}
#: Half of the repository, which no build needs.
LEFT_OUT = ("/doc/", "/samples/", "/tests/")
PACKAGES = ("jsonschema==4.26.0", "packaging==26.4", "pyelftools==0.33", "pykwalify==1.8.0", "PyYAML==6.0.5")
#: A run takes seconds, on two cores a minute.
LONGEST_RUN_S = 300


@dataclass(frozen=True)
class Variant:
    """One way to build the application, and the board to run it on."""

    board: str
    settings: tuple[str, ...] = ()
    risc_v: bool = False


VARIANTS = {
    "1000-hz": Variant("mps2/an385", ("-DCONFIG_SYS_CLOCK_TICKS_PER_SEC=1000",)),
    "100-hz": Variant("mps2/an385", ("-DCONFIG_SYS_CLOCK_TICKS_PER_SEC=100",)),
    "insight": Variant("mps2/an385", ("-DCONFIG_SYS_CLOCK_TICKS_PER_SEC=1000", "-DEXTRA_CONF_FILE=insight.conf")),
    "one-place": Variant("mps2/an385", ("-DCONFIG_SYS_CLOCK_TICKS_PER_SEC=1000", "-DCONFIG_EMBR_OS_OTHER_THREADS=1")),
    "fpu": Variant("mps2/an386", ("-DCONFIG_SYS_CLOCK_TICKS_PER_SEC=1000", "-DCONFIG_FPU=y", "-DCONFIG_FPU_SHARING=y")),
    # Its guard is half of the contract's stacks, and a checked k_spinlock too big (README.md).
    "two-cores": Variant("qemu_riscv64/qemu_virt_riscv64/smp",
                         ("-DCONFIG_SCHED_CPU_MASK=y", "-DCONFIG_HW_STACK_PROTECTION=n", "-DCONFIG_SPIN_VALIDATE=n",
                          "-DEXTRA_LDFLAGS=-Wl,--no-warn-rwx-segments"), risc_v=True),
}


def python_of_venv() -> Path:
    return FOLDER / "venv/bin/python"


def install() -> int:
    """Fetches what is missing or of another version into FOLDER."""
    if not shutil.which("git"):
        print("FAIL: git is needed to fetch Zephyr")
        return 1
    FOLDER.mkdir(parents=True, exist_ok=True)
    for name, (url, commit) in REPOSITORIES.items():
        if version_of(name) == commit:
            continue
        print(f"Fetching {name}...", flush=True)
        git = ["git", "-C", str(FOLDER / name)]
        steps = [["git", "init", "--quiet", str(FOLDER / name)]]
        if name == "zephyr":
            steps.append([*git, "sparse-checkout", "set", "--no-cone", "/*", *(f"!{part}" for part in LEFT_OUT)])
        steps += [[*git, "fetch", "--quiet", "--depth", "1", "--filter=blob:none", url, commit],
                  # The other files come when they are checked out, from a remote of a name.
                  [*git, "config", "remote.origin.url", url],
                  [*git, "config", "remote.origin.promisor", "true"],
                  [*git, "config", "remote.origin.partialclonefilter", "blob:none"],
                  [*git, "-c", "advice.detachedHead=false", "checkout", "--quiet", "--force", commit]]
        for step in steps:
            if subprocess.run(step, check=False).returncode != 0:
                print(f"FAIL: {' '.join(step)}")
                return 1
    if missing_packages():
        print("Installing the Python packages of Zephyr's build...", flush=True)
        venv.create(FOLDER / "venv", clear=True, with_pip=True)
        # docopt, which pykwalify needs, has no wheel.
        return subprocess.run([str(python_of_venv()), "-m", "pip", "install", "--quiet", "--disable-pip-version-check",
                               "--only-binary", ":all:", "--no-binary", "docopt", *PACKAGES], check=False).returncode
    return 0


def version_of(name: str) -> str:
    """The commit that is checked out in FOLDER; "" if none is."""
    if not (FOLDER / name / ".git").exists():
        return ""
    return subprocess.run(["git", "-C", str(FOLDER / name), "rev-parse", "--quiet", "--verify", "HEAD"],
                          stdout=subprocess.PIPE, text=True, check=False).stdout.strip()


def missing_packages() -> bool:
    if not python_of_venv().exists():
        return True
    listed = subprocess.run([str(python_of_venv()), "-m", "pip", "list", "--format=freeze", "--disable-pip-version-check"],
                            stdout=subprocess.PIPE, text=True, check=False).stdout.lower().split()
    return any(package.lower() not in listed for package in PACKAGES)


def missing(env: dict[str, str]) -> list[str]:
    """What is needed and isn't there, each with what to do about it."""
    problems = [f"{name} at {FOLDER / name}, of Zephyr {VERSION}: python3 embr.py --run zephyr --install"
                for name, (_, commit) in REPOSITORIES.items() if version_of(name) != commit]
    if missing_packages():
        problems.append(f"the Python packages of Zephyr's build in {FOLDER / 'venv'}: python3 embr.py --run zephyr --install")
    for tool, package in {"cmake": "cmake", "ninja": "ninja-build", "dtc": "device-tree-compiler",
                          "qemu-system-arm": "qemu-system-arm"}.items():
        if not shutil.which(tool, path=env["PATH"]):
            brew = {"device-tree-compiler": "dtc", "ninja-build": "ninja", "qemu-system-arm": "qemu"}.get(package, package)
            problems.append(f"{tool}: apt-get install {package}, or brew install {brew}")
    if not find_arm_toolchain()[0]:
        problems.append("arm-none-eabi-gcc: the Arm GNU Toolchain 13.2.Rel1, from developer.arm.com")
    return problems


def environment(variant: Variant, env: dict[str, str]) -> dict[str, str]:
    """For Zephyr's build: where it is, and which compiler."""
    env = {**env, "ZEPHYR_BASE": str(FOLDER / "zephyr")}
    if variant.risc_v:
        gcc = find_riscv_toolchain()[0] or ""
        return {**env, "ZEPHYR_TOOLCHAIN_VARIANT": "cross-compile", "CROSS_COMPILE": gcc.removesuffix("gcc")}
    return {**env, "ZEPHYR_TOOLCHAIN_VARIANT": "gnuarmemb", "GNUARMEMB_TOOLCHAIN_PATH": str(find_arm_toolchain()[1])}


def build(variant: Variant, folder: Path, env: dict[str, str]) -> str:
    """What went wrong; "" if nothing did."""
    modules = ";".join(str(p) for p in (*(FOLDER / name for name in REPOSITORIES if name != "zephyr"), ROOT))
    # Its cache and its links would go on with a Zephyr that has moved, or another version.
    shutil.rmtree(folder, ignore_errors=True)
    for step in (["cmake", "-GNinja", "-S", str(APPLICATION), "-B", str(folder), f"-DBOARD={variant.board}",
                  f"-DZEPHYR_MODULES={modules}", f"-DPython3_EXECUTABLE={python_of_venv()}",
                  f"-DUSER_CACHE_DIR={folder / 'cache'}", *variant.settings],
                 ["cmake", "--build", str(folder), "--parallel", os.environ.get("CMAKE_BUILD_PARALLEL_LEVEL", str(os.cpu_count() or 4))]):
        done = subprocess.run(step, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, check=False)
        if done.returncode != 0:
            return done.stdout[-6000:]
    return ""


def run(folder: Path, env: dict[str, str]) -> tuple[bool, str]:
    """Runs it by Zephyr's own `run`, until it says how it went. Whether well, and all it said."""
    process = subprocess.Popen(["cmake", "--build", str(folder), "--target", "run"], env=env, stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, errors="replace",
                               start_new_session=True)
    late = threading.Timer(LONGEST_RUN_S, os.killpg, (process.pid, signal.SIGKILL))
    late.start()
    said: list[str] = []
    passed = False
    assert process.stdout is not None
    for line in process.stdout:
        said.append(line)
        if line.startswith(("PASS", "FAIL:")):
            passed = line.startswith("PASS")
            break
    else:
        said.append(f"It ended, or took longer than {LONGEST_RUN_S} s, without a result.\n")
    late.cancel()
    try:
        os.killpg(process.pid, signal.SIGKILL)  # The emulator goes on for ever
    except ProcessLookupError:
        pass
    process.wait()
    return passed, "".join(said)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--install", action="store_true", help="fetch Zephyr first, where it is missing")
    parser.add_argument("--only-install", action="store_true", help="fetch it, and don't run anything")
    parser.add_argument("--variant", choices=list(VARIANTS), help="only this one")
    args = parser.parse_args()

    if IS_WINDOWS:
        print("FAIL: this runs on macOS and Linux")
        return 1
    configure(ROOT)
    if args.install or args.only_install:
        problem = install()
        if problem or args.only_install:
            return problem
    env = build_child_env()
    problems = missing(env)
    if problems:
        print("Missing, to run on Zephyr:")
        for problem in problems:
            print(f"  {problem}")
        return 1

    failed = 0
    for name, variant in VARIANTS.items():
        if args.variant not in (None, name):
            continue
        qemu = "qemu-system-riscv64"
        if variant.risc_v and not (find_riscv_toolchain()[0] and shutil.which(qemu, path=env["PATH"])):
            print(f"  skip {name}: needs {qemu} and riscv-none-elf-gcc (see docs/topics/development.md)")
            failed += args.variant is not None
            continue
        folder = ROOT / "build/zephyr" / name
        its_env = environment(variant, env)
        problem = build(variant, folder, its_env)
        if problem:
            passed, said = False, problem
        else:
            passed, said = run(folder, its_env)
        counts = ", then ".join(re.findall(r"^\d+ passed.*$", said, re.M))
        print(f"  {'ok  ' if passed else 'FAIL'} {name} ({variant.board}): {counts if passed else said}", flush=True)
        failed += not passed
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
