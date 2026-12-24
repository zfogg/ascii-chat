"""Select complete JUnit files for the Codecov upload."""

from pathlib import Path
import sys
import xml.etree.ElementTree as ET


def valid_junit_reports(directory: Path) -> list[Path]:
    reports = []
    for path in sorted(directory.glob("*.xml")):
        if not path.is_file():
            continue
        try:
            root = ET.parse(path).getroot()
        except (ET.ParseError, OSError) as exc:
            print(f"::warning::Skipping JUnit report {path}: {exc}", file=sys.stderr)
            continue
        if root.tag not in {"testsuite", "testsuites"}:
            print(f"::warning::Skipping non-JUnit report {path}", file=sys.stderr)
            continue
        reports.append(path)
    return reports


def merge_reports(directory: Path) -> Path | None:
    # A comma-separated list of thousands of Catch2 paths exceeds the OS
    # environment limit when Actions passes the files input to Codecov.
    merged = ET.Element("testsuites")
    for path in valid_junit_reports(directory):
        root = ET.parse(path).getroot()
        if root.tag == "testsuite":
            merged.append(root)
        else:
            merged.extend(root.findall("testsuite"))
    if not len(merged):
        return None
    output = directory.parent / "codecov-junit.xml"
    ET.ElementTree(merged).write(output, encoding="utf-8", xml_declaration=True)
    return output


if __name__ == "__main__":
    report = merge_reports(Path(sys.argv[1]))
    if report:
        print(report.as_posix())
