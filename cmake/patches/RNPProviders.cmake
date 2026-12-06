# The app links librnp directly. The upstream CLI targets independently
# discover packages and are unnecessary for both builds and installation.
set(root "${RNP_SOURCE_DIR}/CMakeLists.txt")
file(READ "${root}" root_source)
if(root_source MATCHES "add_subdirectory[(]src/rnp[)]")
  string(REPLACE "add_subdirectory(src/rnp)\nadd_subdirectory(src/rnpkeys)"
    "# ascii-chat links librnp without the upstream CLI targets."
    root_source "${root_source}")
  file(WRITE "${root}" "${root_source}")
endif()
# Keep the pinned upstream source's normal dependency discovery for its own
# builds and share the already configured providers when built by ascii-chat.
set(path "${RNP_SOURCE_DIR}/src/lib/CMakeLists.txt")
file(READ "${path}" source)
if(source MATCHES "# ascii-chat OpenSSL provider")
  return()
endif()

foreach(package IN ITEMS BZip2 ZLIB JSON-C)
  string(REGEX MATCH "find_package[(]${package} [^\n]*[)]" original "${source}")
  if(NOT original)
    message(FATAL_ERROR "Cannot wire RNP's ${package} provider")
  endif()
  string(REPLACE "${original}"
    "if(NOT TARGET ${package}::${package})\n  ${original}\nendif()"
    source "${source}")
endforeach()

set(original "  find_package(OpenSSL 1.1.1 REQUIRED)\n  include(FindOpenSSLFeatures)")
string(FIND "${source}" "${original}" offset)
if(offset LESS 0)
  message(FATAL_ERROR "Cannot wire RNP's OpenSSL provider")
endif()
string(REPLACE "${original}" [=[
  # ascii-chat OpenSSL provider
  # These are the algorithms required by RNP's OpenSSL backend and supplied by
  # ascii-chat's standard OpenSSL 3 build. Provider-specific algorithms are
  # configured separately.
  function(OpenSSLHasFeature feature result)
    if(feature STREQUAL "LEGACY")
      set(${result} FALSE PARENT_SCOPE)
    else()
      set(${result} TRUE PARENT_SCOPE)
    endif()
  endfunction()
]=] source "${source}")
file(WRITE "${path}" "${source}")

# OpenSSL OCB requires an IV before EVP_CipherUpdate accepts associated data.
# Keep Botan's original ordering. This change is limited to GnuPG G10 read.
set(path "${RNP_SOURCE_DIR}/src/librekey/key_store_g10.cpp")
file(READ "${path}" source)
set(original [=[
    if (associated_data != nullptr && associated_data_len != 0) {
        if (!dec->set_ad(associated_data, associated_data_len)) {
            goto done;
        }
    }
    // Nonce shall be the last chunk of associated data
    if (!dec->set_iv(prot.iv, info->iv_size)) {
        goto done;
    }
]=])
set(replacement [=[
#if defined(CRYPTO_BACKEND_OPENSSL)
    if (!dec->set_iv(prot.iv, info->iv_size)) {
        goto done;
    }
#endif
    if (associated_data != nullptr && associated_data_len != 0) {
        if (!dec->set_ad(associated_data, associated_data_len)) {
            goto done;
        }
    }
#if !defined(CRYPTO_BACKEND_OPENSSL)
    // Nonce shall be the last chunk of associated data
    if (!dec->set_iv(prot.iv, info->iv_size)) {
        goto done;
    }
#endif
]=])
string(FIND "${source}" "${original}" offset)
if(offset LESS 0)
  message(FATAL_ERROR "Cannot apply RNP G10 OCB compatibility fix")
endif()
string(REPLACE "${original}" "${replacement}" source "${source}")
file(WRITE "${path}" "${source}")
