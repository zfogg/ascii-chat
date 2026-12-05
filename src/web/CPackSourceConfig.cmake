# This file will be configured to contain variables for CPack. These variables
# should be set in the CMake list file of the project before CPack module is
# included. The list of available CPACK_xxx variables and their associated
# documentation may be obtained using
#  cpack --help-variable-list
#
# Some variables are common to all generators (e.g. CPACK_PACKAGE_NAME)
# and some are specific to a generator
# (e.g. CPACK_NSIS_EXTRA_INSTALL_COMMANDS). The generator specific variables
# usually begin with CPACK_<GENNAME>_xxxx.

set(CPACK_BUILD_SOURCE_DIRS
    "/home/zfogg/src/github.com/zfogg/ascii-chat/src/web;/home/zfogg/src/github.com/zfogg/ascii-chat/src/web"
)
set(CPACK_CMAKE_GENERATOR "Unix Makefiles")
set(CPACK_COMPONENT_UNSPECIFIED_HIDDEN "TRUE")
set(CPACK_COMPONENT_UNSPECIFIED_REQUIRED "TRUE")
set(CPACK_DEFAULT_PACKAGE_DESCRIPTION_FILE
    "/home/linuxbrew/.linuxbrew/share/cmake/Templates/CPack.GenericDescription.txt"
)
set(CPACK_DEFAULT_PACKAGE_DESCRIPTION_SUMMARY
    "ascii-chat-mirror-wasm built using CMake")
set(CPACK_GENERATOR "TBZ2;TGZ;TXZ;TZ")
set(CPACK_IGNORE_FILES
    "/CVS/;/\\.svn/;/\\.bzr/;/\\.hg/;/\\.git/;\\.swp\$;\\.#;/#"
)
set(CPACK_INNOSETUP_ARCHITECTURE "x64")
set(CPACK_INSTALLED_DIRECTORIES
    "/home/zfogg/src/github.com/zfogg/ascii-chat/src/web;/")
set(CPACK_INSTALL_CMAKE_PROJECTS "")
set(CPACK_INSTALL_PREFIX "/usr/local")
set(CPACK_MODULE_PATH
    "/home/zfogg/src/github.com/zfogg/ascii-chat/.deps-cache/Debug/web/opus-src/cmake"
)
set(CPACK_NSIS_DISPLAY_NAME "ascii-chat-mirror-wasm 0.1.1")
set(CPACK_NSIS_INSTALLER_ICON_CODE "")
set(CPACK_NSIS_INSTALLER_MUI_ICON_CODE "")
set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES")
set(CPACK_NSIS_PACKAGE_NAME "ascii-chat-mirror-wasm 0.1.1")
set(CPACK_NSIS_UNINSTALL_NAME "Uninstall")
set(CPACK_OBJCOPY_EXECUTABLE "/home/linuxbrew/.linuxbrew/bin/llvm-objcopy")
set(CPACK_OBJDUMP_EXECUTABLE "/home/linuxbrew/.linuxbrew/bin/llvm-objdump")
set(CPACK_OUTPUT_CONFIG_FILE
    "/home/zfogg/src/github.com/zfogg/ascii-chat/src/web/CPackConfig.cmake")
set(CPACK_PACKAGE_DEFAULT_LOCATION "/")
set(CPACK_PACKAGE_DESCRIPTION_FILE
    "/home/linuxbrew/.linuxbrew/share/cmake/Templates/CPack.GenericDescription.txt"
)
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "ascii-chat-mirror-wasm built using CMake"
)
set(CPACK_PACKAGE_FILE_NAME "ascii-chat-mirror-wasm-0.1.1-Source")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "ascii-chat-mirror-wasm 0.1.1")
set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "ascii-chat-mirror-wasm 0.1.1")
set(CPACK_PACKAGE_NAME "ascii-chat-mirror-wasm")
set(CPACK_PACKAGE_RELOCATABLE "true")
set(CPACK_PACKAGE_VENDOR "Humanity")
set(CPACK_PACKAGE_VERSION "0.1.1")
set(CPACK_PACKAGE_VERSION_MAJOR "0")
set(CPACK_PACKAGE_VERSION_MINOR "1")
set(CPACK_PACKAGE_VERSION_PATCH "1")
set(CPACK_READELF_EXECUTABLE "/home/linuxbrew/.linuxbrew/bin/llvm-readelf")
set(CPACK_RESOURCE_FILE_LICENSE
    "/home/linuxbrew/.linuxbrew/share/cmake/Templates/CPack.GenericLicense.txt")
set(CPACK_RESOURCE_FILE_README
    "/home/linuxbrew/.linuxbrew/share/cmake/Templates/CPack.GenericDescription.txt"
)
set(CPACK_RESOURCE_FILE_WELCOME
    "/home/linuxbrew/.linuxbrew/share/cmake/Templates/CPack.GenericWelcome.txt")
set(CPACK_RPM_PACKAGE_SOURCES "ON")
set(CPACK_SET_DESTDIR "OFF")
set(CPACK_SOURCE_GENERATOR "TBZ2;TGZ;TXZ;TZ")
set(CPACK_SOURCE_IGNORE_FILES
    "/CVS/;/\\.svn/;/\\.bzr/;/\\.hg/;/\\.git/;\\.swp\$;\\.#;/#"
)
set(CPACK_SOURCE_INSTALLED_DIRECTORIES
    "/home/zfogg/src/github.com/zfogg/ascii-chat/src/web;/")
set(CPACK_SOURCE_OUTPUT_CONFIG_FILE
    "/home/zfogg/src/github.com/zfogg/ascii-chat/src/web/CPackSourceConfig.cmake"
)
set(CPACK_SOURCE_PACKAGE_FILE_NAME "ascii-chat-mirror-wasm-0.1.1-Source")
set(CPACK_SOURCE_RPM "OFF")
set(CPACK_SOURCE_TBZ2 "ON")
set(CPACK_SOURCE_TGZ "ON")
set(CPACK_SOURCE_TOPLEVEL_TAG "Linux-Source")
set(CPACK_SOURCE_TXZ "ON")
set(CPACK_SOURCE_TZ "ON")
set(CPACK_SOURCE_ZIP "OFF")
set(CPACK_STRIP_FILES "")
set(CPACK_SYSTEM_NAME "Linux")
set(CPACK_THREADS "1")
set(CPACK_TOPLEVEL_TAG "Linux-Source")
set(CPACK_WIX_SIZEOF_VOID_P "8")

if(NOT CPACK_PROPERTIES_FILE)
  set(CPACK_PROPERTIES_FILE
      "/home/zfogg/src/github.com/zfogg/ascii-chat/src/web/CPackProperties.cmake"
  )
endif()

if(EXISTS ${CPACK_PROPERTIES_FILE})
  include(${CPACK_PROPERTIES_FILE})
endif()
