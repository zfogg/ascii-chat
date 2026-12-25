#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/crypto/ssh/ssh_agent.h>
#include <ascii-chat/crypto/ssh/ssh_keys.h>
#include <ascii-chat/tests/logging.h>
#include <ascii-chat/util/endian.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/filesystem.h>
#include <libplatform/system.h>
#include <libplatform/thread.h>
#include <recast/defer.h>
#include <sodium.h>
#include <string.h>
#include <vector>

static bool agent_started;
static char directory[PLATFORM_MAX_PATH_LENGTH],
    socket_path[PLATFORM_MAX_PATH_LENGTH];
static char *old_socket;
static char *old_password;
static char *old_agent_pid;

static void teardown(void) {
  if (agent_started) {
    const char *args[] = {"ssh-agent", "-k", NULL};
    char output[512];
    platform_execute_subprocess("/usr/bin/ssh-agent", args, output,
                                sizeof(output), NULL, NULL);
    agent_started = false;
  }
  if (old_agent_pid) {
    platform_setenv("SSH_AGENT_PID", old_agent_pid);
    SAFE_FREE(old_agent_pid);
  } else {
    platform_unsetenv("SSH_AGENT_PID");
  }
  if (old_socket) {
    platform_setenv("SSH_AUTH_SOCK", old_socket);
    SAFE_FREE(old_socket);
  } else {
    platform_unsetenv("SSH_AUTH_SOCK");
  }
  if (old_password) {
    platform_setenv("ASCII_CHAT_KEY_PASSWORD", old_password);
    SAFE_FREE(old_password);
  } else {
    platform_unsetenv("ASCII_CHAT_KEY_PASSWORD");
  }
  if (directory[0])
    platform_rmdir_recursive(directory);
  log_destroy();
}

static void setup(void) {
  if (!platform_is_regular_file("/usr/bin/ssh-agent"))
    SKIP("test skipped");
  log_init(NULL, LOG_FATAL, false, false);
  const char *original = getenv("SSH_AUTH_SOCK");
  old_socket = NULL;
  if (original)
    SAFE_STRDUP(old_socket, original);
  original = getenv("ASCII_CHAT_KEY_PASSWORD");
  old_password = NULL;
  if (original)
    SAFE_STRDUP(old_password, original);
  original = getenv("SSH_AGENT_PID");
  old_agent_pid = NULL;
  if (original)
    SAFE_STRDUP(old_agent_pid, original);
  REQUIRE((platform_mkdtemp(directory, sizeof(directory), "agent-live")) ==
          (ASCIICHAT_OK));
  safe_snprintf(socket_path, sizeof(socket_path), "%s/socket", directory);
  REQUIRE((platform_setenv("SSH_AUTH_SOCK", socket_path)) == (0));
  const char *args[] = {"ssh-agent", "-s", "-a", socket_path, NULL};
  char output[1024];
  REQUIRE((platform_execute_subprocess("/usr/bin/ssh-agent", args, output,
                                       sizeof(output), NULL, NULL)) == (0));
  char *pid_start = strstr(output, "SSH_AGENT_PID=");
  REQUIRE((pid_start) != nullptr);
  pid_start += strlen("SSH_AGENT_PID=");
  char *pid_end = strchr(pid_start, ';');
  REQUIRE((pid_end) != nullptr);
  *pid_end = '\0';
  REQUIRE((platform_setenv("SSH_AGENT_PID", pid_start)) == (0));
  agent_started = true;
  for (unsigned attempt = 0; attempt < 200; ++attempt) {
    if (ssh_agent_is_available())
      return;
    platform_sleep_us(10000);
  }
  FAIL("Isolated ssh-agent did not become ready within two seconds");
}
static void make_key(private_key_t *secret, public_key_t *public_key,
                     uint8_t seed_byte) {
  memset(secret, 0, sizeof(*secret));
  memset(public_key, 0, sizeof(*public_key));
  secret->type = public_key->type = KEY_TYPE_ED25519;
  uint8_t seed[32];
  memset(seed, seed_byte, sizeof(seed));
  REQUIRE((crypto_sign_seed_keypair(public_key->key, secret->key.ed25519,
                                    seed)) == (0));
  memcpy(secret->public_key, public_key->key, 32);
  sodium_memzero(seed, sizeof(seed));
}

namespace {
struct ssh_agent_live_fixture {
  ssh_agent_live_fixture() { setup(); }
  ~ssh_agent_live_fixture() { teardown(); }
};
} // namespace

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_agent_live/"
    "empty_agent_then_add_list_and_sign_with_independent_verification",
    "[ssh_agent_live] [unit]") {
  private_key_t secret;
  public_key_t public_key;
  make_key(&secret, &public_key, 7);
  REQUIRE(!(ssh_agent_has_key(&public_key)));
  REQUIRE((ssh_agent_add_key(&secret, "isolated-test-key")) == (ASCIICHAT_OK));
  REQUIRE(ssh_agent_has_key(&public_key));
  REQUIRE((ssh_agent_add_key(&secret, NULL)) == (ASCIICHAT_OK));
  REQUIRE(ssh_agent_has_key(&public_key));
  const uint8_t message[] = {'a', 0, 'b', 0xff};
  uint8_t signature[64], direct[64];
  REQUIRE((ssh_agent_sign(&public_key, message, sizeof(message), signature)) ==
          (ASCIICHAT_OK));
  REQUIRE((crypto_sign_verify_detached(signature, message, sizeof(message),
                                       public_key.key)) == (0));
  REQUIRE((crypto_sign_detached(direct, NULL, message, sizeof(message),
                                secret.key.ed25519)) == (0));
  REQUIRE(std::memcmp((signature), (direct), (sizeof(signature))) == 0);
  uint8_t altered[] = {'a', 0, 'c', 0xff};
  REQUIRE((crypto_sign_verify_detached(signature, altered, sizeof(altered),
                                       public_key.key)) != (0));
  sodium_memzero(&secret, sizeof(secret));
}

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_agent_live/"
    "signing_selects_the_requested_key_and_supports_agent_backed_private_keys",
    "[ssh_agent_live] [unit]") {
  private_key_t first, second;
  public_key_t first_public, second_public;
  make_key(&first, &first_public, 10);
  make_key(&second, &second_public, 20);
  REQUIRE((ssh_agent_add_key(&first, "first")) == (ASCIICHAT_OK));
  REQUIRE((ssh_agent_add_key(&second, "second")) == (ASCIICHAT_OK));
  REQUIRE(ssh_agent_has_key(&first_public));
  REQUIRE(ssh_agent_has_key(&second_public));
  const uint8_t message[] = "agent-selection";
  uint8_t signature[64];
  first.use_ssh_agent = true;
  sodium_memzero(first.key.ed25519, sizeof(first.key.ed25519));
  REQUIRE((ed25519_sign_message(&first, message, sizeof(message), signature)) ==
          (ASCIICHAT_OK));
  REQUIRE((crypto_sign_verify_detached(signature, message, sizeof(message),
                                       first_public.key)) == (0));
  REQUIRE((crypto_sign_verify_detached(signature, message, sizeof(message),
                                       second_public.key)) != (0));
  REQUIRE((ssh_agent_sign(&second_public, message, 0, signature)) ==
          (ASCIICHAT_OK));
  REQUIRE((crypto_sign_verify_detached(signature, message, 0,
                                       second_public.key)) == (0));
  sodium_memzero(&first, sizeof(first));
  sodium_memzero(&second, sizeof(second));
}

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_agent_live/missing_key_refusal_does_not_publish_a_signature",
    "[ssh_agent_live] [unit]") {
  private_key_t secret;
  public_key_t public_key;
  make_key(&secret, &public_key, 30);
  const uint8_t message[] = "missing-key";
  uint8_t signature[64];
  memset(signature, 0xa5, sizeof(signature));
  REQUIRE((ssh_agent_sign(&public_key, message, sizeof(message), signature)) ==
          (ERROR_CRYPTO));
  for (size_t i = 0; i < sizeof(signature); ++i)
    REQUIRE((signature[i]) == (0xa5));
  char oversized[BUFFER_SIZE_XXLARGE + 1];
  memset(oversized, 'x', sizeof(oversized) - 1);
  oversized[sizeof(oversized) - 1] = '\0';
  REQUIRE((ssh_agent_add_key(&secret, oversized)) == (ERROR_BUFFER_OVERFLOW));
  REQUIRE(!(ssh_agent_has_key(&public_key)));
  REQUIRE((ssh_agent_add_key(&secret, "after-refusal")) == (ASCIICHAT_OK));
  REQUIRE(ssh_agent_has_key(&public_key));
  sodium_memzero(&secret, sizeof(secret));
}

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_agent_live/"
    "openssh_generated_plain_and_encrypted_keys_sign_the_matching_public_key",
    "[ssh_agent_live] [unit]") {
  const char *ciphers[] = {"none", "aes256-ctr", "aes256-cbc"};
  for (size_t index = 0; index < sizeof(ciphers) / sizeof(ciphers[0]);
       ++index) {
    char private_path[PLATFORM_MAX_PATH_LENGTH],
        public_path[PLATFORM_MAX_PATH_LENGTH];
    safe_snprintf(private_path, sizeof(private_path), "%s/id-%zu", directory,
                  index);
    safe_snprintf(public_path, sizeof(public_path), "%s.pub", private_path);
    const char *password = index ? "fixture-passphrase" : "";
    const char *args[] = {"ssh-keygen",   "-q",         "-t",
                          "ed25519",      "-a",         "1",
                          "-N",           password,     "-Z",
                          ciphers[index], "-C",         "fixture-comment",
                          "-f",           private_path, NULL};
    REQUIRE((platform_execute_subprocess("/usr/bin/ssh-keygen", args, NULL, 0,
                                         NULL, NULL)) == (0));
    REQUIRE((platform_setenv("ASCII_CHAT_KEY_PASSWORD", password)) == (0));
    public_key_t public_key;
    private_key_t secret;
    REQUIRE((parse_public_key(public_path, &public_key)) == (ASCIICHAT_OK));
    REQUIRE((validate_ssh_key_file(private_path)) == (ASCIICHAT_OK));
    memset(&secret, 0xa5, sizeof(secret));
    REQUIRE((parse_ssh_private_key(private_path, &secret)) == (ASCIICHAT_OK));
    REQUIRE((secret.type) == (KEY_TYPE_ED25519));
    REQUIRE(!(secret.use_ssh_agent));
    REQUIRE(!(secret.use_gpg_agent));
    REQUIRE(std::memcmp((secret.public_key), (public_key.key),
                        (sizeof(public_key.key))) == 0);
    const uint8_t message[] = "OpenSSH interoperability";
    uint8_t signature[64];
    REQUIRE((ed25519_sign_message(&secret, message, sizeof(message),
                                  signature)) == (ASCIICHAT_OK));
    REQUIRE((crypto_sign_verify_detached(signature, message, sizeof(message),
                                         public_key.key)) == (0));
    REQUIRE((ed25519_verify_signature(public_key.key, message, sizeof(message),
                                      signature, NULL)) == (ASCIICHAT_OK));
    uint8_t converted_public[32], converted_secret[32], derived_public[32];
    REQUIRE((public_key_to_x25519(&public_key, converted_public)) ==
            (ASCIICHAT_OK));
    REQUIRE((private_key_to_x25519(&secret, converted_secret)) ==
            (ASCIICHAT_OK));
    REQUIRE((crypto_scalarmult_base(derived_public, converted_secret)) == (0));
    REQUIRE(std::memcmp((converted_public), (derived_public),
                        (sizeof(derived_public))) == 0);
    sodium_memzero(&secret, sizeof(secret));
    sodium_memzero(converted_secret, sizeof(converted_secret));
    if (index) {
      memset(&secret, 0xa5, sizeof(secret));
      REQUIRE((parse_ssh_private_key(private_path, &secret)) == (ASCIICHAT_OK));
      REQUIRE(secret.use_ssh_agent);
      REQUIRE(!(secret.use_gpg_agent));
      REQUIRE((ed25519_sign_message(&secret, message, sizeof(message),
                                    signature)) == (ASCIICHAT_OK));
      REQUIRE((crypto_sign_verify_detached(signature, message, sizeof(message),
                                           public_key.key)) == (0));
      sodium_memzero(&secret, sizeof(secret));
      platform_setenv("SSH_AUTH_SOCK", directory);
      platform_setenv("ASCII_CHAT_KEY_PASSWORD", "wrong-passphrase");
      REQUIRE((parse_ssh_private_key(private_path, &secret)) ==
              (ERROR_CRYPTO_KEY));
      sodium_memzero(&secret, sizeof(secret));
      platform_setenv("SSH_AUTH_SOCK", socket_path);
    }
  }
}

static void write_blob(const char *path, const uint8_t *blob, size_t length) {
  char encoded[4096];
  REQUIRE((sodium_bin2base64(encoded, sizeof(encoded), blob, length,
                             sodium_base64_VARIANT_ORIGINAL)) != nullptr);
  FILE *file = platform_fopen("malformed-openssh-fixture", path, "wb");
  REQUIRE((file) != nullptr);
  REQUIRE((platform_chmod(path, 0600)) == (0));
  REQUIRE((fputs("-----BEGIN OPENSSH PRIVATE KEY-----\n", file)) >= (0));
  REQUIRE((fputs(encoded, file)) >= (0));
  REQUIRE((fputs("\n-----END OPENSSH PRIVATE KEY-----\n", file)) >= (0));
  REQUIRE((fclose(file)) == (0));
}

static size_t read_blob(const char *path, uint8_t *blob, size_t capacity) {
  FILE *file = platform_fopen("openssh-source-fixture", path, "rb");
  REQUIRE((file) != nullptr);
  char text[4096];
  size_t text_length = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  text[text_length] = '\0';
  char *body = strchr(text, '\n');
  REQUIRE((body) != nullptr);
  ++body;
  char *footer = strstr(body, "-----END");
  REQUIRE((footer) != nullptr);
  size_t length;
  REQUIRE((sodium_base642bin(blob, capacity, body, footer - body, "\r\n",
                             &length, NULL, sodium_base64_VARIANT_ORIGINAL)) ==
          (0));
  sodium_memzero(text, sizeof(text));
  return length;
}

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_agent_live/"
    "encrypted_openssh_truncations_are_rejected_before_decryption_reads",
    "[ssh_agent_live] [unit]") {
  char path[PLATFORM_MAX_PATH_LENGTH], malformed[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(path, sizeof(path), "%s/encrypted-source", directory);
  safe_snprintf(malformed, sizeof(malformed), "%s/encrypted-malformed",
                directory);
  const char *args[] = {"ssh-keygen", "-q",         "-t", "ed25519",
                        "-a",         "1",          "-N", "fixture-passphrase",
                        "-Z",         "aes256-ctr", "-C", "fixture",
                        "-f",         path,         NULL};
  REQUIRE((platform_execute_subprocess("/usr/bin/ssh-keygen", args, NULL, 0,
                                       NULL, NULL)) == (0));
  uint8_t blob[2048];
  size_t length = read_blob(path, blob, sizeof(blob));
  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "fixture-passphrase");
  private_key_t secret;
  write_blob(malformed, blob, length);
  REQUIRE((parse_ssh_private_key(malformed, &secret)) == (ASCIICHAT_OK));
  sodium_memzero(&secret, sizeof(secret));
  for (size_t cut = 0; cut < length; ++cut) {
    write_blob(malformed, blob, cut);
    REQUIRE((parse_ssh_private_key(malformed, &secret)) != (ASCIICHAT_OK));
    CLEAR_ERRNO_ALL();
  }
  sodium_memzero(blob, sizeof(blob));
}

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_agent_live/truncated_and_oversized_openssh_fields_are_rejected",
    "[ssh_agent_live] [unit]") {
  char path[PLATFORM_MAX_PATH_LENGTH], malformed[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(path, sizeof(path), "%s/source", directory);
  safe_snprintf(malformed, sizeof(malformed), "%s/malformed", directory);
  const char *args[] = {"ssh-keygen", "-q",      "-t", "ed25519", "-N", "",
                        "-C",         "fixture", "-f", path,      NULL};
  REQUIRE((platform_execute_subprocess("/usr/bin/ssh-keygen", args, NULL, 0,
                                       NULL, NULL)) == (0));
  FILE *file = platform_fopen("openssh-source-fixture", path, "rb");
  REQUIRE((file) != nullptr);
  char text[4096];
  size_t text_length = fread(text, 1, sizeof(text) - 1, file);
  fclose(file);
  text[text_length] = '\0';
  char *body = strchr(text, '\n');
  REQUIRE((body) != nullptr);
  ++body;
  char *footer = strstr(body, "-----END");
  REQUIRE((footer) != nullptr);
  uint8_t blob[2048];
  size_t length;
  REQUIRE((sodium_base642bin(blob, sizeof(blob), body, footer - body, "\r\n",
                             &length, NULL, sodium_base64_VARIANT_ORIGINAL)) ==
          (0));
  REQUIRE((length) > (64));
  size_t offsets[12], fields = 0, position = 15;
  // Locate RFC 4251 strings in the generated OpenSSH container, then the
  // private section.
  for (unsigned field = 0; field < 3; ++field) {
    offsets[fields++] = position;
    position += 4 + read_u32_be(blob + position);
  }
  size_t key_count = position;
  position += 4;
  offsets[fields++] = position;
  position += 4 + read_u32_be(blob + position);
  offsets[fields++] = position;
  position += 4 + 8;
  size_t checkint = position - 8;
  for (unsigned field = 0; field < 3; ++field) {
    offsets[fields++] = position;
    position += 4 + read_u32_be(blob + position);
  }
  REQUIRE((position) < (length));
  private_key_t secret;
  write_blob(malformed, blob, length);
  asciichat_error_t parsed = parse_ssh_private_key(malformed, &secret);
  asciichat_error_context_t context;
  bool found_context = HAS_ERRNO(&context);
  REQUIRE((parsed) == (ASCIICHAT_OK));
  sodium_memzero(&secret, sizeof(secret));
  for (size_t cut = 0; cut < position; ++cut) {
    write_blob(malformed, blob, cut);
    REQUIRE((parse_ssh_private_key(malformed, &secret)) != (ASCIICHAT_OK));
    CLEAR_ERRNO_ALL();
  }
  const uint32_t invalid_lengths[] = {UINT32_MAX, UINT32_MAX - 3};
  for (size_t field = 0; field < fields; ++field) {
    uint8_t original[4];
    memcpy(original, blob + offsets[field], 4);
    for (size_t variant = 0; variant < 2; ++variant) {
      write_u32_be(blob + offsets[field], invalid_lengths[variant]);
      write_blob(malformed, blob, length);
      REQUIRE((parse_ssh_private_key(malformed, &secret)) != (ASCIICHAT_OK));
      CLEAR_ERRNO_ALL();
    }
    memcpy(blob + offsets[field], original, 4);
  }
  blob[checkint] ^= 1;
  write_blob(malformed, blob, length);
  REQUIRE((parse_ssh_private_key(malformed, &secret)) == (ERROR_CRYPTO_KEY));
  blob[checkint] ^= 1;
  write_u32_be(blob + key_count, 0);
  write_blob(malformed, blob, length);
  REQUIRE((parse_ssh_private_key(malformed, &secret)) == (ERROR_CRYPTO_KEY));
  sodium_memzero(blob, sizeof(blob));
  sodium_memzero(text, sizeof(text));
}

TEST_CASE_METHOD(
    ssh_agent_live_fixture,
    "ssh_key_bounds/fields_must_fit_within_their_declared_sections",
    "[ssh_key_bounds] [unit]") {
  REQUIRE(sodium_init() >= 0);
  char path[PLATFORM_MAX_PATH_LENGTH];
  int fd;
  REQUIRE(platform_create_temp_file(path, sizeof(path), "openssh-sections",
                                    &fd) == 0);
  platform_close(fd);
  defer(platform_delete_temp_file(path));

  private_key_t secret;
  public_key_t public_key;
  make_key(&secret, &public_key, 14);
  defer(sodium_memzero(&secret, sizeof(secret)));

  const uint8_t magic[] = "openssh-key-v1";
  std::vector<uint8_t> blob(std::begin(magic), std::end(magic));
  auto append_u32 = [&](uint32_t value) {
    uint8_t bytes[4];
    write_u32_be(bytes, value);
    blob.insert(blob.end(), std::begin(bytes), std::end(bytes));
  };
  auto append_field = [&](const void *data, uint32_t size) {
    append_u32(size);
    if (size) {
      const auto *bytes = static_cast<const uint8_t *>(data);
      blob.insert(blob.end(), bytes, bytes + size);
    }
  };
  append_field("none", 4);
  append_field("none", 4);
  append_field(nullptr, 0);
  append_u32(1);

  const size_t public_length_offset = blob.size();
  append_u32(0);
  const size_t public_start = blob.size();
  append_field("ssh-ed25519", 11);
  append_field(public_key.key, ED25519_PUBLIC_KEY_SIZE);
  const auto public_length = static_cast<uint32_t>(blob.size() - public_start);
  write_u32_be(blob.data() + public_length_offset, public_length);

  const size_t private_length_offset = blob.size();
  append_u32(0);
  const size_t private_start = blob.size();
  append_u32(1);
  append_u32(1);
  append_field("ssh-ed25519", 11);
  append_field(public_key.key, ED25519_PUBLIC_KEY_SIZE);
  append_field(secret.key.ed25519, sizeof(secret.key.ed25519));
  const auto private_key_end =
      static_cast<uint32_t>(blob.size() - private_start);
  append_field(nullptr, 0);
  for (uint8_t padding = 1; (blob.size() - private_start) % 8; ++padding)
    blob.push_back(padding);
  const auto private_length =
      static_cast<uint32_t>(blob.size() - private_start);
  write_u32_be(blob.data() + private_length_offset, private_length);
  defer(sodium_memzero(blob.data(), blob.size()));

  private_key_t parsed{};
  defer(sodium_memzero(&parsed, sizeof(parsed)));
  write_blob(path, blob.data(), blob.size());
  REQUIRE(parse_ssh_private_key(path, &parsed) == ASCIICHAT_OK);
  CHECK(sodium_memcmp(secret.key.ed25519, parsed.key.ed25519,
                      sizeof(secret.key.ed25519)) == 0);

  write_u32_be(blob.data() + public_length_offset, public_length - 1);
  write_blob(path, blob.data(), blob.size());
  CHECK(parse_ssh_private_key(path, &parsed) == ERROR_CRYPTO_KEY);
  write_u32_be(blob.data() + public_length_offset, public_length);

  write_u32_be(blob.data() + private_length_offset, private_key_end - 1);
  write_blob(path, blob.data(), blob.size());
  CHECK(parse_ssh_private_key(path, &parsed) == ERROR_CRYPTO_KEY);
  CLEAR_ERRNO_ALL();
}

TEST_CASE("ssh_key_gcm/decrypts_aes256_gcm_and_extracts_header_pubkey",
          "[ssh_key_gcm] [unit]") {
  REQUIRE(sodium_init() >= 0);

  char key_path[PLATFORM_MAX_PATH_LENGTH];
  int fd = -1;
  REQUIRE(platform_create_temp_file(key_path, sizeof(key_path),
                                    "openssh-gcm-key", &fd) == 0);
  platform_close(fd);
  platform_delete_temp_file(key_path);

  char pub_path[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(pub_path, sizeof(pub_path), "%s.pub", key_path);
  defer(platform_delete_temp_file(key_path));
  defer(platform_delete_temp_file(pub_path));

  const char *gen_argv[] = {"ssh-keygen", "-q",
                            "-t",         "ed25519",
                            "-Z",         "aes256-gcm@openssh.com",
                            "-N",         "gcm-test-passphrase",
                            "-f",         key_path,
                            NULL};
  if (platform_execute_subprocess(gen_argv[0], gen_argv, NULL, 0, NULL, NULL) !=
      0) {
    SKIP("ssh-keygen with aes256-gcm@openssh.com is not available");
  }

  // Read expected Ed25519 public key from .pub, then delete .pub to verify
  // .pub-less header extraction and decryption.
  public_key_t expected_pub{};
  FILE *pub_f = platform_fopen("test_gcm_pub", pub_path, "r");
  REQUIRE(pub_f != nullptr);
  char pub_line[BUFFER_SIZE_LARGE] = {0};
  REQUIRE(fgets(pub_line, sizeof(pub_line), pub_f) != nullptr);
  SAFE_FCLOSE(pub_f);
  REQUIRE(parse_public_key(pub_line, &expected_pub) == ASCIICHAT_OK);
  REQUIRE(expected_pub.type == KEY_TYPE_ED25519);
  platform_delete_temp_file(pub_path);

  // Extract public key directly from the encrypted private key header without
  // any passphrase or .pub file.
  uint8_t header_pub[ED25519_PUBLIC_KEY_SIZE] = {0};
  REQUIRE(ssh_extract_ed25519_pubkey_from_private_file(key_path, header_pub) ==
          ASCIICHAT_OK);
  CHECK(sodium_memcmp(header_pub, expected_pub.key, ED25519_PUBLIC_KEY_SIZE) ==
        0);

  // Save/restore SSH_AUTH_SOCK and ASCII_CHAT_KEY_PASSWORD so we never touch
  // any live ssh-agent or caller environment.
  const char *orig_pw = SAFE_GETENV("ASCII_CHAT_KEY_PASSWORD");
  std::string saved_pw = orig_pw ? orig_pw : "";
  bool had_pw = (orig_pw != nullptr);
  const char *orig_sock = SAFE_GETENV("SSH_AUTH_SOCK");
  std::string saved_sock = orig_sock ? orig_sock : "";
  bool had_sock = (orig_sock != nullptr);
  defer({
    if (had_pw) {
      platform_setenv("ASCII_CHAT_KEY_PASSWORD", saved_pw.c_str());
    } else {
      platform_unsetenv("ASCII_CHAT_KEY_PASSWORD");
    }
    if (had_sock) {
      platform_setenv("SSH_AUTH_SOCK", saved_sock.c_str());
    } else {
      platform_unsetenv("SSH_AUTH_SOCK");
    }
  });
  platform_setenv("SSH_AUTH_SOCK", "");

  // Wrong passphrase must fail GCM authentication.
  private_key_t parsed{};
  defer(sodium_memzero(&parsed, sizeof(parsed)));
  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "wrong-passphrase");
  CHECK(parse_ssh_private_key(key_path, &parsed) == ERROR_CRYPTO_KEY);
  CLEAR_ERRNO_ALL();

  // Correct passphrase must decrypt aes256-gcm@openssh.com and match pubkey.
  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "gcm-test-passphrase");
  REQUIRE(parse_ssh_private_key(key_path, &parsed) == ASCIICHAT_OK);
  CHECK(parsed.type == KEY_TYPE_ED25519);
  CHECK(sodium_memcmp(parsed.public_key, expected_pub.key,
                      ED25519_PUBLIC_KEY_SIZE) == 0);
  CLEAR_ERRNO_ALL();
}

TEST_CASE("ssh_key_chachapoly/decrypts_chacha20_poly1305_openssh",
          "[ssh_key_chachapoly] [unit]") {
  REQUIRE(sodium_init() >= 0);

  char key_path[PLATFORM_MAX_PATH_LENGTH];
  int fd = -1;
  REQUIRE(platform_create_temp_file(key_path, sizeof(key_path),
                                    "openssh-chacha-key", &fd) == 0);
  platform_close(fd);
  platform_delete_temp_file(key_path);

  char pub_path[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(pub_path, sizeof(pub_path), "%s.pub", key_path);
  defer(platform_delete_temp_file(key_path));
  defer(platform_delete_temp_file(pub_path));

  const char *gen_argv[] = {"ssh-keygen", "-q",
                            "-t",         "ed25519",
                            "-Z",         "chacha20-poly1305@openssh.com",
                            "-N",         "chacha-test-passphrase",
                            "-f",         key_path,
                            NULL};
  if (platform_execute_subprocess(gen_argv[0], gen_argv, NULL, 0, NULL, NULL) !=
      0) {
    SKIP("ssh-keygen with chacha20-poly1305@openssh.com is not available");
  }

  public_key_t expected_pub{};
  FILE *pub_f = platform_fopen("test_chacha_pub", pub_path, "r");
  REQUIRE(pub_f != nullptr);
  char pub_line[BUFFER_SIZE_LARGE] = {0};
  REQUIRE(fgets(pub_line, sizeof(pub_line), pub_f) != nullptr);
  SAFE_FCLOSE(pub_f);
  REQUIRE(parse_public_key(pub_line, &expected_pub) == ASCIICHAT_OK);
  REQUIRE(expected_pub.type == KEY_TYPE_ED25519);
  platform_delete_temp_file(pub_path);

  uint8_t header_pub[ED25519_PUBLIC_KEY_SIZE] = {0};
  REQUIRE(ssh_extract_ed25519_pubkey_from_private_file(key_path, header_pub) ==
          ASCIICHAT_OK);
  CHECK(sodium_memcmp(header_pub, expected_pub.key, ED25519_PUBLIC_KEY_SIZE) ==
        0);

  const char *orig_pw = SAFE_GETENV("ASCII_CHAT_KEY_PASSWORD");
  std::string saved_pw = orig_pw ? orig_pw : "";
  bool had_pw = (orig_pw != nullptr);
  const char *orig_sock = SAFE_GETENV("SSH_AUTH_SOCK");
  std::string saved_sock = orig_sock ? orig_sock : "";
  bool had_sock = (orig_sock != nullptr);
  defer({
    if (had_pw) {
      platform_setenv("ASCII_CHAT_KEY_PASSWORD", saved_pw.c_str());
    } else {
      platform_unsetenv("ASCII_CHAT_KEY_PASSWORD");
    }
    if (had_sock) {
      platform_setenv("SSH_AUTH_SOCK", saved_sock.c_str());
    } else {
      platform_unsetenv("SSH_AUTH_SOCK");
    }
  });
  platform_setenv("SSH_AUTH_SOCK", "");

  private_key_t parsed{};
  defer(sodium_memzero(&parsed, sizeof(parsed)));
  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "wrong-passphrase");
  CHECK(parse_ssh_private_key(key_path, &parsed) == ERROR_CRYPTO_KEY);
  CLEAR_ERRNO_ALL();

  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "chacha-test-passphrase");
  REQUIRE(parse_ssh_private_key(key_path, &parsed) == ASCIICHAT_OK);
  CHECK(parsed.type == KEY_TYPE_ED25519);
  CHECK(sodium_memcmp(parsed.public_key, expected_pub.key,
                      ED25519_PUBLIC_KEY_SIZE) == 0);
  CLEAR_ERRNO_ALL();
}

TEST_CASE("ssh_key_ctr/decrypts_aes256_ctr_via_libssh",
          "[ssh_key_ctr] [unit]") {
  REQUIRE(sodium_init() >= 0);

  char key_path[PLATFORM_MAX_PATH_LENGTH];
  int fd = -1;
  REQUIRE(platform_create_temp_file(key_path, sizeof(key_path),
                                    "openssh-ctr-key", &fd) == 0);
  platform_close(fd);
  platform_delete_temp_file(key_path);

  char pub_path[PLATFORM_MAX_PATH_LENGTH];
  safe_snprintf(pub_path, sizeof(pub_path), "%s.pub", key_path);
  defer(platform_delete_temp_file(key_path));
  defer(platform_delete_temp_file(pub_path));

  const char *gen_argv[] = {
      "ssh-keygen", "-q",         "-t", "ed25519",
      "-Z",         "aes256-ctr", "-N", "ctr-test-passphrase",
      "-f",         key_path,     NULL};
  if (platform_execute_subprocess(gen_argv[0], gen_argv, NULL, 0, NULL, NULL) !=
      0) {
    SKIP("ssh-keygen with aes256-ctr is not available");
  }

  public_key_t expected_pub{};
  FILE *pub_f = platform_fopen("test_ctr_pub", pub_path, "r");
  REQUIRE(pub_f != nullptr);
  char pub_line[BUFFER_SIZE_LARGE] = {0};
  REQUIRE(fgets(pub_line, sizeof(pub_line), pub_f) != nullptr);
  SAFE_FCLOSE(pub_f);
  REQUIRE(parse_public_key(pub_line, &expected_pub) == ASCIICHAT_OK);
  REQUIRE(expected_pub.type == KEY_TYPE_ED25519);
  platform_delete_temp_file(pub_path);

  const char *orig_pw = SAFE_GETENV("ASCII_CHAT_KEY_PASSWORD");
  std::string saved_pw = orig_pw ? orig_pw : "";
  bool had_pw = (orig_pw != nullptr);
  const char *orig_sock = SAFE_GETENV("SSH_AUTH_SOCK");
  std::string saved_sock = orig_sock ? orig_sock : "";
  bool had_sock = (orig_sock != nullptr);
  defer({
    if (had_pw) {
      platform_setenv("ASCII_CHAT_KEY_PASSWORD", saved_pw.c_str());
    } else {
      platform_unsetenv("ASCII_CHAT_KEY_PASSWORD");
    }
    if (had_sock) {
      platform_setenv("SSH_AUTH_SOCK", saved_sock.c_str());
    } else {
      platform_unsetenv("SSH_AUTH_SOCK");
    }
  });
  platform_setenv("SSH_AUTH_SOCK", "");

  private_key_t parsed{};
  defer(sodium_memzero(&parsed, sizeof(parsed)));
  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "wrong-passphrase");
  CHECK(parse_ssh_private_key(key_path, &parsed) == ERROR_CRYPTO_KEY);
  CLEAR_ERRNO_ALL();

  platform_setenv("ASCII_CHAT_KEY_PASSWORD", "ctr-test-passphrase");
  REQUIRE(parse_ssh_private_key(key_path, &parsed) == ASCIICHAT_OK);
  CHECK(parsed.type == KEY_TYPE_ED25519);
  CHECK(sodium_memcmp(parsed.public_key, expected_pub.key,
                      ED25519_PUBLIC_KEY_SIZE) == 0);
  CLEAR_ERRNO_ALL();
}
