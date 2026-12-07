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
};

constexpr std::string_view usage =
    "Usage: asciichat-dispatch-table --config FILE [--output FILE]\n"
    "\nGenerate the C server packet dispatch table from an ordered JSON "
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

unsigned long packet_value(const std::string &body, const std::string &packet) {
  const std::regex assignment(
      "\\b" + packet + R"(\s*=\s*(0[xX][0-9a-fA-F]+|[0-9]+)[uUlL]*\s*(?:,|$))");
  std::smatch match;
  if (!std::regex_search(body, match, assignment))
    throw std::runtime_error(
        packet + " needs an explicit integer literal in packet_type_t");
  const auto literal = match[1].str();
  std::size_t end = 0;
  auto number = std::stoul(literal, &end, 0);
  if (end != literal.size() || number == 0 || number > UINT32_MAX)
    throw std::runtime_error("invalid packet number for " + packet);
  return number;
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
  auto *mapping = yyjson_obj_get(root, "entries");
  if (!yyjson_is_uint(size_value) || yyjson_get_uint(size_value) == 0 ||
      yyjson_get_uint(size_value) > UINT32_MAX)
    throw std::runtime_error("table_size must be a positive uint32_t");
  const auto size = static_cast<std::uint32_t>(yyjson_get_uint(size_value));
  const auto count = yyjson_arr_size(mapping);
  if (count == 0 || count > size || count > 256)
    throw std::runtime_error("entries must contain between 1 and 256 mappings "
                             "that fit in table_size");

  const auto prefix = identifier(root, "prefix");
  const auto table = identifier(root, "table_name");
  const auto handlers = identifier(root, "handler_array");
  const auto handler_type = identifier(root, "handler_typedef");
  const auto entry_type = identifier(root, "entry_typedef");
  const auto header = config_path.parent_path() / string_field(root, "header");
  const auto enum_body = packet_enum(header);
  const auto size_name = prefix + "DISPATCH_HASH_SIZE";
  auto lookup = prefix;
  for (auto &letter : lookup) {
    if (letter >= 'A' && letter <= 'Z')
      letter = static_cast<char>(letter - 'A' + 'a');
  }
  lookup += "dispatch_hash_lookup";

  std::vector<Entry> entries;
  std::vector<int> slots(size, -1);
  std::unordered_set<unsigned long> values;
  for (std::size_t i = 0; i < count; ++i) {
    auto *item = yyjson_arr_get(mapping, i);
    auto packet = identifier(item, "packet");
    auto value = packet_value(enum_body, packet);
    if (!values.insert(value).second)
      throw std::runtime_error("duplicate packet number for " + packet);
    entries.push_back({packet, identifier(item, "handler"), value});
    auto slot = value % size;
    while (slots[slot] != -1)
      slot = (slot + 1) % size;
    slots[slot] = static_cast<int>(i);
  }

  std::ostringstream out;
  out << "/* Generated by asciichat-dispatch-table. Do not edit. */\n\n"
      << "#define " << size_name << ' ' << size << '\n'
      << "#define " << prefix << "DISPATCH_HANDLER_COUNT " << count << "\n\n"
      << "typedef struct {\n  packet_type_t key;\n  uint8_t handler_idx;\n} "
      << entry_type << ";\n\n"
      << "static inline int " << lookup << "(const " << entry_type
      << " *table, packet_type_t type) {\n"
      << "  uint32_t slot = (uint32_t)type % " << size_name << ";\n"
      << "  for (uint32_t i = 0; i < " << size_name << "; ++i) {\n"
      << "    if (table[slot].key == 0)\n      return -1;\n"
      << "    if (table[slot].key == type)\n      return "
         "table[slot].handler_idx;\n"
      << "    slot = (slot + 1) % " << size_name << ";\n"
      << "  }\n  return -1;\n}\n\n";
  for (const auto &entry : entries)
    out << "_Static_assert(" << entry.packet << " == " << entry.value
        << ", \"dispatch packet number changed\");\n";
  out << "\nstatic const " << handler_type << ' ' << handlers << '[' << prefix
      << "DISPATCH_HANDLER_COUNT] = {\n";
  for (const auto &entry : entries)
    out << "  (" << handler_type << ')' << entry.handler << ",\n";
  out << "};\n\nstatic const " << entry_type << ' ' << table << '[' << size_name
      << "] = {\n";
  for (std::size_t slot = 0; slot < slots.size(); ++slot) {
    const auto index = slots[slot];
    if (index >= 0)
      out << "  [" << slot << "] = {" << entries[index].packet << ", " << index
          << "},\n";
  }
  out << "};\n";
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
