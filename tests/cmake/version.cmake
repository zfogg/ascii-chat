cmake_minimum_required(VERSION 3.30)

# Exercise the generated script without application dependencies or a compiler
# toolchain.
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
if(NOT DEFINED VERSION_TEST_BINARY_DIR)
  set(VERSION_TEST_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/version-test")
endif()
cmake_path(ABSOLUTE_PATH VERSION_TEST_BINARY_DIR NORMALIZE)
if(VERSION_TEST_RAPLACE)
  cmake_path(
    CONVERT "${VERSION_TEST_RAPLACE}"
    TO_CMAKE_PATH_LIST VERSION_TEST_RAPLACE
    NORMALIZE)
endif()
find_program(GIT_EXECUTABLE git REQUIRED)
foreach(variable VERSION PROJECT_VERSION_OVERRIDE SOURCE_COMMIT)
  unset(ENV{${variable}})
endforeach()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef run_id)
set(fixture "${VERSION_TEST_BINARY_DIR}/${run_id}")
file(MAKE_DIRECTORY "${fixture}/cmake/install" "${fixture}/deps/raplace/cmake"
     "${fixture}/.raplace")
file(WRITE "${fixture}/.raplace/config.toml" "# fixture root marker\n")
file(COPY "${REPO_ROOT}/cmake/install/template" DESTINATION
     "${fixture}/cmake/install")
foreach(file QueryVersion.cmake ProtocolVersion.cmake VersionState.cmake
        version.toml.in)
  configure_file(
    "${REPO_ROOT}/cmake/install/${file}" "${fixture}/cmake/install/${file}"
    COPYONLY)
endforeach()
file(
  APPEND "${fixture}/cmake/install/QueryVersion.cmake"
  "\nif(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)\n"
  "  file(APPEND \"${fixture}/command-runs.log\" \"\${KIND}\\n\")\n" "endif()\n"
)
configure_file(
  "${REPO_ROOT}/deps/raplace/cmake/Raplace.cmake"
  "${fixture}/deps/raplace/cmake/Raplace.cmake"
  COPYONLY)
if(NOT VERSION_TEST_RAPLACE)
  include("${REPO_ROOT}/deps/raplace/cmake/Raplace.cmake")
  raplace_prepare_host(VERSION_TEST_RAPLACE PACKAGE_DIR
                       "${REPO_ROOT}/deps/raplace")
endif()
file(WRITE "${fixture}/cmake/install/ProtocolVersion.txt" "proto/v2.4.0\n")
file(WRITE "${fixture}/probe.c"
     "/* Tracked fixture for staged and unstaged changes. */\n")
file(
  WRITE "${fixture}/CMakeLists.txt"
  "cmake_minimum_required(VERSION 3.30)\ninclude(\"${REPO_ROOT}/cmake/install/Version.cmake\")\nset(ASCIICHAT_SOURCE_DIR \"\${CMAKE_CURRENT_SOURCE_DIR}\")\nset(ASCIICHAT_RAPLACE_EXECUTABLE \"${VERSION_TEST_RAPLACE}\")\nversion_detect()\nproject(version_probe VERSION \${PROJECT_VERSION_FROM_GIT} LANGUAGES NONE)\nif(VERSION_TEST_NO_GIT)\n  set(GIT_EXECUTABLE \"${CMAKE_COMMAND}/missing-git\")\nendif()\nversion_setup_targets()\nfile(APPEND \"\${CMAKE_BINARY_DIR}/configure.log\" \"configured\\n\")\n"
)

function(run)
  execute_process(
    COMMAND ${ARGV}
    WORKING_DIRECTORY "${fixture}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error)
  if(NOT result EQUAL 0)
    message(
      FATAL_ERROR "Command failed (${result}): ${ARGV}\n${output}\n${error}")
  endif()
endfunction()

function(check_version name expected)
  set(build "${fixture}-build-${name}")
  run(
    "${CMAKE_COMMAND}"
    -S
    "${fixture}"
    -B
    "${build}"
    -G
    Ninja
    -DCMAKE_BUILD_TYPE=Release
    ${ARGN})
  run("${CMAKE_COMMAND}" --build "${build}" --target generate_version)
  file(READ "${build}/generated/ascii-chat/version.h" header)
  foreach(component VERSION_STRING GIT_VERSION)
    string(REGEX MATCH "#define ASCII_CHAT_${component} \"([^\"]*)\"" match
           "${header}")
    set(${component} "${CMAKE_MATCH_1}")
  endforeach()
  string(
    REGEX MATCH "ASCII_CHAT_VERSION_TAG \"([^\"]*)\" ASCII_CHAT_GIT_VERSION"
    match "${header}")
  set(actual "v${VERSION_STRING}${CMAKE_MATCH_1}${GIT_VERSION}")
  if(NOT actual MATCHES "${expected}")
    message(FATAL_ERROR "${name}: expected ${expected}, got '${actual}'")
  endif()
  message(STATUS "${name}: ${actual}")
endfunction()

run("${GIT_EXECUTABLE}" init)
run("${GIT_EXECUTABLE}" config user.name "Version Test")
run("${GIT_EXECUTABLE}" config user.email "version@example.invalid")
run("${GIT_EXECUTABLE}" add --force .raplace/config.toml
    deps/raplace/cmake/Raplace.cmake)
run("${GIT_EXECUTABLE}" add CMakeLists.txt probe.c cmake/install)
set(ENV{GIT_COMMITTER_DATE} "2025-03-04T08:00:00Z")
run(
  "${GIT_EXECUTABLE}"
  -c
  user.name=VersionTest
  -c
  user.email=version@example.invalid
  -c
  commit.gpgsign=false
  commit
  -m
  initial)
unset(ENV{GIT_COMMITTER_DATE})
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag v1.2.3)
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag lib/v0.10.2)
run(
  "${GIT_EXECUTABLE}"
  -c
  user.name=VersionTest
  -c
  user.email=version@example.invalid
  -c
  tag.gpgsign=false
  tag
  -a
  proto/v2.5.1
  -m
  "Fixture wire version")
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag proto/v2.6.0-rc.1)
run(
  "${GIT_EXECUTABLE}"
  -c
  user.name=VersionTest
  -c
  user.email=version@example.invalid
  -c
  tag.gpgsign=false
  tag
  -a
  v1.3.0-rc.1
  -m
  "Fixture CLI prerelease")
check_version(tag "^v1[.]2[.]3$")
file(READ "${fixture}-build-tag/generated/ascii-chat/version.h" version_header)
foreach(
  definition
  "ASCIICHAT_LIB_VERSION \"0.10.2\""
  "ASCIICHAT_LIB_VERSION_MAJOR 0"
  "ASCIICHAT_LIB_VERSION_MINOR 10"
  "ASCIICHAT_LIB_VERSION_PATCH 2"
  "ASCII_CHAT_VERSION_TAG \"v\" ASCII_CHAT_VERSION_STRING"
  "ASCIICHAT_LIB_VERSION_TAG \"v\" ASCIICHAT_LIB_VERSION"
  "PROTOCOL_VERSION_STRING \"2.5.1\""
  "PROTOCOL_VERSION_TAG \"v\" PROTOCOL_VERSION_STRING"
  "PROTOCOL_VERSION_MAJOR 2"
  "PROTOCOL_VERSION_MINOR 5"
  "PROTOCOL_VERSION_PATCH 1")
  string(FIND "${version_header}" "#define ${definition}\n" offset)
  if(offset EQUAL -1)
    message(FATAL_ERROR "Missing version definition: ${definition}")
  endif()
endforeach()
file(APPEND "${fixture}/probe.c" "\n/* tracked change */\n")
check_version(dirty "^v1[.]2[.]3-dirty$")
run("${GIT_EXECUTABLE}" add probe.c)
run(
  "${GIT_EXECUTABLE}"
  -c
  user.name=VersionTest
  -c
  user.email=version@example.invalid
  -c
  commit.gpgsign=false
  commit
  -m
  development)
check_version(development "^v1[.]2[.]3-dev-1[+]g[0-9a-f]+$")
set(ENV{VERSION} "2.3.4")
check_version(environment "^v2[.]3[.]4$")
unset(ENV{VERSION})
set(ENV{PROJECT_VERSION_OVERRIDE} "3.4.5")
check_version(override "^v3[.]4[.]5$")
unset(ENV{PROJECT_VERSION_OVERRIDE})
set(ENV{VERSION} "2.3.4")
set(ENV{SOURCE_COMMIT} "abcdef123")
check_version(docker "^v2[.]3[.]4-dev-gabcdef123$")
unset(ENV{VERSION})
unset(ENV{SOURCE_COMMIT})
check_version(configured "^v4[.]5[.]6$" -DPROJECT_VERSION_FROM_GIT=4.5.6)
check_version(configured_without_git "^v4[.]5[.]6$"
              -DPROJECT_VERSION_FROM_GIT=4.5.6 -DVERSION_TEST_NO_GIT=ON)
file(
  READ "${fixture}-build-configured_without_git/generated/ascii-chat/version.h"
  archive_header)
if(NOT archive_header MATCHES
   "#define PROTOCOL_VERSION_MINOR 4\n#define PROTOCOL_VERSION_PATCH 0\n"
)
  message(FATAL_ERROR "Build without Git did not use the recorded protocol tag")
endif()
if(NOT archive_header MATCHES [=[#define ASCIICHAT_LIB_VERSION "0[.]5[.]0"]=])
  message(
    FATAL_ERROR "Build without Git did not use the templated library fallback")
endif()

# Git can replace a loose branch ref with packed-refs between builds, then
# recreate the loose ref on the next commit. Neither transition needs a manual
# configure.
set(ref_build "${fixture}-build-ref-transition")
run(
  "${CMAKE_COMMAND}"
  -S
  "${fixture}"
  -B
  "${ref_build}"
  -G
  Ninja
  -DCMAKE_BUILD_TYPE=Debug
  -DCMAKE_SUPPRESS_REGENERATION=ON)
set(header "${ref_build}/generated/ascii-chat/version.h")
set(command_cache "${ref_build}/raplace/version/cache/commands.json")
set(trace "${fixture}/command-runs.log")
function(check_build expected_commands)
  file(SIZE "${trace}" before)
  run("${CMAKE_COMMAND}" --build "${ref_build}" --target generate_version)
  file(READ "${trace}" ran OFFSET "${before}")
  if(NOT ran STREQUAL expected_commands)
    message(
      FATAL_ERROR
        "Expected cached command runs [${expected_commands}], got [${ran}]")
  endif()
  file(READ "${ref_build}/configure.log" configures)
  if(NOT configures STREQUAL "configured\n")
    message(FATAL_ERROR "Build reran CMake configuration")
  endif()
endfunction()

function(check_recache family)
  file(SHA256 "${command_cache}" before)
  set(expected "${family}\n")
  if(family STREQUAL "application")
    string(APPEND expected "date\n")
  endif()
  check_build("${expected}")
  file(SHA256 "${command_cache}" refreshed)
  if(refreshed STREQUAL before)
    message(FATAL_ERROR "${family} did not update Raplace's command cache")
  endif()
  file(SHA256 "${header}" refreshed_header)
  check_build("")
  file(SHA256 "${command_cache}" cached)
  file(SHA256 "${header}" cached_header)
  if(NOT cached STREQUAL refreshed
     OR NOT cached_header STREQUAL refreshed_header)
    message(
      FATAL_ERROR "${family} changed cached output on an unchanged rebuild")
  endif()
endfunction()

check_build("")
file(SHA256 "${command_cache}" initial_cache)
file(TIMESTAMP "${header}" initial_header "%s.%f")
# CI discards the restored archive index but keeps validated command results.
set(version_index "${ref_build}/raplace/version/cache/index.json")
file(REMOVE "${version_index}")
check_build("")
if(NOT EXISTS "${version_index}")
  message(
    FATAL_ERROR
      "Raplace did not regenerate the version index after a CI cache restore")
endif()
run("${GIT_EXECUTABLE}" pack-refs --all --prune)
check_build("")
run("${CMAKE_COMMAND}" -E touch "${fixture}/probe.c")
check_build("")
file(WRITE "${fixture}/untracked.txt" "does not affect Git describe")
check_build("")
file(SHA256 "${command_cache}" current_cache)
file(TIMESTAMP "${header}" current_header "%s.%f")
if(NOT current_cache STREQUAL initial_cache
   OR NOT current_header STREQUAL initial_header)
  message(FATAL_ERROR "An unchanged build rewrote the cache or header")
endif()
file(APPEND "${fixture}/probe.c" "\n/* uncommitted */\n")
check_build("application\n")
file(READ "${header}" dirty_header)
if(NOT dirty_header MATCHES "-dirty\""
   OR NOT dirty_header MATCHES "GIT_IS_DIRTY true")
  message(FATAL_ERROR "Unstaged edit must produce the dirty build identity")
endif()
file(APPEND "${fixture}/probe.c" "\n/* still dirty */\n")
check_build("")
run("${GIT_EXECUTABLE}" restore probe.c)
check_build("application\n")
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag v1.2.4)
check_recache(application)
file(READ "${header}" tagged_header)
if(NOT tagged_header MATCHES "VERSION_STRING \"1[.]2[.]4\"")
  message(FATAL_ERROR "A new application tag did not reach the header")
endif()
run("${GIT_EXECUTABLE}" tag -d v1.2.4)
check_build("application\ndate\n")
file(APPEND "${fixture}/probe.c" "\n/* commit after packing */\n")
run("${GIT_EXECUTABLE}" add probe.c)
run(
  "${GIT_EXECUTABLE}"
  -c
  user.name=VersionTest
  -c
  user.email=version@example.invalid
  -c
  commit.gpgsign=false
  commit
  -m
  after-packing)
check_build("library\nprotocol\napplication\ndate\n")
check_build("")
file(READ "${ref_build}/raplace/version/generated/versions.cmake" version_data)
if(NOT version_data MATCHES "ASCIICHAT_GIT_RELEASE_DATE .+2025-03-04")
  message(
    FATAL_ERROR "Release date was not rendered with the cached Git versions")
endif()
file(READ "${ref_build}/generated/ascii-chat/version.h" ref_header)
if(NOT ref_header MATCHES "dev-2[+]g[0-9a-f]+")
  message(
    FATAL_ERROR
      "Version header did not update after packing and committing: ${ref_header}"
  )
endif()
message(STATUS "Packed and recreated branch ref updated the version header")

# Create the release tag on a sibling branch, configure once, and make the
# tag reachable by advancing the checked-out branch.
run("${GIT_EXECUTABLE}" switch -c library-release-probe)
run(
  "${GIT_EXECUTABLE}"
  -c
  user.name=VersionTest
  -c
  user.email=version@example.invalid
  -c
  commit.gpgsign=false
  commit
  --allow-empty
  -m
  "New library release")
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag lib/v0.11.0)
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag proto/v2.7.0)
run("${GIT_EXECUTABLE}" switch -)
run("${CMAKE_COMMAND}" --build "${ref_build}" --target generate_version)
file(READ "${ref_build}/generated/ascii-chat/version.h" ref_header)
if(NOT ref_header MATCHES "ASCIICHAT_LIB_VERSION \"0[.]10[.]2\"")
  message(FATAL_ERROR "Unreachable library tag changed the generated version")
endif()
if(NOT ref_header MATCHES "#define PROTOCOL_VERSION_MINOR 5\n")
  message(FATAL_ERROR "Unreachable protocol tag changed the generated version")
endif()
run("${GIT_EXECUTABLE}" merge --ff-only library-release-probe)
run("${CMAKE_COMMAND}" --build "${ref_build}" --target generate_version)
file(READ "${ref_build}/generated/ascii-chat/version.h" ref_header)
if(NOT ref_header MATCHES "ASCIICHAT_LIB_VERSION \"0[.]11[.]0\"")
  message(
    FATAL_ERROR "A newly reachable library tag did not update the version")
endif()
if(NOT ref_header MATCHES "#define PROTOCOL_VERSION_MINOR 7\n")
  message(
    FATAL_ERROR
      "A newly reachable protocol tag did not update the generated version")
endif()

# A new protocol tag takes precedence over the recorded archive fallback.
run(
  "${GIT_EXECUTABLE}"
  -c
  tag.gpgsign=false
  tag
  -a
  proto/v3.0.0
  -m
  "ACIP 3.0.0")
check_recache(protocol)
file(READ "${ref_build}/generated/ascii-chat/version.h" ref_header)
if(NOT ref_header MATCHES "#define PROTOCOL_VERSION_MAJOR 3\n"
   OR NOT ref_header MATCHES "#define PROTOCOL_VERSION_MINOR 0\n"
)
  message(FATAL_ERROR "The new protocol tag did not take effect")
endif()
run("${GIT_EXECUTABLE}" tag -d proto/v3.0.0)
check_build("protocol\n")

# Tag families expire independently even when HEAD stays fixed.
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag lib/v0.12.0)
check_recache(library)
file(READ "${header}" ref_header)
if(NOT ref_header MATCHES "ASCIICHAT_LIB_VERSION \"0[.]12[.]0\"")
  message(FATAL_ERROR "A new library tag did not update the compiled header")
endif()
set(package_check "${ref_build}/package-version.cmake")
function(check_package_versions expected)
  set(CMAKE_BINARY_DIR "${ref_build}")
  set(PROJECT_VERSION "1.2.3")
  set(ASCIICHAT_LIB_VERSION "0.11.0")
  configure_file(
    "${REPO_ROOT}/cmake/install/CheckPackageVersion.cmake.in" "${package_check}"
    @ONLY)
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -P "${package_check}"
    RESULT_VARIABLE status
    ERROR_VARIABLE error)
  if(expected AND NOT status STREQUAL "0")
    message(FATAL_ERROR "Matching package metadata rejected: ${error}")
  elseif(
    NOT expected AND
    (status STREQUAL "0" OR NOT error MATCHES "differs from the configured"))
    message(
      FATAL_ERROR
        "Expected an explicit stale package error, got ${status}: ${error}")
  endif()
endfunction()
check_package_versions(FALSE)
run("${GIT_EXECUTABLE}" tag -d lib/v0.12.0)
check_build("library\n")
check_package_versions(TRUE)
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag proto/v2.8.0)
check_recache(protocol)
file(READ "${header}" ref_header)
if(NOT ref_header MATCHES "#define PROTOCOL_VERSION_MINOR 8\n"
   OR NOT ref_header MATCHES [=[#define PROTOCOL_VERSION_STRING "2[.]8[.]0"]=]
)
  message(FATAL_ERROR "A new protocol tag did not update the compiled header")
endif()
run("${GIT_EXECUTABLE}" tag -d proto/v2.8.0)
check_build("protocol\n")

# A linked worktree has a .git file and shares loose and packed tags with
# its main checkout. Changes created in the main checkout must reach it.
set(linked "${fixture}-linked")
set(linked_build "${fixture}-build-linked")
run("${GIT_EXECUTABLE}" worktree add --detach "${linked}" HEAD)
run(
  "${CMAKE_COMMAND}"
  -S
  "${linked}"
  -B
  "${linked_build}"
  -G
  Ninja
  -DCMAKE_BUILD_TYPE=Debug
  -DCMAKE_SUPPRESS_REGENERATION=ON)
run("${CMAKE_COMMAND}" --build "${linked_build}" --target generate_version)
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag proto/v2.8.0)
run("${CMAKE_COMMAND}" --build "${linked_build}" --target generate_version)
file(READ "${linked_build}/generated/ascii-chat/version.h" linked_header)
if(NOT linked_header MATCHES "#define PROTOCOL_VERSION_MINOR 8\n")
  message(
    FATAL_ERROR "A shared Git tag did not update the linked worktree's header")
endif()
file(READ "${linked_build}/configure.log" configures)
if(NOT configures STREQUAL "configured\n")
  message(FATAL_ERROR "Linked worktree build reran configuration")
endif()
run("${GIT_EXECUTABLE}" tag -d proto/v2.8.0)

# Repacked tags and a second unchanged build keep all command outputs cached.
run("${GIT_EXECUTABLE}" pack-refs --all --prune)
check_build("")
message(
  STATUS
    "Cache hits, selective invalidation, dirty transitions, and rebuilds without configure verified"
)

# Render the inputs Doxygen uses in both the standalone and native builds.
# Introduce tags after setup to exercise the build-time render path.
configure_file(
  "${REPO_ROOT}/cmake/install/Version.cmake"
  "${fixture}/cmake/install/Version.cmake"
  COPYONLY)
set(docs_header "${ref_build}/header.html")
set(doxyfile "${ref_build}/Doxyfile.html")
configure_file("${REPO_ROOT}/docs/header.html" "${docs_header}.in" COPYONLY)
file(WRITE "${doxyfile}.in" "PROJECT_NUMBER = \"@PROJECT_VERSION@\"\n")

function(check_docs_versions expected_commands application library protocol)
  file(SIZE "${trace}" before)
  run(
    "${CMAKE_COMMAND}"
    "-DSOURCE_DIR=${fixture}"
    "-DVERSION_DIR=${ref_build}/raplace/version"
    "-DRAPLACE_EXECUTABLE=${VERSION_TEST_RAPLACE}"
    "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
    "-DHEADER=${docs_header}"
    "-DDOXYFILE=${doxyfile}"
    -P
    "${REPO_ROOT}/docs/Version.cmake")
  file(READ "${trace}" ran OFFSET "${before}")
  file(READ "${docs_header}" badges)
  file(READ "${doxyfile}" config)
  if(
    NOT
    ran
    STREQUAL
    expected_commands
    OR
    NOT
    badges
    MATCHES
    "<span>Binary ${application}-"
    OR
    NOT
    badges
    MATCHES
    "<span>Library lib/v${library}</span>"
    OR
    NOT
    badges
    MATCHES
    "<span>Protocol proto/v${protocol}</span>"
    OR
    NOT
    config
    MATCHES
    "PROJECT_NUMBER = \"${application}-")
    message(FATAL_ERROR "Unexpected Doxygen versions or Git queries [${ran}]")
  endif()
endfunction()

check_docs_versions("" "v1[.]2[.]3" "0[.]11[.]0" "2[.]7[.]0")
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag v1.4.0)
check_docs_versions("application\ndate\n" "v1[.]4[.]0" "0[.]11[.]0" "2[.]7[.]0")
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag lib/v0.13.0)
check_docs_versions("library\n" "v1[.]4[.]0" "0[.]13[.]0" "2[.]7[.]0")
run("${GIT_EXECUTABLE}" -c tag.gpgsign=false tag proto/v2.9.0)
check_docs_versions("protocol\n" "v1[.]4[.]0" "0[.]13[.]0" "2[.]9[.]0")
check_docs_versions("" "v1[.]4[.]0" "0[.]13[.]0" "2[.]9[.]0")
message(
  STATUS "Doxygen badges and project number follow the cached Git versions")

# Even if a checkout has older reachable tags, the source record is the floor.
file(WRITE "${fixture}/cmake/install/ProtocolVersion.txt" "proto/v3.1.0\n")
run("${CMAKE_COMMAND}" --build "${ref_build}" --target generate_version)
file(READ "${header}" ref_header)
if(NOT ref_header MATCHES [=[#define PROTOCOL_VERSION_STRING "3[.]1[.]0"]=])
  message(FATAL_ERROR "An older reachable tag downgraded the recorded protocol")
endif()
