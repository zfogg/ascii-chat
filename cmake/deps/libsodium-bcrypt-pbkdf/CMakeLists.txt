cmake_minimum_required(VERSION 3.30)
project(cached_libsodium_bcrypt_pbkdf LANGUAGES C)

add_library(
  libsodium-bcrypt-pbkdf STATIC "${BCRYPT_SOURCE_DIR}/src/openbsd-compat/bcrypt_pbkdf.c"
                                "${BCRYPT_SOURCE_DIR}/src/openbsd-compat/blowfish.c"
                                "${BCRYPT_SOURCE_DIR}/src/sodium_bcrypt_pbkdf.c")
target_include_directories(
  libsodium-bcrypt-pbkdf
  PRIVATE "${BCRYPT_SOURCE_DIR}/src" "${BCRYPT_COMPAT_INCLUDE_DIR}" ${BCRYPT_SODIUM_INCLUDE_DIRS})
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  target_compile_options(libsodium-bcrypt-pbkdf PRIVATE -Wno-sizeof-array-div)
endif()
if(BCRYPT_SANITIZER_COMPILE_FLAGS)
  target_compile_options(libsodium-bcrypt-pbkdf PRIVATE ${BCRYPT_SANITIZER_COMPILE_FLAGS})
endif()
set_target_properties(
  libsodium-bcrypt-pbkdf PROPERTIES POSITION_INDEPENDENT_CODE ON ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
foreach(_config DEBUG DEV RELEASE RELWITHDEBINFO MINSIZEREL)
  set_target_properties(
    libsodium-bcrypt-pbkdf PROPERTIES "ARCHIVE_OUTPUT_DIRECTORY_${_config}" "${CMAKE_BINARY_DIR}/lib")
endforeach()
