#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "crusader/PasswordEntry.hpp"
#include "crusader/VaultCrypto.hpp"

namespace crusader {

// Clave de una boveda abierta, junto a lo necesario para volver a derivarla
// de la contraseña maestra. Mientras la boveda siga abierta se cifra siempre
// con ella (con un nonce nuevo cada vez), sin repetir Argon2id al guardar.
struct VaultKey {
  std::uint64_t opslimit = 0;
  std::uint64_t memlimit = 0;
  Salt salt{};
  Key key{};
  // Claves que tuvo antes esta boveda y que el servidor aun puede estar usando.
  // Se guardan cifradas dentro de ella: ver changeVaultKey().
  std::vector<Key> previous;
};

struct OpenedVault {
  std::vector<PasswordEntry> entries;
  VaultKey key;
  // Formato o parametros de Argon2id antiguos: conviene crear una clave con
  // createVaultKey() y volver a guardar.
  bool outdated = false;
};

// Las funciones que reciben la contraseña maestra ejecutan Argon2id: son
// lentas a proposito, y lanzan std::runtime_error si no hay memoria.

VaultKey createVaultKey(const std::string& masterPassword);

// Clave nueva que recuerda la actual, para poder fusionar lo que quede cifrado
// con ella en vez de confundirlo con una contraseña cambiada en otro sitio.
VaultKey changeVaultKey(const VaultKey& current, const std::string& masterPassword);

bool isMasterPassword(const VaultKey& key, const std::string& masterPassword);

// Boveda cifrada <-> entradas. Son los mismos bytes en disco y en el servidor.
Bytes sealVault(const VaultKey& key, const std::vector<PasswordEntry>& entries);

// Devuelve std::nullopt si sealed no tiene el formato esperado, esta
// manipulado, o la contraseña/clave no es la suya.
std::optional<OpenedVault> openVault(const Bytes& sealed, const std::string& masterPassword);
// No prueba key.previous.
std::optional<std::vector<PasswordEntry>> openVault(const Bytes& sealed, const VaultKey& key);
// Solo prueba key.previous.
std::optional<std::vector<PasswordEntry>> openWithPreviousKey(const Bytes& sealed,
                                                              const VaultKey& key);

// (Sobre)escribe path de forma atomica: si falla, conserva la version anterior.
bool saveVault(const std::filesystem::path& path, const VaultKey& key,
               const std::vector<PasswordEntry>& entries);

// Guarda en path una boveda ya cifrada, por ejemplo recibida del servidor.
// Falla si no tiene el formato esperado; la contraseña no se comprueba.
bool saveSealedVault(const std::filesystem::path& path, const Bytes& sealed);

// Como openVault(), y tambien std::nullopt si path no se puede leer.
std::optional<OpenedVault> loadVault(const std::filesystem::path& path, const std::string& masterPassword);

}  // namespace crusader
