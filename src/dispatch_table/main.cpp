#include <yyjson.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Entry {
  std::string packet;
  std::string handler;
  unsigned long value;
  unsigned long slot;
};

constexpr std::string_view usage =
    "Usage: asciichat-dispatch-table --config FILE [--output FILE]\n"
    "\nGenerate the C server packet dispatch header from the configured packet "
    "registry or an ordered JSON "
    "mapping.\n"
    "The packet header is resolved relative to the configuration file.\n"
    "Generated C is written to stdout unless --output is supplied.\n"
    "\n  -h, --help  Show this help.\n"
    "\nExample:\n"
    "  asciichat-dispatch-table --config "
    "lib/network/packet/gen_dispatch.config.json\n";

std::string read_file(const fs::path &path) {
  std::ifstream input(path, std::ios::binary);
  if (!input)
    throw std::runtime_error("cannot open " + path.string());
  return {std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
}

std::string string_field(yyjson_val *object, const char *key) {
  yyjson_val *value = yyjson_obj_get(object, key);
  if (!yyjson_is_str(value) || yyjson_get_len(value) == 0)
    throw std::runtime_error(std::string("expected a nonempty string for ") +
                             key);
  return {yyjson_get_str(value), yyjson_get_len(value)};
}

std::string identifier(yyjson_val *object, const char *key) {
  static const std::regex pattern("[A-Za-z_][A-Za-z_0-9]*");
  auto name = string_field(object, key);
  if (!std::regex_match(name, pattern))
    throw std::runtime_error(std::string(key) +
                             " must be a C identifier: " + name);
  return name;
}

struct Route {
  std::string packet;
  std::string number;
  std::string legacy;
};

std::vector<Route> read_registry(const std::string &header) {
  static const std::regex continuation(R"(\\\r?\n)");
  static const std::regex row(
      R"(\bX\(\s*(PACKET_TYPE_\w+)\s*,\s*(0[xX][0-9a-fA-F]+|[0-9]+)\s*,\s*(\w+)\s*,)");
  const auto text = std::regex_replace(header, continuation, "");
  std::vector<Route> routes;
  for (auto it = std::sregex_iterator(text.begin(), text.end(), row);
       it != std::sregex_iterator(); ++it)
    routes.push_back({(*it)[1].str(), (*it)[2].str(), (*it)[3].str()});
  return routes;
}

std::string packet_enum(const fs::path &header) {
  static const std::regex comments(R"(//[^\r\n]*|/\*[\s\S]*?\*/)");
  static const std::regex declaration(
      R"(typedef\s+enum\s*\{([^{}]*)\}\s*packet_type_t\s*;)");
  auto text = std::regex_replace(read_file(header), comments, " ");
  std::smatch match;
  if (!std::regex_search(text, match, declaration))
    throw std::runtime_error("packet_type_t enum not found in " +
                             header.string());
  return match[1].str();
}

unsigned long parse_packet_number(const std::string &literal,
                                  const std::string &packet) {
  std::size_t end = 0;
  auto number = std::stoul(literal, &end, 0);
  if (end != literal.size() || number == 0 || number > UINT32_MAX)
    throw std::runtime_error("invalid packet number for " + packet);
  return number;
}

unsigned long packet_value(const std::string &body, const std::string &packet) {
  const std::regex assignment(
      "\\b" + packet + R"(\s*=\s*(0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*\s*(?:,|$))");
  std::smatch match;
  if (!std::regex_search(body, match, assignment))
    throw std::runtime_error("no explicit packet number for " + packet);
  return parse_packet_number(match[1].str(), packet);
}

std::string generate(const fs::path &config_path) {
  auto json = read_file(config_path);
  yyjson_read_err error{};
  std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> config(
      yyjson_read_opts(json.data(), json.size(), 0, nullptr, &error),
      yyjson_doc_free);
  if (!config)
    throw std::runtime_error(std::string(error.msg) + " at byte " +
                             std::to_string(error.pos));
  auto *root = yyjson_doc_get_root(config.get());
  auto *size_value = yyjson_obj_get(root, "table_size");
  if (!yyjson_is_uint(size_value) || yyjson_get_uint(size_value) == 0 ||
      yyjson_get_uint(size_value) > UINT32_MAX)
    throw std::runtime_error("table_size must be a positive uint32_t");
  const auto size = static_cast<std::uint32_t>(yyjson_get_uint(size_value));
  const auto prefix = identifier(root, "prefix");
  const auto header = config_path.parent_path() / string_field(root, "header");
  const auto header_text = read_file(header);
  const auto registry = read_registry(header_text);
  const auto size_name = prefix + "DISPATCH_HASH_SIZE";

  std::vector<Entry> entries;
  if (yyjson_obj_get(root, "routes")) {
    if (string_field(root, "routes") != "legacy" ||
        yyjson_obj_get(root, "entries"))
      throw std::runtime_error(
          "routes must be legacy and used without entries");
    for (const auto &route : registry) {
      if (route.legacy != "NULL")
        entries.push_back({route.packet, route.legacy,
                           parse_packet_number(route.number, route.packet), 0});
    }
  } else {
    auto *mapping = yyjson_obj_get(root, "entries");
    const auto count = yyjson_arr_size(mapping);
    const auto enum_body =
        registry.empty() ? packet_enum(header) : std::string{};
    for (std::size_t i = 0; i < count; ++i) {
      auto *item = yyjson_arr_get(mapping, i);
      auto packet = identifier(item, "packet");
      unsigned long value = 0;
      for (const auto &route : registry) {
        if (route.packet == packet) {
          value = parse_packet_number(route.number, packet);
          break;
        }
      }
      if (!value)
        value = packet_value(enum_body, packet);
      entries.push_back({packet, identifier(item, "handler"), value, 0});
    }
  }
  const auto count = entries.size();
  if (count == 0 || count > size || count > 256)
    throw std::runtime_error("entries must contain between 1 and 256 mappings "
                             "that fit in table_size");

  std::unordered_set<unsigned long> slots;
  std::unordered_set<unsigned long> values;
  for (auto &entry : entries) {
    if (!values.insert(entry.value).second)
      throw std::runtime_error("duplicate packet number for " + entry.packet);
    auto slot = entry.value % size;
    while (!slots.insert(slot).second)
      slot = (slot + 1) % size;
    entry.slot = slot;
  }

  std::ostringstream out;
  out << "/* Generated by asciichat-dispatch-table. Do not edit. */\n"
      << "#pragma once\n\n"
      << "#include <ascii-chat/network/packet/types.h> // IWYU pragma: "
         "export\n\n"
      << "#define " << size_name << ' ' << size << '\n'
      << "#define " << prefix << "DISPATCH_HANDLER_COUNT " << count << "\n\n"
      << "/* Each entry is (packet, number, handler, index, hash slot). */\n"
      << "#define " << prefix << "DISPATCH_ENTRIES(X)";
  for (std::size_t index = 0; index < entries.size(); ++index) {
    const auto &entry = entries[index];
    out << " \\\n  X(" << entry.packet << ", " << entry.value << ", "
        << entry.handler << ", " << index << ", " << entry.slot << ')';
  }
  out << '\n';
  return out.str();
}

void write_output(const fs::path &output, const std::string &code) {
  auto temporary = output;
  temporary += ".tmp";
  try {
    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
    stream << code;
    stream.close();
    if (!stream)
      throw std::runtime_error("cannot write " + temporary.string());
    fs::rename(temporary, output);
  } catch (...) {
    std::error_code ignored;
    fs::remove(temporary, ignored);
    throw;
  }
}

} // namespace

int main(int argc, char **argv) {
  fs::path config;
  fs::path output;
  if (argc == 2 && (std::string_view(argv[1]) == "-h" ||
                    std::string_view(argv[1]) == "--help")) {
    std::cout << usage;
    return 0;
  }
  for (int i = 1; i < argc; ++i) {
    const std::string_view option(argv[i]);
    auto *path = option == "--config"   ? &config
                 : option == "--output" ? &output
                                        : nullptr;
    if (!path || !path->empty() || i + 1 == argc ||
        std::string_view(argv[i + 1]).starts_with("--")) {
      std::cerr << "Invalid argument: " << option << "\n\n" << usage;
      return 2;
    }
    *path = argv[++i];
  }
  if (config.empty()) {
    std::cerr << usage;
    return 2;
  }
  try {
    auto code = generate(config);
    if (output.empty())
      std::cout << code;
    else
      write_output(output, code);
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "asciichat-dispatch-table: " << config.string() << ": "
              << error.what() << '\n';
    return 1;
  }
}
