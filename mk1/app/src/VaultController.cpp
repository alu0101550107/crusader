#include "VaultController.hpp"

#include <QDir>
#include <QStandardPaths>
#include <algorithm>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <utility>

#include <sodium.h>

#include "crusader/PasswordGenerator.hpp"
#include "crusader/VaultFile.hpp"
#include "crusader/VaultMerge.hpp"

namespace crusader::gui {

namespace {
constexpr const char* kOutOfMemory = "No hay memoria suficiente para derivar la clave.";

// Vacio si vale.
QString masterPasswordProblem(const QString& password) {
  // toUcs4: que un emoji no cuente como dos caracteres.
  if (password.toUcs4().size() >= VaultController::kMinMasterPasswordLength) return QString();
  return QString("La contraseña maestra debe tener al menos %1 caracteres.")
      .arg(VaultController::kMinMasterPasswordLength);
}
}  // namespace

QString VaultController::defaultDataDir() {
  // AppDataLocation resuelve a una carpeta privada de la app en las dos
  // plataformas que nos importan: ~/.local/share/<org>/<app> en escritorio
  // Linux, y el almacenamiento interno privado de la app en Android (sin
  // pedir ningun permiso de almacenamiento).
  QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  QDir().mkpath(dir);
  return dir;
}

VaultController::VaultController(const QString& dataDir, QObject* parent)
    : QObject(parent), vaultPath_(QString(dataDir + "/crusader.vault").toStdU16String()) {
  entriesProxy_.setSourceModel(&entriesModel_);
}

bool VaultController::vaultExists() const {
  return std::filesystem::exists(vaultPath_);
}

bool VaultController::createVault(const QString& masterPassword) {
  if (vaultExists()) {
    setErrorMessage("Ya existe una boveda -- usa unlock() para abrirla.");
    return false;
  }
  if (QString problem = masterPasswordProblem(masterPassword); !problem.isEmpty()) {
    setErrorMessage(problem);
    return false;
  }

  try {
    key_ = crusader::createVaultKey(masterPassword.toStdString());
  } catch (const std::runtime_error&) {
    setErrorMessage(kOutOfMemory);
    return false;
  }
  entries_.clear();
  if (!persist()) {
    setErrorMessage("No se pudo crear la boveda.");
    return false;
  }

  refreshModel();
  isUnlocked_ = true;
  emit isUnlockedChanged();
  emit vaultExistsChanged();
  setErrorMessage("");
  return true;
}

bool VaultController::unlock(const QString& masterPassword) {
  const std::string password = masterPassword.toStdString();
  std::optional<crusader::OpenedVault> opened;
  try {
    opened = crusader::loadVault(vaultPath_, password);
  } catch (const std::runtime_error&) {
    setErrorMessage(kOutOfMemory);
    return false;
  }
  if (!opened.has_value()) {
    setErrorMessage("Contraseña incorrecta o boveda dañada.");
    return false;
  }
  entries_ = std::move(opened->entries);
  key_ = opened->key;

  if (opened->outdated) {
    // Si falla (sin memoria o sin espacio), se sigue con la clave de antes: el
    // archivo antiguo esta intacto y se reintenta en el proximo desbloqueo.
    try {
      crusader::VaultKey upgraded = crusader::changeVaultKey(key_, password);
      if (crusader::saveVault(vaultPath_, upgraded, entries_)) key_ = upgraded;
    } catch (const std::runtime_error&) {
    }
  }

  refreshModel();
  isUnlocked_ = true;
  emit isUnlockedChanged();
  setErrorMessage("");
  return true;
}

void VaultController::lock() {
  if (!isUnlocked_) return;
  entries_.clear();
  sodium_memzero(key_.key.data(), key_.key.size());
  for (crusader::Key& previous : key_.previous) sodium_memzero(previous.data(), previous.size());
  key_.previous.clear();
  refreshModel();
  isUnlocked_ = false;
  emit isUnlockedChanged();
}

bool VaultController::isMasterPassword(const QString& masterPassword) const {
  if (!isUnlocked_) return false;
  try {
    return crusader::isMasterPassword(key_, masterPassword.toStdString());
  } catch (const std::runtime_error&) {
    return false;
  }
}

QString VaultController::changeMasterPassword(const QString& current, const QString& replacement) {
  if (!isUnlocked_) return "La bóveda está bloqueada.";
  if (QString problem = masterPasswordProblem(replacement); !problem.isEmpty()) return problem;
  if (replacement == current) return "La contraseña nueva es igual que la actual.";
  try {
    if (!crusader::isMasterPassword(key_, current.toStdString())) {
      return "La contraseña actual no es correcta.";
    }
    crusader::VaultKey key = crusader::changeVaultKey(key_, replacement.toStdString());
    if (!crusader::saveVault(vaultPath_, key, entries_)) return "No se pudo guardar la bóveda.";
    key_ = std::move(key);
  } catch (const std::runtime_error&) {
    return kOutOfMemory;
  }
  emit masterPasswordChanged();
  emit editedByUser();  // Para subirla.
  return QString();
}

QString VaultController::entryPassword(const QString& id) const {
  const crusader::PasswordEntry* entry = findById(id);
  return entry ? QString::fromStdString(entry->password) : QString();
}

QVariantMap VaultController::entryDetails(const QString& id) const {
  const crusader::PasswordEntry* it = findById(id);
  if (!it) return QVariantMap();

  QVariantMap details;
  details["name"] = QString::fromStdString(it->name);
  details["username"] = QString::fromStdString(it->username);
  details["password"] = QString::fromStdString(it->password);
  details["url"] = QString::fromStdString(it->url);
  details["notes"] = QString::fromStdString(it->notes);
  return details;
}

bool VaultController::addEntry(const QString& name, const QString& username,
                                const QString& password, const QString& url,
                                const QString& notes) {
  entries_.push_back(crusader::makeEntry(name.toStdString(), username.toStdString(),
                                          password.toStdString(), url.toStdString(),
                                          notes.toStdString()));
  if (!persist()) {
    entries_.pop_back();
    return false;
  }
  refreshModel();
  emit entryAdded(QString::fromStdString(entries_.back().id));
  emit editedByUser();
  return true;
}

bool VaultController::updateEntry(const QString& id, const QString& name,
                                   const QString& username, const QString& password,
                                   const QString& url, const QString& notes) {
  crusader::PasswordEntry* entry = findById(id);
  if (!entry) {
    setErrorMessage("Entrada no encontrada.");
    return false;
  }

  crusader::PasswordEntry backup = *entry;
  crusader::reviseEntry(*entry, {.name = name.toStdString(),
                                 .username = username.toStdString(),
                                 .password = password.toStdString(),
                                 .url = url.toStdString(),
                                 .notes = notes.toStdString(),
                                 .updatedAt = {}});

  if (!persist()) {
    *entry = backup;
    return false;
  }
  refreshModel();
  emit editedByUser();
  return true;
}

bool VaultController::removeEntry(const QString& id) {
  crusader::PasswordEntry* entry = findById(id);
  if (!entry) return false;

  crusader::PasswordEntry backup = *entry;
  crusader::markDeleted(*entry);
  if (!persist()) {
    *entry = backup;
    return false;
  }
  refreshModel();
  emit editedByUser();
  return true;
}

QString VaultController::generatePassword(int length, bool useUpper, bool useLower,
                                           bool useDigits, bool useSymbols) {
  crusader::PasswordGeneratorOptions options;
  options.length = static_cast<std::size_t>(length);
  options.useUpper = useUpper;
  options.useLower = useLower;
  options.useDigits = useDigits;
  options.useSymbols = useSymbols;

  try {
    return QString::fromStdString(crusader::generatePassword(options));
  } catch (const std::invalid_argument& e) {
    setErrorMessage(QString::fromStdString(e.what()));
    return QString();
  }
}

crusader::Bytes VaultController::sealed() const {
  crusader::VaultKey key = key_;
  key.previous.clear();  // Solo le sirven a este dispositivo.
  return crusader::sealVault(key, entries_);
}

void VaultController::forgetPreviousKeys() {
  if (key_.previous.empty()) return;
  key_.previous.clear();
  // Si falla no pasa nada: se repite en la proxima sincronizacion.
  crusader::saveVault(vaultPath_, key_, entries_);
}

VaultController::MergeResult VaultController::mergeRemote(const crusader::Bytes& remote,
                                                          bool& localHasMore,
                                                          const QString* masterPassword) {
  std::optional<std::vector<crusader::PasswordEntry>> remoteEntries;
  crusader::VaultKey key = key_;
  bool passwordChanged = false;
  bool remoteHasOldKey = false;
  if (masterPassword) {
    const std::string password = masterPassword->toStdString();
    try {
      auto opened = crusader::openVault(remote, password);
      if (!opened.has_value()) return MergeResult::WrongKey;
      passwordChanged = !crusader::isMasterPassword(key_, password);
      remoteEntries = std::move(opened->entries);
      key = opened->key;
    } catch (const std::runtime_error&) {
      return MergeResult::SaveFailed;
    }
  } else {
    remoteEntries = crusader::openVault(remote, key_);
    if (remoteEntries.has_value()) {
      forgetPreviousKeys();
      key.previous.clear();
    } else {
      remoteEntries = crusader::openWithPreviousKey(remote, key_);
      if (!remoteEntries.has_value()) return MergeResult::WrongKey;
      remoteHasOldKey = true;
    }
  }

  auto merged = crusader::mergeEntries(entries_, *remoteEntries);
  // mergeEntries con nada solo ordena, para comparar sin que importe el orden.
  localHasMore = remoteHasOldKey || merged != crusader::mergeEntries(*remoteEntries, {});
  if (merged != entries_ || masterPassword) {
    if (!crusader::saveVault(vaultPath_, key, merged)) return MergeResult::SaveFailed;
    entries_ = std::move(merged);
    key_ = key;
    refreshModel();
  }
  if (passwordChanged) emit masterPasswordChanged();
  return MergeResult::Ok;
}

bool VaultController::importSealed(const crusader::Bytes& sealed) {
  if (vaultExists() || !crusader::saveSealedVault(vaultPath_, sealed)) return false;
  emit vaultExistsChanged();
  return true;
}

void VaultController::setErrorMessage(const QString& message) {
  if (errorMessage_ == message) return;
  errorMessage_ = message;
  emit errorMessageChanged();
}

bool VaultController::persist() {
  if (!crusader::saveVault(vaultPath_, key_, entries_)) {
    setErrorMessage("No se pudo guardar la boveda.");
    return false;
  }
  return true;
}

void VaultController::refreshModel() {
  std::vector<crusader::PasswordEntry> visible;
  std::copy_if(entries_.begin(), entries_.end(), std::back_inserter(visible),
               [](const auto& e) { return !e.deleted; });
  entriesModel_.setEntries(visible);
  emit entriesChanged();
}

const crusader::PasswordEntry* VaultController::findById(const QString& id) const {
  auto it = std::find_if(entries_.begin(), entries_.end(), [&](const auto& e) {
    return !e.deleted && e.id == id.toStdString();
  });
  return it == entries_.end() ? nullptr : &*it;
}

crusader::PasswordEntry* VaultController::findById(const QString& id) {
  return const_cast<crusader::PasswordEntry*>(std::as_const(*this).findById(id));
}

}  // namespace crusader::gui
