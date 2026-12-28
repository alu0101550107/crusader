#include <iostream>
#include <stdexcept>
#include <string>

#include <nlohmann/json.hpp>

#include "crusader/PasswordEntry.hpp"

using namespace crusader;

namespace {

void check(bool cond, const char* what) {
  if (!cond) throw std::runtime_error(std::string("FALLO: ") + what);
}

void testMakeEntryFillsIdAndTimestamps() {
  PasswordEntry entry = makeEntry("Ubisoft", "jugador123", "s3cr3t!");
  check(!entry.id.empty(), "makeEntry deberia generar un id");
  check(entry.id.size() == 32, "el id deberia ser 16 bytes en hexadecimal (32 caracteres)");
  check(entry.createdAt == entry.updatedAt, "createdAt y updatedAt deberian coincidir al crear");
  check(entry.name == "Ubisoft", "el nombre deberia guardarse tal cual");
}

void testTwoEntriesGetDifferentIds() {
  PasswordEntry a = makeEntry("A", "", "x");
  PasswordEntry b = makeEntry("B", "", "y");
  check(a.id != b.id, "dos entradas distintas deberian tener ids distintos");
}

void testTouchUpdatesTimestamp() {
  PasswordEntry entry = makeEntry("Ubisoft", "jugador123", "vieja");
  std::string createdAt = entry.createdAt;
  entry.password = "nueva";
  touch(entry);
  check(entry.createdAt == createdAt, "touch() no deberia tocar createdAt");
  check(entry.updatedAt > createdAt, "touch() deberia avanzar incluso en el mismo segundo");

  entry.updatedAt = "2099-12-31T23:59:59Z";
  touch(entry);
  check(entry.updatedAt == "2100-01-01T00:00:00Z", "y con el reloj local atrasado");
}

void testReviseKeepsHistory() {
  PasswordEntry entry = makeEntry("Ubisoft", "yo", "clave0");
  EntryVersion same = entry;
  reviseEntry(entry, same);
  check(entry.history.empty(), "guardar sin cambios no deberia crear historial");

  for (int i = 1; i <= 12; ++i) {
    EntryVersion next = entry;
    next.password = "clave" + std::to_string(i);
    reviseEntry(entry, next);
  }
  check(entry.password == "clave12", "deberia quedar la ultima contraseña");
  check(entry.history.size() == kMaxHistory, "el historial deberia tener un tope");
  check(entry.history.front().password == "clave11", "con lo mas reciente primero");
}

void testMarkDeletedLeavesNoSecrets() {
  PasswordEntry entry = makeEntry("Ubisoft", "yo", "s3cr3t!");
  EntryVersion next = entry;
  next.password = "n3w";
  reviseEntry(entry, next);
  std::string before = entry.updatedAt;
  markDeleted(entry);

  std::string json = nlohmann::json(entry).dump();
  check(entry.deleted && entry.updatedAt > before, "deberia quedar marcada como borrada");
  check(json.find("s3cr3t!") == std::string::npos && json.find("n3w") == std::string::npos &&
            json.find("Ubisoft") == std::string::npos,
        "sin restos del contenido");
}

void testJsonRoundTrip() {
  PasswordEntry original = makeEntry("Ubisoft", "jugador123", "s3cr3t!", "https://ubisoft.com", "cuenta principal");

  nlohmann::json j = original;
  PasswordEntry restored = j.get<PasswordEntry>();

  check(restored == original, "la entrada entera deberia sobrevivir al viaje por JSON");
  check(restored.id == original.id, "id deberia sobrevivir al viaje por JSON");
  check(restored.name == original.name, "name deberia sobrevivir al viaje por JSON");
  check(restored.username == original.username, "username deberia sobrevivir al viaje por JSON");
  check(restored.password == original.password, "password deberia sobrevivir al viaje por JSON");
  check(restored.url == original.url, "url deberia sobrevivir al viaje por JSON");
  check(restored.notes == original.notes, "notes deberia sobrevivir al viaje por JSON");
}

}  // namespace

int main() {
  try {
    testMakeEntryFillsIdAndTimestamps();
    testTwoEntriesGetDifferentIds();
    testTouchUpdatesTimestamp();
    testReviseKeepsHistory();
    testMarkDeletedLeavesNoSecrets();
    testJsonRoundTrip();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }

  std::cout << "OK: todos los tests de PasswordEntry pasaron" << std::endl;
  return 0;
}
