# A Clang musl toolchain for packaged musl SDKs and optional complete sysroots.
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/../utils/MuslValidation.cmake")
set(CMAKE_SYSTEM_NAME Linux)
if(NOT CMAKE_SYSTEM_PROCESSOR)
  set(CMAKE_SYSTEM_PROCESSOR "${CMAKE_HOST_SYSTEM_PROCESSOR}")
  if(NOT CMAKE_SYSTEM_PROCESSOR)
    execute_process(
      COMMAND uname -m
      OUTPUT_VARIABLE CMAKE_SYSTEM_PROCESSOR OUTPUT_STRIP_TRAILING_WHITESPACE
      COMMAND_ERROR_IS_FATAL ANY)
  endif()
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm64|aarch64|ARM64)$")
  set(MUSL_ARCH aarch64)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
  set(MUSL_ARCH x86_64)
else()
  message(
    FATAL_ERROR "Unsupported musl architecture: ${CMAKE_SYSTEM_PROCESSOR}")
endif()
set(MUSL_TARGET "${MUSL_ARCH}-linux-musl" CACHE STRING "musl target")
if(NOT DEPENDENCY_CACHE_SRC_DIR OR NOT DEPENDENCY_CACHE_BUILD_DIR)
  message(
    FATAL_ERROR
      "Resolve the dependency cache target directories before loading the musl toolchain"
  )
endif()
if(DEPENDENCY_CACHE_ROOT)
  # The GCC wrappers are executed as separate processes during compiler probes.
  set(ENV{DEPENDENCY_CACHE_ROOT} "${DEPENDENCY_CACHE_ROOT}")
endif()
if(DEPENDENCY_CACHE_SRC_DIR)
  set(ENV{DEPENDENCY_CACHE_SRC_DIR} "${DEPENDENCY_CACHE_SRC_DIR}")
endif()
if(CMAKE_C_COMPILER MATCHES "(^|/)(gcc|g(cc)?-[0-9]+|musl-gcc-wrapper\\.sh)$")
  set(_asciichat_wrapper_dir "${DEPENDENCY_CACHE_BUILD_DIR}/gcc/toolchain")
  file(MAKE_DIRECTORY "${_asciichat_wrapper_dir}")
  string(REPLACE "'" "'\"'\"'" _asciichat_cache_root_shell
         "${DEPENDENCY_CACHE_ROOT}")
  string(REPLACE "'" "'\"'\"'" _asciichat_cache_src_shell
         "${DEPENDENCY_CACHE_SRC_DIR}")
  foreach(_asciichat_driver IN ITEMS gcc g++)
    set(_asciichat_wrapper
        "${CMAKE_CURRENT_LIST_DIR}/musl-${_asciichat_driver}-wrapper.sh")
    string(REPLACE "'" "'\"'\"'" _asciichat_wrapper_shell
           "${_asciichat_wrapper}")
    configure_file(
      "${CMAKE_CURRENT_LIST_DIR}/musl-cache-wrapper.sh.in"
      "${_asciichat_wrapper_dir}/musl-${_asciichat_driver}-wrapper.sh"
      @ONLY
        FILE_PERMISSIONS
        OWNER_READ
        OWNER_WRITE
        OWNER_EXECUTE
        GROUP_READ
        GROUP_EXECUTE
        WORLD_READ
        WORLD_EXECUTE)
  endforeach()
  set(_asciichat_musl_gcc "${_asciichat_wrapper_dir}/musl-gcc-wrapper.sh")
  set(_asciichat_gxx "${_asciichat_wrapper_dir}/musl-g++-wrapper.sh")
  set(CMAKE_C_COMPILER "${_asciichat_musl_gcc}"
      CACHE FILEPATH "GCC musl C compiler" FORCE)
  set(CMAKE_CXX_COMPILER "${_asciichat_gxx}"
      CACHE FILEPATH "GCC C++ compiler" FORCE)
  set(MUSL_GCC_RUNTIME_DIR "${DEPENDENCY_CACHE_BUILD_DIR}/gcc/runtime"
      CACHE PATH "Cached Alpine GCC runtime libraries" FORCE)
  file(GLOB _asciichat_libstdcpp_roots LIST_DIRECTORIES true
       "${DEPENDENCY_CACHE_SRC_DIR}/libstdcxx/usr/include/c++/*")
  list(SORT _asciichat_libstdcpp_roots)
  if(_asciichat_libstdcpp_roots)
    list(GET _asciichat_libstdcpp_roots 0 MUSL_LIBSTDCPP_INCLUDE_DIR)
  endif()
  if(MUSL_LIBSTDCPP_INCLUDE_DIR)
    file(GLOB _asciichat_libstdcpp_target_roots LIST_DIRECTORIES true
         "${MUSL_LIBSTDCPP_INCLUDE_DIR}/*-linux-musl")
    list(SORT _asciichat_libstdcpp_target_roots)
    list(GET _asciichat_libstdcpp_target_roots 0
         MUSL_LIBSTDCPP_TARGET_INCLUDE_DIR)
  endif()
  set(_asciichat_ssp_nonshared "${MUSL_GCC_RUNTIME_DIR}/libssp_nonshared.a")
  execute_process(
    COMMAND "${_asciichat_musl_gcc}" -print-file-name=include
    OUTPUT_VARIABLE
      MUSL_GCC_BUILTIN_INCLUDE_DIR OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
  set(MUSL_GCC_FIXED_INCLUDE_DIR
      "${MUSL_GCC_BUILTIN_INCLUDE_DIR}/../include-fixed")
  if(NOT EXISTS "${_asciichat_ssp_nonshared}")
    find_program(_asciichat_ar NAMES ar llvm-ar REQUIRED)
    file(MAKE_DIRECTORY "${MUSL_GCC_RUNTIME_DIR}")
    execute_process(
      COMMAND "${_asciichat_ar}" rcs "${_asciichat_ssp_nonshared}"
      COMMAND_ERROR_IS_FATAL ANY)
  endif()
else()
  find_program(CMAKE_C_COMPILER NAMES clang REQUIRED)
  find_program(CMAKE_CXX_COMPILER NAMES clang++ REQUIRED)
  set(CMAKE_C_COMPILER_TARGET "${MUSL_TARGET}")
  set(CMAKE_CXX_COMPILER_TARGET "${MUSL_TARGET}")
endif()
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

if(ASCIICHAT_MUSL_SYSROOT)
  set(CMAKE_SYSROOT "${ASCIICHAT_MUSL_SYSROOT}")
  set(_musl_include_paths "${CMAKE_SYSROOT}/usr/include"
      "${CMAKE_SYSROOT}/include")
  set(_musl_lib_paths "${CMAKE_SYSROOT}/usr/lib" "${CMAKE_SYSROOT}/lib")
else()
  set(_musl_include_paths /usr/lib/musl/include /usr/include/${MUSL_TARGET}
      /usr/${MUSL_TARGET}/include /usr/lib/${MUSL_TARGET}/include)
  set(_musl_lib_paths /usr/lib/musl/lib /usr/lib/${MUSL_TARGET}
      /usr/${MUSL_TARGET}/lib64)
endif()
find_path(
  MUSL_INCLUDE_DIR stdlib.h
  PATHS ${_musl_include_paths} NO_DEFAULT_PATH
  REQUIRED)
find_path(MUSL_LIBDIR libc.a PATHS ${_musl_lib_paths} NO_DEFAULT_PATH REQUIRED)

include("${CMAKE_CURRENT_LIST_DIR}/MuslFlags.cmake")
asciichat_musl_compile_flags(_musl_c_flags _musl_cxx_flags)
string(APPEND CMAKE_C_FLAGS_INIT " ${_musl_c_flags}")
string(APPEND CMAKE_CXX_FLAGS_INIT " ${_musl_cxx_flags}")

if(NOT CMAKE_LINKER_TYPE)
  if(CMAKE_C_COMPILER MATCHES "musl-gcc|(^|/)(gcc|g(cc)?-[0-9]+)$")
    set(CMAKE_LINKER_TYPE BFD CACHE STRING "musl linker type")
  else()
    set(CMAKE_LINKER_TYPE LLD CACHE STRING "musl linker type")
  endif()
endif()

if(CMAKE_C_COMPILER MATCHES "musl-gcc|(^|/)(gcc|g(cc)?-[0-9]+)$")
  set(_musl_exe_link
      "-static-pie -nostdlib -L\"${MUSL_GCC_RUNTIME_DIR}\" -L\"${MUSL_LIBDIR}\" \"${MUSL_LIBDIR}/rcrt1.o\" \"${MUSL_LIBDIR}/crti.o\""
  )
  set(_musl_shared_link
      "-nostdlib -L\"${MUSL_LIBDIR}\" \"${MUSL_LIBDIR}/crti.o\"")
  execute_process(
    COMMAND "${CMAKE_C_COMPILER}" -print-libgcc-file-name
    OUTPUT_VARIABLE _musl_libgcc OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY)
else()
  set(_musl_exe_link
      "-static-pie -nostdlib -nostdlib++ -L\"${MUSL_LIBDIR}\" \"${MUSL_LIBDIR}/rcrt1.o\" \"${MUSL_LIBDIR}/crti.o\""
  )
  set(_musl_shared_link
      "-nostdlib -nostdlib++ -L\"${MUSL_LIBDIR}\" \"${MUSL_LIBDIR}/crti.o\"")
endif()
string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " ${_musl_exe_link}")
string(APPEND CMAKE_SHARED_LINKER_FLAGS_INIT " ${_musl_shared_link}")
string(APPEND CMAKE_MODULE_LINKER_FLAGS_INIT " ${_musl_shared_link}")
if(_musl_libgcc)
  set(CMAKE_C_STANDARD_LIBRARIES_INIT
      "\"${_musl_libgcc}\" -lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
else()
  set(CMAKE_C_STANDARD_LIBRARIES_INIT "-lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
endif()
set(CMAKE_CXX_STANDARD_LIBRARIES_INIT "${CMAKE_C_STANDARD_LIBRARIES_INIT}")
# Do not inherit the host compiler's GCC runtime libraries into musl links.
# Clang/LLVM's compiler-rt archive is selected explicitly by the musl linker
# contract; libgcc_s is neither available nor permitted in the final binary.
set(CMAKE_C_STANDARD_LIBRARIES "-lc -lm \"${MUSL_LIBDIR}/crtn.o\"")
set(CMAKE_CXX_STANDARD_LIBRARIES "${CMAKE_C_STANDARD_LIBRARIES}")

# Programs execute on the host; headers, libraries and packages belong to the
# target.
list(
  APPEND
  CMAKE_FIND_ROOT_PATH
  "${MUSL_LIBDIR}"
  "${MUSL_INCLUDE_DIR}"
  "${DEPENDENCY_CACHE_SRC_DIR}"
  "${DEPENDENCY_CACHE_BUILD_DIR}"
  "${DEPENDENCY_CACHE_BUILD_DIR}/installed")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
list(
  APPEND
  CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
  MUSL_TARGET
  MUSL_INCLUDE_DIR
  MUSL_LIBDIR
  ASCIICHAT_MUSL_SYSROOT
  DEPENDENCY_CACHE_DIR
  DEPENDENCY_CACHE_ROOT
  DEPENDENCY_CACHE_SRC_DIR
  DEPENDENCY_CACHE_BUILD_DIR
  KERNEL_HEADERS_DIR)
