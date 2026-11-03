#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""kjtest - host test runner for kj_sdk components.

Requires Python 3.11+ (tomllib) and CMake 3.23+.
"""

from __future__ import annotations

import argparse
import copy
import datetime
import json
import os
import re
import shutil
import subprocess
import sys
import tomllib
import xml.etree.ElementTree as ET
from dataclasses import dataclass
from pathlib import Path

TOOL_DIR = Path(__file__).resolve().parent
CONFIG_FILE = TOOL_DIR / "kj_test.toml"
SUBCOMMANDS = ("run", "list", "clean", "selftest")

EXIT_OK = 0
EXIT_TEST_FAILURE = 1
EXIT_ERROR = 2

TIMESTAMP_RE = re.compile(r"^\d{4}-\d{2}-\d{2}_\d{6}(-\d+)?$")


class KjError(Exception):
    """Configuration, usage or build error (exit code 2)."""


# ---------------------------------------------------------------------------
# Small helpers
# ---------------------------------------------------------------------------


def reconfigure_stdio() -> None:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="backslashreplace")
        except (AttributeError, ValueError):
            pass


def log(message: str = "") -> None:
    print(message, flush=True)


def load_config() -> dict:
    if not CONFIG_FILE.is_file():
        raise KjError(f"configuration file not found: {CONFIG_FILE}")
    try:
        with CONFIG_FILE.open("rb") as handle:
            raw = tomllib.load(handle)
    except tomllib.TOMLDecodeError as exc:
        raise KjError(f"invalid {CONFIG_FILE.name}: {exc}") from exc

    components = raw.get("components", {})
    build = raw.get("build", {})
    report = raw.get("report", {})
    return {
        "roots": [str(item) for item in components.get("roots", [])],
        "dirs": [str(item) for item in components.get("dirs", [])],
        "exclude": [str(item) for item in components.get("exclude", [])],
        "generator": str(build.get("generator", "")),
        "build_dir": str(build.get("build_dir", "build")),
        "jobs": int(build.get("jobs", 0)),
        "warnings_as_errors": bool(build.get("warnings_as_errors", True)),
        "output_dir": str(report.get("output_dir", "output")),
        "keep_runs": int(report.get("keep_runs", 10)),
    }


def resolve_path(value: str) -> Path:
    path = Path(value)
    if not path.is_absolute():
        path = TOOL_DIR / path
    return path.resolve()


def effective_jobs(value: int) -> int:
    if value < 0:
        raise KjError("jobs must be >= 0 (0 means auto)")
    if value == 0:
        return os.cpu_count() or 1
    return value


def run_captured(
    command: list[str], verbose: bool, quiet: bool = False
) -> tuple[int, str]:
    if verbose:
        log("+ " + " ".join(str(part) for part in command))
    try:
        process = subprocess.run(
            command,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="backslashreplace",
        )
    except FileNotFoundError as exc:
        raise KjError(f"command not found: {command[0]}") from exc
    output = process.stdout or ""
    if output and not quiet:
        print(output, end="" if output.endswith("\n") else "\n", flush=True)
    return process.returncode, output


def find_cmake() -> str:
    cmake = shutil.which("cmake")
    if not cmake:
        raise KjError("cmake not found in PATH (CMake 3.23 or newer is required)")
    return cmake


def find_ctest(cmake: str) -> str:
    ctest = shutil.which("ctest")
    if ctest:
        return ctest
    name = "ctest.exe" if os.name == "nt" else "ctest"
    sibling = Path(cmake).with_name(name)
    if sibling.is_file():
        return str(sibling)
    raise KjError("ctest not found (it normally ships with CMake)")


def pick_generator(cfg: dict) -> list[str]:
    if cfg["generator"]:
        return ["-G", cfg["generator"]]
    if shutil.which("ninja"):
        return ["-G", "Ninja"]
    if os.name == "nt":
        mingw_make = shutil.which("mingw32-make")
        if mingw_make:
            return ["-G", "MinGW Makefiles", f"-DCMAKE_MAKE_PROGRAM={mingw_make}"]
    if shutil.which("make"):
        return ["-G", "Unix Makefiles"]
    if shutil.which("nmake"):
        return ["-G", "NMake Makefiles"]
    raise KjError(
        "no suitable build tool found (need ninja, mingw32-make or make); "
        "set [build].generator in kj_test.toml"
    )


def cmake_version(cmake: str) -> str:
    try:
        output = subprocess.run(
            [cmake, "--version"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="backslashreplace",
        ).stdout
    except OSError:
        return "unknown"
    first = (output or "").splitlines()
    return first[0].strip() if first else "unknown"


def compiler_from_cache(build_dir: Path) -> str:
    cache = build_dir / "CMakeCache.txt"
    if not cache.is_file():
        return "unknown"
    try:
        for line in cache.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith("CMAKE_C_COMPILER:"):
                return line.split("=", 1)[1].strip()
    except OSError:
        pass
    return "unknown"


# ---------------------------------------------------------------------------
# Component discovery
# ---------------------------------------------------------------------------


@dataclass
class Component:
    name: str
    path: Path
    source: str  # "scan" or "explicit"


def discover_components(
    cfg: dict,
    extra_roots: list[str],
    extra_dirs: list[str],
    selected: list[str],
) -> dict[str, Component]:
    discovered: dict[str, Component] = {}

    def add(path: Path, source: str) -> None:
        path = path.resolve()
        if not (path / "CMakeLists.txt").is_file():
            raise KjError(f"component directory has no CMakeLists.txt: {path}")
        name = path.name
        if name in cfg["exclude"]:
            return
        previous = discovered.get(name)
        if previous is not None:
            if previous.path == path:
                return
            raise KjError(
                f"duplicate component name '{name}': "
                f"{previous.path} and {path}"
            )
        discovered[name] = Component(name=name, path=path, source=source)

    for root_value in cfg["roots"] + extra_roots:
        root = resolve_path(root_value)
        if not root.is_dir():
            raise KjError(f"component root does not exist: {root}")
        for child in sorted(root.iterdir()):
            if child.is_dir() and (child / "CMakeLists.txt").is_file():
                add(child, "scan")

    for dir_value in cfg["dirs"] + extra_dirs:
        add(resolve_path(dir_value), "explicit")

    if selected:
        ordered: dict[str, Component] = {}
        missing: list[str] = []
        for name in selected:
            component = discovered.get(name)
            if component is None:
                if name not in missing:
                    missing.append(name)
                continue
            ordered[name] = component
        if missing:
            available = ", ".join(sorted(discovered)) or "(none)"
            raise KjError(
                f"unknown component(s): {', '.join(missing)}; available: {available}"
            )
        return ordered

    return discovered


# ---------------------------------------------------------------------------
# CMake / CTest invocation
# ---------------------------------------------------------------------------


def configure_project(
    cfg: dict,
    build_dir: Path,
    components: dict[str, Component],
    verbose: bool,
    quiet: bool = False,
) -> tuple[int, str]:
    cmake = find_cmake()
    command = [cmake, "-S", str(TOOL_DIR), "-B", str(build_dir)]
    command += pick_generator(cfg)
    joined = ";".join(str(component.path) for component in components.values())
    command.append(f"-DKJ_COMPONENT_DIRS={joined}")
    command.append(
        f"-DKJ_WERROR={'ON' if cfg['warnings_as_errors'] else 'OFF'}"
    )
    return run_captured(command, verbose, quiet)


def build_project(
    build_dir: Path, jobs: int, verbose: bool
) -> tuple[int, str]:
    cmake = find_cmake()
    command = [cmake, "--build", str(build_dir), "--parallel", str(jobs)]
    return run_captured(command, verbose)


def enumerate_tests(ctest: str, build_dir: Path) -> list[str]:
    try:
        process = subprocess.run(
            [ctest, "--test-dir", str(build_dir), "--show-only=json-v1"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="backslashreplace",
        )
    except FileNotFoundError as exc:
        raise KjError(f"failed to run ctest: {exc}") from exc
    if process.returncode != 0:
        raise KjError(
            "failed to enumerate tests with ctest --show-only=json-v1:\n"
            + (process.stdout or "")
        )
    try:
        data = json.loads(process.stdout or "")
    except json.JSONDecodeError as exc:
        raise KjError(f"cannot parse ctest test list: {exc}") from exc
    names = [str(item.get("name", "")) for item in data.get("tests", [])]
    return [name for name in names if name]


def selection_regex(tests: list[str], requested: list[str]) -> str | None:
    if not requested:
        return None
    matched: list[str] = []
    for wanted in requested:
        if "/" in wanted:
            if wanted not in tests:
                raise KjError(f"unknown test: {wanted}")
            matched.append(wanted)
            continue
        hits = [
            name for name in tests if name.rsplit("/", 1)[-1] == wanted
        ]
        if not hits:
            raise KjError(f"unknown test: {wanted}")
        matched.extend(hits)
    unique = sorted(set(matched))
    return "^(" + "|".join(re.escape(name) for name in unique) + ")$"


def run_ctest(
    ctest: str,
    build_dir: Path,
    jobs: int,
    regex: str | None,
    junit_path: Path,
    passthrough: list[str],
    verbose: bool,
) -> tuple[int, str]:
    command = [
        ctest,
        "--test-dir",
        str(build_dir),
        "--output-on-failure",
        "--output-junit",
        str(junit_path),
        "-j",
        str(jobs),
    ]
    if regex:
        command += ["-R", regex]
    command += passthrough
    return run_captured(command, verbose)


# ---------------------------------------------------------------------------
# Report parsing and rendering
# ---------------------------------------------------------------------------


@dataclass
class TestCase:
    name: str
    component: str
    status: str  # PASS / FAIL / SKIP
    duration: float
    message: str = ""


def _component_of(*candidates: str) -> str:
    for candidate in candidates:
        if candidate and "/" in candidate:
            return candidate.split("/", 1)[0]
    return "unknown"


def _display_name(suite_name: str, case_name: str, classname: str) -> str:
    for candidate in (case_name, classname, suite_name):
        if candidate and "/" in candidate:
            return candidate
    if suite_name and case_name and suite_name != case_name:
        return f"{suite_name}/{case_name}"
    return case_name or suite_name or "unknown"


def parse_junit(path: Path) -> list[TestCase]:
    if not path.is_file():
        return []
    try:
        root = ET.parse(path).getroot()
    except ET.ParseError as exc:
        raise KjError(f"cannot parse {path.name}: {exc}") from exc

    if root.tag == "testsuite":
        suites = [root]
    elif root.tag == "testsuites":
        suites = root.findall("testsuite")
    else:
        suites = [root]

    cases: list[TestCase] = []
    for suite in suites:
        suite_name = suite.get("name", "")
        suite_time = _as_float(suite.get("time"))
        for case in suite.findall("testcase"):
            case_name = case.get("name", "")
            classname = case.get("classname", "")
            failures = case.findall("failure") + case.findall("error")
            skipped = case.findall("skipped")
            if failures:
                status = "FAIL"
                parts = []
                for failure in failures:
                    message = failure.get("message", "")
                    text = (failure.text or "").strip()
                    parts.append("\n".join(part for part in (message, text) if part))
                message = "\n".join(parts).strip()
            elif skipped:
                status = "SKIP"
                message = "skipped"
            else:
                status = "PASS"
                message = ""
            duration = _as_float(case.get("time"), suite_time)
            cases.append(
                TestCase(
                    name=_display_name(suite_name, case_name, classname),
                    component=_component_of(case_name, classname, suite_name),
                    status=status,
                    duration=duration,
                    message=message,
                )
            )
    return cases


def _as_float(value: str | None, default: float = 0.0) -> float:
    try:
        return float(value) if value is not None else default
    except (TypeError, ValueError):
        return default


def render_markdown(
    cases: list[TestCase],
    title: str,
    generated: str,
    meta: dict[str, str],
    note: str = "",
) -> str:
    total = len(cases)
    passed = sum(1 for case in cases if case.status == "PASS")
    failed = sum(1 for case in cases if case.status == "FAIL")
    skipped = sum(1 for case in cases if case.status == "SKIP")
    duration = sum(case.duration for case in cases)

    lines: list[str] = [f"# {title}", ""]
    lines += ["| Item | Value |", "| --- | --- |"]
    for key, value in meta.items():
        lines.append(f"| {key} | {value} |")
    lines += [
        "",
        "## Overall",
        "",
        "| Tests | Passed | Failed | Skipped | Duration (s) |",
        "| --- | --- | --- | --- | --- |",
        f"| {total} | {passed} | {failed} | {skipped} | {duration:.3f} |",
        "",
    ]

    if note:
        lines += ["> " + note.replace("\n", "\n> "), ""]

    components = sorted({case.component for case in cases})
    if components:
        lines += [
            "## Components",
            "",
            "| Component | Tests | Passed | Failed | Skipped | Duration (s) |",
            "| --- | --- | --- | --- | --- | --- |",
        ]
        for component in components:
            group = [case for case in cases if case.component == component]
            lines.append(
                "| {} | {} | {} | {} | {} | {:.3f} |".format(
                    component,
                    len(group),
                    sum(1 for case in group if case.status == "PASS"),
                    sum(1 for case in group if case.status == "FAIL"),
                    sum(1 for case in group if case.status == "SKIP"),
                    sum(case.duration for case in group),
                )
            )
        lines.append("")

        lines += ["## Details", ""]
        for component in components:
            group = [case for case in cases if case.component == component]
            lines += [
                f"### {component}",
                "",
                "| Test | Result | Duration (s) |",
                "| --- | --- | --- |",
            ]
            for case in group:
                lines.append(
                    f"| {case.name} | {case.status} | {case.duration:.3f} |"
                )
            lines.append("")

    failures = [case for case in cases if case.status == "FAIL"]
    if failures:
        lines += ["## Failures", ""]
        for case in failures:
            lines += [
                f"### {case.name}",
                "",
                "```",
                case.message.strip() or "(no output)",
                "```",
                "",
            ]

    return "\n".join(lines).rstrip() + "\n"


def filter_junit(source: Path, destination: Path, component: str) -> None:
    new_root = ET.Element("testsuites")
    if source.is_file():
        try:
            root = ET.parse(source).getroot()
        except ET.ParseError:
            root = None
        if root is not None:
            if root.tag == "testsuite":
                suites = [root]
            elif root.tag == "testsuites":
                suites = root.findall("testsuite")
            else:
                suites = [root]
            for suite in suites:
                clone = ET.Element(suite.tag, dict(suite.attrib))
                matched = 0
                for child in suite:
                    if child.tag != "testcase":
                        clone.append(copy.deepcopy(child))
                        continue
                    names = (child.get("name", ""), child.get("classname", ""))
                    if any(_component_of(name) == component for name in names):
                        clone.append(copy.deepcopy(child))
                        matched += 1

                # 单个 suite 同时容纳多个组件的用例时按用例过滤；没有用例时
                # 才退回按 suite 名称判断（例如只有聚合输出的空 suite）。
                suite_match = _component_of(suite.get("name", "")) == component
                if matched == 0 and not (
                    suite_match and not suite.findall("testcase")
                ):
                    continue

                cases = clone.findall("testcase")
                clone.set("tests", str(len(cases)))
                clone.set(
                    "failures",
                    str(sum(
                        1 for case in cases
                        if case.find("failure") is not None
                        or case.find("error") is not None
                    )),
                )
                clone.set(
                    "skipped",
                    str(sum(
                        1 for case in cases
                        if case.find("skipped") is not None
                    )),
                )
                new_root.append(clone)
    ET.ElementTree(new_root).write(
        destination, encoding="utf-8", xml_declaration=True
    )


# ---------------------------------------------------------------------------
# Report destinations
# ---------------------------------------------------------------------------


def make_run_directory(base: Path) -> Path:
    base.mkdir(parents=True, exist_ok=True)
    stamp = datetime.datetime.now().strftime("%Y-%m-%d_%H%M%S")
    candidate = base / stamp
    suffix = 1
    while candidate.exists():
        candidate = base / f"{stamp}-{suffix}"
        suffix += 1
    candidate.mkdir()
    return candidate


def update_latest(output_dir: Path, run_dir: Path) -> None:
    latest = output_dir / "latest"
    shutil.rmtree(latest, ignore_errors=True)
    shutil.copytree(run_dir, latest)


def prune_runs(output_dir: Path, keep: int) -> None:
    if keep <= 0 or not output_dir.is_dir():
        return
    runs = sorted(
        entry
        for entry in output_dir.iterdir()
        if entry.is_dir() and TIMESTAMP_RE.match(entry.name)
    )
    for stale in runs[:-keep]:
        shutil.rmtree(stale, ignore_errors=True)


def report_destination(mode: str | None, cfg: dict) -> tuple[str, Path | None]:
    if mode is None or mode == "output":
        return "output", resolve_path(cfg["output_dir"])
    if mode == "component":
        return "component", None
    return "dir", resolve_path(mode)


def publish_reports(
    kind: str,
    destination: Path | None,
    cfg: dict,
    components: dict[str, Component],
    cases: list[TestCase],
    junit_source: Path,
    generated: str,
    meta: dict[str, str],
    note: str = "",
) -> list[Path]:
    if kind == "component":
        written: list[Path] = []
        for component in components.values():
            group = [case for case in cases if case.component == component.name]
            markdown = render_markdown(
                group,
                f"Test Report - {component.name}",
                generated,
                meta,
                note,
            )
            markdown_path = component.path / "test_report.md"
            markdown_path.write_text(markdown, encoding="utf-8")
            xml_path = component.path / "test_report.xml"
            filter_junit(junit_source, xml_path, component.name)
            written += [markdown_path, xml_path]
        return written

    assert destination is not None
    destination.mkdir(parents=True, exist_ok=True)
    markdown_path = destination / "summary.md"
    markdown_path.write_text(
        render_markdown(cases, "Test Report", generated, meta, note),
        encoding="utf-8",
    )
    written = [markdown_path]
    if junit_source.is_file():
        xml_path = destination / "junit.xml"
        shutil.copyfile(junit_source, xml_path)
        written.append(xml_path)
    return written


def build_failure_report(
    kind: str,
    destination: Path | None,
    components: dict[str, Component],
    stage: str,
    output: str,
    generated: str,
    meta: dict[str, str],
) -> list[Path]:
    if kind == "component":
        return []
    assert destination is not None
    destination.mkdir(parents=True, exist_ok=True)
    tail = "\n".join(output.splitlines()[-120:])
    note = f"{stage} failed. Last lines of output:\n\n```\n{tail}\n```"
    markdown_path = destination / "summary.md"
    markdown_path.write_text(
        render_markdown([], "Test Report", generated, meta, note),
        encoding="utf-8",
    )
    return [markdown_path]


# ---------------------------------------------------------------------------
# Commands
# ---------------------------------------------------------------------------


def cmd_list(cfg: dict, verbose: bool) -> int:
    components = discover_components(cfg, [], [], [])
    if not components:
        log("No components found. Check [components] in kj_test.toml.")
        return EXIT_OK

    build_dir = resolve_path(cfg["build_dir"])
    jobs = effective_jobs(cfg["jobs"])
    configure_code, configure_output = configure_project(
        cfg, build_dir, components, verbose, quiet=True
    )
    if configure_code != 0:
        raise KjError(
            "CMake configure failed:\n" + configure_output.strip()
        )

    cmake = find_cmake()
    ctest = find_ctest(cmake)
    tests = enumerate_tests(ctest, build_dir)

    width = max([len("COMPONENT")] + [len(name) for name in components])
    log(f"{'COMPONENT':<{width}}  {'TESTS':>5}  SOURCE    PATH")
    for component in components.values():
        count = sum(
            1 for test in tests if test.split("/", 1)[0] == component.name
        )
        log(
            f"{component.name:<{width}}  {count:>5}  "
            f"{component.source:<8}  {component.path}"
        )
    if verbose:
        for test in tests:
            log(f"  test: {test}")
    return EXIT_OK


def cmd_clean(cfg: dict, clean_all: bool) -> int:
    targets = [("build", resolve_path(cfg["build_dir"]))]
    if clean_all:
        targets.append(("output", resolve_path(cfg["output_dir"])))
    for label, path in targets:
        if path.exists():
            shutil.rmtree(path)
            log(f"removed {label} directory: {path}")
        else:
            log(f"{label} directory does not exist: {path}")
    return EXIT_OK


def cmd_selftest() -> int:
    command = [
        sys.executable,
        "-m",
        "unittest",
        "discover",
        "-s",
        str(TOOL_DIR / "tests"),
        "-v",
    ]
    try:
        return subprocess.run(command, cwd=TOOL_DIR).returncode
    except FileNotFoundError as exc:
        raise KjError(f"failed to start selftest: {exc}") from exc


def cmd_run(args: argparse.Namespace, cfg: dict) -> int:
    components = discover_components(
        cfg, args.root, args.dir, args.component
    )
    if not components:
        raise KjError(
            "no components selected; check [components] in kj_test.toml "
            "or pass --dir/--root"
        )

    jobs = effective_jobs(
        args.jobs if args.jobs is not None else cfg["jobs"]
    )
    build_dir = resolve_path(cfg["build_dir"])
    if args.clean and build_dir.exists():
        shutil.rmtree(build_dir)
        log(f"cleaned build directory: {build_dir}")

    kind, destination = report_destination(args.report_dir, cfg)
    if kind == "output":
        destination = make_run_directory(destination)
    elif kind == "dir":
        assert destination is not None
        destination.mkdir(parents=True, exist_ok=True)

    generated = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    cmake = find_cmake()
    ctest = find_ctest(cmake)
    meta = {
        "Generated": generated,
        "CMake": cmake_version(cmake),
        "Components": ", ".join(components),
        "Build directory": str(build_dir),
    }

    log(f"Configuring {len(components)} component(s)...")
    configure_code, configure_output = configure_project(
        cfg, build_dir, components, args.verbose
    )
    if configure_code != 0:
        written = build_failure_report(
            kind,
            destination,
            components,
            "CMake configure",
            configure_output,
            generated,
            meta,
        )
        for path in written:
            log(f"report: {path}")
        raise KjError("CMake configure failed")

    meta["Compiler"] = compiler_from_cache(build_dir)

    log("Building...")
    build_code, build_output = build_project(
        build_dir, jobs, args.verbose
    )
    if build_code != 0:
        written = build_failure_report(
            kind,
            destination,
            components,
            "Build",
            build_output,
            generated,
            meta,
        )
        for path in written:
            log(f"report: {path}")
        raise KjError("build failed")

    tests = enumerate_tests(ctest, build_dir)
    if not tests:
        raise KjError(
            "no tests registered; components must call kj_add_test() "
            "inside if(KJ_TEST_UTIL)"
        )
    regex = selection_regex(tests, args.test)

    junit_source = build_dir / "kjtest-junit.xml"
    if junit_source.exists():
        junit_source.unlink()

    log(f"Running {len(tests)} test(s)...")
    test_code, test_output = run_ctest(
        ctest,
        build_dir,
        jobs,
        regex,
        junit_source,
        args.extra_ctest_args,
        args.verbose,
    )

    cases = parse_junit(junit_source)
    wrote_report = publish_reports(
        kind,
        destination,
        cfg,
        components,
        cases,
        junit_source,
        generated,
        meta,
    )

    if kind == "output" and destination is not None:
        update_latest(destination.parent, destination)
        prune_runs(destination.parent, cfg["keep_runs"])

    for path in wrote_report:
        log(f"report: {path}")

    passed = sum(1 for case in cases if case.status == "PASS")
    failed = sum(1 for case in cases if case.status == "FAIL")
    skipped = sum(1 for case in cases if case.status == "SKIP")
    log(
        f"Total: {len(cases)}  Passed: {passed}  "
        f"Failed: {failed}  Skipped: {skipped}"
    )
    for case in cases:
        log(f"  [{case.status}] {case.name} ({case.duration:.3f} s)")

    if failed > 0 or test_code != 0:
        return EXIT_TEST_FAILURE
    if not cases:
        log("warning: ctest produced no result data")
        return EXIT_TEST_FAILURE
    return EXIT_OK


# ---------------------------------------------------------------------------
# Argument parsing
# ---------------------------------------------------------------------------


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="kjtest",
        description="Build and run host unit tests for kj_sdk components.",
    )
    subparsers = parser.add_subparsers(dest="command")

    run_parser = subparsers.add_parser(
        "run", help="build and run tests (default command)"
    )
    run_parser.add_argument(
        "-c", "--component", action="append", default=[], metavar="NAME",
        help="run only this component (repeatable)",
    )
    run_parser.add_argument(
        "-t", "--test", action="append", default=[], metavar="NAME",
        help="run only this test executable name or component/test name",
    )
    run_parser.add_argument(
        "--root", action="append", default=[], metavar="DIR",
        help="additional component root to scan for this run",
    )
    run_parser.add_argument(
        "--dir", action="append", default=[], metavar="DIR",
        help="additional component directory for this run",
    )
    run_parser.add_argument(
        "--report-dir", default=None, metavar="MODE|PATH",
        help="output (default), component, or a directory path",
    )
    run_parser.add_argument(
        "-j", "--jobs", type=int, default=None, metavar="N",
        help="parallel build/test jobs (0 = CPU cores)",
    )
    run_parser.add_argument(
        "--clean", action="store_true",
        help="delete the build directory before configuring",
    )
    run_parser.add_argument(
        "-v", "--verbose", action="store_true",
        help="print every command that is executed",
    )

    subparsers.add_parser("list", help="list discovered components and tests")

    clean_parser = subparsers.add_parser(
        "clean", help="remove generated build artifacts"
    )
    clean_parser.add_argument(
        "--all", action="store_true",
        help="also remove the report output directory",
    )

    subparsers.add_parser(
        "selftest", help="run kjtest's own end-to-end test suite"
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    reconfigure_stdio()
    raw_args = list(sys.argv[1:] if argv is None else argv)
    if not raw_args:
        raw_args = ["run"]
    elif raw_args[0] not in SUBCOMMANDS and raw_args[0] not in (
        "-h",
        "--help",
    ):
        if raw_args[0].startswith("-"):
            raw_args.insert(0, "run")

    parser = build_parser()
    args, extra = parser.parse_known_args(raw_args)

    if args.command is None:
        parser.print_help()
        return EXIT_ERROR

    try:
        cfg = load_config()

        if args.command == "run":
            args.extra_ctest_args = extra
            return cmd_run(args, cfg)
        if extra:
            parser.error(f"unrecognized arguments: {' '.join(extra)}")
        if args.command == "list":
            return cmd_list(cfg, False)
        if args.command == "clean":
            return cmd_clean(cfg, args.all)
        if args.command == "selftest":
            return cmd_selftest()
        parser.error(f"unknown command: {args.command}")
    except KjError as exc:
        log(f"error: {exc}")
        return EXIT_ERROR
    except KeyboardInterrupt:
        log("interrupted")
        return 130

    return EXIT_ERROR


if __name__ == "__main__":
    sys.exit(main())
