#pragma once

#include <cstddef>
#include <cstdint>

#include "crusader/protocol/Wire.hpp"

// Protocolo entre la app y el servidor, siempre sobre TLS.
//
// Mensaje: longitud u32 (tipo + contenido) | tipo u8 | contenido.
//
// El cliente pregunta y el servidor responde, de uno en uno. El primer
// mensaje de cada conexion tiene que ser Enroll o Authenticate.
//
// El servidor solo ve la boveda cifrada: ni la contraseña maestra ni la clave
// aparecen nunca en este protocolo.
namespace crusader::protocol {

inline constexpr std::uint32_t kProtocolVersion = 1;

inline constexpr std::size_t kHeaderBytes = 5;
inline constexpr std::size_t kMaxVaultBytes = 2 * 1024 * 1024;
inline constexpr std::size_t kMaxFrameBytes = kMaxVaultBytes + 64;
// Antes de identificarse no hace falta mas, y asi un desconocido no puede
// hacer reservar memoria al servidor.
inline constexpr std::size_t kMaxFrameBytesBeforeLogin = 1024;

enum class MessageType : std::uint8_t {
  // --- Peticiones ---
  // u32 version, str codigo, str nombre del dispositivo -> Enrolled
  Enroll = 1,
  // u32 version, blob token -> Authenticated
  Authenticate = 2,
  // (vacio) -> Vault
  GetVault = 3,
  // u64 revision de la que parte (0 = ninguna), blob boveda -> Stored | Conflict
  PutVault = 4,
  // (vacio) -> Code. Codigo de un solo uso para añadir otro dispositivo propio.
  CreateCode = 5,
  // (vacio) -> Devices
  ListDevices = 6,
  // u64 id -> Done
  RevokeDevice = 7,
  // u64 revision -> Done. Borra las versiones anteriores a esa, que tiene que
  // ser la actual.
  DeleteOldVaults = 8,

  // --- Respuestas ---
  // u64 id del dispositivo, str usuario, blob token
  Enrolled = 65,
  // u64 id del dispositivo, str usuario, u64 revision actual
  Authenticated = 66,
  // u64 revision, blob boveda. Revision 0 y vacia si aun no hay ninguna.
  Vault = 67,
  // u64 revision nueva
  Stored = 68,
  // u64 revision actual, blob boveda actual: otro dispositivo guardo antes.
  // Hay que fusionar y volver a subir a partir de esa revision.
  Conflict = 69,
  // str codigo, u64 caducidad (segundos Unix)
  Code = 70,
  // u32 cantidad, y por cada uno: u64 id, str nombre, u64 alta, u64 ultimo uso
  Devices = 71,
  // (vacio)
  Done = 72,
  // u8 ErrorCode, str descripcion. El servidor cierra despues la conexion.
  Error = 127,
};

enum class ErrorCode : std::uint8_t {
  BadRequest = 1,
  UnsupportedVersion = 2,
  // Codigo inexistente, usado o caducado.
  InvalidCode = 3,
  // Token desconocido o dispositivo revocado.
  Unauthorized = 4,
  TooManyDevices = 5,
  Internal = 6,
};

inline Bytes encodeFrame(MessageType type, const Bytes& payload) {
  Bytes frame = Writer().u32(static_cast<std::uint32_t>(payload.size() + 1))
                    .u8(static_cast<std::uint8_t>(type))
                    .take();
  frame.insert(frame.end(), payload.begin(), payload.end());
  return frame;
}

}  // namespace crusader::protocol
