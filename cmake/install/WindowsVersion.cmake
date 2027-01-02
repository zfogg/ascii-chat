function(asciichat_version_resource target filename file_type file_version)
  string(REPLACE "." "," file_numbers "${file_version}")
  string(REPLACE "." "," product_numbers "${PROJECT_VERSION}")
  set(resource "${CMAKE_CURRENT_BINARY_DIR}/${target}-version.rc")
  configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/WindowsVersion.rc.in" "${resource}" @ONLY)
  target_sources(${target} PRIVATE "${resource}")
endfunction()

# ascii-chat.exe already embeds its icon and VS_VERSION_INFO from src/ascii-chat.rc.in.
if(TARGET ascii-chat-shared)
  asciichat_version_resource(ascii-chat-shared asciichat.dll VFT_DLL "${ASCIICHAT_LIB_VERSION}")
endif()
