#ifndef _WIN32
#include <sys/un.h>
#include <unistd.h>
#endif

#include <ascii-chat/asciichat_errno.h>
#include <ascii-chat/crypto/ed25519.h>
#include <ascii-chat/crypto/gpg/agent.h>
#include <ascii-chat/crypto/gpg/export.h>
#include <ascii-chat/crypto/gpg/gpg_keys.h>
#include <ascii-chat/crypto/gpg/openpgp.h>
#include <ascii-chat/crypto/gpg/signing.h>
#include <ascii-chat/crypto/gpg/verification.h>
#include <ascii-chat/crypto/https_keys.h>
#include <ascii-chat/crypto/keys.h>
#include <ascii-chat/tests/logging.h>
#include <catch2/catch_test_macros.hpp>
#include <libplatform/filesystem.h>
#include <libplatform/socket.h>
#include <libplatform/system.h>
#include <sodium.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/un.h>
#include <unistd.h>
#endif

namespace {
const std::filesystem::path fixture_root = ASCIICHAT_OPENPGP_FIXTURES;
constexpr char fingerprint[] = "55D56ACA2AD602CE9F8E7BBD4C8EB0BC2A0E8DC4";
constexpr char other[] = "435C0BC369DE19C45CCAC4CCFE53509156A84F8B";
constexpr char password[] = "ascii-chat-fixture";
constexpr uint8_t message[] = "ascii-chat OpenPGP interoperability fixture";
constexpr size_t message_size = sizeof(message) - 1;

class ScopedEnvironment {
public:
  explicit ScopedEnvironment(const char *name) : name_(name) {
    if (const char *value = SAFE_GETENV(name))
      previous_ = value;
  }

  ~ScopedEnvironment() {
    if (previous_)
      platform_setenv(name_, previous_->c_str());
    else
      platform_unsetenv(name_);
  }

  void set(const char *value) { REQUIRE(platform_setenv(name_, value) == 0); }
  void unset() { REQUIRE(platform_unsetenv(name_) == 0); }

private:
  const char *name_;
  std::optional<std::string> previous_;
};

std::string read_fixture(const char *name) {
  std::ifstream stream(fixture_root / name, std::ios::binary);
  REQUIRE(stream.good());
  return {std::istreambuf_iterator<char>(stream),
          std::istreambuf_iterator<char>()};
}

struct NoGpg {
  ScopedEnvironment home{"GNUPGHOME"};
  ScopedEnvironment path{"PATH"};
  ScopedEnvironment agent{"ASCII_CHAT_GPG_AGENT_SOCKET"};
  ScopedEnvironment passphrase{"ASCII_CHAT_KEY_PASSWORD"};

  NoGpg() {
    const auto directory = (fixture_root / "home").string();
    REQUIRE(std::filesystem::exists(fixture_root / "home" / "pubring.kbx"));
    home.set(directory.c_str());
    path.set(directory.c_str());
    const auto absent_socket = (fixture_root / "home" / "no-agent").string();
    agent.set(absent_socket.c_str());
    passphrase.set(password);
  }
};

struct TestAgent {
  std::filesystem::path directory;
  std::string endpoint;
  socket_t listener = INVALID_SOCKET_VALUE;
  bool initialized = false;

  ~TestAgent() {
    if (listener != INVALID_SOCKET_VALUE)
      socket_close(listener);
    if (initialized)
      socket_cleanup();
    if (!directory.empty()) {
      std::error_code error;
      std::filesystem::remove(endpoint, error);
      std::filesystem::remove(directory, error);
    }
  }

  void open() {
    REQUIRE(socket_init() == 0);
    initialized = true;
    std::array<unsigned char, 8> random{};
    randombytes_buf(random.data(), random.size());
    char suffix[17] = {};
    sodium_bin2hex(suffix, sizeof(suffix), random.data(), random.size());
#ifdef _WIN32
    const auto parent = std::filesystem::temp_directory_path();
#else
    const auto parent = std::filesystem::path("/tmp");
#endif
    const auto location = parent / (std::string("ac-agent-") + suffix);
    REQUIRE(std::filesystem::create_directory(location));
    directory = location;
    endpoint = (location / "S.gpg-agent").string();
#ifdef _WIN32
    constexpr int family = AF_INET;
    sockaddr_in address{};
    address.sin_family = family;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
#else
    constexpr int family = AF_UNIX;
    sockaddr_un address{};
    address.sun_family = family;
    REQUIRE(endpoint.size() < sizeof(address.sun_path));
    std::memcpy(address.sun_path, endpoint.c_str(), endpoint.size() + 1);
#endif
    listener = socket_create("test_gpg_agent", family, SOCK_STREAM, 0);
    REQUIRE(listener != INVALID_SOCKET_VALUE);
    REQUIRE(socket_bind(listener, reinterpret_cast<const sockaddr *>(&address),
                        sizeof(address)) == 0);
    REQUIRE(socket_listen(listener, 1) == 0);
#ifdef _WIN32
    socklen_t size = sizeof(address);
    REQUIRE(socket_getsockname(listener, reinterpret_cast<sockaddr *>(&address),
                               &size) == 0);
    std::ofstream file(endpoint, std::ios::binary);
    file << ntohs(address.sin_port) << "\n0123456789abcdef";
    REQUIRE(file.good());
#endif
  }

  std::vector<std::string> transcript() const {
    pollfd pending{listener, POLLIN, 0};
    if (socket_poll(&pending, 1, 5'000'000'000LL) <= 0)
      return {};
    socket_t peer =
        socket_accept(listener, nullptr, nullptr, "test_gpg_agent_peer");
    if (peer == INVALID_SOCKET_VALUE)
      return {};
    socket_set_timeout(peer, 5'000'000'000ULL);
    std::vector<std::string> lines;
#ifdef _WIN32
    char nonce;
    for (int i = 0; i < 16; ++i) {
      if (socket_recv(peer, &nonce, 1, 0) != 1) {
        socket_close(peer);
        return {};
      }
    }
#endif
    socket_send(peer, "OK test agent\n", 14, 0);
    char byte;
    std::string line;
    while (socket_recv(peer, &byte, 1, 0) == 1) {
      if (byte != '\n') {
        line += byte;
        continue;
      }
      if (line == "BYE") {
        constexpr char bye_ok[] = "OK closing connection\n";
        socket_send(peer, bye_ok, sizeof(bye_ok) - 1, 0);
        break;
      }
      lines.push_back(line);
      if (line.starts_with("OPTION putenv=")) {
        constexpr char unknown[] = "ERR 67109038 Unknown option\n";
        socket_send(peer, unknown, sizeof(unknown) - 1, 0);
      } else {
        socket_send(peer, "OK\n", 3, 0);
      }
      line.clear();
    }
    socket_close(peer);
    return lines;
  }
};

#ifdef _WIN32
struct ScopedRegistryHome {
  const std::wstring path = L"Software\\ascii-chat-openpgp-test-" +
                            std::to_wstring(GetCurrentProcessId()) + L"-" +
                            std::to_wstring(GetTickCount64());
  HKEY root = nullptr;
  HKEY gnupg = nullptr;
  bool overridden = false;

  ~ScopedRegistryHome() {
    if (overridden)
      RegOverridePredefKey(HKEY_CURRENT_USER, nullptr);
    if (gnupg)
      RegCloseKey(gnupg);
    if (root) {
      RegCloseKey(root);
      RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str());
    }
  }

  void open() {
    REQUIRE(RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr,
                            REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr, &root,
                            nullptr) == ERROR_SUCCESS);
    REQUIRE(RegCreateKeyExW(root, L"Software\\GNU\\GnuPG", 0, nullptr,
                            REG_OPTION_VOLATILE, KEY_ALL_ACCESS, nullptr,
                            &gnupg, nullptr) == ERROR_SUCCESS);
    REQUIRE(RegOverridePredefKey(HKEY_CURRENT_USER, root) == ERROR_SUCCESS);
    overridden = true;
  }

  void set(const std::wstring &value, DWORD type) {
    const auto bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    REQUIRE(RegSetValueExW(gnupg, L"HomeDir", 0, type,
                           reinterpret_cast<const BYTE *>(value.c_str()),
                           bytes) == ERROR_SUCCESS);
  }
};
#endif
} // namespace

TEST_CASE_METHOD(
    NoGpg, "GnuPG agent receives this session's Pinentry settings without gpg",
    "[gpg_keyring][integration]") {
  TestAgent server;
  server.open();
  agent.set(server.endpoint.c_str());
  ScopedEnvironment tty{"GPG_TTY"};
  ScopedEnvironment display{"DISPLAY"};
  ScopedEnvironment wayland{"WAYLAND_DISPLAY"};
  ScopedEnvironment pinentry{"PINENTRY_USER_DATA"};
  ScopedEnvironment locale{"LC_ALL"};
  ScopedEnvironment ctype{"LC_CTYPE"};
  tty.set("/dev/pts/42");
  display.set(":17");
  wayland.set("wayland-42");
  pinentry.set("literal spaces % and =");
  locale.set("C");
  ctype.set("ignored-because-of-LC_ALL");

  bool invalid = false;
  SECTION("Current client settings override the agent defaults") {}
  SECTION("Environment values cannot add another Assuan command") {
    tty.set("/dev/pts/42\nPKSIGN");
    invalid = true;
  }
  auto exchange =
      std::async(std::launch::async, [&server] { return server.transcript(); });
  const auto connection = gpg_agent_connect();
  if (connection != nullptr)
    gpg_agent_disconnect(connection);
  const auto lines = exchange.get();
  if (invalid) {
    CHECK(connection == nullptr);
    CHECK(lines.empty());
    return;
  }

  REQUIRE(connection != nullptr);
  CHECK(std::ranges::find(lines, "OPTION ttyname=/dev/pts/42") != lines.end());
  CHECK(std::ranges::find(lines, "OPTION display=:17") != lines.end());
  CHECK(std::ranges::find(lines, "OPTION putenv=WAYLAND_DISPLAY=wayland-42") !=
        lines.end());
  CHECK(std::ranges::find(lines,
                          "OPTION pinentry-user-data=literal spaces % and =") !=
        lines.end());
  CHECK(std::ranges::find(lines, "OPTION lc-ctype=C") != lines.end());
  CHECK(std::ranges::find(lines, "OPTION lc-messages=C") != lines.end());
}

#ifdef _WIN32
TEST_CASE_METHOD(NoGpg, "Windows OpenPGP honors the per-user GnuPG HomeDir",
                 "[gpg_keyring][integration]") {
  ScopedRegistryHome registry;
  registry.open();
  const auto directory = (fixture_root / "home").wstring();
  std::array<uint8_t, ED25519_PUBLIC_KEY_SIZE> resolved{}, expected{};
  REQUIRE(gpg_get_public_key(fingerprint, expected.data(), nullptr) ==
          ASCIICHAT_OK);

  registry.set((fixture_root / "unavailable").wstring(), REG_SZ);
  REQUIRE(gpg_get_public_key(fingerprint, resolved.data(), nullptr) ==
          ASCIICHAT_OK);
  CHECK(resolved == expected);

  home.unset();
  CHECK(gpg_get_public_key(fingerprint, resolved.data(), nullptr) ==
        ERROR_CRYPTO_KEY);
  registry.set(directory, REG_SZ);
  REQUIRE(gpg_get_public_key(fingerprint, resolved.data(), nullptr) ==
          ASCIICHAT_OK);
  CHECK(resolved == expected);

  ScopedEnvironment fixture_home{"ASCII_CHAT_TEST_GNUPG_HOME"};
  fixture_home.set((fixture_root / "home").string().c_str());
  registry.set(L"%ASCII_CHAT_TEST_GNUPG_HOME%", REG_EXPAND_SZ);
  REQUIRE(gpg_get_public_key(fingerprint, resolved.data(), nullptr) ==
          ASCIICHAT_OK);
  CHECK(resolved == expected);

  std::array<uint8_t, ED25519_SIGNATURE_SIZE> signature{};
  REQUIRE(gpg_sign_detached_ed25519(fingerprint, message, message_size,
                                    signature.data()) == ASCIICHAT_OK);
  CHECK(gpg_verify_detached_ed25519(fingerprint, message, message_size,
                                    signature.data()) == ASCIICHAT_OK);
}
#endif

TEST_CASE_METHOD(NoGpg, "OpenPGP keyring and exported keys without gpg",
                 "[gpg_keyring][integration]") {
  auto public_armor = read_fixture("public.asc");
  auto secret_armor = read_fixture("secret.asc");
  std::array<uint8_t, ED25519_PUBLIC_KEY_SIZE> local{}, parsed{},
      secret_public{}, regenerated{};
  std::array<uint8_t, ED25519_SEED_SIZE> seed{};
  std::array<uint8_t, ED25519_PRIVATE_KEY_SIZE> secret{};
  char grip[41] = {};

  REQUIRE(gpg_get_public_key(fingerprint, local.data(), grip) == ASCIICHAT_OK);
  CHECK(std::string(grip) == "31B5006F0DEC3C28B91F0F945633C645A86B9255");
  CHECK(gpg_get_public_key("0xC8EB0BC2A0E8DC4", parsed.data(), nullptr) !=
        ASCIICHAT_OK);
  REQUIRE(gpg_get_public_key("0x4C8EB0BC2A0E8DC4", parsed.data(), nullptr) ==
          ASCIICHAT_OK);
  CHECK(parsed == local);
  REQUIRE(gpg_get_public_key("2A0E8DC4", parsed.data(), nullptr) ==
          ASCIICHAT_OK);
  CHECK(parsed == local);
  REQUIRE(openpgp_parse_armored_pubkey(public_armor.c_str(), parsed.data()) ==
          ASCIICHAT_OK);
  CHECK(parsed == local);
  REQUIRE(openpgp_parse_armored_seckey(secret_armor.c_str(),
                                       secret_public.data(),
                                       seed.data()) == ASCIICHAT_OK);
  CHECK(secret_public == local);
  REQUIRE(crypto_sign_seed_keypair(regenerated.data(), secret.data(),
                                   seed.data()) == 0);
  CHECK(regenerated == local);
  sodium_memzero(seed.data(), seed.size());
  sodium_memzero(secret.data(), secret.size());

  std::array<uint8_t, GPG_FINGERPRINT_SIZE> fingerprint_bytes{},
      expected_fingerprint{};
  std::array<uint8_t, GPG_KEY_ID_SIZE> id{};
  char uid[120] = {};
  REQUIRE(sodium_hex2bin(expected_fingerprint.data(),
                         expected_fingerprint.size(), fingerprint,
                         sizeof(fingerprint) - 1, nullptr, nullptr,
                         nullptr) == 0);
  REQUIRE(get_gpg_fingerprint(public_armor.c_str(), fingerprint_bytes.data()) ==
          ASCIICHAT_OK);
  CHECK(fingerprint_bytes == expected_fingerprint);
  REQUIRE(get_gpg_key_id(fingerprint, id.data()) == ASCIICHAT_OK);
  CHECK(
      std::equal(id.begin(), id.end(), expected_fingerprint.end() - id.size()));
  REQUIRE(extract_gpg_key_comment(public_armor.c_str(), uid, sizeof(uid)) ==
          ASCIICHAT_OK);
  CHECK(std::string(uid) ==
        "ascii-chat throwaway test <openpgp@example.invalid>");
  CHECK(extract_gpg_key_comment(public_armor.c_str(), uid, 1) == ERROR_BUFFER);

  bool expired = true;
  CHECK(check_gpg_key_expiry(fingerprint, &expired) == ASCIICHAT_OK);
  CHECK_FALSE(expired);
  CHECK(check_gpg_key_expiry(public_armor.c_str(), &expired) == ASCIICHAT_OK);
  CHECK_FALSE(expired);
  passphrase.set("incorrect passphrase");
  CHECK(openpgp_parse_armored_seckey(secret_armor.c_str(), secret_public.data(),
                                     seed.data()) == ERROR_INVALID_PASSWORD);
}

TEST_CASE_METHOD(NoGpg, "OpenPGP binary exports and keyboxd work without gpg",
                 "[gpg_keyring][integration]") {
  const auto keybox = (fixture_root / "keyboxd").string();
  home.set(keybox.c_str());
  const char *database_fixture = "keyboxd/public-keys.d/pubring.db";
  const auto database_before = read_fixture(database_fixture);
  const auto public_packet = read_fixture("public.pgp");
  const auto secret_packet = read_fixture("secret.pgp");
  const auto signature = read_fixture("message.sig");
  std::array<uint8_t, ED25519_PUBLIC_KEY_SIZE> public_key{}, secret_public{};
  std::array<uint8_t, ED25519_SEED_SIZE> seed{};
  public_key_t parsed{};

  REQUIRE(gpg_get_public_key(fingerprint, public_key.data(), nullptr) ==
          ASCIICHAT_OK);
  REQUIRE(parse_gpg_key_binary(
              reinterpret_cast<const uint8_t *>(public_packet.data()),
              public_packet.size(), &parsed) == ASCIICHAT_OK);
  CHECK(parsed.type == KEY_TYPE_GPG);
  CHECK(std::equal(public_key.begin(), public_key.end(), parsed.key));
  REQUIRE(openpgp_parse_binary_seckey(
              reinterpret_cast<const uint8_t *>(secret_packet.data()),
              secret_packet.size(), secret_public.data(),
              seed.data()) == ASCIICHAT_OK);
  CHECK(secret_public == public_key);
  CHECK(read_fixture(database_fixture) == database_before);
  sodium_memzero(seed.data(), seed.size());
  CHECK(gpg_verify_signature_with_binary(
            reinterpret_cast<const uint8_t *>(signature.data()),
            signature.size(), message, message_size,
            fingerprint) == ASCIICHAT_OK);
}

TEST_CASE("Portable OpenPGP certificate metadata uses the primary packet",
          "[gpg_keyring][integration]") {
  auto armor = read_fixture("public.asc");
  armor.insert(armor.find('\n') + 1, "Comment: display metadata test\n");
  const auto checksum = armor.find("\n=");
  if (checksum != std::string::npos)
    armor.erase(checksum, armor.find('\n', checksum + 1) - checksum);
  uint8_t *packets = nullptr;
  size_t length = 0;
  REQUIRE(openpgp_decode_public_armor(armor.c_str(), &packets, &length) ==
          ASCIICHAT_OK);
  const std::string binary(reinterpret_cast<const char *>(packets), length);
  SAFE_FREE(packets);
  CHECK(binary == read_fixture("public.pgp"));

  std::array<uint8_t, GPG_FINGERPRINT_SIZE> fingerprint_bytes{}, expected{};
  REQUIRE(sodium_hex2bin(expected.data(), expected.size(), fingerprint,
                         sizeof(fingerprint) - 1, nullptr, nullptr,
                         nullptr) == 0);
  const auto *input = reinterpret_cast<const uint8_t *>(binary.data());
  char uid[128]{};
  REQUIRE(openpgp_read_public_metadata(input, binary.size(),
                                       fingerprint_bytes.data(), uid,
                                       sizeof(uid)) == ASCIICHAT_OK);
  CHECK(fingerprint_bytes == expected);
  CHECK(std::string(uid) ==
        "ascii-chat throwaway test <openpgp@example.invalid>");
  CHECK(openpgp_read_public_metadata(input, binary.size(),
                                     fingerprint_bytes.data(), uid,
                                     1) == ERROR_BUFFER);
  CHECK(openpgp_read_public_metadata(input, binary.size() - 1,
                                     fingerprint_bytes.data(), nullptr,
                                     0) == ERROR_CRYPTO_KEY);
  CHECK(openpgp_read_public_metadata(nullptr, binary.size(),
                                     fingerprint_bytes.data(), uid,
                                     sizeof(uid)) == ERROR_INVALID_PARAM);
}

TEST_CASE_METHOD(NoGpg,
                 "Protected OpenPGP exports load through the CLI key path",
                 "[gpg_keyring][integration]") {
  struct TemporaryHome {
    char path[PLATFORM_MAX_PATH_LENGTH]{};
    ~TemporaryHome() {
      if (path[0])
        platform_rmdir_recursive(path);
    }
  } temporary;
  REQUIRE(platform_mkdtemp(temporary.path, sizeof(temporary.path),
                           "ascii-openpgp-key") == ASCIICHAT_OK);
  const auto directory = std::filesystem::path(temporary.path);
  std::array<uint8_t, ED25519_PUBLIC_KEY_SIZE> expected{};
  REQUIRE(gpg_get_public_key(fingerprint, expected.data(), nullptr) ==
          ASCIICHAT_OK);

  for (const char *name : {"secret.asc", "secret.pgp"}) {
    CAPTURE(name);
    const auto export_path = directory / name;
    REQUIRE(std::filesystem::copy_file(fixture_root / name, export_path));
#ifndef _WIN32
    std::filesystem::permissions(export_path,
                                 std::filesystem::perms::owner_read |
                                     std::filesystem::perms::owner_write);
#endif
    const auto path = export_path.string();
    private_key_t key{};
    REQUIRE(parse_private_key(path.c_str(), &key) == ASCIICHAT_OK);
    CHECK(key.type == KEY_TYPE_ED25519);
    CHECK_FALSE(key.use_gpg_agent);
    CHECK(std::memcmp(key.public_key, expected.data(), expected.size()) == 0);

    std::array<uint8_t, ED25519_SIGNATURE_SIZE> signature{};
    auto result =
        ed25519_sign_message(&key, message, message_size, signature.data());
    sodium_memzero(&key, sizeof(key));
    REQUIRE(result == ASCIICHAT_OK);
    CHECK(gpg_verify_signature(expected.data(), message, message_size,
                               signature.data()) == ASCIICHAT_OK);

    passphrase.set("incorrect passphrase");
    CHECK(parse_private_key(path.c_str(), &key) == ERROR_INVALID_PASSWORD);
    sodium_memzero(&key, sizeof(key));
    passphrase.set(password);
  }
}

TEST_CASE_METHOD(
    NoGpg, "OpenPGP HTTPS responses import multiple certificates in memory",
    "[gpg_keyring][integration]") {
  const auto response = read_fixture("two-certs.asc");
  const auto subkey = read_fixture("subkey.asc");
  char **keys = nullptr;
  size_t count = 0;
  REQUIRE(parse_gpg_keys_from_response(response.data(), response.size(), &keys,
                                       &count, 2) == ASCIICHAT_OK);
  CHECK(count == 2);
  public_key_t expected_subkey{};
  REQUIRE(parse_gpg_key_binary(reinterpret_cast<const uint8_t *>(subkey.data()),
                               subkey.size(),
                               &expected_subkey) == ASCIICHAT_OK);
  bool found_subkey = false;
  for (size_t i = 0; i < count; ++i) {
    public_key_t parsed{};
    CHECK(parse_gpg_key_binary(reinterpret_cast<const uint8_t *>(keys[i]),
                               std::strlen(keys[i]), &parsed) == ASCIICHAT_OK);
    found_subkey |= sodium_memcmp(parsed.key, expected_subkey.key,
                                  ED25519_PUBLIC_KEY_SIZE) == 0;
    SAFE_FREE(keys[i]);
  }
  SAFE_FREE(keys);
  CHECK(found_subkey);
}

TEST_CASE_METHOD(NoGpg, "OpenPGP detached signing and verification without gpg",
                 "[gpg_keyring][integration]") {
  auto input = read_fixture("message.sig");
  const auto *external = reinterpret_cast<const uint8_t *>(input.data());
  std::array<uint8_t, GPG_SIGNATURE_PACKET_CAPACITY> signature{};
  std::array<uint8_t, message_size> tampered{};
  std::copy_n(message, message_size, tampered.begin());
  tampered[0] ^= 1;

  REQUIRE(gpg_verify_signature_with_binary(external, input.size(), message,
                                           message_size,
                                           fingerprint) == ASCIICHAT_OK);
  CHECK(gpg_verify_signature_with_binary(external, input.size(), message,
                                         message_size,
                                         other) == ERROR_INVALID_SIGNATURE);
  CHECK(gpg_verify_signature_with_binary(
            external, input.size(), tampered.data(), tampered.size(),
            fingerprint) == ERROR_INVALID_SIGNATURE);

  size_t size = 0;
  REQUIRE(gpg_sign_with_key(fingerprint, message, message_size,
                            signature.data(), &size) == ASCIICHAT_OK);
  REQUIRE(size > ED25519_SIGNATURE_SIZE);
  REQUIRE(size <= signature.size());
  CHECK(gpg_verify_signature_with_binary(signature.data(), size, message,
                                         message_size,
                                         fingerprint) == ASCIICHAT_OK);
  CHECK(gpg_verify_signature_with_binary(signature.data(), size, message,
                                         message_size,
                                         nullptr) == ASCIICHAT_OK);
  signature[size - 1] ^= 1;
  CHECK(gpg_verify_signature_with_binary(signature.data(), size, message,
                                         message_size, fingerprint) ==
        ERROR_INVALID_SIGNATURE);
}

TEST_CASE_METHOD(
    NoGpg, "OpenPGP software keys sign raw challenges without gpg or an agent",
    "[gpg_keyring][integration]") {
  std::array<uint8_t, ED25519_PUBLIC_KEY_SIZE> public_key{};
  std::array<uint8_t, ED25519_SIGNATURE_SIZE> signature{};
  std::array<uint8_t, message_size> tampered{};
  std::copy_n(message, message_size, tampered.begin());
  tampered[0] ^= 1;

  REQUIRE(gpg_get_public_key(fingerprint, public_key.data(), nullptr) ==
          ASCIICHAT_OK);
  REQUIRE(gpg_sign_detached_ed25519(fingerprint, message, message_size,
                                    signature.data()) == ASCIICHAT_OK);
  CHECK(gpg_verify_detached_ed25519(fingerprint, message, message_size,
                                    signature.data()) == ASCIICHAT_OK);
  CHECK(gpg_verify_detached_ed25519(other, message, message_size,
                                    signature.data()) ==
        ERROR_INVALID_SIGNATURE);
  CHECK(gpg_verify_detached_ed25519(fingerprint, tampered.data(),
                                    tampered.size(), signature.data()) ==
        ERROR_INVALID_SIGNATURE);
  std::array<uint8_t, crypto_hash_sha512_BYTES> digest{};
  REQUIRE(crypto_hash_sha512(digest.data(), message, message_size) == 0);
  CHECK(gpg_verify_signature(public_key.data(), digest.data(), digest.size(),
                             signature.data()) == ASCIICHAT_OK);
  CHECK(gpg_verify_signature(public_key.data(), message, message_size,
                             signature.data()) == ERROR_INVALID_SIGNATURE);

  const auto identity = std::string("gpg:") + fingerprint;
  private_key_t key{};
  REQUIRE(parse_private_key(identity.c_str(), &key) == ASCIICHAT_OK);
  REQUIRE(key.use_gpg_agent);
  std::array<uint8_t, ED25519_SIGNATURE_SIZE> challenge_signature{};
  REQUIRE(ed25519_sign_message(&key, message, message_size,
                               challenge_signature.data()) == ASCIICHAT_OK);
  CHECK(challenge_signature == signature);
  CHECK(ed25519_verify_signature(public_key.data(), message, message_size,
                                 challenge_signature.data(),
                                 fingerprint) == ASCIICHAT_OK);
  CHECK(ed25519_verify_signature(public_key.data(), message, message_size,
                                 challenge_signature.data(),
                                 nullptr) == ERROR_INVALID_SIGNATURE);

  passphrase.set("incorrect passphrase");
  CHECK(gpg_sign_detached_ed25519(fingerprint, message, message_size,
                                  signature.data()) == ERROR_INVALID_PASSWORD);
  CHECK(ed25519_sign_message(&key, message, message_size,
                             challenge_signature.data()) ==
        ERROR_INVALID_PASSWORD);
}

TEST_CASE("OpenPGP entry points report invalid parameters",
          "[gpg_keyring][integration]") {
  std::array<uint8_t, ED25519_PUBLIC_KEY_SIZE> public_key{};
  std::array<uint8_t, ED25519_SIGNATURE_SIZE> raw{};
  std::array<uint8_t, GPG_SIGNATURE_PACKET_CAPACITY> packet{};
  size_t size = 0;
  bool expired = false;

  CHECK(gpg_get_public_key(nullptr, public_key.data(), nullptr) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_get_public_key(fingerprint, nullptr, nullptr) ==
        ERROR_INVALID_PARAM);
  CHECK(check_gpg_key_expiry(nullptr, &expired) == ERROR_INVALID_PARAM);
  CHECK(check_gpg_key_expiry(fingerprint, nullptr) == ERROR_INVALID_PARAM);
  CHECK(gpg_sign_with_key(nullptr, message, message_size, packet.data(),
                          &size) == ERROR_INVALID_PARAM);
  CHECK(gpg_sign_with_key(fingerprint, nullptr, message_size, packet.data(),
                          &size) == ERROR_INVALID_PARAM);
  CHECK(gpg_sign_with_key(fingerprint, message, 0, packet.data(), &size) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_sign_with_key(fingerprint, message, message_size, nullptr, &size) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_sign_with_key(fingerprint, message, message_size, packet.data(),
                          nullptr) == ERROR_INVALID_PARAM);
  CHECK(gpg_sign_detached_ed25519(fingerprint, message, message_size,
                                  nullptr) == ERROR_INVALID_PARAM);
  CHECK(gpg_sign_detached_ed25519(nullptr, message, message_size, raw.data()) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_sign_detached_ed25519(fingerprint, nullptr, message_size,
                                  raw.data()) == ERROR_INVALID_PARAM);
  CHECK(gpg_sign_detached_ed25519(fingerprint, message, 0, raw.data()) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_verify_signature(nullptr, message, message_size, raw.data()) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_verify_detached_ed25519(fingerprint, nullptr, message_size,
                                    raw.data()) == ERROR_INVALID_PARAM);
  CHECK(gpg_verify_detached_ed25519(nullptr, message, message_size,
                                    raw.data()) == ERROR_INVALID_PARAM);
  CHECK(gpg_verify_detached_ed25519(fingerprint, message, 0, raw.data()) ==
        ERROR_INVALID_PARAM);
  CHECK(gpg_verify_detached_ed25519(fingerprint, message, message_size,
                                    nullptr) == ERROR_INVALID_PARAM);
  CHECK(gpg_verify_signature_with_binary(nullptr, packet.size(), message,
                                         message_size,
                                         fingerprint) == ERROR_INVALID_PARAM);
  CHECK(gpg_verify_signature_with_binary(packet.data(), packet.size() + 1,
                                         message, message_size,
                                         fingerprint) == ERROR_INVALID_PARAM);

  CLEAR_ERRNO_ALL();
  gpg_agent_disconnect(nullptr);
  CHECK(GET_ERRNO() == ERROR_INVALID_PARAM);
  CLEAR_ERRNO_ALL();
}

TEST_CASE("Ed25519 signing rejects two agents and uses libsodium with neither",
          "[gpg_keyring][integration]") {
  private_key_t key{};
  key.type = KEY_TYPE_ED25519;
  REQUIRE(crypto_sign_keypair(key.public_key, key.key.ed25519) == 0);

  std::array<uint8_t, ED25519_SIGNATURE_SIZE> actual{}, expected{};
  REQUIRE(crypto_sign_detached(expected.data(), nullptr, message, message_size,
                               key.key.ed25519) == 0);
  REQUIRE(ed25519_sign_message(&key, message, message_size, actual.data()) ==
          ASCIICHAT_OK);
  CHECK(actual == expected);

  key.use_gpg_agent = true;
  key.use_ssh_agent = true;
  CLEAR_ERRNO_ALL();
  CHECK(ed25519_sign_message(&key, message, message_size, actual.data()) ==
        ERROR_INVALID_PARAM);
  asciichat_error_context_t error{};
  REQUIRE(errno_has(&error));
  CHECK(error.code == ERROR_INVALID_PARAM);
  CHECK(std::string(error.context_message) ==
        "Ed25519 signing key cannot use both gpg-agent and ssh-agent");
  CLEAR_ERRNO_ALL();
}
