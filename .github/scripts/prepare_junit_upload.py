"""Consolidate JUnit files without hiding malformed reports."""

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


def consolidate_junit_reports(directory: Path, destination: Path) -> int:
    """Write one bounded-size-path report, retaining invalid files as errors."""
    combined = ET.Element("testsuites")
    count = 0
    for path in sorted(directory.glob("*.xml")):
        if not path.is_file() or path.resolve() == destination.resolve():
            continue
        count += 1
        try:
            root = ET.parse(path).getroot()
            if root.tag not in {"testsuite", "testsuites"}:
                raise ValueError(f"unexpected root element {root.tag!r}")
            if root.tag == "testsuite":
                combined.append(root)
            else:
                combined.extend(root.findall("testsuite"))
        except (ET.ParseError, OSError, ValueError) as exc:
            suite = ET.SubElement(
                combined, "testsuite", name="invalid-junit", tests="1", errors="1"
            )
            case = ET.SubElement(suite, "testcase", name=path.name)
            ET.SubElement(case, "error", message="Invalid JUnit report").text = str(exc)
    if count:
        destination.parent.mkdir(parents=True, exist_ok=True)
        ET.ElementTree(combined).write(
            destination, encoding="utf-8", xml_declaration=True
        )
    return count


def merge_reports(directory: Path) -> Path | None:
    output = directory.parent / "codecov-junit.xml"
    return output if consolidate_junit_reports(directory, output) else None


if __name__ == "__main__":
    source, output = Path(sys.argv[1]), Path(sys.argv[2])
    if consolidate_junit_reports(source, output):
        print(output.as_posix())
