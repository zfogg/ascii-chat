include_guard(GLOBAL)

# Locate the host libraries used by the native defer tool. The Windows archive
# contains only the headers and libraries needed for this tool; it does not
# provide a complete LLVM CMake package.
function(asciichat_find_llvm_development)
  if(TARGET asciichat-llvm-support AND TARGET asciichat-libclang)
    return()
  endif()
  set(_root "${ASCIICHAT_LLVM_DEV_ROOT}")
  if(NOT _root AND DEFINED ENV{ASCIICHAT_LLVM_DEV_ROOT})
    set(_root "$ENV{ASCIICHAT_LLVM_DEV_ROOT}")
  endif()
  if(CMAKE_HOST_WIN32)
    # The compiler/toolchain comes from Scoop LLVM when it is installed.
    # Scoop's compiler package does not always contain the development
    # headers and import libraries used by the native defer host tool, so
    # provision the repository's pinned development archive automatically
    # when that separate payload is missing.
    if(NOT _root)
      find_program(
        _scoop_llvm_clang_cl
        NAMES clang-cl
        PATHS
          "$ENV{USERPROFILE}/scoop/apps/llvm/current/bin" NO_DEFAULT_PATH
          NO_CMAKE_FIND_ROOT_PATH)
      if(_scoop_llvm_clang_cl)
        message(STATUS "Using Scoop LLVM toolchain: ${_scoop_llvm_clang_cl}")
        if(
          EXISTS
          "$ENV{USERPROFILE}/scoop/apps/llvm/current/include/llvm/Support/CommandLine.h"
        )
          set(_root "$ENV{USERPROFILE}/scoop/apps/llvm/current")
        endif()
      else()
        message(
          STATUS
            "Scoop LLVM toolchain not found; using the configured host compiler"
        )
      endif()
    endif()
    if(NOT _root AND DEFINED ENV{ProgramFiles})
      set(_windows_llvm_root "$ENV{ProgramFiles}/LLVM")
      if(EXISTS "${_windows_llvm_root}/include/llvm/Support/CommandLine.h")
        set(_root "${_windows_llvm_root}")
        message(STATUS "Using LLVM development installation: ${_root}")
      endif()
    endif()
    if(NOT _root)
      if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
        set(_suffix "-aarch64")
      else()
        set(_suffix "")
      endif()
      get_filename_component(
        _repo_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.."
        ABSOLUTE)
      set(_root "${_repo_root}/.deps-cache/llvm-dev-23.1.3${_suffix}")
    endif()
    if(NOT EXISTS "${_root}/include/llvm/Support/CommandLine.h")
      get_filename_component(
        _repo_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../.."
        ABSOLUTE)
      set(_installer "${_repo_root}/scripts/install-llvm-dev.ps1")
      if(NOT EXISTS "${_installer}")
        message(
          FATAL_ERROR
            "LLVM development files are missing and the installer was not found: ${_installer}"
        )
      endif()
      message(
        STATUS
          "LLVM development files not found; installing the pinned archive into ${_root}"
      )
      execute_process(
        COMMAND
          powershell.exe
          -NoProfile
          -ExecutionPolicy
          Bypass
          -File
          "${_installer}"
          -Destination
          "${_root}"
        RESULT_VARIABLE _llvm_install_result
        COMMAND_ECHO STDOUT)
      if(NOT _llvm_install_result EQUAL 0)
        message(
          FATAL_ERROR
            "LLVM development archive installation failed with exit code ${_llvm_install_result}"
        )
      endif()
    endif()
    foreach(
      _key
      _llvm_include
      _clang_include
      _llvm_support
      _llvm_demangle
      _clang_library
      _clang_runtime)
      unset(${_key} CACHE)
    endforeach()
    find_path(
      _llvm_include llvm/Support/CommandLine.h
      PATHS "${_root}/include" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    find_path(
      _clang_include clang-c/Index.h
      PATHS "${_root}/include" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    find_library(
      _llvm_support
      NAMES LLVMSupport
      PATHS "${_root}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    find_library(
      _llvm_demangle
      NAMES LLVMDemangle
      PATHS "${_root}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    find_library(
      _clang_library
      NAMES libclang clang
      PATHS "${_root}/lib" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    find_file(
      _clang_runtime
      NAMES libclang.dll
      PATHS "${_root}/bin" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    add_library(asciichat-llvm-support INTERFACE IMPORTED GLOBAL)
    set_property(
      TARGET asciichat-llvm-support
      PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${_llvm_include}")
    set_property(
      TARGET asciichat-llvm-support
      PROPERTY
        INTERFACE_LINK_LIBRARIES
        "${_llvm_support};${_llvm_demangle};advapi32;shell32;ole32;version;ws2_32;dbghelp;bcrypt;ntdll"
    )
    add_library(asciichat-libclang SHARED IMPORTED GLOBAL)
    set_target_properties(
      asciichat-libclang
      PROPERTIES
        IMPORTED_IMPLIB "${_clang_library}" IMPORTED_LOCATION
        "${_clang_runtime}" INTERFACE_INCLUDE_DIRECTORIES "${_clang_include}")
  else()
    if(DEFER_HOST_CXX)
      set(_host_compiler "${DEFER_HOST_CXX}")
    else()
      set(_host_compiler "${CMAKE_CXX_COMPILER}")
    endif()
    get_filename_component(_compiler_real "${_host_compiler}" REALPATH)
    get_filename_component(_compiler_bin "${_compiler_real}" DIRECTORY)
    unset(_llvm_config CACHE)
    if(_root)
      find_program(
        _llvm_config
        NAMES llvm-config
        HINTS "${_root}/bin" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
        REQUIRED)
    else()
      set(_llvm_config "")
      foreach(_scope compiler path)
        foreach(
          _name
          llvm-config
          llvm-config-23
          llvm-config-22
          llvm-config-21
          llvm-config-20
          llvm-config-19)
          unset(_candidate CACHE)
          if(_scope STREQUAL "compiler")
            find_program(
              _candidate
              NAMES "${_name}"
              PATHS "${_compiler_bin}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
          else()
            find_program(_candidate NAMES "${_name}" NO_CMAKE_FIND_ROOT_PATH)
          endif()
          if(_candidate)
            execute_process(
              COMMAND "${_candidate}" --version
              OUTPUT_VARIABLE
                _candidate_version OUTPUT_STRIP_TRAILING_WHITESPACE
              RESULT_VARIABLE _candidate_result)
            if(_candidate_result EQUAL 0
               AND _candidate_version VERSION_GREATER_EQUAL 19)
              set(_llvm_config "${_candidate}")
              break()
            endif()
          endif()
        endforeach()
        if(_llvm_config)
          break()
        endif()
      endforeach()
      if(NOT _llvm_config)
        message(FATAL_ERROR "LLVM 19 or newer llvm-config is required")
      endif()
    endif()
    foreach(_query includedir libdir version)
      execute_process(
        COMMAND "${_llvm_config}" "--${_query}"
        OUTPUT_VARIABLE "_llvm_${_query}" OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _result)
      if(NOT _result EQUAL 0)
        message(FATAL_ERROR "${_llvm_config} --${_query} failed")
      endif()
    endforeach()
    if(_llvm_version VERSION_LESS 19)
      message(
        FATAL_ERROR "LLVM 19 or newer is required; found ${_llvm_version}")
    endif()
    execute_process(
      COMMAND "${_llvm_config}" --libs support --system-libs
      OUTPUT_VARIABLE _llvm_link_flags OUTPUT_STRIP_TRAILING_WHITESPACE
      RESULT_VARIABLE _result)
    if(NOT _result EQUAL 0)
      message(
        FATAL_ERROR
          "${_llvm_config} could not provide support library link flags")
    endif()
    separate_arguments(_llvm_link_flags NATIVE_COMMAND "${_llvm_link_flags}")
    execute_process(
      COMMAND "${_llvm_config}" --has-rtti
      OUTPUT_VARIABLE _llvm_has_rtti OUTPUT_STRIP_TRAILING_WHITESPACE
      RESULT_VARIABLE _result)
    if(NOT _result EQUAL 0)
      message(FATAL_ERROR "${_llvm_config} could not report its RTTI setting")
    endif()
    unset(_clang_include CACHE)
    unset(_clang_library CACHE)
    find_path(
      _clang_include clang-c/Index.h
      HINTS "${_llvm_includedir}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    find_library(
      _clang_library
      NAMES clang libclang
      HINTS "${_llvm_libdir}" NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH
      REQUIRED)
    add_library(asciichat-llvm-support INTERFACE IMPORTED GLOBAL)
    set_property(
      TARGET asciichat-llvm-support
      PROPERTY INTERFACE_INCLUDE_DIRECTORIES "${_llvm_includedir}")
    set_property(
      TARGET asciichat-llvm-support
      PROPERTY INTERFACE_LINK_DIRECTORIES "${_llvm_libdir}")
    set_property(
      TARGET asciichat-llvm-support
      PROPERTY INTERFACE_LINK_LIBRARIES "${_llvm_link_flags}")
    if(_llvm_has_rtti STREQUAL "NO")
      set_property(
        TARGET asciichat-llvm-support
        PROPERTY INTERFACE_COMPILE_OPTIONS "-fno-rtti")
    endif()
    add_library(asciichat-libclang UNKNOWN IMPORTED GLOBAL)
    set_target_properties(
      asciichat-libclang
      PROPERTIES
        IMPORTED_LOCATION "${_clang_library}" INTERFACE_INCLUDE_DIRECTORIES
        "${_clang_include}")
  endif()
endfunction()

# LLVM's official Windows development archives use the release MSVC runtime.
# A host tool must use the same C++ runtime ABI even in a Debug project build.
function(ascii_configure_llvm_host_tool target)
  if(WIN32)
    set_property(TARGET "${target}" PROPERTY MSVC_RUNTIME_LIBRARY MultiThreaded)
    target_compile_definitions("${target}" PRIVATE _ITERATOR_DEBUG_LEVEL=0)
  endif()
endfunction()
