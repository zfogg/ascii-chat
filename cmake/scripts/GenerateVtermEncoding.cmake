execute_process(
  COMMAND
    "${CMAKE_COMMAND}"
    -E
    env
    "LC_ALL=C"
    "LANG=C"
    "${PERL}"
    -CSD
    "${GENERATOR}"
    "${INPUT}"
  OUTPUT_FILE "${OUTPUT}"
  COMMAND_ERROR_IS_FATAL ANY)
