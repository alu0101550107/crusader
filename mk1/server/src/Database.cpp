#include "Database.hpp"

#include <ctime>
#include <stdexcept>

#include "Crypto.hpp"

namespace crusader::server {

namespace {

constexpr int kSchemaVersion = 1;

constexpr const char* kSchema = R"sql(
  CREATE TABLE users (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT NOT NULL UNIQUE
  ) STRICT;
  CREATE TABLE codes (
    user_id INTEGER PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
    hash BLOB NOT NULL UNIQUE,
    expires_at INTEGER NOT NULL
  ) STRICT;
  CREATE TABLE devices (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    name TEXT NOT NULL,
    token_hash BLOB NOT NULL UNIQUE,
    created_at INTEGER NOT NULL,
    last_seen_at INTEGER NOT NULL
  ) STRICT;
  CREATE INDEX devices_by_user ON devices(user_id);
  CREATE TABLE vaults (
    user_id INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    revision INTEGER NOT NULL,
    created_at INTEGER NOT NULL,
    device_name TEXT NOT NULL,
    data BLOB NOT NULL,
    PRIMARY KEY (user_id, revision)
  ) STRICT;
)sql";

std::int64_t now() { return static_cast<std::int64_t>(std::time(nullptr)); }

Bytes hashOf(const std::string& s) { return sha256(s.data(), s.size()); }
Bytes hashOf(const Bytes& b) { return sha256(b.data(), b.size()); }

[[noreturn]] void fail(sqlite3* db) {
  throw std::runtime_error(std::string("SQLite: ") + sqlite3_errmsg(db));
}

}  // namespace

class Database::Statement {
 public:
  template <typename... Args>
  Statement(sqlite3* db, const char* sql, const Args&... args) : db_(db) {
    if (sqlite3_prepare_v2(db_, sql, -1, &stmt_, nullptr) != SQLITE_OK) fail(db_);
    [[maybe_unused]] int index = 0;  // Sin usar si no hay args.
    (bind(++index, args), ...);
  }
  ~Statement() { sqlite3_finalize(stmt_); }
  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;

  // true si hay una fila que leer.
  bool step() {
    int rc = sqlite3_step(stmt_);
    if (rc == SQLITE_ROW) return true;
    if (rc != SQLITE_DONE) fail(db_);
    return false;
  }

  std::int64_t integer(int column) { return sqlite3_column_int64(stmt_, column); }
  std::string text(int column) {
    const auto* p = sqlite3_column_text(stmt_, column);
    return p ? std::string(reinterpret_cast<const char*>(p),
                           static_cast<std::size_t>(sqlite3_column_bytes(stmt_, column)))
             : std::string();
  }
  Bytes blob(int column) {
    const auto* p = static_cast<const unsigned char*>(sqlite3_column_blob(stmt_, column));
    return p ? Bytes(p, p + sqlite3_column_bytes(stmt_, column)) : Bytes();
  }

 private:
  // Las referencias enlazadas viven mas que el Statement: siempre son
  // parametros o variables locales de la funcion que lo crea.
  void bind(int index, std::int64_t value) {
    if (sqlite3_bind_int64(stmt_, index, value) != SQLITE_OK) fail(db_);
  }
  void bind(int index, const std::string& value) {
    if (sqlite3_bind_text(stmt_, index, value.data(), static_cast<int>(value.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK) {
      fail(db_);
    }
  }
  void bind(int index, const Bytes& value) {
    if (sqlite3_bind_blob(stmt_, index, value.data(), static_cast<int>(value.size()),
                          SQLITE_TRANSIENT) != SQLITE_OK) {
      fail(db_);
    }
  }

  sqlite3* db_;
  sqlite3_stmt* stmt_ = nullptr;
};

// IMMEDIATE: toma el bloqueo de escritura al empezar, para que lo que se lee
// dentro siga siendo cierto al escribir aunque haya otro proceso.
class Database::Transaction {
 public:
  explicit Transaction(Database& db) : db_(db) { db_.exec("BEGIN IMMEDIATE"); }
  ~Transaction() {
    if (!done_) sqlite3_exec(db_.db_, "ROLLBACK", nullptr, nullptr, nullptr);
  }
  void commit() {
    db_.exec("COMMIT");
    done_ = true;
  }

 private:
  Database& db_;
  bool done_ = false;
};

Database::Database(const std::filesystem::path& path) {
  if (sqlite3_open(reinterpret_cast<const char*>(path.u8string().c_str()), &db_) != SQLITE_OK) {
    std::string message = sqlite3_errmsg(db_);
    sqlite3_close(db_);
    throw std::runtime_error("No se pudo abrir " + path.string() + ": " + message);
  }
  try {
    sqlite3_busy_timeout(db_, 5000);
    exec("PRAGMA journal_mode = WAL");
    exec("PRAGMA synchronous = FULL");
    exec("PRAGMA foreign_keys = ON");
    exec("PRAGMA secure_delete = ON");

    Transaction transaction(*this);
    std::int64_t version = 0;
    {
      Statement s(db_, "PRAGMA user_version");
      if (s.step()) version = s.integer(0);
    }
    if (version > kSchemaVersion) {
      throw std::runtime_error("La base de datos es de una version mas nueva del servidor");
    }
    if (version == 0) {
      exec(kSchema);
      exec(("PRAGMA user_version = " + std::to_string(kSchemaVersion)).c_str());
    }
    transaction.commit();
  } catch (...) {
    sqlite3_close(db_);
    throw;
  }
}

Database::~Database() { sqlite3_close(db_); }

void Database::exec(const char* sql) {
  if (sqlite3_exec(db_, sql, nullptr, nullptr, nullptr) != SQLITE_OK) fail(db_);
}

std::int64_t Database::createUserIfMissing(const std::string& name) {
  Statement(db_, "INSERT INTO users (name) VALUES (?) ON CONFLICT DO NOTHING", name).step();
  return findUser(name).value();
}

std::optional<std::int64_t> Database::findUser(const std::string& name) {
  Statement s(db_, "SELECT id FROM users WHERE name = ?", name);
  if (!s.step()) return std::nullopt;
  return s.integer(0);
}

std::vector<User> Database::users() {
  Statement s(db_,
              "SELECT id, name, (SELECT COUNT(*) FROM devices WHERE user_id = users.id),"
              " (SELECT COALESCE(MAX(revision), 0) FROM vaults WHERE user_id = users.id)"
              " FROM users ORDER BY name");
  std::vector<User> result;
  while (s.step()) result.push_back({s.integer(0), s.text(1), s.integer(2), s.integer(3)});
  return result;
}

Code Database::createCode(std::int64_t userId, std::int64_t lifetimeSeconds) {
  // 128 bits al azar: no hace falta limitar los intentos de adivinarlo.
  Code code{toHex(randomBytes(16)), now() + lifetimeSeconds};
  Statement(db_,
            "INSERT INTO codes (user_id, hash, expires_at) VALUES (?, ?, ?)"
            " ON CONFLICT (user_id) DO UPDATE SET hash = excluded.hash,"
            " expires_at = excluded.expires_at",
            userId, hashOf(code.secret), code.expiresAt)
      .step();
  return code;
}

EnrollResult Database::enroll(const std::string& secret, const std::string& deviceName) {
  Transaction transaction(*this);
  const Bytes hash = hashOf(secret);

  Enrollment enrollment;
  Device& device = enrollment.device;
  {
    Statement s(db_,
                "SELECT users.id, users.name,"
                " (SELECT COUNT(*) FROM devices WHERE user_id = users.id)"
                " FROM codes JOIN users ON users.id = codes.user_id"
                " WHERE codes.hash = ? AND codes.expires_at > ?",
                hash, now());
    if (!s.step()) return {std::nullopt, EnrollError::InvalidCode};
    device.userId = s.integer(0);
    device.userName = s.text(1);
    if (s.integer(2) >= kMaxDevicesPerUser) return {std::nullopt, EnrollError::TooManyDevices};
  }

  device.name = deviceName;
  device.createdAt = device.lastSeenAt = now();
  enrollment.token = randomBytes(32);
  Statement(db_, "DELETE FROM codes WHERE hash = ?", hash).step();
  Statement(db_,
            "INSERT INTO devices (user_id, name, token_hash, created_at, last_seen_at)"
            " VALUES (?, ?, ?, ?, ?)",
            device.userId, device.name, hashOf(enrollment.token), device.createdAt,
            device.lastSeenAt)
      .step();
  device.id = sqlite3_last_insert_rowid(db_);
  transaction.commit();
  return {std::move(enrollment)};
}

std::optional<Device> Database::authenticate(const Bytes& token) {
  Statement s(db_,
              "SELECT devices.id, user_id, users.name, devices.name, created_at"
              " FROM devices JOIN users ON users.id = user_id WHERE token_hash = ?",
              hashOf(token));
  if (!s.step()) return std::nullopt;
  Device device{s.integer(0), s.integer(1), s.text(2), s.text(3), s.integer(4), now()};
  Statement(db_, "UPDATE devices SET last_seen_at = ? WHERE id = ?", device.lastSeenAt, device.id)
      .step();
  return device;
}

bool Database::deviceExists(std::int64_t deviceId) {
  return Statement(db_, "SELECT 1 FROM devices WHERE id = ?", deviceId).step();
}

std::vector<Device> Database::devices(std::int64_t userId) {
  Statement s(db_,
              "SELECT devices.id, user_id, users.name, devices.name, created_at, last_seen_at"
              " FROM devices JOIN users ON users.id = user_id WHERE user_id = ?"
              " ORDER BY devices.id",
              userId);
  std::vector<Device> result;
  while (s.step()) {
    result.push_back(
        {s.integer(0), s.integer(1), s.text(2), s.text(3), s.integer(4), s.integer(5)});
  }
  return result;
}

bool Database::revokeDevice(std::int64_t userId, std::int64_t deviceId) {
  Statement(db_, "DELETE FROM devices WHERE id = ? AND user_id = ?", deviceId, userId).step();
  return sqlite3_changes(db_) > 0;
}

std::int64_t Database::currentRevision(std::int64_t userId) {
  Statement s(db_, "SELECT COALESCE(MAX(revision), 0) FROM vaults WHERE user_id = ?", userId);
  s.step();
  return s.integer(0);
}

StoredVault Database::currentVault(std::int64_t userId) {
  Statement s(db_,
              "SELECT revision, data FROM vaults WHERE user_id = ?"
              " ORDER BY revision DESC LIMIT 1",
              userId);
  if (!s.step()) return {};
  return {s.integer(0), s.blob(1)};
}

std::optional<Bytes> Database::vaultAt(std::int64_t userId, std::int64_t revision) {
  Statement s(db_, "SELECT data FROM vaults WHERE user_id = ? AND revision = ?", userId, revision);
  if (!s.step()) return std::nullopt;
  return s.blob(0);
}

std::vector<VaultRevision> Database::revisions(std::int64_t userId) {
  Statement s(db_,
              "SELECT revision, created_at, LENGTH(data), device_name FROM vaults"
              " WHERE user_id = ? ORDER BY revision DESC",
              userId);
  std::vector<VaultRevision> result;
  while (s.step()) result.push_back({s.integer(0), s.integer(1), s.integer(2), s.text(3)});
  return result;
}

std::optional<std::int64_t> Database::storeVault(const Device& device, std::int64_t baseRevision,
                                                 const Bytes& data) {
  Transaction transaction(*this);
  if (currentRevision(device.userId) != baseRevision) return std::nullopt;

  const std::int64_t revision = baseRevision + 1;
  Statement(db_,
            "INSERT INTO vaults (user_id, revision, created_at, device_name, data)"
            " VALUES (?, ?, ?, ?, ?)",
            device.userId, revision, now(), device.name, data)
      .step();
  Statement(db_, "DELETE FROM vaults WHERE user_id = ? AND revision <= ?", device.userId,
            revision - kKeptRevisions)
      .step();
  transaction.commit();
  return revision;
}

bool Database::deleteOldVaults(std::int64_t userId, std::int64_t revision) {
  {
    Transaction transaction(*this);
    if (revision == 0 || currentRevision(userId) != revision) return false;
    Statement(db_, "DELETE FROM vaults WHERE user_id = ? AND revision < ?", userId, revision).step();
    transaction.commit();
  }
  // El WAL todavia conserva las paginas de antes.
  exec("PRAGMA wal_checkpoint(TRUNCATE)");
  return true;
}

}  // namespace crusader::server
