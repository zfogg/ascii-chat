function(asciichat_raplace_host source build result)
  set(tool "${source}/deps/raplace")
  if(NOT EXISTS "${tool}/cmake/Raplace.cmake")
    find_program(git NAMES git REQUIRED NO_CMAKE_FIND_ROOT_PATH)
    execute_process(
      COMMAND "${git}" submodule update --init -- deps/raplace
      WORKING_DIRECTORY "${source}"
      COMMAND_ERROR_IS_FATAL ANY)
  endif()

  set(ASCIICHAT_RAPLACE_EXECUTABLE ""
      CACHE FILEPATH "Path to a prebuilt host Raplace executable")
  set(binary "${ASCIICHAT_RAPLACE_EXECUTABLE}")
  if(NOT binary)
    find_program(
      ASCIICHAT_CARGO_EXECUTABLE
      NAMES cargo
      REQUIRED NO_CMAKE_FIND_ROOT_PATH)
    set(cargo_dir "${build}/raplace/cargo")
    execute_process(
      COMMAND
        "${ASCIICHAT_CARGO_EXECUTABLE}"
        build
        --release
        --locked
        --manifest-path
        "${tool}/Cargo.toml"
        --target-dir
        "${cargo_dir}"
      COMMAND_ERROR_IS_FATAL ANY)
    set(binary "${cargo_dir}/release/raplace")
    if(CMAKE_HOST_WIN32)
      string(APPEND binary ".exe")
    endif()
    if(NOT CMAKE_SCRIPT_MODE_FILE)
      file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${tool}/src/*.rs")
      set_property(
        DIRECTORY
        APPEND
        PROPERTY
          CMAKE_CONFIGURE_DEPENDS "${tool}/Cargo.toml" "${tool}/Cargo.lock"
          "${tool}/cmake/Raplace.cmake" ${sources})
    endif()
  endif()
  set("${result}" "${binary}" PARENT_SCOPE)
endfunction()

function(asciichat_configure_templates source)
  set(output "${CMAKE_BINARY_DIR}/raplace/generated")
  set(ASCIICHAT_OPTION_OUTPUT "${output}" PARENT_SCOPE)
  if(TARGET ascii-chat-template)
    return()
  endif()

  asciichat_raplace_host("${source}" "${CMAKE_BINARY_DIR}" binary)
  set(ASCIICHAT_RAPLACE_HOST "${binary}" PARENT_SCOPE)
  include("${source}/deps/raplace/cmake/Raplace.cmake")
  raplace_add_target(
    ascii-chat-template
    EXECUTABLE
    "${binary}"
    SOURCE_DIR
    "${source}"
    CONFIG_DIR
    ".raplace"
    OUTPUT_DIR
    "${output}"
    OUTPUTS
    ascii-chat/options/value.h
    ascii-chat/options/service.h
    raplace/enum.inc
    raplace/help.inc
    raplace/text.inc
    raplace/service.cmake
    docs/topics/acds.dox)
  set_property(
    DIRECTORY
    APPEND
    PROPERTY
      CMAKE_CONFIGURE_DEPENDS "${source}/.raplace/service.toml"
      "${source}/template/raplace/service.cmake.j2")
  include_directories(BEFORE "${output}")
endfunction()
