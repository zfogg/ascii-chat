#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/gpg/export.h>
#include <ascii-chat/crypto/gpg/openpgp.h>
#include <ascii-chat/crypto/gpg/signing.h>
#include <ascii-chat/crypto/gpg/verification.h>
#include <ascii-chat/tests/logging.h>
#include <ascii-chat/util/pcre2.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/filesystem.h>
#include <libplatform/socket.h>
#include <libplatform/system.h>
#include <libplatform/thread.h>
#include <sodium.h>
#include <stdlib.h>
#include <string.h>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/un.h>
#endif

static char directory[PLATFORM_MAX_PATH_LENGTH], fingerprint[41];
static char gpg_homedir_arg[PLATFORM_MAX_PATH_LENGTH];
static const char *gpg_exe = "gpg";
static const char *gpgconf_exe = "gpgconf";
static bool gpg_uses_msys_paths = false;
static char *old_home;
static gpg_agent_t *agent_handle = nullptr;

static void resolve_gpg_tools(void) {
  gpg_exe = "gpg";
  gpgconf_exe = "gpgconf";
  gpg_uses_msys_paths = false;
#ifdef _WIN32
  static const char *const gpg_candidates[] = {
      "C:\\Program Files (x86)\\GnuPG\\bin\\gpg.exe",
      "C:\\Program Files\\GnuPG\\bin\\gpg.exe",
  };
  static const char *const gpgconf_candidates[] = {
      "C:\\Program Files (x86)\\GnuPG\\bin\\gpgconf.exe",
      "C:\\Program Files\\GnuPG\\bin\\gpgconf.exe",
  };
  for (size_t i = 0; i < ARRAY_SIZE(gpg_candidates); ++i) {
    if (platform_is_regular_file(gpg_candidates[i])) {
      gpg_exe = gpg_candidates[i];
      if (platform_is_regular_file(gpgconf_candidates[i])) {
        gpgconf_exe = gpgconf_candidates[i];
      }
      return;
    }
  }
  char output[4096] = {0};
  const char *version_args[] = {gpg_exe, "--version", NULL};
  if (platform_execute_subprocess(gpg_exe, version_args, output, sizeof(output),
                                  NULL, NULL) == 0) {
    const char *home_line = strstr(output, "Home: ");
    if (home_line && home_line[6] == '/') {
      gpg_uses_msys_paths = true;
    }
  }
#endif
}

static void format_gpg_homedir(const char *native_dir, char *out,
                               size_t out_size) {
#ifdef _WIN32
  if (gpg_uses_msys_paths && native_dir &&
      ((native_dir[0] >= 'A' && native_dir[0] <= 'Z') ||
       (native_dir[0] >= 'a' && native_dir[0] <= 'z')) &&
      native_dir[1] == ':' && (native_dir[2] == '\\' || native_dir[2] == '/')) {
    char drive = static_cast<char>(native_dir[0] >= 'A' && native_dir[0] <= 'Z'
                                       ? native_dir[0] + 32
                                       : native_dir[0]);
    size_t pos = 0;
    if (out_size > 2) {
      out[pos++] = '/';
      out[pos++] = drive;
    }
    for (const char *p = native_dir + 2; *p && pos + 1 < out_size; ++p) {
      out[pos++] = (*p == '\\') ? '/' : *p;
    }
    out[pos] = '\0';
    return;
  }
#endif
  SAFE_STRNCPY(out, native_dir ? native_dir : "", out_size);
}

static void teardown(void) {
  if (agent_handle != nullptr)
    gpg_agent_disconnect(agent_handle);
  agent_handle = nullptr;
  if (directory[0]) {
    const char *home_arg = gpg_homedir_arg[0] ? gpg_homedir_arg : directory;
    const char *args[] = {gpgconf_exe, "--homedir", home_arg,
                          "--kill",    "gpg-agent", NULL};
    (void)platform_execute_subprocess(gpgconf_exe, args, NULL, 0, NULL, NULL);
    platform_rmdir_recursive(directory);
    directory[0] = 0;
    gpg_homedir_arg[0] = 0;
  }
  if (old_home) {
    platform_setenv("GNUPGHOME", old_home);
    SAFE_FREE(old_home);
  } else {
    platform_unsetenv("GNUPGHOME");
  }
  log_destroy();
}
static void setup(void) {
  resolve_gpg_tools();
  log_init(NULL, LOG_FATAL, false, false);
  const char *original = getenv("GNUPGHOME");
  if (original)
    SAFE_STRDUP(old_home, original);
  REQUIRE((platform_mkdtemp(directory, sizeof(directory), "gpg-live")) ==
          (ASCIICHAT_OK));
  format_gpg_homedir(directory, gpg_homedir_arg, sizeof(gpg_homedir_arg));
  REQUIRE((platform_setenv("GNUPGHOME", directory)) == (0));
  const char *create[] = {gpg_exe,
                          "--homedir",
                          gpg_homedir_arg,
                          "--batch",
                          "--pinentry-mode",
                          "loopback",
                          "--passphrase",
                          "",
                          "--quick-generate-key",
                          "Coverage Fixture <coverage@example.invalid>",
                          "ed25519",
                          "sign,auth",
                          "0",
                          NULL};
  REQUIRE((platform_execute_subprocess(gpg_exe, create, NULL, 0, NULL, NULL)) ==
          (0));
  const char *list[] = {gpg_exe,   "--homedir",     gpg_homedir_arg,
                        "--batch", "--with-colons", "--list-keys",
                        NULL};
  char output[4096];
  REQUIRE((platform_execute_subprocess(gpg_exe, list, output, sizeof(output),
                                       NULL, NULL)) == (0));
  char *line = strstr(output, "fpr:");
  REQUIRE((line) != nullptr);
  for (unsigned field = 0; field < 9; ++field) {
    line = strchr(line, ':');
    REQUIRE((line) != nullptr);
    ++line;
  }
  REQUIRE((strcspn(line, ":\n")) == (40));
  memcpy(fingerprint, line, 40);
  fingerprint[40] = 0;
}
struct LiveGnuPG {
  LiveGnuPG() {
    resolve_gpg_tools();
    const char *args[] = {gpg_exe, "--version", nullptr};
    if (platform_execute_subprocess(gpg_exe, args, nullptr, 0, nullptr,
                                    nullptr))
      SKIP("GnuPG is only required for live interoperability tests");
    try {
      setup();
    } catch (...) {
      teardown();
      throw;
    }
  }

  ~LiveGnuPG() { teardown(); }
};

TEST_CASE_METHOD(
    LiveGnuPG,
    "gpg_live/"
    "packet_signatures_verify_and_reject_altered_messages_signatures_and_"
    "signers",
    "[gpg_live] [unit]") {
  uint8_t message[] = {'m', 0, 'e', 0xff, 's', 's', 'a', 'g', 'e'};
  uint8_t signature[512];
  size_t length = 0;
  REQUIRE((gpg_sign_with_key(fingerprint, message, sizeof(message), signature,
                             &length)) == (0));
  REQUIRE((length) > (64));
  REQUIRE((length) <= (sizeof(signature)));
  REQUIRE((gpg_verify_signature_with_binary(signature, length, message,
                                            sizeof(message), fingerprint)) ==
          (0));
  REQUIRE((gpg_verify_signature_with_binary(signature, length, message,
                                            sizeof(message), NULL)) == (0));
  REQUIRE((gpg_verify_signature_with_binary(signature, length, message,
                                            sizeof(message), "")) == (0));
  REQUIRE((gpg_verify_signature_with_binary(
              signature, length, message, sizeof(message),
              "0000000000000000000000000000000000000000")) != (0));
  message[2] ^= 1;
  REQUIRE((gpg_verify_signature_with_binary(signature, length, message,
                                            sizeof(message), fingerprint)) !=
          (0));
  message[2] ^= 1;
  signature[length - 1] ^= 1;
  REQUIRE((gpg_verify_signature_with_binary(signature, length, message,
                                            sizeof(message), fingerprint)) !=
          (0));
  REQUIRE((gpg_verify_signature_with_binary(
              signature, 1, message, sizeof(message), fingerprint)) != (0));
}

TEST_CASE_METHOD(
    LiveGnuPG,
    "gpg_live/exported_public_key_matches_independent_gpg_ssh_export",
    "[gpg_live] [unit]") {
  const char *args[] = {gpg_exe,         "--homedir",
                        gpg_homedir_arg, "--export-ssh-key",
                        fingerprint,     NULL};
  char output[2048];
  REQUIRE((platform_execute_subprocess(gpg_exe, args, output, sizeof(output),
                                       NULL, NULL)) == (0));
  REQUIRE((strncmp(output, "ssh-ed25519 ", 12)) == (0));
  char *end = strchr(output + 12, ' ');
  REQUIRE((end) != nullptr);
  uint8_t wire[128];
  size_t length = 0;
  REQUIRE(((sodium_base642bin(wire, sizeof(wire), output + 12,
                              (size_t)(end - output - 12), NULL, &length, NULL,
                              sodium_base64_VARIANT_ORIGINAL))) == (0));
  REQUIRE((length) == (51));
  REQUIRE(std::memcmp((wire + 4), ("ssh-ed25519"), (11)) == 0);
  uint8_t public_key[32];
  char grip[41] = {0};
  REQUIRE((gpg_get_public_key(fingerprint, public_key, grip)) == (0));
  REQUIRE(std::memcmp((public_key), (wire + 19), (32)) == 0);
  REQUIRE((strlen(grip)) == (40));
  uint8_t again[32];
  REQUIRE((gpg_get_public_key(fingerprint, again, NULL)) == (0));
  REQUIRE(std::memcmp((again), (public_key), (32)) == 0);
  REQUIRE((gpg_get_public_key("0000000000000000", again, NULL)) != (0));
}

namespace {
struct RestoredFixture_crypto_gpg_live_test_cpp {
  RestoredFixture_crypto_gpg_live_test_cpp() { setup(); }
  ~RestoredFixture_crypto_gpg_live_test_cpp() { teardown(); }
};
} // namespace

TEST_CASE_METHOD(RestoredFixture_crypto_gpg_live_test_cpp,
                 "gpg_live/invalid_arguments_are_rejected_before_running_gpg",
                 "[gpg_live] [unit]") {
  uint8_t message[] = "message", signature[512] = {0};
  size_t length = 999;
  REQUIRE((gpg_sign_with_key(NULL, message, sizeof(message), signature,
                             &length)) != (0));
  REQUIRE((gpg_sign_with_key(fingerprint, NULL, sizeof(message), signature,
                             &length)) != (0));
  REQUIRE((gpg_sign_with_key(fingerprint, message, 0, signature, &length)) !=
          (0));
  REQUIRE((gpg_sign_with_key(fingerprint, message, sizeof(message), NULL,
                             &length)) != (0));
  REQUIRE((gpg_sign_with_key(fingerprint, message, sizeof(message), signature,
                             NULL)) != (0));
  REQUIRE((length) == (999));
  REQUIRE((gpg_verify_signature_with_binary(NULL, 20, message, sizeof(message),
                                            NULL)) != (0));
  REQUIRE((gpg_verify_signature_with_binary(signature, 0, message,
                                            sizeof(message), NULL)) != (0));
  REQUIRE((gpg_verify_signature_with_binary(signature, 513, message,
                                            sizeof(message), NULL)) != (0));
  REQUIRE((gpg_verify_signature_with_binary(signature, 20, NULL,
                                            sizeof(message), NULL)) != (0));
  REQUIRE((gpg_verify_signature_with_binary(signature, 20, message, 0, NULL)) !=
          (0));
}
TEST_CASE_METHOD(
    LiveGnuPG,
    "gpg_live/"
    "real_armored_keys_parse_to_the_same_public_key_and_a_usable_ed25519_seed",
    "[gpg_live] [unit]") {
  char armor[8192];
  const char *pubargs[] = {gpg_exe,   "--homedir", gpg_homedir_arg, "--batch",
                           "--armor", "--export",  fingerprint,     NULL};
  REQUIRE((platform_execute_subprocess(gpg_exe, pubargs, armor, sizeof(armor),
                                       NULL, NULL)) == (0));
  uint8_t exported[32], parsed[32], secret_public[32], seed[32];
  REQUIRE((gpg_get_public_key(fingerprint, exported, NULL)) == (0));
  REQUIRE((openpgp_parse_armored_pubkey(armor, parsed)) == (ASCIICHAT_OK));
  REQUIRE(std::memcmp((parsed), (exported), (32)) == 0);
  const char *secargs[] = {gpg_exe,           "--homedir",
                           gpg_homedir_arg,   "--batch",
                           "--pinentry-mode", "loopback",
                           "--passphrase",    "",
                           "--armor",         "--export-secret-keys",
                           fingerprint,       NULL};
  REQUIRE((platform_execute_subprocess(gpg_exe, secargs, armor, sizeof(armor),
                                       NULL, NULL)) == (0));
  REQUIRE((openpgp_parse_armored_seckey(armor, secret_public, seed)) ==
          (ASCIICHAT_OK));
  REQUIRE(std::memcmp((secret_public), (exported), (32)) == 0);
  uint8_t sodium_public[32], sodium_secret[64], signature[64];
  REQUIRE((crypto_sign_seed_keypair(sodium_public, sodium_secret, seed)) ==
          (0));
  REQUIRE(std::memcmp((sodium_public), (exported), (32)) == 0);
  const uint8_t message[] = {'s', 'e', 'e', 'd', 0, 0xff};
  REQUIRE((crypto_sign_detached(signature, NULL, message, sizeof(message),
                                sodium_secret)) == (0));
  REQUIRE((crypto_sign_verify_detached(signature, message, sizeof(message),
                                       exported)) == (0));
  sodium_memzero(seed, sizeof(seed));
  sodium_memzero(sodium_secret, sizeof(sodium_secret));
  sodium_memzero(armor, sizeof(armor));
}
TEST_CASE_METHOD(
    LiveGnuPG,
    "gpg_live/"
    "agent_signature_verifies_independently_over_the_documented_sha512_digest",
    "[gpg_live] [unit]") {
  uint8_t public_key[32], signature[64], digest[crypto_hash_sha512_BYTES];
  char grip[41];
  REQUIRE((gpg_get_public_key(fingerprint, public_key, grip)) == (0));
  REQUIRE(gpg_agent_is_available());
  agent_handle = gpg_agent_connect();
  REQUIRE((agent_handle) != nullptr);
  const uint8_t message[] = {'a', 'g', 'e', 'n', 't', 0, 0xff};
  size_t signature_length = 0;
  REQUIRE((gpg_agent_sign(agent_handle, grip, message, sizeof(message),
                          signature, &signature_length)) == (0));
  REQUIRE((signature_length) == (64));
  REQUIRE((crypto_hash_sha512(digest, message, sizeof(message))) == (0));
  REQUIRE((crypto_sign_verify_detached(signature, digest, sizeof(digest),
                                       public_key)) == (0));
  digest[0] ^= 1;
  REQUIRE((crypto_sign_verify_detached(signature, digest, sizeof(digest),
                                       public_key)) != (0));
}
namespace {
std::vector<uint8_t> build_canonical_part(const char *tag,
                                          const std::vector<uint8_t> &bytes) {
  std::string header = "(" + std::to_string(std::strlen(tag)) + ":" + tag +
                       std::to_string(bytes.size()) + ":";
  std::vector<uint8_t> out(header.begin(), header.end());
  out.insert(out.end(), bytes.begin(), bytes.end());
  out.push_back(')');
  return out;
}

std::vector<uint8_t> build_eddsa_sexp(const std::vector<uint8_t> &r,
                                      const std::vector<uint8_t> &s,
                                      bool reverse_order = false,
                                      const std::string &extra_eddsa = "",
                                      const std::string &extra_outer = "") {
  std::vector<uint8_t> out;
  auto append_str = [&out](const std::string &str) {
    out.insert(out.end(), str.begin(), str.end());
  };
  append_str("(7:sig-val(5:eddsa");
  if (!extra_eddsa.empty())
    append_str(extra_eddsa);
  auto r_part = build_canonical_part("r", r);
  auto s_part = build_canonical_part("s", s);
  if (reverse_order) {
    out.insert(out.end(), s_part.begin(), s_part.end());
    out.insert(out.end(), r_part.begin(), r_part.end());
  } else {
    out.insert(out.end(), r_part.begin(), r_part.end());
    out.insert(out.end(), s_part.begin(), s_part.end());
  }
  append_str(")");
  if (!extra_outer.empty())
    append_str(extra_outer);
  append_str(")");
  return out;
}

std::string assuan_escape(const std::vector<uint8_t> &bytes,
                          bool corrupt_escape = false) {
  static const char hex[] = "0123456789ABCDEF";
  std::string out;
  for (uint8_t b : bytes) {
    if (b == '%' || b == '\r' || b == '\n') {
      out.push_back('%');
      out.push_back(corrupt_escape ? 'Z' : hex[b >> 4]);
      out.push_back(hex[b & 0x0f]);
    } else {
      out.push_back(static_cast<char>(b));
    }
  }
  return out;
}
} // namespace

TEST_CASE("gpg_sexp/ed25519_sig_parser_handles_lengths_ordering_and_extras",
          "[gpg_sexp] [unit]") {
  std::vector<uint8_t> r32(32), s32(32);
  for (size_t i = 0; i < 32; ++i) {
    r32[i] = static_cast<uint8_t>(i);
    s32[i] = static_cast<uint8_t>(0x80 + i);
  }
  r32[4] = '%';
  r32[5] = '\n';
  s32[0] = 0x81; // MSB set (typical trigger for 33-byte MPI encoding)

  std::array<uint8_t, 64> expected{};
  std::memcpy(expected.data(), r32.data(), 32);
  std::memcpy(expected.data() + 32, s32.data(), 32);

  SECTION("standard 32-byte r and s") {
    auto sexp = build_eddsa_sexp(r32, s32);
    std::array<uint8_t, 64> actual{};
    REQUIRE(gpg_parse_ed25519_sig_sexp(sexp.data(), sexp.size(),
                                       actual.data()) == ASCIICHAT_OK);
    REQUIRE(actual == expected);
  }

  SECTION("31-byte r and s are left-padded with zero") {
    std::vector<uint8_t> r31(r32.begin() + 1, r32.end());
    std::vector<uint8_t> s31(s32.begin() + 1, s32.end());
    auto sexp = build_eddsa_sexp(r31, s31);
    std::array<uint8_t, 64> expected_padded = expected;
    expected_padded[0] = 0x00;
    expected_padded[32] = 0x00;
    std::array<uint8_t, 64> actual{};
    actual.fill(0xa5);
    REQUIRE(gpg_parse_ed25519_sig_sexp(sexp.data(), sexp.size(),
                                       actual.data()) == ASCIICHAT_OK);
    REQUIRE(actual == expected_padded);
  }

  SECTION("33-byte r and s with leading zero byte are stripped to 32 bytes") {
    std::vector<uint8_t> r33 = {0x00};
    r33.insert(r33.end(), r32.begin(), r32.end());
    std::vector<uint8_t> s33 = {0x00};
    s33.insert(s33.end(), s32.begin(), s32.end());
    auto sexp = build_eddsa_sexp(r33, s33);
    std::array<uint8_t, 64> actual{};
    REQUIRE(gpg_parse_ed25519_sig_sexp(sexp.data(), sexp.size(),
                                       actual.data()) == ASCIICHAT_OK);
    REQUIRE(actual == expected);
  }

  SECTION("reordered fields (s before r) and extra tags are accepted") {
    auto sexp = build_eddsa_sexp(r32, s32, true, "(5:flags5:eddsa)",
                                 "(4:hash6:sha512)");
    std::array<uint8_t, 64> actual{};
    REQUIRE(gpg_parse_ed25519_sig_sexp(sexp.data(), sexp.size(),
                                       actual.data()) == ASCIICHAT_OK);
    REQUIRE(actual == expected);
  }

  SECTION("malformed inputs are rejected without modifying sig_out") {
    std::array<uint8_t, 64> sentinel{};
    sentinel.fill(0xa5);
    std::array<uint8_t, 64> actual = sentinel;

    CHECK(gpg_parse_ed25519_sig_sexp(nullptr, 10, actual.data()) ==
          ERROR_INVALID_PARAM);
    CHECK(gpg_parse_ed25519_sig_sexp(r32.data(), 0, actual.data()) ==
          ERROR_INVALID_PARAM);
    CHECK(gpg_parse_ed25519_sig_sexp(r32.data(), 32, nullptr) ==
          ERROR_INVALID_PARAM);

    // 33-byte r with non-zero leading byte must fail
    std::vector<uint8_t> r33_bad = {0x01};
    r33_bad.insert(r33_bad.end(), r32.begin(), r32.end());
    auto overflow_sexp = build_eddsa_sexp(r33_bad, s32);
    CHECK(gpg_parse_ed25519_sig_sexp(overflow_sexp.data(), overflow_sexp.size(),
                                     actual.data()) == ERROR_CRYPTO);
    CHECK(actual == sentinel);

    // Empty s value must fail
    auto empty_s = build_eddsa_sexp(r32, {});
    CHECK(gpg_parse_ed25519_sig_sexp(empty_s.data(), empty_s.size(),
                                     actual.data()) == ERROR_CRYPTO);
    CHECK(actual == sentinel);

    // Wrong algorithm tag
    const std::string wrong_alg = "(7:sig-val(3:rsa(1:s1:x)))";
    CHECK(gpg_parse_ed25519_sig_sexp(
              reinterpret_cast<const uint8_t *>(wrong_alg.data()),
              wrong_alg.size(), actual.data()) == ERROR_CRYPTO);
    CHECK(actual == sentinel);

    // Missing s component
    const std::string missing_s = "(7:sig-val(5:eddsa(1:r1:x)))";
    CHECK(gpg_parse_ed25519_sig_sexp(
              reinterpret_cast<const uint8_t *>(missing_s.data()),
              missing_s.size(), actual.data()) == ERROR_CRYPTO);
    CHECK(actual == sentinel);

    // Truncated S-expression
    auto truncated = build_eddsa_sexp(r32, s32);
    truncated.pop_back();
    CHECK(gpg_parse_ed25519_sig_sexp(truncated.data(), truncated.size(),
                                     actual.data()) == ERROR_CRYPTO);
    CHECK(actual == sentinel);

    // Trailing garbage
    auto trailing = build_eddsa_sexp(r32, s32);
    trailing.push_back('X');
    CHECK(gpg_parse_ed25519_sig_sexp(trailing.data(), trailing.size(),
                                     actual.data()) == ERROR_CRYPTO);
    CHECK(actual == sentinel);
  }
}

TEST_CASE("gpg_agent_wire/"
          "binary_nulls_and_percent_escapes_preserve_signature_bytes_and_bad_"
          "frames_are_rejected",
          "[gpg_agent_wire] [unit]") {
  log_init(NULL, LOG_FATAL, false, false);
  REQUIRE(socket_init() == 0);

  const char *prev_socket_env = SAFE_GETENV("ASCII_CHAT_GPG_AGENT_SOCKET");
  std::string saved_socket_env = prev_socket_env ? prev_socket_env : "";
  bool had_socket_env = (prev_socket_env != nullptr);

  for (unsigned mode = 0; mode < 4; ++mode) {
    // mode 0: valid 32-byte r/s with embedded NUL, %, \r, \n
    // mode 1: valid 33-byte signed-MPI r and 31-byte s across two D lines
    // mode 2: truncated S-expression
    // mode 3: agent returns ERR on PKSIGN
    std::array<unsigned char, 8> rnd{};
    randombytes_buf(rnd.data(), rnd.size());
    char suffix[17] = {};
    sodium_bin2hex(suffix, sizeof(suffix), rnd.data(), rnd.size());
#ifdef _WIN32
    auto dir = std::filesystem::temp_directory_path() /
               (std::string("ac-w-") + suffix);
#else
    auto dir = std::filesystem::path("/tmp") / (std::string("ac-w-") + suffix);
#endif
    REQUIRE(std::filesystem::create_directory(dir));
    std::string endpoint = (dir / "S.gpg-agent").string();

#ifdef _WIN32
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socket_t listener =
        socket_create("gpg-wire-listen", AF_INET, SOCK_STREAM, 0);
#else
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    REQUIRE(endpoint.size() < sizeof(address.sun_path));
    std::memcpy(address.sun_path, endpoint.c_str(), endpoint.size() + 1);
    socket_t listener =
        socket_create("gpg-wire-listen", AF_UNIX, SOCK_STREAM, 0);
#endif
    REQUIRE(listener != INVALID_SOCKET_VALUE);
    REQUIRE(socket_bind(listener, reinterpret_cast<const sockaddr *>(&address),
                        sizeof(address)) == 0);
    REQUIRE(socket_listen(listener, 1) == 0);
#ifdef _WIN32
    socklen_t addr_len = sizeof(address);
    REQUIRE(socket_getsockname(listener, reinterpret_cast<sockaddr *>(&address),
                               &addr_len) == 0);
    {
      std::ofstream file(endpoint, std::ios::binary);
      file << ntohs(address.sin_port) << "\n0123456789abcdef";
      REQUIRE(file.good());
    }
#endif

    std::vector<uint8_t> r_expected(32), s_expected(32);
    for (size_t i = 0; i < 32; ++i) {
      r_expected[i] = static_cast<uint8_t>(i);
      s_expected[i] = static_cast<uint8_t>(32 + i);
    }
    r_expected[4] = '%';
    r_expected[5] = '\r';
    r_expected[6] = '\n';
    if (mode == 1) {
      s_expected[0] = 0x00;
    }

    std::vector<uint8_t> r_wire = r_expected;
    std::vector<uint8_t> s_wire = s_expected;
    if (mode == 1) {
      r_wire.insert(r_wire.begin(), 0x00);
      s_wire.erase(s_wire.begin());
    }
    auto sexp = build_eddsa_sexp(r_wire, s_wire);
    if (mode == 2) {
      sexp.pop_back();
    }

    auto server_future = std::async(std::launch::async, [listener, sexp, mode] {
      pollfd pfd{listener, POLLIN, 0};
      if (socket_poll(&pfd, 1, 5'000'000'000LL) <= 0)
        return;
      socket_t peer =
          socket_accept(listener, nullptr, nullptr, "gpg-wire-peer");
      if (peer == INVALID_SOCKET_VALUE)
        return;
      socket_set_timeout(peer, 5'000'000'000ULL);
#ifdef _WIN32
      char nonce[16];
      for (int i = 0; i < 16; ++i) {
        if (socket_recv(peer, &nonce[i], 1, 0) != 1) {
          socket_close(peer);
          return;
        }
      }
#endif
      const char greeting[] = "OK test agent\n";
      (void)socket_send(peer, greeting, sizeof(greeting) - 1, 0);
      std::string line;
      char ch = 0;
      while (socket_recv(peer, &ch, 1, 0) == 1) {
        if (ch != '\n') {
          if (ch != '\r')
            line.push_back(ch);
          continue;
        }
        if (line == "BYE") {
          const char bye_ok[] = "OK closing connection\n";
          (void)socket_send(peer, bye_ok, sizeof(bye_ok) - 1, 0);
          break;
        }
        if (line == "PKSIGN") {
          if (mode == 3) {
            const char err_resp[] = "ERR 1 rejected\n";
            (void)socket_send(peer, err_resp, sizeof(err_resp) - 1, 0);
          } else if (mode == 1) {
            size_t mid = sexp.size() / 2;
            std::vector<uint8_t> part1(sexp.begin(), sexp.begin() + mid);
            std::vector<uint8_t> part2(sexp.begin() + mid, sexp.end());
            std::string resp = "S INQUIRE_MAXLEN 100\nD " +
                               assuan_escape(part1) + "\nD " +
                               assuan_escape(part2) + "\nOK\n";
            (void)socket_send(peer, resp.data(), resp.size(), 0);
          } else {
            std::string resp = "D " + assuan_escape(sexp) + "\nOK\n";
            (void)socket_send(peer, resp.data(), resp.size(), 0);
          }
        } else {
          const char ok[] = "OK\n";
          (void)socket_send(peer, ok, sizeof(ok) - 1, 0);
        }
        line.clear();
      }
      socket_close(peer);
    });

    REQUIRE(platform_setenv("ASCII_CHAT_GPG_AGENT_SOCKET", endpoint.c_str()) ==
            0);
    gpg_agent_t *client = gpg_agent_connect();
    REQUIRE(client != nullptr);

    uint8_t actual[64];
    std::memset(actual, 0xa5, sizeof(actual));
    size_t signature_len = 999;
    const uint8_t message[] = "wire";
    asciichat_error_t result =
        gpg_agent_sign(client, "0123456789012345678901234567890123456789",
                       message, sizeof(message), actual, &signature_len);

    gpg_agent_disconnect(client);
    server_future.get();
    socket_close(listener);
    std::error_code ec;
    std::filesystem::remove(endpoint, ec);
    std::filesystem::remove(dir, ec);

    if (mode >= 2) {
      REQUIRE(result != ASCIICHAT_OK);
      REQUIRE(signature_len == 999);
      for (size_t i = 0; i < sizeof(actual); ++i)
        REQUIRE(actual[i] == 0xa5);
    } else {
      REQUIRE(result == ASCIICHAT_OK);
      REQUIRE(signature_len == 64);
      REQUIRE(std::memcmp(actual, r_expected.data(), 32) == 0);
      REQUIRE(std::memcmp(actual + 32, s_expected.data(), 32) == 0);
    }
  }

  if (had_socket_env)
    platform_setenv("ASCII_CHAT_GPG_AGENT_SOCKET", saved_socket_env.c_str());
  else
    platform_unsetenv("ASCII_CHAT_GPG_AGENT_SOCKET");
  socket_cleanup();
  log_destroy();
}
TEST_CASE_METHOD(
    LiveGnuPG,
    "gpg_live/"
    "public_key_export_falls_back_to_packet_parsing_when_the_isolated_"
    "agent_stops",
    "[gpg_live] [unit]") {
  uint8_t expected[32], actual[32];
  char grip[41];
  REQUIRE((gpg_get_public_key(fingerprint, expected, grip)) == (0));
  const char *stop[] = {gpgconf_exe, "--homedir", gpg_homedir_arg,
                        "--kill",    "gpg-agent", NULL};
  REQUIRE((platform_execute_subprocess(gpgconf_exe, stop, NULL, 0, NULL,
                                       NULL)) == (0));
  for (unsigned attempt = 0; attempt < 100 && gpg_agent_is_available();
       ++attempt)
    platform_sleep_us(10000);
  REQUIRE(!(gpg_agent_is_available()));
  memset(actual, 0xa5, sizeof(actual));
  REQUIRE((gpg_get_public_key(fingerprint, actual, NULL)) == (0));
  REQUIRE(std::memcmp((actual), (expected), (sizeof(actual))) == 0);
}
