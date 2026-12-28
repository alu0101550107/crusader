#pragma once

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

#include "Crypto.hpp"
#include "Database.hpp"

namespace crusader::server {

// Atiende el protocolo de crusader/protocol/Protocol.hpp.
//
// Un solo hilo a proposito: cada peticion son unos milisegundos de SQLite, de
// sobra para un grupo pequeño, y evita bloqueos entre hilos.
class Server {
 public:
  struct Options {
    std::string address = "0.0.0.0";
    std::uint16_t port = 8443;
    // Limite para el handshake TLS, y para cada lectura o escritura.
    std::chrono::milliseconds timeout = std::chrono::seconds(20);
    std::size_t maxConnections = 256;
    // Holgado: detras de un proxy (el de Docker, por ejemplo) todos los
    // clientes pueden llegar con la misma IP.
    std::size_t maxConnectionsPerIp = 64;
  };

  // Empieza a escuchar; las conexiones se atienden al ejecutar io().
  Server(Database& db, const CertificatePaths& certificate, Options options);

  boost::asio::io_context& io() { return io_; }
  // El puerto real, si se pidio el 0.
  std::uint16_t port() const { return port_; }

 private:
  class ConnectionSlot;

  boost::asio::awaitable<void> acceptLoop(boost::asio::ip::tcp::acceptor acceptor);
  boost::asio::awaitable<void> serve(boost::asio::ip::tcp::socket socket, std::string ip);

  Database& db_;
  Options options_;
  boost::asio::ssl::context tls_;
  std::uint16_t port_ = 0;
  std::size_t connections_ = 0;
  std::map<std::string, std::size_t> connectionsByIp_;
  // El ultimo, para destruirse el primero: al hacerlo termina las conexiones
  // que sigan abiertas, y esas aun usan todo lo anterior.
  boost::asio::io_context io_{1};
};

}  // namespace crusader::server
