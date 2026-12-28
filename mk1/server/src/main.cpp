#include <sys/stat.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Crypto.hpp"
#include "Database.hpp"
#include "Server.hpp"

using namespace crusader::server;

namespace {

constexpr std::int64_t kInviteLifetime = 48 * 3600;

constexpr const char* kUsage = R"(Uso: crusader_server <orden>

  serve                               Arranca el servidor
  invite <usuario>                    Crea la cuenta si no existe y da un codigo
                                      para añadir un dispositivo (48 horas, un uso)
  users                               Lista las cuentas
  devices <usuario>                   Lista los dispositivos de una cuenta
  revoke <usuario> <id>               Quita el acceso a un dispositivo
  versions <usuario>                  Lista las bovedas guardadas de una cuenta
  export <usuario> <version> <ruta>   Saca una boveda, aun cifrada, a un archivo

Variables de entorno:
  CRUSADER_DATA_DIR      Donde guardar los datos (por defecto ./data)
  CRUSADER_PORT          Puerto en el que escuchar (8443)
  CRUSADER_PUBLIC_HOST   Nombre o IP con que los clientes llegan al servidor
  CRUSADER_PUBLIC_PORT   Puerto con que llegan (por defecto CRUSADER_PORT)
)";

struct UsageError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::string env(const char* name, const std::string& fallback) {
  const char* value = std::getenv(name);
  return value && *value ? value : fallback;
}

std::int64_t parseNumber(const std::string& text) {
  std::int64_t value = 0;
  auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (ec != std::errc() || end != text.data() + text.size() || value <= 0) {
    throw UsageError("Numero no valido: " + text);
  }
  return value;
}

std::uint16_t parsePort(const std::string& text) {
  std::int64_t port = parseNumber(text);
  if (port > 65535) throw UsageError("Puerto no valido: " + text);
  return static_cast<std::uint16_t>(port);
}

std::string formatTime(std::int64_t seconds) {
  std::time_t time = static_cast<std::time_t>(seconds);
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M UTC", std::gmtime(&time));
  return buf;
}

std::int64_t requireUser(Database& db, const std::string& name) {
  auto id = db.findUser(name);
  if (!id) throw std::runtime_error("No existe la cuenta " + name);
  return *id;
}

void serve(Database& db, const std::filesystem::path& dataDir) {
  Server::Options options;
  options.port = parsePort(env("CRUSADER_PORT", "8443"));

  CertificatePaths certificate = ensureCertificate(dataDir);
  Server server(db, certificate, options);
  boost::asio::signal_set signals(server.io(), SIGINT, SIGTERM);
  signals.async_wait([&](auto, int) { server.io().stop(); });

  std::cout << "Crusader escuchando en el puerto " << server.port() << "\nHuella del certificado: "
            << certificateFingerprint(certificate.certificate) << std::endl;
  server.io().run();
}

void invite(Database& db, const std::filesystem::path& dataDir, const std::string& name) {
  std::string host = env("CRUSADER_PUBLIC_HOST", "");
  if (host.empty()) throw UsageError("Falta CRUSADER_PUBLIC_HOST");
  if (host.find(':') != std::string::npos && host.front() != '[') host = "[" + host + "]";
  std::uint16_t port =
      parsePort(env("CRUSADER_PUBLIC_PORT", env("CRUSADER_PORT", "8443")));

  bool validName = !name.empty() && name.size() <= 32 &&
                   std::all_of(name.begin(), name.end(), [](char c) {
                     return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
                   });
  if (!validName) {
    throw UsageError("El usuario solo puede tener a-z, 0-9, - y _, hasta 32 caracteres");
  }

  std::string fingerprint = certificateFingerprint(ensureCertificate(dataDir).certificate);
  Code code = db.createCode(db.createUserIfMissing(name), kInviteLifetime);
  std::cout << "Invitacion para " << name << ", de un solo uso, hasta "
            << formatTime(code.expiresAt) << ".\nQuien la tenga entra en la cuenta: enviala por un "
            << "medio privado.\n\ncrusader://" << host << ":" << port << "/" << code.secret
            << "?fp=" << fingerprint << std::endl;
}

void exportVault(Database& db, const std::string& user, std::int64_t revision,
                 const std::filesystem::path& path) {
  auto data = db.vaultAt(requireUser(db, user), revision);
  if (!data) throw std::runtime_error("Esa version no existe");
  if (std::filesystem::exists(path)) throw std::runtime_error("Ya existe " + path.string());
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data->data()),
            static_cast<std::streamsize>(data->size()));
  out.close();
  if (!out) throw std::runtime_error("No se pudo escribir " + path.string());
}

void run(const std::vector<std::string>& args) {
  const std::string command = args.empty() ? "" : args[0];
  auto expect = [&](std::size_t count) {
    if (args.size() != count + 1) throw UsageError("Argumentos incorrectos para " + command);
  };
  const bool known = command == "serve" || command == "invite" || command == "users" ||
                     command == "devices" || command == "revoke" || command == "versions" ||
                     command == "export";
  if (!known) throw UsageError(command.empty() ? "Falta la orden" : "Orden desconocida: " + command);

  // Todo lo que se crea (base de datos, clave TLS) es solo para este usuario.
  ::umask(077);
  std::filesystem::path dataDir = env("CRUSADER_DATA_DIR", "data");
  std::filesystem::create_directories(dataDir);
  Database db(dataDir / "crusader.db");

  if (command == "serve") {
    expect(0);
    serve(db, dataDir);
  } else if (command == "invite") {
    expect(1);
    invite(db, dataDir, args[1]);
  } else if (command == "users") {
    expect(0);
    for (const User& u : db.users()) {
      std::cout << std::left << std::setw(34) << u.name << u.deviceCount
                << " dispositivo(s), version " << u.revision << "\n";
    }
  } else if (command == "devices") {
    expect(1);
    for (const Device& d : db.devices(requireUser(db, args[1]))) {
      std::cout << std::left << std::setw(6) << d.id << d.name << "  (alta "
                << formatTime(d.createdAt) << ", ultimo uso " << formatTime(d.lastSeenAt) << ")\n";
    }
  } else if (command == "revoke") {
    expect(2);
    if (!db.revokeDevice(requireUser(db, args[1]), parseNumber(args[2]))) {
      throw std::runtime_error("Ese dispositivo no existe en la cuenta");
    }
    std::cout << "Dispositivo revocado\n";
  } else if (command == "versions") {
    expect(1);
    for (const VaultRevision& v : db.revisions(requireUser(db, args[1]))) {
      std::cout << std::left << std::setw(6) << v.revision << formatTime(v.createdAt) << "  "
                << v.size << " bytes, desde " << v.deviceName << "\n";
    }
  } else if (command == "export") {
    expect(3);
    exportVault(db, args[1], parseNumber(args[2]), args[3]);
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  try {
    run(std::vector<std::string>(argv + 1, argv + argc));
    return 0;
  } catch (const UsageError& e) {
    std::cerr << e.what() << "\n\n" << kUsage;
    return 2;
  } catch (const std::exception& e) {
    std::cerr << "Error: " << e.what() << std::endl;
    return 1;
  }
}
