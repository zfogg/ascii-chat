set(flags --extern-only --defined-only)
if(PROVIDER MATCHES "[.]so([.]|$)")
  list(APPEND flags --dynamic)
endif()
execute_process(
  COMMAND "${NM}" ${flags} "${PROVIDER}"
  RESULT_VARIABLE status
  OUTPUT_VARIABLE symbols
  ERROR_VARIABLE diagnostics)
if(NOT status EQUAL 0)
  message(FATAL_ERROR "Could not inspect SQLite3MC symbols: ${diagnostics}")
endif()
if(NOT symbols MATCHES "[ \t]sqlite3_key[\r\n]")
  message(FATAL_ERROR "The inspected provider did not export sqlite3_key")
endif()
if(symbols MATCHES
   "[ \t]crypto_(stream_chacha20|onetimeauth_poly1305)_[a-z0-9_]+")
  message(
    FATAL_ERROR
      "SQLite3MC exports an embedded crypto symbol that can collide with libsodium"
  )
endif()
