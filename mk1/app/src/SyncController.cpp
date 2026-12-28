#include "SyncController.hpp"

#include <QFile>
#include <QGuiApplication>
#include <QLocale>
#include <QSysInfo>
#include <utility>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

#include "SyncConnection.hpp"
#include "VaultController.hpp"
#include "crusader/protocol/Protocol.hpp"

namespace crusader::gui {

using namespace crusader::protocol;

namespace {

constexpr int kMaxUploadsPerSync = 5;
constexpr qsizetype kMaxDeviceNameBytes = 64;

// Lanza WireError si la respuesta no es la esperada: SyncConnection lo trata
// igual que un mensaje mal formado.
void expect(MessageType actual, MessageType expected) {
  if (actual != expected) throw WireError("respuesta inesperada");
}

Bytes toBytes(const QByteArray& data) { return Bytes(data.begin(), data.end()); }

void authenticate(SyncConnection& connection, const SyncConfig& config,
                  std::function<void(quint64 revision)> then) {
  connection.send(MessageType::Authenticate,
                  Writer().u32(kProtocolVersion).blob(toBytes(config.token)).take(),
                  [then = std::move(then)](MessageType type, const Bytes& payload) {
                    expect(type, MessageType::Authenticated);
                    Reader in(payload);
                    in.u64();
                    in.str();
                    then(in.u64());
                  });
}

QString cleanDeviceName(QString name) {
  name = name.simplified();
  while (name.toUtf8().size() > kMaxDeviceNameBytes) name.chop(1);
  return name;
}

}  // namespace

SyncController::SyncController(VaultController& vault, const QString& dataDir,
                               std::chrono::milliseconds pollInterval,
                               std::chrono::milliseconds editDelay, QObject* parent)
    : QObject(parent),
      vault_(vault),
      configPath_(dataDir + "/sync.json"),
      config_(SyncConfig::load(configPath_)) {
  pollTimer_.setInterval(pollInterval);
  connect(&pollTimer_, &QTimer::timeout, this, [this] {
    const auto state = QGuiApplication::applicationState();
    if (state != Qt::ApplicationSuspended && state != Qt::ApplicationHidden) syncNow();
  });
  editTimer_.setInterval(editDelay);
  editTimer_.setSingleShot(true);
  connect(&editTimer_, &QTimer::timeout, this, &SyncController::syncNow);

  connect(&vault_, &VaultController::isUnlockedChanged, this, &SyncController::onUnlockedChanged);
  connect(&vault_, &VaultController::editedByUser, this, &SyncController::onEdited);
  connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](auto state) {
    if (state == Qt::ApplicationActive && vault_.isUnlocked()) syncNow();
  });
}

QString SyncController::defaultDeviceName() const {
#ifdef Q_OS_ANDROID
  QString name =
      QJniObject::getStaticObjectField("android/os/Build", "MODEL", "Ljava/lang/String;").toString();
#else
  QString name = QSysInfo::machineHostName();
#endif
  name = cleanDeviceName(name);
  return name.isEmpty() ? QStringLiteral("Dispositivo") : name;
}

QString SyncController::statusText() const {
  if (!linked()) return QString();
  if (needsPassword()) return "Falta la contraseña maestra de la cuenta";
  if (syncConnection_) return "Sincronizando...";
  if (hasError()) return error_;
  if (!lastSync_.isValid()) return "Sin sincronizar todavía";
  return "Sincronizado a las " + QLocale().toString(lastSync_.time(), QLocale::ShortFormat);
}

// --- Sincronizacion -------------------------------------------------------

void SyncController::onUnlockedChanged() {
  delete syncConnection_;
  editTimer_.stop();
  syncAgain_ = false;
  baseRevision_.reset();
  pendingRemote_.reset();
  dirty_ = false;
  emit statusChanged();

  if (vault_.isUnlocked()) {
    pollTimer_.start();
    syncNow();
  } else {
    pollTimer_.stop();
  }
}

void SyncController::onEdited() {
  ++edits_;
  dirty_ = true;
  editTimer_.start();
}

void SyncController::syncNow() {
  if (!linked() || needsPassword()) return;
  if (syncConnection_) {
    syncAgain_ = true;
    return;
  }

  if (!vault_.vaultExists()) {
    startSync([this](SyncConnection& connection, quint64 revision) {
      if (revision == 0) {
        finishSync();
        emit accountHasNoVault();
      } else {
        downloadFirstVault(connection);
      }
    });
  } else if (vault_.isUnlocked()) {
    startSync([this](SyncConnection& connection, quint64 revision) {
      if (revision == 0 && !baseRevision_) {
        baseRevision_ = 0;
        dirty_ = true;
      }
      if (baseRevision_ != revision) {
        download(connection);
      } else if (dirty_) {
        upload(connection);
      } else {
        finishSync();
      }
    });
  }
}

void SyncController::startSync(std::function<void(SyncConnection&, quint64)> onAuthenticated) {
  uploads_ = 0;
  auto* connection = new SyncConnection(config_->server, this);
  syncConnection_ = connection;
  connect(connection, &SyncConnection::failed, this,
          [this](const QString& message, bool) { finishSync(message); });
  authenticate(*connection, *config_,
               [connection, onAuthenticated = std::move(onAuthenticated)](quint64 revision) {
                 onAuthenticated(*connection, revision);
               });
  emit statusChanged();
}

void SyncController::finishSync(const QString& error) {
  if (syncConnection_) {
    syncConnection_->disconnect(this);
    syncConnection_->deleteLater();
    syncConnection_ = nullptr;
  }
  error_ = error;
  if (error.isEmpty() && !needsPassword()) lastSync_ = QDateTime::currentDateTime();
  emit statusChanged();

  // Tras un fallo se espera al siguiente intento normal.
  if (std::exchange(syncAgain_, false) && error.isEmpty()) syncNow();
}

void SyncController::downloadFirstVault(SyncConnection& connection) {
  connection.send(MessageType::GetVault, {}, [this](MessageType type, const Bytes& payload) {
    expect(type, MessageType::Vault);
    Reader in(payload);
    in.u64();
    Bytes data = in.blob();
    in.finish();
    if (!vault_.importSealed(data)) {
      finishSync("No se pudo guardar la bóveda recibida.");
      return;
    }
    finishSync();
    emit vaultImported();
  });
}

void SyncController::download(SyncConnection& connection) {
  connection.send(MessageType::GetVault, {},
                  [this, &connection](MessageType type, const Bytes& payload) {
                    expect(type, MessageType::Vault);
                    Reader in(payload);
                    RemoteVault remote{in.u64(), in.blob()};
                    in.finish();
                    applyRemote(connection, std::move(remote));
                  });
}

void SyncController::applyRemote(SyncConnection& connection, RemoteVault remote) {
  bool localHasMore = true;
  // Sin boveda en el servidor (se restauro vacio, por ejemplo) solo hay que subir.
  if (remote.revision != 0) {
    switch (vault_.mergeRemote(remote.data, localHasMore)) {
      case VaultController::MergeResult::WrongKey:
        pendingRemote_ = std::move(remote);
        finishSync();
        return;
      case VaultController::MergeResult::SaveFailed:
        finishSync("No se pudo guardar la bóveda en este dispositivo.");
        return;
      case VaultController::MergeResult::Ok:
        break;
    }
  }
  baseRevision_ = remote.revision;
  dirty_ = localHasMore;
  if (dirty_) {
    upload(connection);
  } else {
    finishSync();
  }
}

void SyncController::upload(SyncConnection& connection) {
  if (++uploads_ > kMaxUploadsPerSync) {
    finishSync("Otro dispositivo está guardando a la vez. Se reintentará.");
    return;
  }
  Bytes data = vault_.sealed();
  if (data.size() > kMaxVaultBytes) {
    finishSync("La bóveda es demasiado grande para el servidor.");
    return;
  }
  const quint64 uploadedEdits = edits_;
  connection.send(MessageType::PutVault, Writer().u64(*baseRevision_).blob(data).take(),
                  [this, &connection, uploadedEdits](MessageType type, const Bytes& payload) {
                    Reader in(payload);
                    if (type == MessageType::Conflict) {
                      RemoteVault remote{in.u64(), in.blob()};
                      in.finish();
                      applyRemote(connection, std::move(remote));
                      return;
                    }
                    expect(type, MessageType::Stored);
                    baseRevision_ = in.u64();
                    dirty_ = edits_ != uploadedEdits;
                    if (dirty_) {
                      upload(connection);
                    } else {
                      vault_.forgetPreviousKeys();
                      finishSync();
                    }
                  });
}

bool SyncController::submitPassword(const QString& masterPassword) {
  if (!pendingRemote_ || !vault_.isUnlocked()) return false;
  bool localHasMore = false;
  if (vault_.mergeRemote(pendingRemote_->data, localHasMore, &masterPassword) !=
      VaultController::MergeResult::Ok) {
    return false;
  }
  baseRevision_ = pendingRemote_->revision;
  dirty_ = localHasMore;
  pendingRemote_.reset();
  emit statusChanged();
  syncNow();
  return true;
}

// --- Peticiones del usuario -----------------------------------------------

void SyncController::setBusy(bool busy) {
  if (busy_ == busy) return;
  busy_ = busy;
  emit busyChanged();
}

SyncConnection* SyncController::startRequest() {
  if (busy_ || !linked()) return nullptr;
  setBusy(true);
  auto* connection = new SyncConnection(config_->server, this);
  connect(connection, &SyncConnection::failed, this,
          [this, connection](const QString& message, bool) {
            finishRequest(*connection);
            emit requestFailed(message);
          });
  authenticate(*connection, *config_, [](quint64) {});
  return connection;
}

void SyncController::finishRequest(SyncConnection& connection) {
  connection.disconnect(this);
  connection.deleteLater();
  setBusy(false);
}

void SyncController::link(const QString& text, const QString& deviceName) {
  if (busy_ || linked()) return;
  auto invitation = Invitation::parse(text);
  if (!invitation) {
    emit requestFailed("Eso no es una invitación de Crusader. Cópiala entera, desde crusader://");
    return;
  }
  QString name = cleanDeviceName(deviceName);
  if (name.isEmpty()) name = defaultDeviceName();

  setBusy(true);
  auto* connection = new SyncConnection(invitation->server, this);
  connect(connection, &SyncConnection::failed, this,
          [this, connection](const QString& message, bool) {
            finishRequest(*connection);
            emit requestFailed(message);
          });
  connection->send(MessageType::Enroll,
                   Writer()
                       .u32(kProtocolVersion)
                       .str(invitation->code.toStdString())
                       .str(name.toStdString())
                       .take(),
                   [this, connection, server = invitation->server](MessageType type,
                                                                   const Bytes& payload) {
                     expect(type, MessageType::Enrolled);
                     Reader in(payload);
                     SyncConfig config;
                     config.server = server;
                     config.deviceId = in.u64();
                     config.account = QString::fromStdString(in.str());
                     Bytes token = in.blob();
                     in.finish();
                     config.token = QByteArray(reinterpret_cast<const char*>(token.data()),
                                               static_cast<qsizetype>(token.size()));
                     finishRequest(*connection);
                     if (!config.save(configPath_)) {
                       emit requestFailed(
                           "No se pudo guardar la conexión en este dispositivo. Pide otra "
                           "invitación.");
                       return;
                     }
                     config_ = config;
                     error_.clear();
                     lastSync_ = QDateTime();
                     baseRevision_.reset();
                     emit linkedChanged();
                     emit statusChanged();
                     syncNow();
                   });
}

void SyncController::unlink() {
  if (!linked()) return;
  // Avisa al servidor si se puede, pero no depende de ello: el dispositivo
  // olvida su token igualmente.
  auto* farewell = new SyncConnection(config_->server, this);
  connect(farewell, &SyncConnection::failed, farewell, &QObject::deleteLater);
  authenticate(*farewell, *config_, [](quint64) {});
  farewell->send(MessageType::RevokeDevice, Writer().u64(config_->deviceId).take(),
                 [farewell](MessageType, const Bytes&) { farewell->deleteLater(); });

  delete syncConnection_;
  syncAgain_ = false;
  QFile::remove(configPath_);
  config_.reset();
  baseRevision_.reset();
  pendingRemote_.reset();
  error_.clear();
  devices_.clear();
  emit linkedChanged();
  emit statusChanged();
  emit devicesChanged();
}

void SyncController::createInvitation() {
  SyncConnection* connection = startRequest();
  if (!connection) return;
  connection->send(MessageType::CreateCode, {},
                   [this, connection](MessageType type, const Bytes& payload) {
                     expect(type, MessageType::Code);
                     Invitation invitation{config_->server,
                                           QString::fromStdString(Reader(payload).str())};
                     finishRequest(*connection);
                     emit invitationReady(invitation.toString());
                   });
}

void SyncController::refreshDevices() {
  SyncConnection* connection = startRequest();
  if (!connection) return;
  connection->send(MessageType::ListDevices, {},
                   [this, connection](MessageType type, const Bytes& payload) {
                     expect(type, MessageType::Devices);
                     Reader in(payload);
                     QVariantList devices;
                     for (std::uint32_t left = in.u32(); left > 0; --left) {
                       quint64 id = in.u64();
                       QString name = QString::fromStdString(in.str());
                       in.u64();
                       auto lastSeen =
                           QDateTime::fromSecsSinceEpoch(static_cast<qint64>(in.u64()));
                       devices.append(QVariantMap{
                           {"id", QString::number(id)},
                           {"name", name},
                           {"lastSeen", QLocale().toString(lastSeen, QLocale::ShortFormat)},
                           {"current", id == config_->deviceId},
                       });
                     }
                     devices_ = devices;
                     finishRequest(*connection);
                     emit devicesChanged();
                   });
}

void SyncController::revokeDevice(const QString& id) {
  SyncConnection* connection = startRequest();
  if (!connection) return;
  connection->send(MessageType::RevokeDevice, Writer().u64(id.toULongLong()).take(),
                   [this, connection](MessageType type, const Bytes&) {
                     expect(type, MessageType::Done);
                     finishRequest(*connection);
                     refreshDevices();
                   });
}

void SyncController::deleteOldVersions() {
  // Si queda algo por subir, la version actual del servidor aun es de las que
  // hay que borrar.
  if (!baseRevision_ || dirty_ || syncConnection_ || needsPassword()) {
    emit requestFailed("Espera a que termine de sincronizarse y vuelve a intentarlo.");
    return;
  }
  SyncConnection* connection = startRequest();
  if (!connection) return;
  connection->send(MessageType::DeleteOldVaults, Writer().u64(*baseRevision_).take(),
                   [this, connection](MessageType type, const Bytes&) {
                     expect(type, MessageType::Done);
                     finishRequest(*connection);
                     emit oldVersionsDeleted();
                   });
}

}  // namespace crusader::gui
