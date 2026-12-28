#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "crusader/VaultMerge.hpp"

using namespace crusader;

namespace {

using Entries = std::vector<PasswordEntry>;

void check(bool cond, const char* what) {
  if (!cond) throw std::runtime_error(std::string("FALLO: ") + what);
}

PasswordEntry base() {
  PasswordEntry entry = makeEntry("GitHub", "yo", "original");
  entry.createdAt = entry.updatedAt = "2026-01-01T00:00:00Z";
  return entry;
}

PasswordEntry edited(PasswordEntry entry, const char* password, const char* when) {
  EntryVersion next = entry;
  next.password = password;
  reviseEntry(entry, next);
  entry.updatedAt = when;
  return entry;
}

PasswordEntry removed(PasswordEntry entry, const char* when) {
  markDeleted(entry);
  entry.updatedAt = when;
  return entry;
}

// Fusiona comprobando de paso que el orden da igual y que repetir la fusion
// no cambia nada.
Entries merge(const Entries& a, const Entries& b) {
  Entries merged = mergeEntries(a, b);
  check(merged == mergeEntries(b, a), "el orden no deberia importar");
  check(merged == mergeEntries(merged, a) && merged == mergeEntries(merged, b),
        "repetir la fusion no deberia cambiar nada");
  return merged;
}

void testKeepsEntriesFromBothSides() {
  PasswordEntry shared = base();
  PasswordEntry onlyA = makeEntry("A", "", "a");
  PasswordEntry onlyB = makeEntry("B", "", "b");
  Entries merged = merge({shared, onlyA}, {shared, onlyB});
  check(merged.size() == 3, "deberian quedar las de los dos lados, sin duplicar");
  check(merged[0] == shared, "ordenadas por fecha de creacion");
}

void testSimpleEditIsNotAConflict() {
  PasswordEntry old = base();
  PasswordEntry updated = edited(old, "nueva", "2026-02-01T00:00:00Z");
  check(merge({old}, {updated}) == Entries{updated}, "deberia quedar tal cual la editada");
}

void testConflictKeepsLoserInHistory() {
  PasswordEntry old = base();
  PasswordEntry phone = edited(old, "movil", "2026-02-01T00:00:00Z");
  PasswordEntry laptop = edited(old, "portatil", "2026-02-02T00:00:00Z");
  Entries merged = merge({phone}, {laptop});
  check(merged.size() == 1 && merged[0].password == "portatil", "gana la mas reciente");
  check(merged[0].history.size() == 2 && merged[0].history[0].password == "movil" &&
            merged[0].history[1].password == "original",
        "la que pierde deberia quedar en el historial");
}

void testSameSecondConflictIsDeterministic() {
  PasswordEntry old = base();
  Entries merged = merge({edited(old, "x", "2026-02-01T00:00:00Z")},
                         {edited(old, "y", "2026-02-01T00:00:00Z")});
  check(merged[0].history.size() == 2, "tampoco en el mismo segundo se pierde nada");
}

void testDeletes() {
  PasswordEntry old = base();
  Entries gone = merge({old}, {removed(old, "2026-02-01T00:00:00Z")});
  check(gone.size() == 1 && gone[0].deleted, "una copia vieja no deberia resucitarla");
  check(gone[0].password.empty() && gone[0].history.empty(), "ni recuperar su contenido");

  PasswordEntry later = edited(old, "nueva", "2026-03-01T00:00:00Z");
  Entries kept = merge({later}, {removed(old, "2026-02-01T00:00:00Z")});
  check(kept == Entries{later}, "una edicion posterior al borrado deberia ganar");

  PasswordEntry sameTime = edited(old, "nueva", "2026-02-01T00:00:00Z");
  check(merge({sameTime}, {removed(old, "2026-02-01T00:00:00Z")})[0].deleted,
        "a la misma hora gana el borrado");
}

void testHistoryIsCapped() {
  PasswordEntry old = base();
  PasswordEntry a = old;
  PasswordEntry b = old;
  for (int i = 0; i < 8; ++i) {
    std::string day = "0" + std::to_string(i + 1);
    a = edited(a, ("a" + day).c_str(), ("2026-02-" + day + "T00:00:00Z").c_str());
    b = edited(b, ("b" + day).c_str(), ("2026-03-" + day + "T00:00:00Z").c_str());
  }
  Entries merged = merge({a}, {b});
  check(merged[0].history.size() == kMaxHistory, "el historial fusionado deberia tener tope");
  check(merged[0].history.front().password == "b07", "conservando lo mas reciente");
}

}  // namespace

int main() {
  try {
    testKeepsEntriesFromBothSides();
    testSimpleEditIsNotAConflict();
    testConflictKeepsLoserInHistory();
    testSameSecondConflictIsDeterministic();
    testDeletes();
    testHistoryIsCapped();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }

  std::cout << "OK: todos los tests de VaultMerge pasaron" << std::endl;
  return 0;
}
