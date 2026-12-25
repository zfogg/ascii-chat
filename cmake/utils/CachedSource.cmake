include_guard(GLOBAL)

# Copy a vendored checkout before applying platform-specific patches. The
# content key includes local edits and patch revisions, so a changed checkout
# receives a fresh copy without modifying or deleting an existing cache entry.
function(asciichat_cached_source_copy output source name)
  cmake_parse_arguments(PARSE_ARGV 3 COPY "" "" "PATCHES")
  if(NOT DEPENDENCY_CACHE_SRC_DIR)
    message(
      FATAL_ERROR
        "DEPENDENCY_CACHE_SRC_DIR must be initialized before caching sources")
  endif()
  if(NOT name MATCHES "^[a-z0-9][a-z0-9.-]*$")
    message(FATAL_ERROR "Invalid cached source name: ${name}")
  endif()
  find_program(_cached_source_git git REQUIRED)
  file(
    GLOB_RECURSE
    _files
    RELATIVE
    "${source}"
    LIST_DIRECTORIES
    FALSE
    "${source}/*")
  list(SORT _files)
  set(_identity "cached-source-v1")
  foreach(_file IN LISTS _files)
    if(
      _file
      MATCHES
      "(^|/)(\\.git|build|install|\\.deps-cache|\\.venv|\\.ruff_cache|\\.pytest_cache|__pycache__|node_modules)(/|$)"
      OR
      _file
      MATCHES
      "(^|/)[^/]+\\.egg-info(/|$)"
      OR
      _file
      MATCHES
      "\\.(o|obj|a|lib|dll|so|dylib|pyc)$")
      continue()
    endif()
    file(SHA256 "${source}/${_file}" _hash)
    string(APPEND _identity "|${_file}:${_hash}")
  endforeach()
  foreach(_patch IN LISTS COPY_PATCHES)
    file(SHA256 "${_patch}" _hash)
    string(APPEND _identity "|patch:${_hash}")
  endforeach()
  string(SHA256 _identity "${_identity}")
  string(SUBSTRING "${_identity}" 0 20 _identity)
  set(_cache "${DEPENDENCY_CACHE_SRC_DIR}/${name}")
  set(_final "${_cache}/${_identity}")
  file(MAKE_DIRECTORY "${_cache}")
  file(LOCK "${_cache}/.populate.lock" GUARD FUNCTION TIMEOUT 300)
  if(NOT EXISTS "${_final}/.complete")
    if(EXISTS "${_final}")
      message(FATAL_ERROR "Incomplete cached source entry: ${_final}")
    endif()
    string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef _nonce)
    set(_stage "${_cache}/.populate-${_nonce}")
    set(_work "${_stage}/${name}")
    set(_pristine "${_stage}/pristine")
    file(MAKE_DIRECTORY "${_work}" "${_pristine}")
    file(
      COPY
      "${source}/"
      DESTINATION
      "${_work}"
      PATTERN
      ".git"
      EXCLUDE
      PATTERN
      "build"
      EXCLUDE
      PATTERN
      "install"
      EXCLUDE
      PATTERN
      ".deps-cache"
      EXCLUDE
      PATTERN
      ".venv"
      EXCLUDE
      PATTERN
      ".ruff_cache"
      EXCLUDE
      PATTERN
      ".pytest_cache"
      EXCLUDE
      PATTERN
      "__pycache__"
      EXCLUDE
      PATTERN
      "node_modules"
      EXCLUDE
      PATTERN
      "*.egg-info"
      EXCLUDE
      PATTERN
      "*.pyc"
      EXCLUDE
      PATTERN
      "*.o"
      EXCLUDE
      PATTERN
      "*.obj"
      EXCLUDE
      PATTERN
      "*.a"
      EXCLUDE
      PATTERN
      "*.lib"
      EXCLUDE
      PATTERN
      "*.dll"
      EXCLUDE
      PATTERN
      "*.so"
      EXCLUDE
      PATTERN
      "*.dylib"
      EXCLUDE)
    execute_process(
      COMMAND "${_cached_source_git}" -C "${source}" rev-parse --show-toplevel
      RESULT_VARIABLE _git_root_result
      OUTPUT_VARIABLE _git_root OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    cmake_path(ABSOLUTE_PATH source NORMALIZE OUTPUT_VARIABLE _source_absolute)
    if(_git_root_result EQUAL 0)
      cmake_path(ABSOLUTE_PATH _git_root NORMALIZE)
    endif()
    if(_git_root_result EQUAL 0 AND _git_root STREQUAL _source_absolute)
      execute_process(
        COMMAND
          "${_cached_source_git}"
          -C
          "${source}"
          archive
          --format=tar
          -o
          "${_stage}/pristine.tar"
          HEAD
        RESULT_VARIABLE _result ERROR_QUIET)
    else()
      set(_result 1)
    endif()
    if(NOT _result STREQUAL "0")
      # Source distributions may not contain Git metadata. Preserve their
      # existing contents rather than guessing which edits are local patches.
      file(
        COPY
        "${source}/"
        DESTINATION
        "${_pristine}"
        PATTERN
        ".git"
        EXCLUDE
        PATTERN
        "build"
        EXCLUDE
        PATTERN
        "install"
        EXCLUDE
        PATTERN
        ".deps-cache"
        EXCLUDE
        PATTERN
        ".venv"
        EXCLUDE
        PATTERN
        ".ruff_cache"
        EXCLUDE
        PATTERN
        ".pytest_cache"
        EXCLUDE
        PATTERN
        "__pycache__"
        EXCLUDE
        PATTERN
        "node_modules"
        EXCLUDE
        PATTERN
        "*.egg-info"
        EXCLUDE
        PATTERN
        "*.pyc"
        EXCLUDE
        PATTERN
        "*.o"
        EXCLUDE
        PATTERN
        "*.obj"
        EXCLUDE
        PATTERN
        "*.a"
        EXCLUDE
        PATTERN
        "*.lib"
        EXCLUDE
        PATTERN
        "*.dll"
        EXCLUDE
        PATTERN
        "*.so"
        EXCLUDE
        PATTERN
        "*.dylib"
        EXCLUDE)
    else()
      execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar xf "${_stage}/pristine.tar"
        WORKING_DIRECTORY "${_pristine}"
        COMMAND_ERROR_IS_FATAL ANY)
    endif()
    foreach(_dir "${_work}" "${_pristine}")
      execute_process(
        COMMAND "${_cached_source_git}" init -q "${_dir}"
        COMMAND_ERROR_IS_FATAL ANY)
    endforeach()
    # Earlier builds may have patched the checkout in place. Reverse a patch
    # only when it is present locally but absent from the committed source.
    foreach(_patch IN LISTS COPY_PATCHES)
      execute_process(
        COMMAND "${_cached_source_git}" apply --reverse --check "${_patch}"
        WORKING_DIRECTORY "${_work}"
        RESULT_VARIABLE _work_has_patch OUTPUT_QUIET ERROR_QUIET)
      execute_process(
        COMMAND "${_cached_source_git}" apply --reverse --check "${_patch}"
        WORKING_DIRECTORY "${_pristine}"
        RESULT_VARIABLE _commit_has_patch OUTPUT_QUIET ERROR_QUIET)
      if(_work_has_patch EQUAL 0 AND NOT _commit_has_patch EQUAL 0)
        execute_process(
          COMMAND "${_cached_source_git}" apply --reverse "${_patch}"
          WORKING_DIRECTORY "${_work}"
          COMMAND_ERROR_IS_FATAL ANY)
      endif()
    endforeach()
    file(WRITE "${_stage}/.complete" "${_identity}\n")
    file(RENAME "${_stage}" "${_final}")
  endif()
  set(${output} "${_final}/${name}" PARENT_SCOPE)
endfunction()
