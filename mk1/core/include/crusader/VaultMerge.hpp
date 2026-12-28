#pragma once

#include <vector>

#include "crusader/PasswordEntry.hpp"

namespace crusader {

// Fusiona dos copias de la misma boveda modificadas por separado. En cada
// entrada gana el cambio (edicion o borrado) con updatedAt mas reciente; una
// edicion que pierde frente a otra queda en el historial.
//
// El resultado no depende del orden de los argumentos, para que todos los
// dispositivos lleguen a la misma boveda.
std::vector<PasswordEntry> mergeEntries(const std::vector<PasswordEntry>& a,
                                        const std::vector<PasswordEntry>& b);

}  // namespace crusader
