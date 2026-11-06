#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""kjlint - run clang-tidy over kj_sdk components.

The run reads the compilation database produced by test_util
(test_util/build/compile_commands.json), so component sources and the
configuration variants used by the tests are analyzed with the real flags.

Only production files under components/<name>/{include,src,config} are
reported. Test translation units are still analyzed because header-only
components (for example kj_common and kj_log) only exist as includes of their
tests; diagnostics located under a test/ directory are discarded.

Requires Python 3.11+ (tomllib) and clang-tidy in PATH (or --clang-tidy).
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import re
import shutil
import subprocess
import sys
import time
import tomllib
from collections import Counter
from dataclasses import dataclass
from pathlib import Path

TOOL_DIR = Path(__file__).resolve().parent
ROOT = TOOL_DIR.parent
COMPONENTS_DIR = ROOT / "components"
TEST_UTIL_DIR = ROOT / "test_util"
TEST_CONFIG = TEST_UTIL_DIR / "kj_test.toml"
DEFAULT_BUILD_DIR = TEST_UTIL_DIR / "build"

EXIT_OK = 0
EXIT_FINDINGS = 1
EXIT_ERROR = 2

# Components that are never linted, even if they gain a CMakeLists.txt later.
ALWAYS_EXCLUDED = {"kj_third_part"}

# clang-tidy prints one diagnostic header per finding. Source excerpts and
# "note: expanded from macro" lines do not match and are ignored.
DIAGNOSTIC_RE = re.compile(
    r"^(?P<file>.+?):(?P<line>\d+):(?P<column>\d+): "
    r"(?P<severity>warning|error|remark): (?P<message>.*?)"
    r"(?: \[(?P<check>[^\]]+)\])?$"
)


class KjlintError(Exception):
    """Configuration, usage or tool error (exit code 2)."""


@dataclass(frozen=True)
class Diagnostic:
    file: Path
    line: int
    column: int
    severity: str
    message: str
    check: str


@dataclass
class TuResult:
    file: Path
    diagnostics: list[Diagnostic]
    failures: list[str]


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


def absolute_path(value: str | Path) -> Path:
    path = Path(value)
    if not path.is_absolute():
        path = ROOT / path
    return path.resolve()


def display_path(path: Path) -> str:
    try:
        return path.resolve().relative_to(ROOT).as_posix()
    except ValueError:
        return path.resolve().as_posix()


def effective_jobs(value: int) -> int:
    if value < 0:
        raise KjlintError("jobs must be >= 0 (0 means auto)")
    if value == 0:
        return os.cpu_count() or 1
    return value


# ---------------------------------------------------------------------------
# Configuration and discovery
# ---------------------------------------------------------------------------


def load_lint_config() -> tuple[Path, set[str]]:
    build_dir = DEFAULT_BUILD_DIR
    excluded = set(ALWAYS_EXCLUDED)

    if TEST_CONFIG.is_file():
        try:
            with TEST_CONFIG.open("rb") as handle:
                raw = tomllib.load(handle)
        except tomllib.TOMLDecodeError as exc:
            raise KjlintError(f"invalid {TEST_CONFIG.name}: {exc}") from exc

        build = raw.get("build", {})
        value = Path(str(build.get("build_dir", "build")))
        build_dir = value if value.is_absolute() else TEST_UTIL_DIR / value

        components = raw.get("components", {})
        excluded.update(str(name) for name in components.get("exclude", []))

    return build_dir.resolve(), excluded


def discover_components(excluded: set[str]) -> dict[str, Path]:
    if not COMPONENTS_DIR.is_dir():
        raise KjlintError(f"components directory not found: {COMPONENTS_DIR}")

    components: dict[str, Path] = {}
    for entry in sorted(COMPONENTS_DIR.iterdir()):
        if not entry.is_dir() or entry.name in excluded:
            continue
        if not (entry / "CMakeLists.txt").is_file():
            continue
        components[entry.name] = entry.resolve()

    if not components:
        raise KjlintError("no lintable components found under components/")
    return components


def component_of(path: Path, components: dict[str, Path]) -> str | None:
    try:
        relative = path.resolve().relative_to(COMPONENTS_DIR.resolve())
    except ValueError:
        return None
    if not relative.parts:
        return None
    name = relative.parts[0]
    return name if name in components else None


def is_test_file(path: Path, component_dir: Path) -> bool:
    try:
        relative = path.resolve().relative_to(component_dir.resolve())
    except ValueError:
        return False
    return any(part == "test" for part in relative.parts[:-1])


# ---------------------------------------------------------------------------
# Tool and compilation database
# ---------------------------------------------------------------------------


def find_clang_tidy(explicit: str | None) -> str:
    candidate = explicit or os.environ.get("CLANG_TIDY") or "clang-tidy"
    path = Path(candidate)
    if path.is_file():
        return str(path.resolve())

    found = shutil.which(candidate)
    if found:
        return found

    raise KjlintError(
        "clang-tidy not found. Install it and make sure it is in PATH, "
        "or pass --clang-tidy <path>."
    )


def clang_tidy_version(executable: str, verbose: bool) -> str:
    command = [executable, "--version"]
    if verbose:
        log("+ " + " ".join(command))
    try:
        process = subprocess.run(
            command,
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="backslashreplace",
        )
    except OSError as exc:
        raise KjlintError(f"failed to run clang-tidy: {exc}") from exc

    if process.returncode != 0:
        raise KjlintError(
            "clang-tidy --version failed:\n" + (process.stderr or "").strip()
        )

    lines = (process.stdout or "").strip().splitlines()
    return lines[0] if lines else "clang-tidy"


def ensure_compile_commands(db_path: Path, configure: bool, verbose: bool) -> None:
    if db_path.is_file():
        return

    if not configure:
        raise KjlintError(
            f"compilation database not found: {db_path}\n"
            "Run 'python test_util/kjtest.py list' first, or pass --configure."
        )

    command = [sys.executable, str(TEST_UTIL_DIR / "kjtest.py"), "list"]
    if verbose:
        log("+ " + " ".join(command))
    try:
        process = subprocess.run(command, cwd=str(ROOT))
    except OSError as exc:
        raise KjlintError(f"failed to run test_util/kjtest.py: {exc}") from exc
    if process.returncode != 0 or not db_path.is_file():
        raise KjlintError("failed to generate compile_commands.json")


def load_translation_units(
    db_path: Path, components: dict[str, Path]
) -> set[Path]:
    try:
        with db_path.open(encoding="utf-8") as handle:
            entries = json.load(handle)
    except (OSError, json.JSONDecodeError) as exc:
        raise KjlintError(f"failed to read {db_path}: {exc}") from exc

    if not isinstance(entries, list):
        raise KjlintError(f"invalid compilation database: {db_path}")

    files: set[Path] = set()
    for entry in entries:
        if not isinstance(entry, dict) or "file" not in entry:
            continue
        path = absolute_path(str(entry["file"]))
        if component_of(path, components) is not None:
            files.add(path)
    return files


def git_changed_files(base: str) -> set[Path]:
    commands = [
        ["diff", "--name-only", "-z", "--diff-filter=ACMR", base],
        ["ls-files", "-z", "--others", "--exclude-standard"],
    ]
    changed: set[Path] = set()

    for arguments in commands:
        command = [
            "git",
            "-C",
            str(ROOT),
            "-c",
            "core.quotepath=false",
            *arguments,
        ]
        try:
            process = subprocess.run(
                command,
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="backslashreplace",
            )
        except OSError as exc:
            raise KjlintError(f"failed to run git: {exc}") from exc

        if process.returncode != 0:
            raise KjlintError(
                "git failed: " + " ".join(command) + "\n" + (process.stderr or "").strip()
            )

        changed.update(
            absolute_path(item) for item in (process.stdout or "").split("\0") if item
        )

    return changed


def prefer_production_translation_units(
    tus: set[Path],
    components: dict[str, Path],
    include_tests: bool,
) -> set[Path]:
    """Drop test TUs when the component has production TUs.

    Analyzer findings from a test TU can point into a production .c file (the
    bug is in the test's setup path, but the reported location is the function
    being analyzed). Running only production TUs keeps the "tests are not part
    of the lint verdict" promise. Header-only components have no production TU,
    so their test TUs remain the only way to analyze the headers.
    """
    if include_tests:
        return tus

    by_component: dict[str, set[Path]] = {}
    for tu in tus:
        name = component_of(tu, components)
        if name is not None:
            by_component.setdefault(name, set()).add(tu)

    result: set[Path] = set()
    for name, component_tus in by_component.items():
        production = {
            tu
            for tu in component_tus
            if not is_test_file(tu, components[name])
        }
        result.update(production if production else component_tus)
    return result


def select_translation_units(
    all_tus: set[Path],
    selected: set[str],
    components: dict[str, Path],
    args: argparse.Namespace,
) -> set[Path]:
    tus = {tu for tu in all_tus if component_of(tu, components) in selected}
    if not args.changed:
        return prefer_production_translation_units(
            tus, components, args.include_tests
        )

    changed = git_changed_files(args.base)
    if (ROOT / ".clang-tidy").resolve() in changed:
        return prefer_production_translation_units(
            tus, components, args.include_tests
        )

    result: set[Path] = set()
    for path in changed:
        name = component_of(path, components)
        if name is None or name not in selected:
            continue

        component_dir = components[name]

        # Tests are not part of the lint verdict. A header change still needs
        # all test translation units, because they may be the only place where
        # that header is analyzed.
        if is_test_file(path, component_dir) and not args.include_tests:
            continue

        is_header = path.suffix.lower() in {".h", ".hpp"}
        affects_all = is_header or path.name == "CMakeLists.txt"
        if affects_all or path not in all_tus:
            result.update(
                tu for tu in tus if component_of(tu, components) == name
            )
        else:
            result.add(path)

    return prefer_production_translation_units(
        result, components, args.include_tests
    )


# ---------------------------------------------------------------------------
# clang-tidy invocation
# ---------------------------------------------------------------------------


def make_header_filter(components: set[str], include_tests: bool) -> str:
    names = "|".join(re.escape(name) for name in sorted(components))
    if include_tests:
        return rf".*[\\/]components[\\/]({names})[\\/].*"
    # Only production subtrees participate. In particular, test/ must be
    # excluded from --fix: a naming diagnostic in a fake test header can
    # otherwise rewrite references in production code (for example renaming
    # FreeRTOS API calls).
    return rf".*[\\/]components[\\/]({names})[\\/](include|src|config)[\\/].*"


def build_command(
    executable: str,
    db_path: Path,
    translation_unit: Path,
    header_filter: str,
    args: argparse.Namespace,
) -> list[str]:
    command = [
        executable,
        "-p",
        str(db_path),
        "--quiet",
        f"--header-filter={header_filter}",
        # The database carries -Werror from the test build. Lint findings are
        # not build errors here; keep compiler diagnostics visible as warnings.
        "--extra-arg=-Wno-error",
        # Stable absolute paths make parser output easy to filter and dedupe.
        "--extra-arg=-fdiagnostics-absolute-paths",
        "--extra-arg=-fno-color-diagnostics",
    ]
    if args.warnings_as_errors:
        command.append("--warnings-as-errors=*")
    if args.fix:
        command.append("--fix")
    # The source file must be positional. Everything after "--" is forwarded to
    # the compiler, so appending the source there makes clang-tidy report
    # "no input files specified". Compiler options already go through
    # --extra-arg above, so no separator is needed.
    command.append(str(translation_unit))
    return command


def parse_diagnostics(output: str) -> list[Diagnostic]:
    diagnostics: list[Diagnostic] = []
    for line in output.splitlines():
        match = DIAGNOSTIC_RE.match(line)
        if not match:
            continue

        path = Path(match.group("file").strip())
        if not path.is_absolute():
            path = ROOT / path

        diagnostics.append(
            Diagnostic(
                file=path.resolve(),
                line=int(match.group("line")),
                column=int(match.group("column")),
                severity=match.group("severity"),
                message=match.group("message"),
                check=match.group("check") or "",
            )
        )
    return diagnostics


def run_translation_unit(
    translation_unit: Path,
    executable: str,
    db_path: Path,
    header_filter: str,
    args: argparse.Namespace,
) -> TuResult:
    command = build_command(
        executable, db_path, translation_unit, header_filter, args
    )
    if args.verbose:
        log("+ " + " ".join(command))

    try:
        process = subprocess.run(
            command,
            cwd=str(ROOT),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="backslashreplace",
        )
    except OSError as exc:
        return TuResult(translation_unit, [], [str(exc)])

    stdout = process.stdout or ""
    stderr = process.stderr or ""
    output = stdout + ("\n" + stderr if stderr else "")
    diagnostics = parse_diagnostics(output)

    failures: list[str] = []
    if process.returncode > 1:
        failures.append(f"clang-tidy exited with {process.returncode}")
    if process.returncode != 0 and not diagnostics:
        failures.append("clang-tidy reported a failure without diagnostics")
    if "Error while processing" in output and not diagnostics:
        failures.append("clang-tidy could not parse the translation unit")
    if failures:
        excerpt = "\n".join(output.strip().splitlines()[:12])
        if excerpt:
            failures.append(excerpt)

    return TuResult(translation_unit, diagnostics, failures)


# ---------------------------------------------------------------------------
# Reporting
# ---------------------------------------------------------------------------


def filter_diagnostics(
    diagnostics: list[Diagnostic],
    components: dict[str, Path],
    selected: set[str],
    include_tests: bool,
) -> list[Diagnostic]:
    result: list[Diagnostic] = []
    for diagnostic in diagnostics:
        name = component_of(diagnostic.file, components)
        if name is None or name not in selected:
            continue
        if not include_tests and is_test_file(diagnostic.file, components[name]):
            continue
        result.append(diagnostic)
    return result


def deduplicate(diagnostics: list[Diagnostic]) -> list[Diagnostic]:
    unique: dict[tuple, Diagnostic] = {}
    for diagnostic in diagnostics:
        key = (
            diagnostic.file,
            diagnostic.line,
            diagnostic.column,
            diagnostic.severity,
            diagnostic.message,
            diagnostic.check,
        )
        unique.setdefault(key, diagnostic)
    return sorted(
        unique.values(),
        key=lambda item: (
            str(item.file).lower(),
            item.line,
            item.column,
            item.check,
            item.message,
        ),
    )


def render_report(
    version: str,
    tu_count: int,
    components: dict[str, Path],
    selected: set[str],
    diagnostics: list[Diagnostic],
    failures: list[tuple[Path, list[str]]],
    elapsed: float,
) -> str:
    lines = [
        f"kjlint: {version}",
        f"kjlint: {tu_count} translation unit(s), {len(selected)} component(s)",
    ]

    if diagnostics:
        lines.append("")
        for diagnostic in diagnostics:
            suffix = f" [{diagnostic.check}]" if diagnostic.check else ""
            lines.append(
                f"{display_path(diagnostic.file)}:{diagnostic.line}:"
                f"{diagnostic.column}: {diagnostic.severity}: "
                f"{diagnostic.message}{suffix}"
            )

    if failures:
        lines.append("")
        lines.append(f"kjlint: clang-tidy failed for {len(failures)} translation unit(s):")
        for file, messages in failures:
            lines.append(f"  {display_path(file)}")
            for message in messages:
                for line in message.splitlines():
                    lines.append(f"    {line}")

    lines.append("")
    if diagnostics:
        check_counts = Counter(
            diagnostic.check or "<compiler>" for diagnostic in diagnostics
        )
        component_counts = Counter(
            component_of(diagnostic.file, components) or "<unknown>"
            for diagnostic in diagnostics
        )
        lines.append(
            f"kjlint: {len(diagnostics)} diagnostic(s) in "
            f"{len({diagnostic.file for diagnostic in diagnostics})} file(s)"
        )
        for name, count in sorted(component_counts.items()):
            lines.append(f"  {name}: {count}")
        lines.append("  by check:")
        for name, count in sorted(check_counts.items()):
            lines.append(f"    {name}: {count}")
    else:
        lines.append("kjlint: clean")

    if failures:
        lines.append(f"kjlint: {len(failures)} translation unit(s) could not be analyzed")

    lines.append(f"kjlint: finished in {elapsed:.1f}s")
    return "\n".join(lines) + "\n"


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="kjlint",
        description=(
            "Run clang-tidy over kj_sdk components. The compilation database "
            "is read from test_util/build/compile_commands.json."
        ),
    )
    parser.add_argument(
        "-c",
        "--component",
        action="append",
        default=[],
        metavar="NAME",
        help="lint only this component (may be repeated)",
    )
    parser.add_argument(
        "--changed",
        action="store_true",
        help="lint components touched since --base (default HEAD)",
    )
    parser.add_argument(
        "--base",
        default="HEAD",
        metavar="REV",
        help="git revision used by --changed (default: HEAD)",
    )
    parser.add_argument(
        "--include-tests",
        action="store_true",
        help="analyze test translation units and include test/ diagnostics",
    )
    parser.add_argument(
        "--fix",
        action="store_true",
        help="apply clang-tidy fixes (runs sequentially; review the diff)",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=0,
        metavar="N",
        help="parallel clang-tidy processes (0 = CPU cores)",
    )
    parser.add_argument(
        "--configure",
        action="store_true",
        help="generate compile_commands.json when it is missing",
    )
    parser.add_argument(
        "--build-dir",
        metavar="DIR",
        help="build directory holding compile_commands.json",
    )
    parser.add_argument(
        "--clang-tidy",
        metavar="PATH",
        help="path to clang-tidy (default: PATH or CLANG_TIDY)",
    )
    parser.add_argument(
        "--warnings-as-errors",
        action="store_true",
        help="pass --warnings-as-errors=* to clang-tidy",
    )
    parser.add_argument(
        "--output",
        metavar="FILE",
        help="also write the report to FILE",
    )
    parser.add_argument(
        "-v",
        "--verbose",
        action="store_true",
        help="print every clang-tidy command",
    )
    return parser


def cmd_lint(args: argparse.Namespace) -> int:
    started = time.monotonic()

    build_dir, excluded = load_lint_config()
    if args.build_dir:
        build_dir = Path(args.build_dir).expanduser().resolve()

    components = discover_components(excluded)
    selected = set(args.component) if args.component else set(components)

    unknown = selected - set(components)
    if unknown:
        raise KjlintError(
            "unknown component(s): "
            + ", ".join(sorted(unknown))
            + "\nknown components: "
            + ", ".join(sorted(components))
        )

    executable = find_clang_tidy(args.clang_tidy)
    version = clang_tidy_version(executable, args.verbose)

    db_path = build_dir / "compile_commands.json"
    ensure_compile_commands(db_path, args.configure, args.verbose)

    all_tus = load_translation_units(db_path, components)
    tus = select_translation_units(all_tus, selected, components, args)
    if not tus:
        if args.changed:
            log("kjlint: no changed component translation units")
        else:
            log("kjlint: no component translation units found")
        return EXIT_OK

    if args.fix:
        log("kjlint: fix mode runs sequentially; review the diff before committing")
        jobs = 1
    else:
        jobs = effective_jobs(args.jobs)

    header_filter = make_header_filter(selected, args.include_tests)
    results: list[TuResult] = []
    failures: list[tuple[Path, list[str]]] = []

    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = {
            pool.submit(
                run_translation_unit,
                translation_unit,
                executable,
                db_path,
                header_filter,
                args,
            ): translation_unit
            for translation_unit in sorted(tus)
        }
        for future in concurrent.futures.as_completed(futures):
            translation_unit = futures[future]
            try:
                results.append(future.result())
            except Exception as exc:  # pragma: no cover - defensive
                failures.append((translation_unit, [str(exc)]))

    diagnostics: list[Diagnostic] = []
    for result in results:
        diagnostics.extend(result.diagnostics)
        if result.failures:
            failures.append((result.file, result.failures))

    diagnostics = filter_diagnostics(
        diagnostics, components, selected, args.include_tests
    )
    diagnostics = deduplicate(diagnostics)
    compile_errors = [
        diagnostic for diagnostic in diagnostics if diagnostic.severity == "error"
    ]

    report = render_report(
        version,
        len(tus),
        components,
        selected,
        diagnostics,
        failures,
        time.monotonic() - started,
    )
    log(report.rstrip())

    if args.output:
        output_path = Path(args.output).expanduser().resolve()
        try:
            output_path.parent.mkdir(parents=True, exist_ok=True)
            output_path.write_text(report, encoding="utf-8")
        except OSError as exc:
            raise KjlintError(f"failed to write {output_path}: {exc}") from exc

    if failures or compile_errors:
        return EXIT_ERROR
    return EXIT_FINDINGS if diagnostics else EXIT_OK


def main(argv: list[str] | None = None) -> int:
    reconfigure_stdio()
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return cmd_lint(args)
    except KjlintError as exc:
        print(f"kjlint: error: {exc}", file=sys.stderr)
        return EXIT_ERROR
    except KeyboardInterrupt:
        print("kjlint: interrupted", file=sys.stderr)
        return EXIT_ERROR


if __name__ == "__main__":
    raise SystemExit(main())
