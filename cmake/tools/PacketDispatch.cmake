include_guard(GLOBAL)

function(asciichat_prepare_packet_dispatch)
  set(_dir "${CMAKE_BINARY_DIR}/generated/ascii-chat/network/packet")
  if(NOT TARGET server-dispatch)
    set(_repo "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../..")
    set(_tool_source "${_repo}/src/dispatch_table")
    set(_tool_build "${CMAKE_BINARY_DIR}/dispatch-table-tool")
    if(CMAKE_CROSSCOMPILING)
      include(ExternalProject)
      include("${_repo}/cmake/utils/HostTools.cmake")
      asciichat_host_toolchain(_dispatch_host_cc _dispatch_host_cxx
                               _dispatch_host_cache)
      asciichat_host_linker_cmake_args(_dispatch_host_linker_args)
      set(_exe_suffix "")
      if(CMAKE_HOST_WIN32)
        set(_exe_suffix ".exe")
      endif()
      set(_tool "${_tool_build}/bin/dispatch-table${_exe_suffix}")
      externalproject_add(
        dispatch-table-host
        SOURCE_DIR "${_tool_source}"
        BINARY_DIR "${_tool_build}"
        CONFIGURE_COMMAND
          "${CMAKE_COMMAND}"
          -E
          env
          --unset=CC
          --unset=CXX
          --unset=CFLAGS
          --unset=CXXFLAGS
          --unset=LDFLAGS
          "${CMAKE_COMMAND}"
          -G
          Ninja
          -S
          "<SOURCE_DIR>"
          -B
          "<BINARY_DIR>"
          "-DCMAKE_C_COMPILER=${_dispatch_host_cc}"
          "-DCMAKE_CXX_COMPILER=${_dispatch_host_cxx}"
          -DCMAKE_BUILD_TYPE=Release
          ${_dispatch_host_linker_args}
        BUILD_COMMAND "${CMAKE_COMMAND}" --build "<BINARY_DIR>"
        BUILD_ALWAYS TRUE
        BUILD_BYPRODUCTS "${_tool}"
        INSTALL_COMMAND "")
      set(_tool_target dispatch-table-host)
    else()
      add_subdirectory("${_tool_source}" "${_tool_build}")
      set(_tool "$<TARGET_FILE:dispatch-table>")
      set(_tool_target dispatch-table)
    endif()

    set(_config_dir "${_repo}/lib/network/packet")
    set(_config "${_config_dir}/gen_dispatch.config.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_config}")
    file(READ "${_config}" _mapping)
    string(JSON _packet_header GET "${_mapping}" header)
    cmake_path(
      ABSOLUTE_PATH _packet_header
      BASE_DIRECTORY "${_config_dir}"
      NORMALIZE)
    set(_include "${_dir}/server_dispatch.h")
    add_custom_command(
      OUTPUT "${_include}"
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${_dir}"
      COMMAND "${_tool}" --config "${_config}" --output "${_include}"
      DEPENDS "${_tool}" "${_config}" "${_packet_header}"
      COMMENT "Generating server packet dispatch table"
      VERBATIM)
    add_custom_target(server-dispatch ALL DEPENDS "${_include}")
    add_dependencies(server-dispatch ${_tool_target})
  endif()
endfunction()

function(asciichat_use_packet_dispatch target)
  asciichat_prepare_packet_dispatch()
  add_dependencies(${target} server-dispatch)
  target_include_directories(
    ${target}
    BEFORE
    PRIVATE "${CMAKE_BINARY_DIR}/generated")
endfunction()
