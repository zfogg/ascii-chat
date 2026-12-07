# The app links librnp directly. The upstream CLI targets independently
# discover packages and are unnecessary for both builds and installation.
set(root "${RNP_SOURCE_DIR}/CMakeLists.txt")
file(READ "${root}" root_source)
if(root_source MATCHES "add_subdirectory[(]src/rnp[)]")
  string(
    REPLACE "add_subdirectory(src/rnp)\nadd_subdirectory(src/rnpkeys)"
    "# ascii-chat links librnp without the upstream CLI targets." root_source
    "${root_source}")
  file(WRITE "${root}" "${root_source}")
endif()
# Keep the pinned upstream source's normal dependency discovery for its own
# builds and share the already configured providers when built by ascii-chat.
set(path "${RNP_SOURCE_DIR}/src/lib/CMakeLists.txt")
file(READ "${path}" source)
if(NOT source MATCHES "# ascii-chat OpenSSL provider")

  foreach(package IN ITEMS BZip2 ZLIB JSON-C)
    string(REGEX MATCH "find_package[(]${package} [^\n]*[)]" original
           "${source}")
    if(NOT original)
      message(FATAL_ERROR "Cannot wire RNP's ${package} provider")
    endif()
    string(
      REPLACE "${original}"
      "if(NOT TARGET ${package}::${package})\n  ${original}\nendif()" source
      "${source}")
  endforeach()

  set(original
      "  find_package(OpenSSL 1.1.1 REQUIRED)\n  include(FindOpenSSLFeatures)")
  string(FIND "${source}" "${original}" offset)
  if(offset LESS 0)
    message(FATAL_ERROR "Cannot wire RNP's OpenSSL provider")
  endif()
  string(
    REPLACE "${original}"
    [=[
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
]=]
    source "${source}")
  file(WRITE "${path}" "${source}")
endif()

# OpenSSL OCB requires an IV before EVP_CipherUpdate accepts associated data.
# Keep Botan's original ordering. This change is limited to GnuPG G10 read.
set(path "${RNP_SOURCE_DIR}/src/librekey/key_store_g10.cpp")
file(READ "${path}" source)
set(original
    [=[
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
set(replacement
    [=[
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
if(NOT offset LESS 0)
  string(REPLACE "${original}" "${replacement}" source "${source}")
  file(WRITE "${path}" "${source}")
elseif(NOT source MATCHES
       "#if defined[(]CRYPTO_BACKEND_OPENSSL[)]\n    if [(]!dec->set_iv"
)
  message(FATAL_ERROR "Cannot apply RNP G10 OCB compatibility fix")
endif()

# Expose only the legacy Ed25519 seed from an unlocked RNP key. This supports
# libsodium challenge signing with GnuPG's G10 software keys without serializing
# private MPIs to JSON or reimplementing the G10 format in ascii-chat.
set(path "${RNP_SOURCE_DIR}/src/lib/rnp.cpp")
file(READ "${path}" source)
if(NOT source MATCHES "asciichat_rnp_ed25519_seed")
  file(
    APPEND "${path}"
    [=[

extern "C" rnp_result_t
asciichat_rnp_ed25519_seed(rnp_key_handle_t handle, uint8_t *output, size_t size)
try {
    if (!handle || !output || size != 32) {
        return RNP_ERROR_BAD_PARAMETERS;
    }
    auto *key = get_key_require_secret(handle);
    if (!key || key->is_locked() || key->alg() != PGP_PKA_EDDSA) {
        return RNP_ERROR_NO_SUITABLE_KEY;
    }
    const auto *material = dynamic_cast<const pgp::ECKeyMaterial *>(key->material());
    if (!material || material->curve() != PGP_CURVE_ED25519) {
        return RNP_ERROR_NO_SUITABLE_KEY;
    }
    const auto &mpi = material->x();
    if (!mpi.size() || mpi.size() > size) {
        return RNP_ERROR_BAD_FORMAT;
    }
    memset(output, 0, size - mpi.size());
    memcpy(output + size - mpi.size(), mpi.data(), mpi.size());
    return RNP_SUCCESS;
}
FFI_GUARD
]=])
endif()

# getopt is only used by the upstream command-line tools. Keep the common
# Windows header usable by the library without installing a getopt port.
set(path "${RNP_SOURCE_DIR}/src/common/uniwin.h")
file(READ "${path}" source)
if(source MATCHES "getoptwin[.]h")
  string(REPLACE "#include \"getoptwin.h\"\n" "" source "${source}")
  file(WRITE "${path}" "${source}")
endif()

# libc++ does not supply these C library declarations through other headers.
foreach(relative_path IN ITEMS src/common/file-utils.cpp src/lib/crypto/mem.h)
  set(path "${RNP_SOURCE_DIR}/${relative_path}")
  file(READ "${path}" source)
  if(NOT source MATCHES "#include <cstdlib>")
    string(FIND "${source}" "#include" first_include)
    if(first_include LESS 0)
      message(
        FATAL_ERROR "Cannot add RNP's cstdlib include to ${relative_path}")
    endif()
    string(SUBSTRING "${source}" 0 ${first_include} before_includes)
    string(SUBSTRING "${source}" ${first_include} -1 after_includes)
    file(WRITE "${path}"
         "${before_includes}#include <cstdlib>\n${after_includes}"
    )
  endif()
endforeach()
