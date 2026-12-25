/**
 * @file
 * @ingroup crypto
 * @brief S-expression parser for gpg-agent Ed25519 PKSIGN responses using
 * rnp-sexpp
 */

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/sizes.h>

#include <sexpp/sexp.h>

#include <cstdio>
#include <cstring>
#include <exception>
#include <sstream>
#include <string>

namespace {

bool normalize_ed25519_part(const sexp::sexp_simple_string_t &raw,
                            uint8_t out[ED25519_SIGNATURE_PART_SIZE]) {
  const uint8_t *bytes = raw.data();
  size_t len = raw.size();
  if (len == 0) {
    return false;
  }

  // Strip leading 0x00 padding bytes from signed-MPI encodings (e.g. 33-byte
  // values with a leading 0x00 when the MSB is set).
  while (len > ED25519_SIGNATURE_PART_SIZE && bytes[0] == 0x00) {
    ++bytes;
    --len;
  }

  if (len > ED25519_SIGNATURE_PART_SIZE) {
    return false;
  }

  const size_t pad = ED25519_SIGNATURE_PART_SIZE - len;
  if (pad > 0) {
    std::memset(out, 0, pad);
  }
  std::memcpy(out + pad, bytes, len);
  return true;
}

/**
 * @brief Extract and normalize the `(r <bytes>)` and `(s <bytes>)` components
 * from an `(eddsa ...)` S-expression list into a 64-byte raw Ed25519 signature.
 */
asciichat_error_t
extract_eddsa_components(const sexp::sexp_list_t &eddsa,
                         uint8_t parsed[ED25519_SIGNATURE_SIZE]) {
  bool has_r = false;
  bool has_s = false;

  // Walk all child lists in arbitrary order, tolerating extra metadata tags.
  for (size_t i = 1; i < eddsa.size(); ++i) {
    const auto *field = eddsa.sexp_list_at(i);
    if (!field || field->size() < 2) {
      continue;
    }
    const auto *name = field->sexp_simple_string_at(0);
    if (!name) {
      continue;
    }

    if (*name == "r") {
      if (has_r || field->size() != 2) {
        return SET_ERRNO(
            ERROR_CRYPTO,
            "Invalid Ed25519 signature S-expression: malformed r field");
      }
      const auto *val = field->sexp_simple_string_at(1);
      if (!val || !normalize_ed25519_part(*val, parsed)) {
        return SET_ERRNO(
            ERROR_CRYPTO,
            "Invalid Ed25519 signature S-expression: invalid r value");
      }
      has_r = true;
    } else if (*name == "s") {
      if (has_s || field->size() != 2) {
        return SET_ERRNO(
            ERROR_CRYPTO,
            "Invalid Ed25519 signature S-expression: malformed s field");
      }
      const auto *val = field->sexp_simple_string_at(1);
      if (!val ||
          !normalize_ed25519_part(*val, parsed + ED25519_SIGNATURE_PART_SIZE)) {
        return SET_ERRNO(
            ERROR_CRYPTO,
            "Invalid Ed25519 signature S-expression: invalid s value");
      }
      has_s = true;
    }
  }

  if (!has_r || !has_s) {
    return SET_ERRNO(
        ERROR_CRYPTO,
        "Invalid Ed25519 signature S-expression: missing r or s component");
  }
  return ASCIICHAT_OK;
}

} // namespace

extern "C" asciichat_error_t
gpg_parse_ed25519_sig_sexp(const uint8_t *data, size_t len,
                           uint8_t sig_out[ED25519_SIGNATURE_SIZE]) {
  if (!data || len == 0 || !sig_out) {
    return SET_ERRNO(
        ERROR_INVALID_PARAM,
        "Invalid Ed25519 signature S-expression input or output buffer");
  }

  try {
    // Parse the top-level canonical S-expression and reject trailing bytes.
    std::string input(reinterpret_cast<const char *>(data), len);
    std::istringstream stream(input, std::ios::binary);
    sexp::sexp_input_stream_t sis(&stream);

    auto root_obj = sis.scan_object();
    if (!root_obj || !root_obj->is_sexp_list()) {
      return SET_ERRNO(ERROR_CRYPTO,
                       "Invalid Ed25519 signature S-expression: not a list");
    }

    sis.skip_white_space();
    if (sis.get_next_char() != EOF) {
      return SET_ERRNO(
          ERROR_CRYPTO,
          "Invalid Ed25519 signature S-expression: trailing bytes");
    }

    // Verify the outer (sig-val ...) envelope.
    const auto *root = root_obj->sexp_list_view();
    if (!root || root->size() < 2) {
      return SET_ERRNO(ERROR_CRYPTO,
                       "Invalid Ed25519 signature S-expression: too short");
    }

    const auto *root_tag = root->sexp_simple_string_at(0);
    if (!root_tag || *root_tag != "sig-val") {
      return SET_ERRNO(
          ERROR_CRYPTO,
          "Invalid Ed25519 signature S-expression: missing sig-val tag");
    }

    // Locate the unique (eddsa ...) child list, ignoring sibling tags.
    const sexp::sexp_list_t *eddsa = nullptr;
    for (size_t i = 1; i < root->size(); ++i) {
      const auto *child = root->sexp_list_at(i);
      if (!child || child->empty()) {
        continue;
      }
      const auto *tag = child->sexp_simple_string_at(0);
      if (tag && *tag == "eddsa") {
        if (eddsa != nullptr) {
          return SET_ERRNO(
              ERROR_CRYPTO,
              "Invalid Ed25519 signature S-expression: duplicate eddsa");
        }
        eddsa = child;
      }
    }

    if (!eddsa || eddsa->size() < 3) {
      return SET_ERRNO(
          ERROR_CRYPTO,
          "Invalid Ed25519 signature S-expression: missing eddsa body");
    }

    // Extract into a staging buffer so sig_out is untouched on error.
    uint8_t parsed[ED25519_SIGNATURE_SIZE] = {0};
    asciichat_error_t rc = extract_eddsa_components(*eddsa, parsed);
    if (rc != ASCIICHAT_OK) {
      return rc;
    }

    std::memcpy(sig_out, parsed, ED25519_SIGNATURE_SIZE);
    return ASCIICHAT_OK;
  } catch (const sexp::sexp_exception_t &ex) {
    return SET_ERRNO(ERROR_CRYPTO,
                     "Failed to parse Ed25519 signature S-expression: %s",
                     ex.what());
  } catch (const std::exception &ex) {
    return SET_ERRNO(ERROR_CRYPTO,
                     "Unexpected error parsing Ed25519 signature S-expression: "
                     "%s",
                     ex.what());
  }
}
