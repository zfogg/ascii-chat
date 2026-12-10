# Compute the cheap Git state that determines each cached version command.
function(asciichat_version_render root directory executable)
  file(MAKE_DIRECTORY "${directory}")
  file(LOCK "${directory}/version.lock" GUARD FUNCTION TIMEOUT 30)
  set(ASCIICHAT_SOURCE_DIR "${root}")
  include("${root}/cmake/install/QueryVersion.cmake")
  set(VERSION_GIT "${GIT_EXECUTABLE}")
  set(VERSION_DATE_TAG "${ASCIICHAT_VERSION_DATE_TAG}")
  configure_file(
    "${root}/cmake/install/version.toml.in" "${directory}/version.toml"
    @ONLY)

  asciichat_version_git(head rev-parse --verify HEAD)
  asciichat_version_git(
    refs
    for-each-ref
    "--format=%(refname) %(objectname)"
    "refs/tags/v*"
    "refs/tags/lib"
    "refs/tags/proto"
    "refs/replace")
  asciichat_version_git(dirty diff-index --name-only
                        --ignore-submodules=untracked HEAD --)
  if(head AND NOT dirty STREQUAL "")
    # diff-index may report a timestamp-only edit until Git refreshes its index.
    # diff compares worktree content without counting untracked files.
    asciichat_version_git(dirty diff --name-only --ignore-submodules=untracked
                          HEAD --)
  endif()
  if(NOT dirty STREQUAL "")
    set(dirty true)
  else()
    set(dirty false)
  endif()

  asciichat_version_git(shallow rev-parse --path-format=absolute --git-path
                        shallow)
  set(shallow_digest "")
  if(shallow AND EXISTS "${shallow}")
    file(SHA256 "${shallow}" shallow_digest)
  endif()
  asciichat_version_git(abbrev config --get core.abbrev)
  asciichat_version_git(suffix config --get-all versionsort.suffix)
  file(SHA256 "${root}/cmake/install/QueryVersion.cmake" query_digest)
  set(common "${head}\n${shallow_digest}\n${query_digest}\n")
  string(REPLACE "\n" ";" refs "${refs}")
  set(application_refs "")
  set(library_refs "")
  set(protocol_refs "")
  foreach(ref IN LISTS refs)
    if(ref MATCHES "^refs/tags/v[0-9]")
      string(APPEND application_refs "${ref}\n")
    elseif(ref MATCHES "^refs/tags/lib/v")
      string(APPEND library_refs "${ref}\n")
    elseif(ref MATCHES "^refs/tags/proto/v")
      string(APPEND protocol_refs "${ref}\n")
    elseif(ref MATCHES "^refs/replace/")
      string(APPEND common "${ref}\n")
    endif()
  endforeach()
  set(application "${dirty}\n${abbrev}\n${application_refs}")
  set(library "${suffix}\n${library_refs}")
  file(SHA256 "${root}/cmake/install/ProtocolVersion.txt" protocol_fallback)
  set(protocol "${suffix}\n${protocol_refs}\n${protocol_fallback}")
  set(date "${abbrev}\n${application_refs}\n${VERSION_DATE_TAG}")
  foreach(family application library protocol date)
    set(state "${directory}/${family}.state")
    set(contents "${common}${${family}}")
    # A content-derived filename also changes the watch membership when touching
    # twice on a filesystem with coarse timestamp resolution.
    string(SHA256 fingerprint "${contents}")
    string(CONCAT stamp "${state}." "${fingerprint}")
    if(NOT EXISTS "${stamp}")
      file(GLOB old "${state}.*")
      if(old)
        file(REMOVE ${old})
      endif()
      file(WRITE "${stamp}" "")
    endif()
  endforeach()

  include("${root}/deps/raplace/cmake/Raplace.cmake")
  raplace_render(
    CONFIG_TYPES
    project
    VERIFY_CONTENT
    ALLOW_OVERWRITE
    EXECUTABLE
    "${executable}"
    SOURCE_DIR
    "${root}"
    CONFIG_FILE
    "${directory}/version.toml"
    OUTPUT_DIR
    "${directory}/generated"
    CACHE_DIR
    "${directory}/cache")
  set(ASCIICHAT_VERSION_DATA "${directory}/generated/versions.cmake"
      PARENT_SCOPE)
  set(ASCIICHAT_GIT_HEAD "${head}" PARENT_SCOPE)
  set(ASCIICHAT_GIT_DIRTY "${dirty}" PARENT_SCOPE)
endfunction()
