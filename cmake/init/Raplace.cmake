function(asciichat_configure_templates source)
  if(TARGET ascii-chat-template)
    return()
  endif()

  set(tool "${source}/deps/replace")
  set(ASCIICHAT_RAPLACE_EXECUTABLE "" CACHE FILEPATH "Path to a prebuilt host Raplace executable")
  set(binary "${ASCIICHAT_RAPLACE_EXECUTABLE}")
  if(NOT binary)
    find_program(ASCIICHAT_CARGO_EXECUTABLE NAMES cargo REQUIRED NO_CMAKE_FIND_ROOT_PATH)
    set(cargo_dir "${CMAKE_BINARY_DIR}/raplace/cargo")
    execute_process(
      COMMAND "${ASCIICHAT_CARGO_EXECUTABLE}" build --release --locked
        --manifest-path "${tool}/Cargo.toml" --target-dir "${cargo_dir}"
      COMMAND_ERROR_IS_FATAL ANY)
    set(binary "${cargo_dir}/release/raplace")
    if(CMAKE_HOST_WIN32)
      string(APPEND binary ".exe")
    endif()
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${tool}/src/*.rs")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      "${tool}/Cargo.toml" "${tool}/Cargo.lock" "${tool}/cmake/Raplace.cmake" ${sources})
  endif()

  include("${tool}/cmake/Raplace.cmake")
  set(output "${CMAKE_BINARY_DIR}/raplace/generated")
  set(browser "web/packages/shared/src/wasm/catalog.ts")
  raplace_add_target(ascii-chat-template
    EXECUTABLE "${binary}"
    SOURCE_DIR "${source}"
    OUTPUT_DIR "${output}"
    OUTPUTS ascii-chat/options/value.h raplace/enum.inc raplace/help.inc "${browser}")
  # Browser-only builds also consume a checked-in snapshot.
  add_custom_target(ascii-chat-template-browser
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${output}/${browser}" "${source}/${browser}"
    VERBATIM)
  add_dependencies(ascii-chat-template-browser ascii-chat-template)
  include_directories(BEFORE "${output}")
  set(ASCIICHAT_OPTION_OUTPUT "${output}" PARENT_SCOPE)
  set(ASCIICHAT_RAPLACE_HOST "${binary}" PARENT_SCOPE)
endfunction()
