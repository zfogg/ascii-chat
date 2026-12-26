# =============================================================================
# CPack Project Configuration File
# =============================================================================
# This file is processed at CPack runtime (not configure time) and allows
# generator-specific configuration. Variables set here override those from
# the CMakeLists.txt/Install.cmake at packaging time.
#
# Key difference from CMakeLists.txt:
#   - CMakeLists.txt: processed once at configure time
#   - CPackProjectConfig.cmake: processed for EACH generator at package time
#
# This allows different generators to have different install prefixes:
#   - STGZ/TGZ: "/" (relative paths for Homebrew compatibility)
#   - productbuild: "/usr/local" (standard macOS .pkg location)
#   - DEB/RPM: "/usr" (standard Linux FHS location)
# =============================================================================

# STGZ (Self-extracting TGZ) and TGZ (plain tar.gz) should use relative paths
# This creates archives with: bin/ascii-chat, lib/libasciichat.dylib, etc.
# Users can then install to any prefix: ./installer.sh --prefix=/custom/path
# Homebrew uses: --prefix=/opt/homebrew/Cellar/ascii-chat/VERSION
if(CPACK_GENERATOR MATCHES "STGZ|TGZ|TXZ|TBZ2|ZIP")
  set(CPACK_PACKAGING_INSTALL_PREFIX "/")
  message(
    STATUS
      "CPack: ${CPACK_GENERATOR} using install prefix: ${CPACK_PACKAGING_INSTALL_PREFIX}"
  )
endif()

# productbuild (.pkg) should install to /usr/local for standard macOS behavior
# This is the expected location for command-line tools on macOS
if(CPACK_GENERATOR STREQUAL "productbuild")
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr/local")
  message(
    STATUS
      "CPack: ${CPACK_GENERATOR} using install prefix: ${CPACK_PACKAGING_INSTALL_PREFIX}"
  )
endif()

# DEB and RPM should use /usr for Linux FHS compliance
if(CPACK_GENERATOR MATCHES "DEB|RPM")
  set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
  message(
    STATUS
      "CPack: ${CPACK_GENERATOR} using install prefix: ${CPACK_PACKAGING_INSTALL_PREFIX}"
  )
endif()

# Windows installers don't use CPACK_PACKAGING_INSTALL_PREFIX
# They use CPACK_PACKAGE_INSTALL_DIRECTORY instead

if(CPACK_GENERATOR STREQUAL "WIX")
  list(APPEND CPACK_PRE_BUILD_SCRIPTS
       "${CMAKE_CURRENT_LIST_DIR}/WixRuntimeDlls.cmake")
endif()

if(CPACK_GENERATOR STREQUAL "NSIS" AND CPACK_ASCIICHAT_NSIS_SERVICES_SCRIPT)
  string(REPLACE "/" "\\" service_script
         "${CPACK_ASCIICHAT_NSIS_SERVICES_SCRIPT}")
  set(service_hook
      [=[
    InitPluginsDir
    File /oname=$PLUGINSDIR\WindowsServices.ps1 "@service_script@"
    nsExec::ExecToLog '"$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "$PLUGINSDIR\WindowsServices.ps1" -Action @service_action@ -InstallDir "$INSTDIR\."'
    Pop $0
    ${If} $0 != "0"
        SetErrorLevel 1
        MessageBox MB_OK|MB_ICONSTOP "Could not @service_action@ the ascii-chat Windows services. See the installer details for the error." /SD IDOK
        Abort
    ${EndIf}
]=])
  set(service_action Install)
  string(CONFIGURE "${service_hook}" CPACK_NSIS_EXTRA_INSTALL_COMMANDS @ONLY)
  set(service_action Remove)
  string(CONFIGURE "${service_hook}" CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS @ONLY)
endif()
