# Build the installed archive with the source-built libraries used by the
# native linker. Keep the in-tree archive separate so its callers can still
# choose dependencies through their CMake targets.
function(_asciichat_mark_sdk_archives directory)
  get_property(_targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
  get_property(_imported DIRECTORY "${directory}" PROPERTY IMPORTED_TARGETS)
  foreach(_target IN LISTS _targets _imported)
    if(_target STREQUAL "ascii-chat-static-lib"
       OR _target STREQUAL "ascii-chat-macos-sdk" OR NOT TARGET "${_target}")
      continue()
    endif()
    get_target_property(_type "${_target}" TYPE)
    if(_type STREQUAL "STATIC_LIBRARY")
      set_property(
        TARGET "${_target}"
        PROPERTY INTERFACE_ASCIICHAT_SDK_ARCHIVES "$<TARGET_FILE:${_target}>")
    endif()
  endforeach()
  get_property(_children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
  foreach(_child IN LISTS _children)
    _asciichat_mark_sdk_archives("${_child}")
  endforeach()
endfunction()

_asciichat_mark_sdk_archives("${CMAKE_SOURCE_DIR}")
foreach(_target IN ITEMS bearssl-archive rnnoise ngtcp2 ngtcp2-crypto nghttp3)
  if(TARGET "${_target}")
    get_target_property(_type "${_target}" TYPE)
    if(_type STREQUAL "STATIC_LIBRARY")
      set_property(
        TARGET "${_target}"
        PROPERTY INTERFACE_ASCIICHAT_SDK_ARCHIVES "$<TARGET_FILE:${_target}>")
    endif()
  endif()
endforeach()

add_library(ascii-chat-sdk-dependencies INTERFACE)
target_link_libraries(
  ascii-chat-sdk-dependencies
  INTERFACE ascii-chat-static ascii-chat-lib)
set_property(
  TARGET ascii-chat-sdk-dependencies
  PROPERTY TRANSITIVE_LINK_PROPERTIES ASCIICHAT_SDK_ARCHIVES)
set(_sdk_archives
    "$<TARGET_PROPERTY:ascii-chat-sdk-dependencies,INTERFACE_ASCIICHAT_SDK_ARCHIVES>"
)

# ICU renames its C symbols by ABI version. Keep the exact archives chosen
# during compilation so another installed ICU version can coexist.
list(APPEND _sdk_archives "$<TARGET_FILE:ICU::uc>" "$<TARGET_FILE:ICU::data>")
if(NATPMP_LIBRARY)
  list(APPEND _sdk_archives "${NATPMP_LIBRARY}")
endif()
foreach(_dep_target IN ITEMS libassuan libgpg-error libgpg_error)
  if(TARGET "${_dep_target}")
    get_target_property(_dep_libs "${_dep_target}" INTERFACE_LINK_LIBRARIES)
    if(_dep_libs)
      foreach(_dep_lib IN LISTS _dep_libs)
        if(_dep_lib MATCHES "\\.a$" AND EXISTS "${_dep_lib}")
          list(APPEND _sdk_archives "${_dep_lib}")
        endif()
      endforeach()
    endif()
  endif()
endforeach()
# Homebrew's libgpg-error.a is built with NLS and depends on gettext's
# libintl.a.
find_library(
  _sdk_intl_archive
  NAMES libintl.a
  HINTS /opt/homebrew/opt/gettext/lib /usr/local/opt/gettext/lib NO_DEFAULT_PATH
)
if(_sdk_intl_archive
   AND _sdk_intl_archive MATCHES "\\.a$" AND EXISTS "${_sdk_intl_archive}")
  list(APPEND _sdk_archives "${_sdk_intl_archive}")
endif()
set(_sdk_archives "$<REMOVE_DUPLICATES:${_sdk_archives}>")

set(_sdk_library_dir "${CMAKE_LIBRARY_OUTPUT_DIRECTORY}/sdk")
set(_sdk_static_archive "${_sdk_library_dir}/libasciichat.a")
# Bundled archives can contain LLVM bitcode. Use the archiver from the
# selected toolchain so its bitcode reader matches the compiler.
get_filename_component(_sdk_archiver_dir "${CMAKE_AR}" DIRECTORY)
find_program(
  _sdk_libtool
  NAMES llvm-libtool-darwin
  PATHS "${_sdk_archiver_dir}" NO_DEFAULT_PATH)
if(NOT _sdk_libtool)
  set(_sdk_libtool /usr/bin/libtool)
endif()
add_custom_command(
  OUTPUT "${_sdk_static_archive}"
  COMMAND "${CMAKE_COMMAND}" -E make_directory "${_sdk_library_dir}"
  COMMAND
    "${_sdk_libtool}" -static -o "${_sdk_static_archive}.tmp"
    "$<TARGET_FILE:ascii-chat-static-lib>" "${_sdk_archives}"
  COMMAND
    "${CMAKE_COMMAND}" -E rename "${_sdk_static_archive}.tmp"
    "${_sdk_static_archive}"
  DEPENDS
    build-ascii-chat-static-lib "$<TARGET_FILE:ascii-chat-static-lib>"
    "${_sdk_archives}" "${CMAKE_CURRENT_LIST_FILE}"
  COMMAND_EXPAND_LISTS
  VERBATIM
  COMMENT "Merging the macOS SDK and its bundled static dependencies")
add_custom_target(ascii-chat-macos-sdk ALL DEPENDS "${_sdk_static_archive}")
add_dependencies(static-lib ascii-chat-macos-sdk)
