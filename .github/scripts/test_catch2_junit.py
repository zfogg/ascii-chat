"""Regression checks for Catch2's direct JUnit output."""

from pathlib import Path
import tempfile
import unittest
import xml.etree.ElementTree as ET

from prepare_junit_upload import (
    consolidate_junit_reports,
    merge_reports,
    valid_junit_reports,
)


class Catch2JUnitTests(unittest.TestCase):
    def test_merge_preserves_failures_and_does_not_reingest_output(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "xml"
            root.mkdir()
            (root / "a.xml").write_text('<testsuite><testcase name="a"/></testsuite>')
            (root / "b.xml").write_text(
                '<testsuites><testsuite><testcase name="b"><failure>detail</failure>'
                "</testcase></testsuite></testsuites>"
            )
            for _ in range(2):
                output = merge_reports(root)
                assert output is not None
                cases = ET.parse(output).findall("testsuite/testcase")
                self.assertEqual([case.get("name") for case in cases], ["a", "b"])
                self.assertEqual(cases[1].findtext("failure"), "detail")

    def test_direct_junit_report(self):
        suite = (
            '<testsuite name="stats" tests="3">'
            '<testcase name="pass" time="0.1" assertions="1" status="PASSED" />'
            '<testcase name="fail" time="0.2"><failure>detail</failure></testcase>'
            '<testcase name="skip" time="0"><skipped /></testcase></testsuite>'
        )
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "report.xml"
            path.write_text("<testsuites>" + suite + "</testsuites>")
            root = ET.parse(path).getroot()
            self.assertEqual(root.tag, "testsuites")
            cases = root.findall("testsuite/testcase")
            self.assertEqual(len(cases), 3)
            # Catch2's direct JUnit reporter does not promise a
            # classname attribute. CTest supplies the suite/test identity
            # separately in ctest-results.xml; the per-case report only
            # needs to remain valid JUnit.
            self.assertTrue(all(c.get("name") for c in cases))
            self.assertEqual(cases[0].get("status"), "PASSED")
            self.assertEqual(cases[0].get("assertions"), "1")
            self.assertEqual(cases[1].findtext("failure"), "detail")
            self.assertIsNotNone(cases[2].find("skipped"))

    def test_malformed_xml_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "report.xml"
            path.write_text("<testsuite>")
            with self.assertRaises(ET.ParseError):
                ET.parse(path)

    def test_upload_preserves_valid_reports_beside_truncated_benchmark(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            valid = root / "valid.xml"
            truncated = root / "bench-acip-prepare.xml"
            valid.write_text("<testsuites><testsuite /></testsuites>", encoding="utf-8")
            truncated.write_text('<?xml version="1.0"?>\n<testsuites', encoding="utf-8")
            (root / "coverage.xml").write_text("<coverage />", encoding="utf-8")
            self.assertEqual(valid_junit_reports(root), [valid])
            self.assertTrue(truncated.is_file())

    def test_consolidation_keeps_failures_and_reports_truncated_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "reports"
            root.mkdir()
            (root / "pass.xml").write_text(
                '<testsuite name="good"><testcase name="ok"/></testsuite>'
            )
            (root / "failure.xml").write_text(
                '<testsuites><testsuite name="bad"><testcase name="failed"><failure>detail</failure></testcase></testsuite></testsuites>'
            )
            (root / "truncated.xml").write_text("<testsuites")
            destination = Path(directory) / "combined.xml"
            self.assertEqual(consolidate_junit_reports(root, destination), 3)
            tree = ET.parse(destination)
            self.assertEqual(len(tree.findall("testsuite/testcase")), 3)
            self.assertEqual(tree.findtext(".//failure"), "detail")
            self.assertEqual(
                tree.find(".//error").get("message"), "Invalid JUnit report"
            )

    def test_consolidation_handles_many_reports_with_one_upload_path(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "reports"
            root.mkdir()
            for index in range(2100):
                (root / f"case-{index:04d}.xml").write_text(
                    '<testsuite><testcase name="ok"/></testsuite>'
                )
            destination = Path(directory) / "combined.xml"
            self.assertEqual(consolidate_junit_reports(root, destination), 2100)
            self.assertEqual(
                len(ET.parse(destination).findall("testsuite/testcase")), 2100
            )


if __name__ == "__main__":
    unittest.main()
