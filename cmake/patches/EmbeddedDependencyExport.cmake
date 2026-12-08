# ascii-chat packages its own targets. Upstream install exports cannot refer
# to the private provider targets in this build.
file(READ "${EMBEDDED_CMAKE_FILE}" source)
if(NOT source MATCHES "# ascii-chat owns dependency packaging")
  string(
    REGEX MATCH "install[(]EXPORT [^\n]*\n[^)]*[)]" export_rule "${source}")
  if(NOT export_rule)
    message(
      FATAL_ERROR
        "Cannot find upstream install export in ${EMBEDDED_CMAKE_FILE}")
  endif()
  string(REPLACE "${export_rule}" "# ascii-chat owns dependency packaging"
         source "${source}")
  file(WRITE "${EMBEDDED_CMAKE_FILE}" "${source}")
endif()
