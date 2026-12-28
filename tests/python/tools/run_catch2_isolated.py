"""Run each case in a migrated Criterion suite in a fresh process."""

import ctypes
import subprocess
import sys
import tempfile
from pathlib import Path
from xml.etree import ElementTree


def _disable_windows_error_dialogs() -> None:
    if sys.platform != "win32":
        return
    # Inherited by child test processes so missing-DLL or crash hard errors
    # terminate immediately instead of stalling CTest on a modal dialog.
    sem_failcriticalerrors = 0x0001
    sem_nogpfaulterrorbox = 0x0002
    sem_noopenfileerrorbox = 0x8000
    ctypes.windll.kernel32.SetErrorMode(
        sem_failcriticalerrors | sem_nogpfaulterrorbox | sem_noopenfileerrorbox
    )


def _format_returncode(returncode: int) -> str:
    if sys.platform == "win32" and (returncode < 0 or returncode >= 0x80000000):
        return f"{returncode} (0x{returncode & 0xFFFFFFFF:08x})"
    return str(returncode)


def run_cases(binary: str, report: Path, *, env=None, timeout=None) -> int:
    _disable_windows_error_dialogs()
    listing = subprocess.run(
        [binary, "--list-tests", "--verbosity", "quiet"],
        check=True,
        text=True,
        capture_output=True,
        env=env,
        timeout=timeout,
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
            test_filter = "".join(
                "\\" + char if char in r"\,*?[]" else char for char in case
            )
            command = [
                binary,
                f'"{test_filter}"',
                "--reporter",
                f"junit::out={case_report}",
            ]
            try:
                result = subprocess.run(command, env=env, timeout=timeout)
                returncode = result.returncode
                error = (
                    f"Test exited without a report ({_format_returncode(returncode)})"
                )
            except subprocess.TimeoutExpired:
                returncode = 1
                error = f"Test timed out after {timeout} seconds"
            try:
                case_suites = ElementTree.parse(case_report).getroot()
                results.extend(case_suites)
            except (FileNotFoundError, ElementTree.ParseError):
                suite = ElementTree.SubElement(
                    results, "testsuite", name=Path(binary).stem, tests="1", errors="1"
                )
                test = ElementTree.SubElement(suite, "testcase", name=case)
                ElementTree.SubElement(test, "error", message=error)
                failed = True
                print(f"{case}: {error}", file=sys.stderr)
            if returncode:
                failed = True
                print(
                    f"{case}: failed ({_format_returncode(returncode)})",
                    file=sys.stderr,
                )

    report.parent.mkdir(parents=True, exist_ok=True)
    ElementTree.ElementTree(results).write(
        report, encoding="utf-8", xml_declaration=True
    )
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(run_cases(sys.argv[1], Path(sys.argv[2])))
