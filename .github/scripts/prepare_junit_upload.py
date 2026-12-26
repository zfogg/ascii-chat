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


if __name__ == "__main__":
    print(",".join(path.as_posix() for path in valid_junit_reports(Path(sys.argv[1]))))
