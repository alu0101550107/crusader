#include "Server.hpp"

#include <boost/beast/core/tcp_stream.hpp>

#include <algorithm>
#include <array>
#include <iostream>
#include <optional>
#include <stdexcept>

#include "crusader/protocol/Protocol.hpp"

namespace crusader::server {

namespace asio = boost::asio;
using asio::ip::tcp;
using boost::system::error_code;
using namespace crusader::protocol;

namespace {

constexpr std::int64_t kDeviceCodeLifetime = 10 * 60;
constexpr std::size_t kMaxDeviceNameBytes = 64;

struct Reply {
  MessageType type;
  Bytes payload;
};

// Rechaza la peticion y cierra la conexion.
struct RequestError : std::runtime_error {
  RequestError(ErrorCode code, const char* message) : std::runtime_error(message), code(code) {}
  ErrorCode code;
};

void requireVersion(std::uint32_t version) {
  if (version != kProtocolVersion) {
    throw RequestError(ErrorCode::UnsupportedVersion, "Version de protocolo no soportada");
  }
}

// El nombre acaba en la terminal del administrador (y en el registro): sin
// caracteres de control.
bool isValidDeviceName(const std::string& name) {
  return !name.empty() && name.size() <= kMaxDeviceNameBytes &&
         std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}

Reply handleLogin(Database& db, MessageType type, const Bytes& payload,
                  std::optional<Device>& device) {
  Reader in(payload);
  if (type == MessageType::Enroll) {
    requireVersion(in.u32());
    std::string code = in.str();
    std::string name = in.str();
    in.finish();
    if (!isValidDeviceName(name)) {
      throw RequestError(ErrorCode::BadRequest, "Nombre de dispositivo no valido");
    }
    EnrollResult result = db.enroll(code, name);
    if (!result.enrollment) {
      if (result.error == EnrollError::TooManyDevices) {
        throw RequestError(ErrorCode::TooManyDevices, "La cuenta tiene demasiados dispositivos");
      }
      throw RequestError(ErrorCode::InvalidCode, "Codigo no valido o caducado");
    }
    device = result.enrollment->device;
    std::cout << "Alta de dispositivo " << device->id << " de " << device->userName << std::endl;
    return {MessageType::Enrolled, Writer()
                                       .u64(static_cast<std::uint64_t>(device->id))
                                       .str(device->userName)
                                       .blob(result.enrollment->token)
                                       .take()};
  }
  if (type == MessageType::Authenticate) {
    requireVersion(in.u32());
    Bytes token = in.blob();
    in.finish();
    device = db.authenticate(token);
    if (!device) throw RequestError(ErrorCode::Unauthorized, "Dispositivo no autorizado");
    return {MessageType::Authenticated,
            Writer()
                .u64(static_cast<std::uint64_t>(device->id))
                .str(device->userName)
                .u64(static_cast<std::uint64_t>(db.currentRevision(device->userId)))
                .take()};
  }
  throw RequestError(ErrorCode::Unauthorized, "Hay que identificarse primero");
}

Reply handleRequest(Database& db, MessageType type, const Bytes& payload, const Device& device) {
  // En cada peticion: revocar un dispositivo corta tambien sus conexiones.
  if (!db.deviceExists(device.id)) {
    throw RequestError(ErrorCode::Unauthorized, "Dispositivo no autorizado");
  }

  Reader in(payload);
  switch (type) {
    case MessageType::GetVault: {
      in.finish();
      StoredVault vault = db.currentVault(device.userId);
      return {MessageType::Vault,
              Writer().u64(static_cast<std::uint64_t>(vault.revision)).blob(vault.data).take()};
    }
    case MessageType::PutVault: {
      auto base = static_cast<std::int64_t>(in.u64());
      Bytes data = in.blob();
      in.finish();
      if (data.empty() || data.size() > kMaxVaultBytes) {
        throw RequestError(ErrorCode::BadRequest, "Tamaño de boveda no valido");
      }
      if (auto revision = db.storeVault(device, base, data)) {
        return {MessageType::Stored, Writer().u64(static_cast<std::uint64_t>(*revision)).take()};
      }
      StoredVault vault = db.currentVault(device.userId);
      return {MessageType::Conflict,
              Writer().u64(static_cast<std::uint64_t>(vault.revision)).blob(vault.data).take()};
    }
    case MessageType::CreateCode: {
      in.finish();
      Code code = db.createCode(device.userId, kDeviceCodeLifetime);
      return {MessageType::Code,
              Writer().str(code.secret).u64(static_cast<std::uint64_t>(code.expiresAt)).take()};
    }
    case MessageType::ListDevices: {
      in.finish();
      std::vector<Device> devices = db.devices(device.userId);
      Writer out;
      out.u32(static_cast<std::uint32_t>(devices.size()));
      for (const Device& d : devices) {
        out.u64(static_cast<std::uint64_t>(d.id))
            .str(d.name)
            .u64(static_cast<std::uint64_t>(d.createdAt))
            .u64(static_cast<std::uint64_t>(d.lastSeenAt));
      }
      return {MessageType::Devices, out.take()};
    }
    case MessageType::RevokeDevice: {
      auto id = static_cast<std::int64_t>(in.u64());
      in.finish();
      if (!db.revokeDevice(device.userId, id)) {
        throw RequestError(ErrorCode::BadRequest, "Ese dispositivo no existe");
      }
      std::cout << "Dispositivo " << id << " de " << device.userName << " revocado" << std::endl;
      return {MessageType::Done, {}};
    }
    case MessageType::DeleteOldVaults: {
      auto revision = static_cast<std::int64_t>(in.u64());
      in.finish();
      if (!db.deleteOldVaults(device.userId, revision)) {
        throw RequestError(ErrorCode::BadRequest, "Esa no es la version actual");
      }
      std::cout << "Versiones antiguas de " << device.userName << " borradas" << std::endl;
      return {MessageType::Done, {}};
    }
    default:
      throw RequestError(ErrorCode::BadRequest, "Peticion desconocida");
  }
}

}  // namespace

// Cuenta una conexion mientras vive.
class Server::ConnectionSlot {
 public:
  ConnectionSlot(Server& server, const std::string& ip) : server_(server), ip_(ip) {
    ++server_.connections_;
    ++server_.connectionsByIp_[ip_];
  }
  ~ConnectionSlot() {
    --server_.connections_;
    auto it = server_.connectionsByIp_.find(ip_);
    if (--it->second == 0) server_.connectionsByIp_.erase(it);
  }
  ConnectionSlot(const ConnectionSlot&) = delete;
  ConnectionSlot& operator=(const ConnectionSlot&) = delete;

 private:
  Server& server_;
  std::string ip_;
};

Server::Server(Database& db, const CertificatePaths& certificate, Options options)
    : db_(db), options_(std::move(options)), tls_(asio::ssl::context::tls_server) {
  if (SSL_CTX_set_min_proto_version(tls_.native_handle(), TLS1_3_VERSION) != 1) {
    throw std::runtime_error("OpenSSL no soporta TLS 1.3");
  }
  tls_.use_certificate_chain_file(certificate.certificate.string());
  tls_.use_private_key_file(certificate.privateKey.string(), asio::ssl::context::pem);

  tcp::acceptor acceptor(
      io_, tcp::endpoint(asio::ip::make_address(options_.address), options_.port));
  port_ = acceptor.local_endpoint().port();
  asio::co_spawn(io_, acceptLoop(std::move(acceptor)), asio::detached);
}

asio::awaitable<void> Server::acceptLoop(tcp::acceptor acceptor) {
  for (;;) {
    error_code ec;
    tcp::socket socket(io_);
    co_await acceptor.async_accept(socket, asio::redirect_error(asio::use_awaitable, ec));
    if (ec) {
      // Transitorio (por ejemplo, sin descriptores libres): la espera evita
      // reintentar en bucle a toda velocidad.
      std::cerr << "No se pudo aceptar una conexion: " << ec.message() << std::endl;
      asio::steady_timer pause(io_, std::chrono::milliseconds(200));
      co_await pause.async_wait(asio::redirect_error(asio::use_awaitable, ec));
      continue;
    }

    tcp::endpoint remote = socket.remote_endpoint(ec);
    if (ec) continue;
    std::string ip = remote.address().to_string();
    auto sameIp = connectionsByIp_.find(ip);
    if (connections_ >= options_.maxConnections ||
        (sameIp != connectionsByIp_.end() && sameIp->second >= options_.maxConnectionsPerIp)) {
      continue;
    }
    // El handshake va en serve(), nunca aqui: un cliente que conecta y calla
    // no puede impedir que entren los demas.
    asio::co_spawn(io_, serve(std::move(socket), std::move(ip)), asio::detached);
  }
}

asio::awaitable<void> Server::serve(tcp::socket socket, std::string ip) {
  ConnectionSlot slot(*this, ip);
  try {
    asio::ssl::stream<boost::beast::tcp_stream> stream(std::move(socket), tls_);
    auto& lowest = stream.next_layer();
    lowest.expires_after(options_.timeout);
    co_await stream.async_handshake(asio::ssl::stream_base::server, asio::use_awaitable);

    std::optional<Device> device;
    for (;;) {
      lowest.expires_after(options_.timeout);
      Bytes header(kHeaderBytes);
      co_await asio::async_read(stream, asio::buffer(header), asio::use_awaitable);
      Reader in(header);
      const std::size_t length = in.u32();
      const auto type = static_cast<MessageType>(in.u8());

      std::optional<Reply> reply;
      bool close = false;
      if (length == 0 || length > (device ? kMaxFrameBytes : kMaxFrameBytesBeforeLogin)) {
        reply = Reply{MessageType::Error, Writer()
                                              .u8(static_cast<std::uint8_t>(ErrorCode::BadRequest))
                                              .str("Tamaño de mensaje no valido")
                                              .take()};
        close = true;
      } else {
        Bytes payload(length - 1);
        co_await asio::async_read(stream, asio::buffer(payload), asio::use_awaitable);

        ErrorCode code = ErrorCode::Internal;
        std::string message;
        try {
          reply = device ? handleRequest(db_, type, payload, *device)
                         : handleLogin(db_, type, payload, device);
        } catch (const RequestError& e) {
          code = e.code;
          message = e.what();
        } catch (const WireError& e) {
          code = ErrorCode::BadRequest;
          message = e.what();
        } catch (const std::exception& e) {
          // El detalle se queda en el registro del servidor.
          std::cerr << "Error interno: " << e.what() << std::endl;
          message = "Error interno del servidor";
        }
        if (!reply) {
          reply = Reply{MessageType::Error,
                        Writer().u8(static_cast<std::uint8_t>(code)).str(message).take()};
          close = true;
        }
      }

      Bytes frame = encodeFrame(reply->type, reply->payload);
      lowest.expires_after(options_.timeout);
      co_await asio::async_write(stream, asio::buffer(frame), asio::use_awaitable);
      if (close) {
        co_await stream.async_shutdown(asio::use_awaitable);
        co_return;
      }
    }
  } catch (const std::exception&) {
    // Desconexion, tiempo agotado o algo que no hablaba TLS: nada que hacer.
  }
}

}  // namespace crusader::server
