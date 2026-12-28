#pragma once

#include <sqlite3.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "crusader/protocol/Wire.hpp"

namespace crusader::server {

using protocol::Bytes;

struct User {
  std::int64_t id = 0;
  std::string name;
  std::int64_t deviceCount = 0;
  std::int64_t revision = 0;
};

struct Device {
  std::int64_t id = 0;
  std::int64_t userId = 0;
  std::string userName;
  std::string name;
  std::int64_t createdAt = 0;
  std::int64_t lastSeenAt = 0;
};

struct StoredVault {
  std::int64_t revision = 0;
  Bytes data;
};

struct VaultRevision {
  std::int64_t revision = 0;
  std::int64_t createdAt = 0;
  std::int64_t size = 0;
  std::string deviceName;
};

struct Code {
  std::string secret;
  std::int64_t expiresAt = 0;
};

struct Enrollment {
  Device device;
  Bytes token;
};

enum class EnrollError { InvalidCode, TooManyDevices };

struct EnrollResult {
  std::optional<Enrollment> enrollment;
  EnrollError error = EnrollError::InvalidCode;
};

// Cuentas, dispositivos y bovedas cifradas. De los codigos y los tokens solo
// se guarda el hash: con una copia de la base de datos no se puede entrar.
//
// Lanza std::runtime_error si falla SQLite. Un objeto no se puede usar desde
// varios hilos, pero si abrir la misma base desde varios procesos.
class Database {
 public:
  static constexpr std::int64_t kMaxDevicesPerUser = 20;
  static constexpr std::int64_t kKeptRevisions = 50;

  explicit Database(const std::filesystem::path& path);
  ~Database();
  Database(const Database&) = delete;
  Database& operator=(const Database&) = delete;

  std::int64_t createUserIfMissing(const std::string& name);
  std::optional<std::int64_t> findUser(const std::string& name);
  std::vector<User> users();

  // Codigo de un solo uso para dar de alta un dispositivo del usuario. Anula
  // el anterior que tuviera pendiente.
  Code createCode(std::int64_t userId, std::int64_t lifetimeSeconds);
  EnrollResult enroll(const std::string& secret, const std::string& deviceName);

  // Comprueba el token y anota el uso.
  std::optional<Device> authenticate(const Bytes& token);
  bool deviceExists(std::int64_t deviceId);
  std::vector<Device> devices(std::int64_t userId);
  bool revokeDevice(std::int64_t userId, std::int64_t deviceId);

  std::int64_t currentRevision(std::int64_t userId);
  // Revision 0 si no hay ninguna.
  StoredVault currentVault(std::int64_t userId);
  std::optional<Bytes> vaultAt(std::int64_t userId, std::int64_t revision);
  std::vector<VaultRevision> revisions(std::int64_t userId);
  // Guarda data si baseRevision sigue siendo la actual, y devuelve la nueva.
  // std::nullopt si otro dispositivo guardo antes.
  std::optional<std::int64_t> storeVault(const Device& device, std::int64_t baseRevision,
                                         const Bytes& data);
  // Deja solo la version actual, y sin rastro de las demas en el archivo.
  // false, sin borrar nada, si revision no es la actual.
  bool deleteOldVaults(std::int64_t userId, std::int64_t revision);

 private:
  class Statement;
  class Transaction;

  void exec(const char* sql);

  sqlite3* db_ = nullptr;
};

}  // namespace crusader::server
