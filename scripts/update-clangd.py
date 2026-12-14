#!/usr/bin/env python3
"""Refresh Mac clangd commands for Linux programs, host tests and ESP32 sketches."""
import argparse
import json
import os
from pathlib import Path
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build/clangd"
FQBN = "esp32:esp32:esp32s3:FlashSize=16M,PSRAM=disabled,CDCOnBoot=default"
os.environ["PATH"] = "/opt/homebrew/bin:/usr/local/bin:" + os.environ.get("PATH", "")


def entry(source, arguments):
    return {"directory": str(ROOT), "file": str(source), "arguments": arguments + ["-c", str(source)]}


def expand_response(arguments):
    result = []
    for argument in arguments:
        if argument.startswith("@"):
            result.extend(expand_response(shlex.split(Path(argument[1:]).read_text())))
        else:
            result.append(argument)
    return result


def arduino_entries(sketch):
    build = BUILD / "arduino" / sketch.parent.name
    print(f"Reading Arduino build flags: {sketch.relative_to(ROOT)}", flush=True)
    subprocess.run([
        "arduino-cli", "compile", "--fqbn", FQBN, "--only-compilation-database",
        "--build-path", str(build), str(sketch.parent),
    ], cwd=ROOT, check=True)
    commands = json.loads((build / "compile_commands.json").read_text())
    compiler_headers = {}
    # Keep the real SDK, board macros and Xtensa target. Only remove GCC-only flags.
    unsupported = {"-mlongcalls", "-mdisable-hardware-atomics", "-freorder-blocks",
                   "-fstrict-volatile-bitfields", "-fno-tree-switch-conversion"}
    for command in commands:
        original = command["file"]
        source = sketch if original.endswith(".ino.cpp") else Path(original)
        cpp = source.suffix != ".c"
        compiler = command["arguments"][0]
        if compiler not in compiler_headers:
            probe = subprocess.run([compiler, "-E", "-x", "c++" if cpp else "c", "-v", "/dev/null"],
                                   capture_output=True, text=True, check=True)
            system_headers = probe.stderr.split("#include <...> search starts here:\n", 1)[1].split("End of search list.", 1)[0]
            compiler_headers[compiler] = []
            for directory in system_headers.splitlines():
                compiler_headers[compiler].extend(["-isystem", str(Path(directory.strip()).resolve())])
        arguments = ["/usr/bin/clang++" if cpp else "/usr/bin/clang",
                     "--target=xtensa-esp32s3-elf", *compiler_headers[compiler]]
        iterator = iter(expand_response(command["arguments"][1:]))
        for argument in iterator:
            if argument == "-o":
                next(iterator)
            elif argument not in unsupported and argument not in {"-c", "-MMD", original}:
                arguments.append(argument)
        if source == sketch:
            arguments.extend(["-x", "c++", "-include", "Arduino.h"])
        yield entry(source, arguments)


def refresh():
    sysroot = ROOT / "build/vscode-sysroot"
    if not (sysroot / "usr/include/stdio.h").exists():
        subprocess.run([str(ROOT / "scripts/vscode-imx6ull.sh"), "prepare"], check=True)
    BUILD.mkdir(parents=True, exist_ok=True)
    commands = []
    sources = sorted(source for folder in ("apps", "examples", "tests")
                     for source in (ROOT / folder).rglob("*")
                     if source.suffix in {".c", ".cpp", ".ino"} and "build" not in source.relative_to(ROOT).parts)
    for source in sources:
        relative = source.relative_to(ROOT)
        if source.suffix == ".ino":
            commands.extend(arduino_entries(source))
            continue
        if relative.parts[0] == "tests":
            cpp = source.suffix == ".cpp"
            arguments = ["/usr/bin/clang++" if cpp else "/usr/bin/clang",
                         "-std=c++11" if cpp else "-std=c11", "-I", str(ROOT / "tests/stubs")]
            if source.name in {"dht11-learning-test.cpp", "esp32-link-parser.cpp"}:
                # clangd-only aliases avoid fake/firmware USR collisions; actual builds are unchanged.
                prefix = source.stem.replace("-", "_")
                arguments.extend(f"-D{name}={prefix}_{name}" for name in ("Serial0", "DHT", "millis", "delay"))
        else:
            cpp = source.suffix == ".cpp"
            arguments = ["/usr/bin/clang++" if cpp else "/usr/bin/clang",
                         "--target=arm-linux-gnueabihf", f"--sysroot={sysroot}",
                         "-mcpu=cortex-a7", "-mfpu=neon-vfpv4", "-mfloat-abi=hard",
                         "-std=c++17" if cpp else "-std=c11"]
            if "mqtt-demo" in relative.parts:
                arguments.extend(["-I", str(ROOT / "build/mqtt-sdk/include")])
            if "dht11-receiver" in relative.parts:
                arguments.extend(["-I", str(ROOT / "build/libevent/arm/include"), "-I",
                                  str(ROOT / "build/libevent/libevent-2.1.13-stable/include")])
        commands.append(entry(source, arguments))
    commands = list({command["file"]: command for command in commands}.values())
    database = BUILD / "compile_commands.json"
    temporary = database.with_suffix(".json.tmp")
    temporary.write_text(json.dumps(commands, indent=2) + "\n")
    temporary.replace(database)
    print(f"Updated {database}: {len(sources)} project sources, {len(commands)} indexed files", flush=True)
    return sources


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Run clangd --check for every project C/C++/Arduino source")
    arguments = parser.parse_args()
    sources = refresh()
    failed = []
    if arguments.check:
        logs = BUILD / "checks"
        logs.mkdir(exist_ok=True)
        for source in sources:
            # clangd's refactoring-tweak self-tests are unrelated to parsing/navigation.
            result = subprocess.run(["/usr/bin/clangd", f"--check={source}",
                                     f"--compile-commands-dir={BUILD}", "--tweaks=none"],
                                    cwd=ROOT, capture_output=True, text=True)
            log = logs / (str(source.relative_to(ROOT)).replace("/", "__") + ".log")
            log.write_text(result.stdout + result.stderr)
            print(f"{'PASS' if result.returncode == 0 else 'FAIL'} {source.relative_to(ROOT)}", flush=True)
            if result.returncode:
                failed.append(source)
        print(f"clangd: {len(sources) - len(failed)}/{len(sources)} passed; logs: {logs}")
    return bool(failed)


if __name__ == "__main__":
    sys.exit(main())
