#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>
#include <filesystem>
#include <string>
#include <vector>

#include "EntryFilterProxyModel.hpp"
#include "PasswordEntryListModel.hpp"
#include "crusader/PasswordEntry.hpp"
#include "crusader/VaultFile.hpp"

namespace crusader::gui {

// Backend (QObject normal, sin Qt Widgets) que expone core/ a QML. La
// vista (qml/) solo lee propiedades y llama a metodos invocables; toda la
// logica de bloqueo/persistencia vive aqui.
class VaultController : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool isUnlocked READ isUnlocked NOTIFY isUnlockedChanged)
  Q_PROPERTY(bool vaultExists READ vaultExists NOTIFY vaultExistsChanged)
  Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY errorMessageChanged)
  // QObject* (no un tipo concreto): es lo que QML/ListView esperan para
  // usarlo como "model" sin tener que registrar ningun tipo QML aparte.
  // Expone el proxy de filtrado (ver EntryFilterProxyModel), no
  // entriesModel_ directamente -- QML lee/escribe vault.entries.filterText
  // para buscar, y el ListView ve las filas ya filtradas sin enterarse.
  Q_PROPERTY(QObject* entries READ entriesModel CONSTANT)

 public:
  enum class MergeResult {
    Ok,
    // remote no se abre con la clave actual (o con la contraseña dada).
    WrongKey,
    SaveFailed,
  };

  // Carpeta privada de la app en cada plataforma, creada si hace falta.
  static QString defaultDataDir();

  explicit VaultController(const QString& dataDir = defaultDataDir(), QObject* parent = nullptr);

  bool isUnlocked() const { return isUnlocked_; }
  bool vaultExists() const;
  QString errorMessage() const { return errorMessage_; }
  QObject* entriesModel() { return &entriesProxy_; }

  // Para contraseñas maestras nuevas. Las que ya existan se siguen aceptando.
  static constexpr int kMinMasterPasswordLength = 8;

  // Crea una boveda nueva (vacia) y la deja desbloqueada. Falla si ya
  // existe una -- usar unlock() en ese caso.
  Q_INVOKABLE bool createVault(const QString& masterPassword);

  // Descifra la boveda existente con masterPassword y pobla entries. Tarda
  // (Argon2id) y bloquea el hilo: la interfaz debe avisar antes de llamar.
  Q_INVOKABLE bool unlock(const QString& masterPassword);

  // Olvida la clave y las entradas de memoria.
  Q_INVOKABLE void lock();

  // true si masterPassword es la que abrio la boveda actual. Siempre false
  // con la boveda bloqueada. Tarda lo mismo que unlock().
  Q_INVOKABLE bool isMasterPassword(const QString& masterPassword) const;

  // Vuelve a cifrar la boveda con otra contraseña maestra. Devuelve el motivo
  // si no se pudo, y entonces todo sigue como estaba. Tarda el doble que
  // unlock().
  Q_INVOKABLE QString changeMasterPassword(const QString& current, const QString& replacement);

  // Contraseña en claro de una entrada -- separada del modelo de la lista
  // a proposito (ver PasswordEntryListModel), se pide solo al pulsar
  // "revelar" o "copiar".
  Q_INVOKABLE QString entryPassword(const QString& id) const;

  // Todos los campos de una entrada (incluida la contraseña), para
  // rellenar el formulario de edicion. Igual que entryPassword(), separado
  // del modelo de la lista a proposito -- solo se pide al entrar a
  // editar, no mientras se pinta la lista. Mapa vacio si el id no existe.
  Q_INVOKABLE QVariantMap entryDetails(const QString& id) const;

  Q_INVOKABLE bool addEntry(const QString& name, const QString& username,
                             const QString& password, const QString& url,
                             const QString& notes);
  Q_INVOKABLE bool updateEntry(const QString& id, const QString& name,
                                const QString& username, const QString& password,
                                const QString& url, const QString& notes);
  Q_INVOKABLE bool removeEntry(const QString& id);

  Q_INVOKABLE QString generatePassword(int length, bool useUpper, bool useLower,
                                        bool useDigits, bool useSymbols);

  // --- Para SyncController ---

  // La boveda desbloqueada, cifrada tal como se sube al servidor.
  crusader::Bytes sealed() const;

  // El servidor ya tiene la boveda cifrada con la clave actual. Desde aqui lo
  // cifrado con las anteriores se rechaza: quien haya averiguado una
  // contraseña antigua no debe poder colar cambios.
  void forgetPreviousKeys();

  // Fusiona una boveda recibida del servidor con la abierta. localHasMore
  // queda a true si el resultado tiene algo que a remote le falta.
  //
  // Si remote esta cifrada con otra clave hace falta su contraseña maestra,
  // que pasa a ser tambien la de este dispositivo.
  MergeResult mergeRemote(const crusader::Bytes& remote, bool& localHasMore,
                          const QString* masterPassword = nullptr);

  // Estrena este dispositivo con una boveda del servidor. Queda bloqueada.
  bool importSealed(const crusader::Bytes& sealed);

 signals:
  // El usuario ha cambiado algo (ya guardado en este dispositivo).
  void editedByUser();
  void entryAdded(const QString& id);
  // Las entradas pueden haber cambiado, por el usuario o al sincronizar.
  void entriesChanged();
  void masterPasswordChanged();
  void isUnlockedChanged();
  void vaultExistsChanged();
  void errorMessageChanged();

 private:
  void setErrorMessage(const QString& message);
  // Reescribe el archivo con entries_ tal cual esta en memoria ahora mismo.
  bool persist();
  void refreshModel();
  // nullptr si no existe o esta borrada.
  crusader::PasswordEntry* findById(const QString& id);
  const crusader::PasswordEntry* findById(const QString& id) const;

  std::filesystem::path vaultPath_;
  PasswordEntryListModel entriesModel_;
  EntryFilterProxyModel entriesProxy_;
  // Incluye las marcas de borrado, que la interfaz nunca ve.
  std::vector<crusader::PasswordEntry> entries_;
  // Solo vive en memoria mientras la boveda esta desbloqueada. La contraseña
  // maestra no se guarda: con la clave derivada basta.
  crusader::VaultKey key_;
  bool isUnlocked_ = false;
  QString errorMessage_;
};

}  // namespace crusader::gui
