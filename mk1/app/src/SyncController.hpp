#pragma once

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <chrono>
#include <functional>
#include <optional>

#include "SyncConfig.hpp"
#include "crusader/protocol/Wire.hpp"

namespace crusader::gui {

class SyncConnection;
class VaultController;

// Mantiene la boveda al dia con el servidor: al desbloquear, tras cada cambio,
// al volver a la app y cada minuto mientras esta abierta.
//
// La boveda local manda: todo funciona sin conexion, y lo pendiente se sube
// cuando se pueda. Al servidor solo llega cifrada.
class SyncController : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool linked READ linked NOTIFY linkedChanged)
  Q_PROPERTY(QString account READ account NOTIFY linkedChanged)
  Q_PROPERTY(QString server READ server NOTIFY linkedChanged)
  Q_PROPERTY(QString defaultDeviceName READ defaultDeviceName CONSTANT)
  // Peticion del usuario en curso (enlazar, listar dispositivos...).
  Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
  Q_PROPERTY(QString statusText READ statusText NOTIFY statusChanged)
  Q_PROPERTY(bool hasError READ hasError NOTIFY statusChanged)
  // La boveda del servidor tiene otra contraseña maestra: ver submitPassword().
  Q_PROPERTY(bool needsPassword READ needsPassword NOTIFY statusChanged)
  Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)

 public:
  static constexpr std::chrono::milliseconds kPollInterval = std::chrono::minutes(1);
  static constexpr std::chrono::milliseconds kEditDelay = std::chrono::seconds(1);

  SyncController(VaultController& vault, const QString& dataDir,
                 std::chrono::milliseconds pollInterval = kPollInterval,
                 std::chrono::milliseconds editDelay = kEditDelay, QObject* parent = nullptr);

  bool linked() const { return config_.has_value(); }
  QString account() const { return config_ ? config_->account : QString(); }
  QString server() const { return config_ ? config_->server.host : QString(); }
  QString defaultDeviceName() const;
  bool busy() const { return busy_; }
  QString statusText() const;
  bool hasError() const { return !error_.isEmpty(); }
  bool needsPassword() const { return pendingRemote_.has_value(); }
  QVariantList devices() const { return devices_; }

  // Une este dispositivo a la cuenta de la invitacion. Si ya tiene una
  // boveda, se fusionara con la del servidor.
  Q_INVOKABLE void link(const QString& invitation, const QString& deviceName);
  // Olvida el servidor. La boveda de este dispositivo se queda como esta.
  Q_INVOKABLE void unlink();

  Q_INVOKABLE void syncNow();
  // Contraseña maestra de la boveda del servidor. Lenta, como unlock().
  Q_INVOKABLE bool submitPassword(const QString& masterPassword);

  Q_INVOKABLE void createInvitation();
  Q_INVOKABLE void refreshDevices();
  Q_INVOKABLE void revokeDevice(const QString& id);
  // Deja en el servidor solo la version actual de la boveda.
  Q_INVOKABLE void deleteOldVersions();

 signals:
  void linkedChanged();
  void busyChanged();
  void statusChanged();
  void devicesChanged();

  void invitationReady(const QString& invitation);
  void oldVersionsDeleted();
  // Fallo de una peticion del usuario; los de sincronizar van a statusText.
  void requestFailed(const QString& message);
  // En un dispositivo sin boveda: se ha descargado la de la cuenta, o la
  // cuenta aun no tiene ninguna y hay que crearla aqui.
  void vaultImported();
  void accountHasNoVault();

 private:
  struct RemoteVault {
    quint64 revision = 0;
    protocol::Bytes data;
  };

  void onUnlockedChanged();
  void onEdited();

  void startSync(std::function<void(SyncConnection&, quint64 revision)> onAuthenticated);
  void finishSync(const QString& error = QString());
  void download(SyncConnection& connection);
  void downloadFirstVault(SyncConnection& connection);
  void upload(SyncConnection& connection);
  void applyRemote(SyncConnection& connection, RemoteVault remote);

  // Conexion ya identificada para una peticion del usuario.
  SyncConnection* startRequest();
  void finishRequest(SyncConnection& connection);
  void setBusy(bool busy);

  VaultController& vault_;
  QString configPath_;
  std::optional<SyncConfig> config_;
  bool busy_ = false;
  QVariantList devices_;

  QTimer pollTimer_;
  QTimer editTimer_;
  QPointer<SyncConnection> syncConnection_;
  bool syncAgain_ = false;
  int uploads_ = 0;

  // Version del servidor que ya esta incluida en la boveda local. Vacia hasta
  // la primera descarga tras desbloquear: asi no hay que guardar en disco si
  // quedo algo por subir, se ve al comparar.
  std::optional<quint64> baseRevision_;
  bool dirty_ = false;
  // Cuenta cambios, para notar los que llegan mientras se sube.
  quint64 edits_ = 0;
  std::optional<RemoteVault> pendingRemote_;

  QString error_;
  QDateTime lastSync_;
};

}  // namespace crusader::gui
