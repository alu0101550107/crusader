#include "crusader/VaultFile.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

#include "crusader/VaultCrypto.hpp"

namespace crusader {

namespace {

constexpr char kMagic[4] = {'C', 'R', 'S', 'V'};
constexpr std::uint16_t kFormatVersion = 1;

template <typename T>
void appendRaw(Bytes& out, const T& value) {
  const auto* bytes = reinterpret_cast<const unsigned char*>(&value);
  out.insert(out.end(), bytes, bytes + sizeof(value));
}

template <typename T>
bool readRaw(std::ifstream& in, T& value) {
  in.read(reinterpret_cast<char*>(&value), sizeof(value));
  return static_cast<bool>(in);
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

bool saveVault(const std::string& path, const std::string& masterPassword,
               const std::vector<PasswordEntry>& entries) {
  const std::uint64_t opslimit = crypto_pwhash_OPSLIMIT_INTERACTIVE;
  const std::uint64_t memlimit = crypto_pwhash_MEMLIMIT_INTERACTIVE;
  const std::uint32_t alg = crypto_pwhash_ALG_ARGON2ID13;

  Salt salt = generateSalt();
  Key key = deriveKey(masterPassword, salt, opslimit, memlimit, alg);

  nlohmann::json root;
  root["entries"] = entries;
  std::string plaintextJson = root.dump();
  Bytes plaintext(plaintextJson.begin(), plaintextJson.end());
  Bytes encrypted = encrypt(plaintext, key);

  Bytes out(std::begin(kMagic), std::end(kMagic));
  appendRaw(out, kFormatVersion);
  appendRaw(out, opslimit);
  appendRaw(out, memlimit);
  appendRaw(out, alg);
  out.insert(out.end(), salt.begin(), salt.end());
  out.insert(out.end(), encrypted.begin(), encrypted.end());

  return writeFileAtomically(path, out);
}

std::optional<std::vector<PasswordEntry>> loadVault(const std::string& path,
                                                      const std::string& masterPassword) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;

  char magic[4];
  in.read(magic, sizeof(magic));
  if (!in || std::memcmp(magic, kMagic, sizeof(kMagic)) != 0) return std::nullopt;

  std::uint16_t version = 0;
  std::uint64_t opslimit = 0;
  std::uint64_t memlimit = 0;
  std::uint32_t alg = 0;
  Salt salt;
  if (!readRaw(in, version) || version != kFormatVersion) return std::nullopt;
  if (!readRaw(in, opslimit) || !readRaw(in, memlimit) || !readRaw(in, alg)) return std::nullopt;
  in.read(reinterpret_cast<char*>(salt.data()), static_cast<std::streamsize>(salt.size()));
  if (!in) return std::nullopt;

  Bytes encrypted((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

  Key key = deriveKey(masterPassword, salt, opslimit, memlimit, static_cast<int>(alg));
  std::optional<Bytes> plaintext = decrypt(encrypted, key);
  if (!plaintext.has_value()) return std::nullopt;

  try {
    nlohmann::json root = nlohmann::json::parse(*plaintext);
    return root.at("entries").get<std::vector<PasswordEntry>>();
  } catch (const nlohmann::json::exception&) {
    return std::nullopt;
  }
}

}  // namespace crusader
