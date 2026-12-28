#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

#include "Crypto.hpp"
#include "Database.hpp"
#include "Server.hpp"
#include "crusader/protocol/Protocol.hpp"

using namespace crusader::server;
using namespace crusader::protocol;
using namespace std::chrono_literals;
namespace asio = boost::asio;
using asio::ip::tcp;

namespace {

void check(bool cond, const std::string& what) {
  if (!cond) throw std::runtime_error("FALLO: " + what);
}

Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

struct TempDir {
  std::filesystem::path path;
  TempDir() {
    std::string pattern = (std::filesystem::temp_directory_path() / "crusader-test-XXXXXX").string();
    if (!mkdtemp(pattern.data())) throw std::runtime_error("mkdtemp");
    path = pattern;
  }
  ~TempDir() { std::filesystem::remove_all(path); }
};

struct Frame {
  MessageType type;
  Bytes payload;
};

class Client {
 public:
  explicit Client(std::uint16_t port, int maxTlsVersion = TLS1_3_VERSION)
      : tls_(asio::ssl::context::tls_client), stream_(io_, tls_) {
    SSL_set_max_proto_version(stream_.native_handle(), maxTlsVersion);
    stream_.next_layer().connect({asio::ip::address_v4::loopback(), port});
    stream_.handshake(asio::ssl::stream_base::client);
  }

  std::string fingerprint() {
    Bytes digest(32);
    X509* cert = SSL_get1_peer_certificate(stream_.native_handle());
    X509_digest(cert, EVP_sha256(), digest.data(), nullptr);
    X509_free(cert);
    return toHex(digest);
  }

  void sendRaw(const Bytes& data) { asio::write(stream_, asio::buffer(data)); }

  Frame receive() {
    Bytes header(kHeaderBytes);
    asio::read(stream_, asio::buffer(header));
    Reader in(header);
    std::size_t length = in.u32();
    auto type = static_cast<MessageType>(in.u8());
    Bytes payload(length - 1);
    asio::read(stream_, asio::buffer(payload));
    return {type, payload};
  }

  Frame request(MessageType type, const Bytes& payload = {}) {
    sendRaw(encodeFrame(type, payload));
    return receive();
  }

  bool closedByServer() {
    boost::system::error_code ec;
    unsigned char byte;
    asio::read(stream_, asio::buffer(&byte, 1), ec);
    return static_cast<bool>(ec);
  }

  Frame enroll(const std::string& code, const std::string& name = "movil") {
    return request(MessageType::Enroll, Writer().u32(kProtocolVersion).str(code).str(name).take());
  }
  Frame login(const Bytes& token) {
    return request(MessageType::Authenticate, Writer().u32(kProtocolVersion).blob(token).take());
  }
  Frame put(std::uint64_t base, const Bytes& vault) {
    return request(MessageType::PutVault, Writer().u64(base).blob(vault).take());
  }

 private:
  asio::io_context io_;
  asio::ssl::context tls_;
  asio::ssl::stream<tcp::socket> stream_;
};

// Servidor en otro hilo. db es otra conexion a la misma base, como la que
// abren las ordenes de administracion.
struct TestServer {
  explicit TestServer(Server::Options options = {}) {
    options.address = "127.0.0.1";
    options.port = 0;
    server.emplace(serverDb, certificate, options);
    port = server->port();
    thread = std::thread([this] { server->io().run(); });
  }
  ~TestServer() {
    server->io().stop();
    thread.join();
  }

  std::string invite(const std::string& user) {
    return db.createCode(db.createUserIfMissing(user), 60).secret;
  }

  TempDir dir;
  Database serverDb{dir.path / "crusader.db"};
  Database db{dir.path / "crusader.db"};
  CertificatePaths certificate = ensureCertificate(dir.path);
  std::optional<Server> server;
  std::uint16_t port = 0;
  std::thread thread;
};

struct Enrolled {
  std::uint64_t id;
  std::string user;
  Bytes token;
};

Enrolled readEnrolled(const Frame& frame) {
  check(frame.type == MessageType::Enrolled, "deberia aceptar el alta");
  Reader in(frame.payload);
  Enrolled e{in.u64(), in.str(), in.blob()};
  in.finish();
  return e;
}

void checkError(const Frame& frame, ErrorCode code, const std::string& what) {
  check(frame.type == MessageType::Error && frame.payload.at(0) == static_cast<unsigned char>(code),
        what);
}

void checkStored(const Frame& frame, std::uint64_t revision) {
  check(frame.type == MessageType::Stored && Reader(frame.payload).u64() == revision,
        "deberia guardarse como version " + std::to_string(revision));
}

void checkVault(const Frame& frame, MessageType type, std::uint64_t revision, const Bytes& vault) {
  check(frame.type == type, "tipo de respuesta");
  Reader in(frame.payload);
  check(in.u64() == revision && in.blob() == vault, "deberia devolver la boveda actual");
}

void testEnrollAndSync() {
  TestServer s;
  std::string code = s.invite("ana");

  Client phone(s.port);
  check(phone.fingerprint() == certificateFingerprint(s.certificate.certificate),
        "la huella de la invitacion deberia ser la del certificado servido");
  Enrolled a = readEnrolled(phone.enroll(code));
  check(a.user == "ana" && a.token.size() == 32, "datos del alta");
  checkVault(phone.request(MessageType::GetVault), MessageType::Vault, 0, {});
  checkStored(phone.put(0, bytes("v1")), 1);

  checkError(Client(s.port).enroll(code), ErrorCode::InvalidCode, "un codigo solo sirve una vez");

  // Segundo dispositivo con un codigo creado desde el primero.
  Frame codeFrame = phone.request(MessageType::CreateCode);
  check(codeFrame.type == MessageType::Code, "CreateCode");
  Client laptop(s.port);
  Enrolled b = readEnrolled(laptop.enroll(Reader(codeFrame.payload).str(), "portátil"));
  check(b.user == "ana" && b.id != a.id && b.token != a.token, "misma cuenta, otro dispositivo");
  checkVault(laptop.request(MessageType::GetVault), MessageType::Vault, 1, bytes("v1"));

  // Los dos parten de la version 1: el segundo en llegar recibe un conflicto.
  checkStored(laptop.put(1, bytes("v2-portatil")), 2);
  checkVault(phone.put(1, bytes("v2-movil")), MessageType::Conflict, 2, bytes("v2-portatil"));
  checkStored(phone.put(2, bytes("v3-fusion")), 3);

  Client again(s.port);
  Frame login = again.login(a.token);
  check(login.type == MessageType::Authenticated, "deberia entrar con su token");
  Reader in(login.payload);
  check(in.u64() == a.id && in.str() == "ana" && in.u64() == 3, "datos de la sesion");
}

void testUsersAreIsolated() {
  TestServer s;
  Client ana(s.port);
  Client leo(s.port);
  Enrolled a = readEnrolled(ana.enroll(s.invite("ana")));
  readEnrolled(leo.enroll(s.invite("leo")));
  checkStored(ana.put(0, bytes("de ana")), 1);

  checkVault(leo.request(MessageType::GetVault), MessageType::Vault, 0, {});
  checkStored(leo.put(0, bytes("de leo")), 1);
  checkVault(ana.request(MessageType::GetVault), MessageType::Vault, 1, bytes("de ana"));

  Frame devices = leo.request(MessageType::ListDevices);
  check(devices.type == MessageType::Devices && Reader(devices.payload).u32() == 1,
        "solo deberia ver sus dispositivos");
  checkError(leo.request(MessageType::RevokeDevice, Writer().u64(a.id).take()),
             ErrorCode::BadRequest, "no deberia poder revocar los de otro");
  check(ana.request(MessageType::GetVault).type == MessageType::Vault, "ana sigue dentro");
}

void testRevoke() {
  TestServer s;
  Client phone(s.port);
  Client lost(s.port);
  readEnrolled(phone.enroll(s.invite("ana")));
  Enrolled b = readEnrolled(lost.enroll(s.invite("ana"), "perdido"));

  check(phone.request(MessageType::RevokeDevice, Writer().u64(b.id).take()).type ==
            MessageType::Done,
        "deberia revocarlo");
  checkError(lost.request(MessageType::GetVault), ErrorCode::Unauthorized,
             "la conexion ya abierta deberia dejar de servir");
  check(lost.closedByServer(), "y cerrarse");
  checkError(Client(s.port).login(b.token), ErrorCode::Unauthorized, "el token tampoco");
}

void testRejectsBadRequests() {
  TestServer s;
  checkError(Client(s.port).request(MessageType::GetVault), ErrorCode::Unauthorized,
             "sin identificarse no se puede pedir nada");
  checkError(Client(s.port).login(Bytes(32)), ErrorCode::Unauthorized, "token inventado");
  checkError(Client(s.port).enroll(""), ErrorCode::InvalidCode, "codigo vacio");
  checkError(Client(s.port).request(MessageType::Authenticate,
                                    Writer().u32(99).blob(Bytes(32)).take()),
             ErrorCode::UnsupportedVersion, "version desconocida");
  checkError(Client(s.port).request(MessageType::Authenticate, Bytes{0, 0}), ErrorCode::BadRequest,
             "mensaje cortado");
  // Un blob que dice medir 4 GB dentro de un mensaje pequeño.
  checkError(Client(s.port).request(MessageType::Authenticate,
                                    Writer().u32(kProtocolVersion).u32(0xffffffff).take()),
             ErrorCode::BadRequest, "longitud falsa");
  checkError(Client(s.port).enroll(s.invite("ana"), "a\x1b[31mb"), ErrorCode::BadRequest,
             "caracteres de control en el nombre");

  for (std::uint32_t length : {std::uint32_t{0}, std::uint32_t{2048}, std::uint32_t{0xffffffff}}) {
    Client client(s.port);
    client.sendRaw(Writer().u32(length).u8(2).take());
    checkError(client.receive(), ErrorCode::BadRequest, "tamaño de mensaje no valido");
  }

  Client ana(s.port);
  readEnrolled(ana.enroll(s.invite("ana")));
  Bytes biggest(kMaxVaultBytes, 7);
  checkStored(ana.put(0, biggest), 1);
  checkVault(ana.request(MessageType::GetVault), MessageType::Vault, 1, biggest);
  checkError(ana.put(1, Bytes(kMaxVaultBytes + 1)), ErrorCode::BadRequest, "boveda demasiado grande");
}

void testRequiresTls13() {
  TestServer s;
  bool rejected = false;
  try {
    Client old(s.port, TLS1_2_VERSION);
  } catch (const boost::system::system_error&) {
    rejected = true;
  }
  check(rejected, "TLS 1.2 no deberia aceptarse");
}

void testSilentClientsDoNotBlock() {
  Server::Options options;
  options.timeout = 500ms;
  options.maxConnectionsPerIp = 5;
  TestServer s(options);

  asio::io_context io;
  std::vector<tcp::socket> silent;
  for (int i = 0; i < 4; ++i) {
    silent.emplace_back(io).connect({asio::ip::address_v4::loopback(), s.port});
  }
  auto start = std::chrono::steady_clock::now();
  Client ana(s.port);
  readEnrolled(ana.enroll(s.invite("ana")));
  check(std::chrono::steady_clock::now() - start < 400ms, "los demas deberian entrar sin esperar");

  bool rejected = false;
  try {
    Client tooMany(s.port);
  } catch (const boost::system::system_error&) {
    rejected = true;
  }
  check(rejected, "deberia haber un limite de conexiones por IP");

  unsigned char byte;
  boost::system::error_code ec;
  silent[0].read_some(asio::buffer(&byte, 1), ec);
  check(static_cast<bool>(ec), "un cliente callado deberia acabar desconectado");
  std::this_thread::sleep_for(200ms);
  check(ana.closedByServer(), "una sesion inactiva tambien");
  Client(s.port).enroll(s.invite("ana"));  // Los huecos se liberan.
}

void testDatabaseRules() {
  TempDir dir;
  Database db(dir.path / "crusader.db");
  std::int64_t ana = db.createUserIfMissing("ana");
  check(db.createUserIfMissing("ana") == ana, "no deberia duplicar la cuenta");

  check(!db.enroll(db.createCode(ana, -1).secret, "x").enrollment, "codigo caducado");
  std::string replaced = db.createCode(ana, 60).secret;
  std::string code = db.createCode(ana, 60).secret;
  check(!db.enroll(replaced, "x").enrollment, "un codigo nuevo anula el anterior");

  EnrollResult enrolled = db.enroll(code, "movil");
  check(enrolled.enrollment.has_value(), "alta");
  const Device device = enrolled.enrollment->device;

  const int total = static_cast<int>(Database::kKeptRevisions) + 5;
  for (int i = 0; i < total; ++i) {
    check(db.storeVault(device, i, bytes(std::to_string(i + 1))) == i + 1, "guardar");
  }
  auto revisions = db.revisions(ana);
  check(revisions.size() == Database::kKeptRevisions && revisions.front().revision == total,
        "deberia conservar solo las ultimas versiones");
  check(!db.vaultAt(ana, 5) && db.vaultAt(ana, 6) == bytes("6"), "versiones antiguas");
  check(!db.storeVault(device, total - 1, bytes("x")) && !db.storeVault(device, total + 1, bytes("x")),
        "solo se puede guardar a partir de la actual");

  for (std::int64_t i = 1; i < Database::kMaxDevicesPerUser; ++i) {
    check(db.enroll(db.createCode(ana, 60).secret, "otro").enrollment.has_value(), "alta");
  }
  EnrollResult full = db.enroll(db.createCode(ana, 60).secret, "sobra");
  check(!full.enrollment && full.error == EnrollError::TooManyDevices, "tope de dispositivos");
}

void testNoSecretsOnDisk() {
  TempDir dir;
  std::string code;
  Bytes token;
  {
    Database db(dir.path / "crusader.db");
    std::int64_t ana = db.createUserIfMissing("ana");
    token = db.enroll(db.createCode(ana, 60).secret, "movil").enrollment->token;
    code = db.createCode(ana, 60).secret;
  }
  std::ifstream in(dir.path / "crusader.db", std::ios::binary);
  std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  check(content.find("movil") != std::string::npos, "la base de datos deberia tener contenido");
  check(content.find(code) == std::string::npos &&
            content.find(std::string(token.begin(), token.end())) == std::string::npos,
        "ni codigos ni tokens deberian estar en claro");
}

void testDeleteOldVaults() {
  TempDir dir;
  Database db(dir.path / "crusader.db");
  auto enroll = [&](const char* user) {
    return db.enroll(db.createCode(db.createUserIfMissing(user), 60).secret, "movil")
        .enrollment->device;
  };
  Device ana = enroll("ana");
  Device luis = enroll("luis");
  db.storeVault(ana, 0, bytes("version-antigua-de-ana"));
  db.storeVault(ana, 1, bytes("version-actual-de-ana"));
  db.storeVault(luis, 0, bytes("primera-de-luis"));
  db.storeVault(luis, 1, bytes("segunda-de-luis"));

  check(!db.deleteOldVaults(ana.userId, 1) && !db.deleteOldVaults(ana.userId, 3) &&
            db.revisions(ana.userId).size() == 2,
        "solo a partir de la version actual");
  check(db.deleteOldVaults(ana.userId, 2) && db.revisions(ana.userId).size() == 1 &&
            db.currentVault(ana.userId).data == bytes("version-actual-de-ana"),
        "deberia quedar solo la actual");
  check(db.revisions(luis.userId).size() == 2, "sin tocar otras cuentas");

  std::string content;
  for (const char* name : {"crusader.db", "crusader.db-wal"}) {
    std::ifstream in(dir.path / name, std::ios::binary);
    content.append((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  }
  check(content.find("version-actual-de-ana") != std::string::npos &&
            content.find("version-antigua-de-ana") == std::string::npos,
        "lo borrado no deberia seguir en el disco");
}

void testCertificateIsStable() {
  TempDir dir;
  CertificatePaths first = ensureCertificate(dir.path);
  std::string fingerprint = certificateFingerprint(first.certificate);
  check(certificateFingerprint(ensureCertificate(dir.path).certificate) == fingerprint,
        "deberia reutilizar el certificado");

  std::filesystem::remove(first.privateKey);
  bool refused = false;
  try {
    ensureCertificate(dir.path);
  } catch (const std::runtime_error&) {
    refused = true;
  }
  check(refused, "no deberia sustituirlo en silencio si falta la clave");
}

}  // namespace

int main() {
  // Si algo se queda esperando para siempre, que el test falle y no se cuelgue.
  alarm(60);
  try {
    testDatabaseRules();
    testNoSecretsOnDisk();
    testDeleteOldVaults();
    testCertificateIsStable();
    testEnrollAndSync();
    testUsersAreIsolated();
    testRevoke();
    testRejectsBadRequests();
    testRequiresTls13();
    testSilentClientsDoNotBlock();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }
  std::cout << "OK: todos los tests del servidor pasaron" << std::endl;
  return 0;
}
