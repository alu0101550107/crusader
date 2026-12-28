#pragma once

#include <filesystem>
#include <string>

#include "crusader/protocol/Wire.hpp"

namespace crusader::server {

using protocol::Bytes;

Bytes randomBytes(std::size_t size);
Bytes sha256(const void* data, std::size_t size);
std::string toHex(const Bytes& bytes);

struct CertificatePaths {
  std::filesystem::path certificate;
  std::filesystem::path privateKey;
};

// Certificado autofirmado del servidor, creado la primera vez. Los clientes no
// lo validan contra una CA sino por su huella, que viaja en la invitacion: si
// se pierde el archivo hay que volver a invitar a todos los dispositivos.
CertificatePaths ensureCertificate(const std::filesystem::path& dataDir);

// SHA-256 del certificado, en hexadecimal.
std::string certificateFingerprint(const std::filesystem::path& certificate);

}  // namespace crusader::server
