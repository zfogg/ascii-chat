/**
 * @file
 * @ingroup testing
 * @brief Suppress modal Windows CRT, abort, and loader dialogs in test binaries
 *
 * Unattended Windows Debug test runs link the Debug CRT (ucrtbased.dll), whose
 * default report mode for _CRT_ASSERT and _CRT_ERROR opens a modal MessageBox
 * that stalls CTest until the test timeout expires. Redirect CRT diagnostics
 * to stderr and suppress system error dialogs while preserving
 * _CALL_REPORTFAULT so Windows Error Reporting LocalDumps captures minidumps.
 */

#ifdef _WIN32
#include <crtdbg.h>
#include <stdlib.h>
#include <windows.h>

static void asciichat_configure_windows_nonmodal_crt(void) {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX |
               SEM_NOOPENFILEERRORBOX);
  _set_error_mode(_OUT_TO_STDERR);
  _set_abort_behavior(_CALL_REPORTFAULT, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
  _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
  _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
}

#if defined(__clang__) || defined(__GNUC__)
__attribute__((constructor(101))) static void
asciichat_init_windows_nonmodal_crt(void) {
  asciichat_configure_windows_nonmodal_crt();
}
#elif defined(_MSC_VER)
#pragma section(".CRT$XCU", read)
__declspec(allocate(".CRT$XCU")) static void (
    *asciichat_windows_nonmodal_crt_init)(void) =
    asciichat_configure_windows_nonmodal_crt;
#endif
#endif
