#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include "crusader/PasswordEntry.hpp"
#include "crusader/VaultCrypto.hpp"
#include "crusader/VaultFile.hpp"

using namespace crusader;

namespace {

void check(bool cond, const char* what) {
  if (!cond) throw std::runtime_error(std::string("FALLO: ") + what);
}

// Boveda de formato 1 de verdad, escrita por la app antes del formato 2.
constexpr const char* kVaultV1Hex =
    "4352535601000200000000000000000000040000000002000000bbdde0b6b020c2b8f24a3a7f11436365b32e"
    "b7c0e870c584506a6e771d519ab63f9039c7b615d6e4a4c9e12647b51adc71f800d64970e9534f3f3fdb4950"
    "7e5ed8240e094054650428a0502fd8334bfcf70b9cce84dff7a586bab6bab98d4104a99bad5e967907bdc660"
    "f3e1669ad7aa4affa910b20df86797d1827ba69fb097e17dce83318726109bedab91b50b7d60d6be6ebab887"
    "d273f27ed29ee387b1e8cb971cd42e518645ab7e8f341b6d50f053fcb0f99318f1045ae9f6a4ad677a8bc430"
    "d4f7ef5bbb8b5a13efb7e46b961c462cb1e2663334d9198f48b247d160dfd8fde41f5b063961f22dfe9d4b2c"
    "1d4e8e01150d97c10713f87c611bde8166a16ccd5f555967b4a659924fdc2d4475c6982fcaa23435f2846bc5"
    "55af888c7f6496c79c01ec1ce769420c89f3656416cdba86096f11041da268fe2daefb594740a222d39e6b6c"
    "04dc134b8809b68c4e752ffcf5b19b3b802677d0e9352b88f8ad0dc4e2d67123f42e7b0a788fc3e5734e49e4"
    "e63fad49b4e8d8efa9e570234e6fb3351fad7b088250aaa987f290839a8fcd18d320ec0408ae14222b0139de"
    "33a7048f39d57d6710bbd72422250b850b69f3e97ae8459ea30f3e842379";

std::string tempVaultPath() {
  return (std::filesystem::temp_directory_path() / "crusader_test_vault.bin").string();
}

void testRoundTrip() {
  std::string path = tempVaultPath();
  std::vector<PasswordEntry> entries = {
      makeEntry("Ubisoft", "jugador123", "s3cr3t!"),
      makeEntry("GitHub", "yo@example.com", "otra-clave", "https://github.com"),
  };

  check(saveVault(path, createVaultKey("contraseña maestra"), entries), "saveVault deberia tener exito");

  auto loaded = loadVault(path, "contraseña maestra");
  check(loaded.has_value(), "loadVault deberia tener exito con la contraseña correcta");
  check(loaded->entries.size() == entries.size(), "deberian recuperarse todas las entradas");
  check(loaded->entries[0].name == "Ubisoft", "la primera entrada deberia ser Ubisoft");
  check(loaded->entries[1].url == "https://github.com", "los campos opcionales deberian sobrevivir");

  std::remove(path.c_str());
}

void testWrongPassword() {
  std::string path = tempVaultPath();
  saveVault(path, createVaultKey("correcta"), {makeEntry("A", "", "x")});

  auto loaded = loadVault(path, "incorrecta");
  check(!loaded.has_value(), "loadVault deberia fallar con la contraseña incorrecta");

  std::remove(path.c_str());
}

void testMissingFile() {
  auto loaded = loadVault("/ruta/que/no/existe/crusader.vault", "cualquiera");
  check(!loaded.has_value(), "loadVault deberia devolver nullopt si el archivo no existe");
}

void testCorruptedFile() {
  std::string path = tempVaultPath();
  saveVault(path, createVaultKey("contraseña"), {makeEntry("A", "", "x")});

  // Corrompe un byte dentro del blob cifrado (despues de la cabecera).
  std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
  f.seekp(0, std::ios::end);
  auto size = f.tellp();
  f.seekp(size - static_cast<std::streamoff>(1));
  f.put('\x00');
  f.close();

  auto loaded = loadVault(path, "contraseña");
  check(!loaded.has_value(), "loadVault deberia rechazar un archivo manipulado");

  std::remove(path.c_str());
}

void testFailedSaveKeepsPreviousVault() {
  std::string path = tempVaultPath();
  check(saveVault(path, createVaultKey("clave"), {makeEntry("Original", "", "x")}), "el primer guardado");
  check(!std::filesystem::exists(path + ".tmp"), "no deberia quedar ningun temporal");

  // Un directorio donde iria el temporal hace fallar la escritura.
  std::filesystem::create_directory(path + ".tmp");
  bool saved = saveVault(path, createVaultKey("clave"), {makeEntry("Nueva", "", "y")});
  std::filesystem::remove(path + ".tmp");
  check(!saved, "saveVault deberia avisar de que no pudo escribir");

  auto loaded = loadVault(path, "clave");
  check(loaded.has_value() && loaded->entries.size() == 1 && loaded->entries[0].name == "Original",
        "la boveda anterior deberia seguir intacta");

  std::remove(path.c_str());
}

void testOpensFormat1() {
  Bytes sealed(std::string(kVaultV1Hex).size() / 2);
  sodium_hex2bin(sealed.data(), sealed.size(), kVaultV1Hex, sealed.size() * 2, nullptr, nullptr,
                 nullptr);

  auto opened = openVault(sealed, "maestra v1");
  check(opened.has_value(), "deberia abrir una boveda de formato 1");
  check(opened->outdated, "y marcarla como antigua");
  check(opened->entries.size() == 2 && opened->entries[0].password == "clave1" &&
            opened->entries[0].notes == "nota" && opened->entries[1].name == "Steam",
        "conservando sus datos");
  check(!opened->entries[0].deleted && opened->entries[0].history.empty(),
        "sin borrados ni historial");

  auto migrated = openVault(sealVault(createVaultKey("maestra v1"), opened->entries), "maestra v1");
  check(migrated.has_value() && !migrated->outdated && migrated->entries == opened->entries,
        "al guardarla de nuevo deberia quedar igual en formato 2");
}

void testOpenWithKey() {
  VaultKey key = createVaultKey("clave");
  std::vector<PasswordEntry> entries = {makeEntry("A", "", "x")};
  Bytes first = sealVault(key, entries);
  check(first != sealVault(key, entries), "cada cifrado deberia usar un nonce nuevo");

  auto opened = openVault(first, key);
  check(opened.has_value() && *opened == entries, "deberia abrirse con la clave ya derivada");
  check(!openVault(first, createVaultKey("clave")).has_value(), "pero no con otra clave");
  check(isMasterPassword(key, "clave") && !isMasterPassword(key, "otra"),
        "isMasterPassword deberia distinguir la contraseña");
}

void testChangeKey() {
  VaultKey first = createVaultKey("debil");
  std::vector<PasswordEntry> entries = {makeEntry("A", "", "x")};
  Bytes old = sealVault(first, entries);

  VaultKey third = changeVaultKey(changeVaultKey(first, "otra"), "fuerte");
  Bytes sealed = sealVault(third, entries);
  check(!openVault(sealed, "debil").has_value() && !openVault(sealed, "otra").has_value(),
        "las contraseñas anteriores no deberian abrirla");
  auto opened = openVault(sealed, "fuerte");
  check(opened.has_value() && opened->entries == entries && opened->key.previous == third.previous,
        "la nueva si, y las claves anteriores deberian sobrevivir");

  check(!openVault(old, opened->key).has_value(), "openVault no deberia probar las anteriores");
  check(openWithPreviousKey(old, opened->key) == entries, "openWithPreviousKey si");
  check(!openWithPreviousKey(sealed, opened->key).has_value(), "y solo esas");
}

void testRejectsTamperedHeader() {
  VaultKey key = createVaultKey("clave");
  Bytes sealed = sealVault(key, {makeEntry("A", "", "x")});
  constexpr std::size_t kHeaderSize = 4 + 2 + 8 + 8 + 4 + kSaltBytes;
  for (std::size_t i = 0; i < kHeaderSize; ++i) {
    Bytes tampered = sealed;
    tampered[i] ^= 1;
    check(!openVault(tampered, key).has_value(), "la cabecera deberia ir autenticada");
  }

  Bytes hugeMemory = sealed;
  hugeMemory[4 + 2 + 8 + 5] = 0xff;
  check(!openVault(hugeMemory, "clave").has_value(), "no deberia pedir memoria sin limite");

  for (std::size_t size = 0; size < kHeaderSize + 1; ++size) {
    check(!openVault(Bytes(sealed.begin(), sealed.begin() + static_cast<std::ptrdiff_t>(size)), key)
               .has_value(),
          "un archivo cortado no deberia abrirse");
  }
}

}  // namespace

int main() {
  if (!init()) {
    std::cerr << "No se pudo inicializar libsodium" << std::endl;
    return 1;
  }

  try {
    testRoundTrip();
    testWrongPassword();
    testMissingFile();
    testCorruptedFile();
    testFailedSaveKeepsPreviousVault();
    testOpensFormat1();
    testOpenWithKey();
    testChangeKey();
    testRejectsTamperedHeader();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }

  std::cout << "OK: todos los tests de VaultFile pasaron" << std::endl;
  return 0;
}
