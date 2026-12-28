#include "crusader/VaultFile.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include <nlohmann/json.hpp>
namespace crusader {

namespace {

// Archivo: cabecera (magic, version, opslimit, memlimit, alg, sal) seguida
// de nonce || ciphertext+tag. Enteros en little-endian, el orden nativo de
// todas las plataformas soportadas.
//
// Version 1: la cabecera no va autenticada, y las entradas no tienen marca
// de borrado ni historial. Solo se lee.
// Version 2: la cabecera va autenticada junto al contenido.
constexpr char kMagic[4] = {'C', 'R', 'S', 'V'};
constexpr std::uint16_t kFormatVersion = 2;

// MODERATE (256 MiB) y no INTERACTIVE: quien consiga el archivo, por ejemplo
// del servidor, puede probar contraseñas sin limite de intentos.
constexpr std::uint64_t kOpslimit = crypto_pwhash_OPSLIMIT_MODERATE;
constexpr std::uint64_t kMemlimit = crypto_pwhash_MEMLIMIT_MODERATE;
constexpr std::uint32_t kAlg = crypto_pwhash_ALG_ARGON2ID13;

// Tope a lo que puede pedir una cabecera, que se lee antes de autenticarla:
// sin el, un archivo manipulado agotaria la memoria o la CPU.
constexpr std::uint64_t kMaxOpslimit = 16;
constexpr std::uint64_t kMaxMemlimit = std::uint64_t{1} << 30;

template <typename T>
void appendRaw(Bytes& out, const T& value) {
  const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
  out.insert(out.end(), bytes, bytes + sizeof(value));
}

struct ParsedVault {
  std::uint16_t version = 0;
  std::uint64_t opslimit = 0;
  std::uint64_t memlimit = 0;
  Salt salt{};
  Bytes header;
  Bytes encrypted;
};

std::optional<ParsedVault> parse(const Bytes& sealed) {
  std::size_t pos = 0;
  auto read = [&](void* out, std::size_t size) {
    if (sealed.size() - pos < size) return false;
    std::copy_n(sealed.begin() + static_cast<std::ptrdiff_t>(pos), size,
                static_cast<unsigned char*>(out));
    pos += size;
    return true;
  };

  ParsedVault parsed;
  char magic[sizeof(kMagic)];
  std::uint32_t alg = 0;
  if (!read(magic, sizeof(magic)) || !std::equal(std::begin(magic), std::end(magic), kMagic) ||
      !read(&parsed.version, sizeof(parsed.version)) ||
      !read(&parsed.opslimit, sizeof(parsed.opslimit)) ||
      !read(&parsed.memlimit, sizeof(parsed.memlimit)) || !read(&alg, sizeof(alg)) ||
      !read(parsed.salt.data(), parsed.salt.size())) {
    return std::nullopt;
  }
  if (parsed.version < 1 || parsed.version > kFormatVersion || alg != kAlg ||
      parsed.opslimit < crypto_pwhash_OPSLIMIT_MIN || parsed.opslimit > kMaxOpslimit ||
      parsed.memlimit < crypto_pwhash_MEMLIMIT_MIN || parsed.memlimit > kMaxMemlimit) {
    return std::nullopt;
  }

  auto body = sealed.begin() + static_cast<std::ptrdiff_t>(pos);
  parsed.header.assign(sealed.begin(), body);
  parsed.encrypted.assign(body, sealed.end());
  return parsed;
}

std::optional<std::vector<PasswordEntry>> decryptEntries(const ParsedVault& parsed,
                                                         const Key& key) {
  std::optional<Bytes> plaintext =
      decrypt(parsed.encrypted, key, parsed.version >= 2 ? parsed.header : Bytes{});
  if (!plaintext.has_value()) return std::nullopt;

  std::optional<std::vector<PasswordEntry>> entries;
  try {
    entries = nlohmann::json::parse(*plaintext).at("entries").get<std::vector<PasswordEntry>>();
  } catch (const nlohmann::json::exception&) {
  }
  sodium_memzero(plaintext->data(), plaintext->size());
  return entries;
}

bool writeAll(int fd, const Bytes& data) {
  std::size_t written = 0;
  while (written < data.size()) {
    ssize_t n = ::write(fd, data.data() + written, data.size() - written);
    if (n < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    written += static_cast<std::size_t>(n);
  }
  return true;
}

// Sustituye path por data de forma atomica: escribe un temporal al lado, lo
// fuerza a disco y lo renombra encima. Si algo falla a medias (sin espacio,
// cierre de la app, apagon), path conserva la version anterior intacta.
bool writeFileAtomically(const std::string& path, const Bytes& data) {
  const std::string tmpPath = path + ".tmp";
  int fd = ::open(tmpPath.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0) return false;

  bool ok = writeAll(fd, data) && ::fsync(fd) == 0;
  ok = (::close(fd) == 0) && ok;
  if (!ok || std::rename(tmpPath.c_str(), path.c_str()) != 0) {
    ::unlink(tmpPath.c_str());
    return false;
  }

  // El rename en si tambien tiene que llegar a disco. Si esto falla, el
  // archivo ya esta guardado y es valido: no se trata como error.
  std::string dir = std::filesystem::path(path).parent_path().string();
  int dirFd = ::open(dir.empty() ? "." : dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dirFd >= 0) {
    ::fsync(dirFd);
    ::close(dirFd);
  }
  return true;
}

}  // namespace

VaultKey createVaultKey(const std::string& masterPassword) {
  VaultKey key{kOpslimit, kMemlimit, generateSalt(), {}};
  key.key = deriveKey(masterPassword, key.salt, key.opslimit, key.memlimit, kAlg);
  return key;
}

bool isMasterPassword(const VaultKey& key, const std::string& masterPassword) {
  Key candidate = deriveKey(masterPassword, key.salt, key.opslimit, key.memlimit, kAlg);
  bool matches = sodium_memcmp(candidate.data(), key.key.data(), candidate.size()) == 0;
  sodium_memzero(candidate.data(), candidate.size());
  return matches;
}

Bytes sealVault(const VaultKey& key, const std::vector<PasswordEntry>& entries) {
  Bytes sealed(std::begin(kMagic), std::end(kMagic));
  appendRaw(sealed, kFormatVersion);
  appendRaw(sealed, key.opslimit);
  appendRaw(sealed, key.memlimit);
  appendRaw(sealed, kAlg);
  sealed.insert(sealed.end(), key.salt.begin(), key.salt.end());

  std::string json = nlohmann::json{{"entries", entries}}.dump();
  Bytes plaintext(json.begin(), json.end());
  Bytes encrypted = encrypt(plaintext, key.key, sealed);
  sodium_memzero(json.data(), json.size());
  sodium_memzero(plaintext.data(), plaintext.size());

  sealed.insert(sealed.end(), encrypted.begin(), encrypted.end());
  return sealed;
}

std::optional<OpenedVault> openVault(const Bytes& sealed, const std::string& masterPassword) {
  std::optional<ParsedVault> parsed = parse(sealed);
  if (!parsed.has_value()) return std::nullopt;

  VaultKey key{parsed->opslimit, parsed->memlimit, parsed->salt, {}};
  key.key = deriveKey(masterPassword, key.salt, key.opslimit, key.memlimit, kAlg);
  auto entries = decryptEntries(*parsed, key.key);
  if (!entries.has_value()) return std::nullopt;

  bool outdated = parsed->version < kFormatVersion || key.opslimit < kOpslimit ||
                  key.memlimit < kMemlimit;
  return OpenedVault{std::move(*entries), key, outdated};
}

std::optional<std::vector<PasswordEntry>> openVault(const Bytes& sealed, const VaultKey& key) {
  std::optional<ParsedVault> parsed = parse(sealed);
  if (!parsed.has_value()) return std::nullopt;
  return decryptEntries(*parsed, key.key);
}

bool saveVault(const std::string& path, const VaultKey& key,
               const std::vector<PasswordEntry>& entries) {
  return writeFileAtomically(path, sealVault(key, entries));
}

bool saveSealedVault(const std::string& path, const Bytes& sealed) {
  return parse(sealed).has_value() && writeFileAtomically(path, sealed);
}

std::optional<OpenedVault> loadVault(const std::string& path, const std::string& masterPassword) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  Bytes sealed((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return openVault(sealed, masterPassword);
}

}  // namespace crusader
