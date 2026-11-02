# -*- coding: utf-8 -*-
"""End-to-end tests for the kjtest CLI. Triggered by `kjtest selftest`."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import textwrap
import unittest
from pathlib import Path

TOOL_DIR = Path(__file__).resolve().parent.parent
CLI = TOOL_DIR / "kjtest.py"
EXAMPLES = TOOL_DIR / "examples"


def run_cli(*args) -> subprocess.CompletedProcess:
    env = os.environ.copy()
    env["PYTHONIOENCODING"] = "utf-8"
    return subprocess.run(
        [sys.executable, str(CLI), *map(str, args)],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        encoding="utf-8",
        errors="backslashreplace",
        env=env,
    )


class KjtestCliTests(unittest.TestCase):
    def test_clean_removes_build_dir(self) -> None:
        result = run_cli("clean")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertFalse((TOOL_DIR / "build").exists())

    def test_component_report_dir(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            copy_dir = Path(tmp) / "kj_crc16_copy"
            shutil.copytree(EXAMPLES / "kj_crc16", copy_dir)

            result = run_cli(
                "run",
                "--dir",
                copy_dir,
                "-c",
                "kj_crc16_copy",
                "--report-dir",
                "component",
            )

            self.assertEqual(result.returncode, 0, result.stdout)
            markdown_path = copy_dir / "test_report.md"
            xml_path = copy_dir / "test_report.xml"
            self.assertTrue(markdown_path.is_file())
            self.assertTrue(xml_path.is_file())
            markdown = markdown_path.read_text(encoding="utf-8")
            self.assertIn("kj_crc16_copy/test_crc16", markdown)
            self.assertIn("PASS", markdown)

    def test_failing_component_exits_1_and_reports_failure(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            component = root / "kj_faildemo"
            (component / "test").mkdir(parents=True)
            (component / "CMakeLists.txt").write_text(
                textwrap.dedent(
                    """\
                    if(KJ_TEST_UTIL)
                        kj_add_test(test_fail SOURCES test/test_fail.c)
                    endif()
                    """
                ),
                encoding="utf-8",
            )
            (component / "test" / "test_fail.c").write_text(
                textwrap.dedent(
                    """\
                    #include "unity.h"

                    void setUp(void) {}
                    void tearDown(void) {}

                    static void test_always_fails(void)
                    {
                        TEST_ASSERT_EQUAL_INT(1, 2);
                    }

                    int main(void)
                    {
                        UNITY_BEGIN();
                        RUN_TEST(test_always_fails);
                        return UNITY_END();
                    }
                    """
                ),
                encoding="utf-8",
            )

            report_dir = root / "report"
            result = run_cli(
                "run",
                "--dir",
                component,
                "-c",
                "kj_faildemo",
                "--report-dir",
                report_dir,
            )

            self.assertEqual(result.returncode, 1, result.stdout)
            summary = (report_dir / "summary.md").read_text(encoding="utf-8")
            self.assertIn("FAIL", summary)
            self.assertIn("kj_faildemo/test_fail", summary)

    def test_list_discovers_component(self) -> None:
        result = run_cli("list")
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assertIn("kj_crc16", result.stdout)

    def test_run_generates_reports(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            report_dir = Path(tmp) / "report"
            result = run_cli(
                "run", "-c", "kj_crc16", "--report-dir", report_dir
            )

            self.assertEqual(result.returncode, 0, result.stdout)
            markdown_path = report_dir / "summary.md"
            xml_path = report_dir / "junit.xml"
            self.assertTrue(markdown_path.is_file())
            self.assertTrue(xml_path.is_file())
            markdown = markdown_path.read_text(encoding="utf-8")
            self.assertIn("kj_crc16/test_crc16", markdown)
            self.assertIn("PASS", markdown)

    def test_unknown_component_exits_2(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            result = run_cli(
                "run",
                "-c",
                "does_not_exist",
                "--report-dir",
                Path(tmp) / "report",
            )
            self.assertEqual(result.returncode, 2, result.stdout)
            self.assertIn("unknown component", result.stdout)


if __name__ == "__main__":
    unittest.main()
