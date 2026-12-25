# Generates assuan.h on Windows without requiring a host compiler or bash.
# Inputs:
#   SRC_DIR      - <libassuan>/src
#   OUT_DIR      - output directory for assuan.h
#   PKG_VERSION  - e.g. 3.0.2
#   PKG_VER_NUM  - e.g. 0x030002

if(NOT SRC_DIR OR NOT OUT_DIR)
  message(FATAL_ERROR "SRC_DIR and OUT_DIR are required")
endif()

file(MAKE_DIRECTORY "${OUT_DIR}")

function(_assuan_read_inc filepath out_var)
  file(READ "${filepath}" _raw)
  string(REPLACE "\r\n" "\n" _raw "${_raw}")
  string(REPLACE "\n" ";" _lines "${_raw}")
  set(_res "")
  foreach(_l IN LISTS _lines)
    if(_l MATCHES "^##EOF##")
      break()
    endif()
    if(_l MATCHES "^##")
      continue()
    endif()
    string(APPEND _res "${_l}\n")
  endforeach()
  set(${out_var} "${_res}" PARENT_SCOPE)
endfunction()

_assuan_read_inc("${SRC_DIR}/w32-includes.inc.h" _inc_includes)
_assuan_read_inc("${SRC_DIR}/w32-types.inc.h" _inc_types)
_assuan_read_inc("${SRC_DIR}/w32-fd-t.inc.h" _inc_fd_t)
_assuan_read_inc("${SRC_DIR}/w32-sock-nonce.inc.h" _inc_sock_nonce)

file(READ "${SRC_DIR}/assuan.h.in" _hdr_raw)
string(REPLACE "\r\n" "\n" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:includes@" "${_inc_includes}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:types@" "${_inc_types}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:fd-t@" "${_inc_fd_t}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@include:sock-nonce@" "${_inc_sock_nonce}" _hdr_raw "${_hdr_raw}")
string(REPLACE "@version@" "\"${PKG_VERSION}\"" _hdr_raw "${_hdr_raw}")
string(REPLACE "@version-number@" "${PKG_VER_NUM}" _hdr_raw "${_hdr_raw}")

file(WRITE "${OUT_DIR}/assuan.h" "${_hdr_raw}")
