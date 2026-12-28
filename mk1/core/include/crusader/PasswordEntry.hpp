#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace crusader {

// Contenido de una entrada en un momento dado (updatedAt).
struct EntryVersion {
  std::string name;
  std::string username;
  std::string password;
  std::string url;
  std::string notes;
  std::string updatedAt;

  bool operator==(const EntryVersion&) const = default;
};

struct PasswordEntry : EntryVersion {
  std::string id;
  std::string createdAt;
  // Una entrada borrada se queda como marca vacia: sin ella, otro
  // dispositivo que aun la tuviera la devolveria al sincronizar.
  bool deleted = false;
  // Versiones anteriores, de la mas nueva a la mas vieja.
  std::vector<EntryVersion> history;

  bool operator==(const PasswordEntry&) const = default;
};

inline constexpr std::size_t kMaxHistory = 10;

void to_json(nlohmann::json& j, const EntryVersion& version);
void from_json(const nlohmann::json& j, EntryVersion& version);
void to_json(nlohmann::json& j, const PasswordEntry& entry);
void from_json(const nlohmann::json& j, PasswordEntry& entry);

// Id aleatorio (128 bits, en hexadecimal) para una entrada nueva. Usa el
// mismo CSPRNG de libsodium que ya usamos para sales y nonces.
std::string generateEntryId();

// Marca temporal actual en UTC, formato ISO 8601. Ordenarlas como texto las
// ordena por fecha.
std::string currentTimestamp();

// Crea una entrada nueva con id y marcas de tiempo ya rellenados.
PasswordEntry makeEntry(std::string name, std::string username, std::string password,
                         std::string url = "", std::string notes = "");

// Adelanta updatedAt a la hora actual. Siempre queda por delante del valor
// anterior, aunque el reloj de este dispositivo vaya atrasado: si no, al
// fusionar ganaria la version vieja.
void touch(PasswordEntry& entry);

// Cambia el contenido de entry y guarda el anterior en su historial.
// updatedAt de content se ignora. No hace nada si el contenido es el mismo.
void reviseEntry(PasswordEntry& entry, EntryVersion content);

// Convierte entry en una marca de borrado, sin contenido ni historial.
void markDeleted(PasswordEntry& entry);

}  // namespace crusader
