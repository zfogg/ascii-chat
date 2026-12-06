"""Run each case in a migrated Criterion suite in a fresh process."""

import subprocess
import sys
import tempfile
from pathlib import Path
from xml.etree import ElementTree


def main(binary: str, report: Path) -> int:
    listing = subprocess.run(
        [binary, "--list-tests", "--verbosity", "quiet"],
        check=True,
        text=True,
        capture_output=True,
    )
    cases = listing.stdout.splitlines()
    if not cases:
        raise RuntimeError(f"{binary} did not list any test cases")

    results = ElementTree.Element("testsuites")
    failed = False
    with tempfile.TemporaryDirectory(prefix="ascii-chat-catch2-") as directory:
        case_report = Path(directory) / "case.xml"
        for case in cases:
            case_report.unlink(missing_ok=True)
            # Catch2 uses backslashes to escape special characters in a test filter.
            test_filter = ''.join(
                '\\' + char if char in r'\,*?[]' else char for char in case
            )
            result = subprocess.run(
                [binary, f'"{test_filter}"', "--reporter", f"junit::out={case_report}"]
            )
            try:
                case_suites = ElementTree.parse(case_report).getroot()
                results.extend(case_suites)
            except (FileNotFoundError, ElementTree.ParseError):
                suite = ElementTree.SubElement(
                    results, "testsuite", name=Path(binary).stem, tests="1", errors="1"
                )
                test = ElementTree.SubElement(suite, "testcase", name=case)
                ElementTree.SubElement(
                    test, "error", message=f"Test exited without a report ({result.returncode})"
                )
                failed = True
                print(f"{case}: exited without a test report ({result.returncode})", file=sys.stderr)
            if result.returncode:
                failed = True
                print(f"{case}: failed ({result.returncode})", file=sys.stderr)

    report.parent.mkdir(parents=True, exist_ok=True)
    ElementTree.ElementTree(results).write(report, encoding="utf-8", xml_declaration=True)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1], Path(sys.argv[2])))
