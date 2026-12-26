/**
 * @file
 * @ingroup main
 */

/**
 * @weakgroup main
 * @{
 */

#include "windows_service.h"

#include <ascii-chat/common.h>
#include <ascii-chat/log/log.h>
#include <libplatform/windows_compat.h>
#include <stdio.h>
#include <stdlib.h>
#include <winsvc.h>

static SERVICE_STATUS_HANDLE service_handle;
static SERVICE_STATUS service_status = {.dwServiceType =
                                            SERVICE_WIN32_OWN_PROCESS};
static SRWLOCK service_lock = SRWLOCK_INIT;
static int service_argc;
static char **service_argv;
static int (*service_run)(int, char **);
static void (*service_stop)(void);
static int service_exit_code = ERROR_INVALID_STATE;

// The caller holds service_lock after registering the control handler.
static void service_report(DWORD state, int exit_code) {
  bool pending =
      state == SERVICE_START_PENDING || state == SERVICE_STOP_PENDING;
  service_status.dwCurrentState = state;
  service_status.dwControlsAccepted =
      state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN
                               : 0;
  service_status.dwWin32ExitCode =
      exit_code ? ERROR_SERVICE_SPECIFIC_ERROR : NO_ERROR;
  service_status.dwServiceSpecificExitCode = (DWORD)exit_code;
  service_status.dwCheckPoint = pending ? 1 : 0;
  service_status.dwWaitHint = pending ? 30000 : 0;
  SetServiceStatus(service_handle, &service_status);
}

static DWORD WINAPI service_control(DWORD control, DWORD event_type,
                                    LPVOID event_data, LPVOID context) {
  (void)event_type;
  (void)event_data;
  (void)context;
  if (control == SERVICE_CONTROL_INTERROGATE)
    return NO_ERROR;
  if (control != SERVICE_CONTROL_STOP && control != SERVICE_CONTROL_SHUTDOWN)
    return ERROR_CALL_NOT_IMPLEMENTED;

  AcquireSRWLockExclusive(&service_lock);
  if (service_status.dwCurrentState == SERVICE_RUNNING) {
    service_report(SERVICE_STOP_PENDING, 0);
    service_stop();
  }
  ReleaseSRWLockExclusive(&service_lock);
  return NO_ERROR;
}

bool windows_service_is_active(void) { return service_handle != NULL; }

void windows_service_ready(void) {
  if (!windows_service_is_active())
    return;
  AcquireSRWLockExclusive(&service_lock);
  if (service_status.dwCurrentState == SERVICE_START_PENDING)
    service_report(SERVICE_RUNNING, 0);
  ReleaseSRWLockExclusive(&service_lock);
}

static void service_finished(void) {
  AcquireSRWLockExclusive(&service_lock);
  service_report(SERVICE_STOPPED, service_exit_code);
  ReleaseSRWLockExclusive(&service_lock);
}

static void WINAPI service_main(DWORD argc, LPWSTR *argv) {
  if (!argc)
    return;
  AcquireSRWLockExclusive(&service_lock);
  service_handle =
      RegisterServiceCtrlHandlerExW(argv[0], service_control, NULL);
  if (!service_handle) {
    ReleaseSRWLockExclusive(&service_lock);
    return;
  }
  service_report(SERVICE_START_PENDING, 0);
  ReleaseSRWLockExclusive(&service_lock);

  // Report STOPPED after the normal application atexit cleanup releases
  // resources.
  if (atexit(service_finished) != 0) {
    service_finished();
    return;
  }
  // Services have no console. Give the existing headless paths valid streams.
  FILE *stream;
  if (freopen_s(&stream, "NUL", "r", stdin) ||
      freopen_s(&stream, "NUL", "w", stdout) ||
      freopen_s(&stream, "NUL", "w", stderr)) {
    service_exit_code = ERROR_FILE_OPERATION;
  } else {
    service_exit_code = service_run(service_argc, service_argv);
  }
  AcquireSRWLockExclusive(&service_lock);
  if (service_status.dwCurrentState == SERVICE_RUNNING)
    service_report(SERVICE_STOP_PENDING, 0);
  ReleaseSRWLockExclusive(&service_lock);
  exit(service_exit_code);
}

int windows_service_dispatch(int argc, char **argv, int (*run)(int, char **),
                             void (*stop)(void)) {
  service_argc = argc;
  service_argv = argv;
  service_run = run;
  service_stop = stop;
  wchar_t service_name[] =
      L""; // The SCM ignores this table name for own-process services.
  const SERVICE_TABLE_ENTRYW table[] = {{service_name, service_main},
                                        {NULL, NULL}};
  if (!StartServiceCtrlDispatcherW(table)) {
    DWORD error = GetLastError();
    log_error("Cannot connect to the Windows Service Control Manager (Windows "
              "error %lu)",
              (unsigned long)error);
  }
  return service_exit_code;
}

/** @} */
