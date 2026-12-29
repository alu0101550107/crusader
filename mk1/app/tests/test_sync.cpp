#include <QAbstractItemModel>
#include <QFile>
#include <QGuiApplication>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QThread>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

#include "Crypto.hpp"
#include "Database.hpp"
#include "PasswordEntryListModel.hpp"
#include "Server.hpp"
#include "SyncController.hpp"
#include "VaultController.hpp"
#include "crusader/VaultCrypto.hpp"
#include "crusader/VaultFile.hpp"

using namespace crusader::gui;
using namespace std::chrono_literals;
namespace server = crusader::server;

namespace {

void check(bool cond, const std::string& what) {
  if (!cond) throw std::runtime_error("FALLO: " + what);
}

void waitFor(const std::function<bool()>& condition, const std::string& what) {
  QDeadlineTimer deadline(8000);
  while (!condition()) {
    check(!deadline.hasExpired(), "esperando a: " + what);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(1);
  }
}

void settle(std::chrono::milliseconds duration = 300ms) {
  QDeadlineTimer deadline(duration);
  while (!deadline.hasExpired()) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(1);
  }
}

class TestServer {
 public:
  TestServer() { start(0); }
  ~TestServer() { stop(); }

  void stop() {
    if (!server_) return;
    server_->io().stop();
    thread_.join();
    server_.reset();
  }
  void restart() { start(port_); }

  QString invite(const std::string& user) {
    auto code = db.createCode(db.createUserIfMissing(user), 60);
    return QString("crusader://127.0.0.1:%1/%2?fp=%3")
        .arg(port_)
        .arg(QString::fromStdString(code.secret),
             QString::fromStdString(server::certificateFingerprint(certificate_.certificate)));
  }
  std::int64_t revision(const std::string& user) {
    return db.currentRevision(db.findUser(user).value());
  }

 private:
  void start(std::uint16_t port) {
    server::Server::Options options;
    options.address = "127.0.0.1";
    options.port = port;
    server_ = std::make_unique<server::Server>(serverDb_, certificate_, options);
    port_ = server_->port();
    thread_ = std::thread([this] { server_->io().run(); });
  }

  QTemporaryDir dir_;
  std::filesystem::path path_ = dir_.path().toStdString();
  server::Database serverDb_{path_ / "crusader.db"};
  server::CertificatePaths certificate_ = server::ensureCertificate(path_);
  std::unique_ptr<server::Server> server_;
  std::uint16_t port_ = 0;
  std::thread thread_;

 public:
  server::Database db{path_ / "crusader.db"};
};

struct TestDevice {
  // Sin sondeo por defecto, para que cada test decida cuando se sincroniza.
  explicit TestDevice(std::chrono::milliseconds poll = 1h) : poll(poll) { open(); }

  void open() {
    sync.reset();
    vault = std::make_unique<VaultController>(dir.path());
    sync = std::make_unique<SyncController>(*vault, dir.path(), poll, 10ms);
    QObject::connect(sync.get(), &SyncController::requestFailed, sync.get(),
                     [this](const QString& message) { failure = message; });
    QObject::connect(sync.get(), &SyncController::invitationReady, sync.get(),
                     [this](const QString& text) { invitation = text; });
  }

  void link(const QString& text, const QString& name = "test") {
    failure.clear();
    sync->link(text, name);
    waitFor([&] { return !sync->busy(); }, "enlazar");
  }
  bool idle() { return !sync->busy() && !sync->statusText().startsWith("Sincronizando"); }
  void syncAndWait() {
    sync->syncNow();
    waitFor([&] { return idle(); }, "sincronizar");
  }

  QAbstractItemModel& model() { return *qobject_cast<QAbstractItemModel*>(vault->entriesModel()); }
  QStringList names() {
    QStringList names;
    for (int row = 0; row < model().rowCount(); ++row) {
      names << model().index(row, 0).data(PasswordEntryListModel::NameRole).toString();
    }
    names.sort();
    return names;
  }
  QString id(const QString& name) {
    for (int row = 0; row < model().rowCount(); ++row) {
      QModelIndex index = model().index(row, 0);
      if (index.data(PasswordEntryListModel::NameRole) == name) {
        return index.data(PasswordEntryListModel::IdRole).toString();
      }
    }
    throw std::runtime_error("no existe " + name.toStdString());
  }
  void setPassword(const QString& name, const QString& password) {
    check(vault->updateEntry(id(name), name, "", password, "", ""), "updateEntry");
  }
  QString password(const QString& name) { return vault->entryPassword(id(name)); }

  QTemporaryDir dir;
  std::chrono::milliseconds poll;
  std::unique_ptr<VaultController> vault;
  std::unique_ptr<SyncController> sync;
  QString failure;
  QString invitation;
};

// Un movil con boveda y un portatil nuevo, ya enlazados y desbloqueados.
struct Pair {
  explicit Pair(std::chrono::milliseconds poll = 1h) : phone(poll), laptop(poll) {
    check(phone.vault->createVault("maestra-1") && phone.vault->addEntry("GitHub", "", "a", "", ""),
          "boveda del movil");
    phone.link(server.invite("ana"));
    waitFor([&] { return phone.idle() && server.revision("ana") == 1; }, "primera subida");

    phone.sync->createInvitation();
    waitFor([&] { return !phone.invitation.isEmpty(); }, "invitacion desde el movil");
    laptop.link("Pega esto: " + phone.invitation + " y listo");
    waitFor([&] { return laptop.vault->vaultExists(); }, "descarga en el portatil");
    check(laptop.vault->unlock("maestra-1"), "deberia abrirse con la contraseña de siempre");
    waitFor([&] { return laptop.idle(); }, "portatil al dia");
  }

  TestServer server;
  TestDevice phone;
  TestDevice laptop;
};

void testNewDeviceAndEdits() {
  Pair p;
  check(p.laptop.names() == QStringList{"GitHub"}, "el portatil deberia tener las cuentas");
  check(p.server.revision("ana") == 1, "entrar sin cambios no deberia subir nada");
#ifndef Q_OS_WIN  // Alli los permisos van por ACL: hereda los de la carpeta del usuario.
  check(QFile::permissions(p.phone.dir.filePath("sync.json")) ==
            (QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser),
        "el token solo deberia poder leerlo el usuario");
#endif

  // Un cambio se sube solo.
  check(p.laptop.vault->addEntry("Steam", "", "b", "", ""), "addEntry");
  waitFor([&] { return p.server.revision("ana") == 2; }, "subida automatica");
  p.phone.syncAndWait();
  check(p.phone.names() == QStringList({"GitHub", "Steam"}), "el movil deberia recibirlo");

  check(p.phone.vault->removeEntry(p.phone.id("GitHub")), "removeEntry");
  waitFor([&] { return p.server.revision("ana") == 3; }, "subir el borrado");
  p.laptop.syncAndWait();
  check(p.laptop.names() == QStringList{"Steam"}, "el borrado deberia llegar");
}

void testOfflineConflict() {
  Pair p;
  p.server.stop();
  p.phone.setPassword("GitHub", "del movil");
  QThread::msleep(1100);  // updatedAt tiene resolucion de segundos.
  p.laptop.setPassword("GitHub", "del portatil");
  check(p.laptop.vault->addEntry("Sin red", "", "x", "", ""), "sin conexion se puede seguir");
  waitFor([&] { return p.phone.sync->hasError() && p.laptop.sync->hasError(); }, "aviso de error");

  // Lo pendiente sobrevive a cerrar la app.
  p.phone.open();
  check(p.phone.vault->unlock("maestra-1"), "unlock");
  waitFor([&] { return p.phone.idle(); }, "fallo sin red");

  p.server.restart();
  p.laptop.syncAndWait();
  p.phone.syncAndWait();
  p.laptop.syncAndWait();
  for (TestDevice* d : {&p.phone, &p.laptop}) {
    check(!d->sync->hasError(), "sin errores: " + d->sync->statusText().toStdString());
    check(d->names() == QStringList({"GitHub", "Sin red"}), "los dos deberian tener todo");
    check(d->password("GitHub") == "del portatil", "gana el cambio mas reciente");
  }
}

void testSimultaneousUploads() {
  Pair p;
  for (int i = 0; i < 5; ++i) {
    p.phone.vault->addEntry("m" + QString::number(i), "", "x", "", "");
    p.laptop.vault->addEntry("p" + QString::number(i), "", "x", "", "");
    settle(30ms);
  }
  settle();
  p.phone.syncAndWait();
  p.laptop.syncAndWait();
  p.phone.syncAndWait();
  check(p.phone.names().size() == 11 && p.phone.names() == p.laptop.names(),
        "no deberia perderse ninguna");
}

void testPolling() {
  Pair p(100ms);
  p.phone.vault->addEntry("Steam", "", "b", "", "");
  waitFor([&] { return p.laptop.names().size() == 2; }, "recibirlo sin hacer nada");
}

void testJoiningWithAnotherVault() {
  TestServer s;
  TestDevice phone;
  phone.vault->createVault("maestra-1");
  phone.vault->addEntry("GitHub", "", "a", "", "");
  phone.link(s.invite("ana"));
  waitFor([&] { return s.revision("ana") == 1; }, "subida");

  TestDevice laptop;
  laptop.vault->createVault("otra-clave");
  laptop.vault->addEntry("Local", "", "l", "", "");
  bool passwordChanged = false;
  QObject::connect(laptop.vault.get(), &VaultController::masterPasswordChanged, laptop.vault.get(),
                   [&] { passwordChanged = true; });
  laptop.link(s.invite("ana"));
  waitFor([&] { return laptop.sync->needsPassword(); }, "pedir la contraseña de la cuenta");
  check(s.revision("ana") == 1 && laptop.names() == QStringList{"Local"},
        "mientras tanto no deberia tocar nada");

  check(!laptop.sync->submitPassword("otra-clave"), "contraseña que no es");
  check(laptop.sync->needsPassword() && !passwordChanged, "deberia seguir pidiendola");
  check(laptop.sync->submitPassword("maestra-1"), "contraseña correcta");
  check(passwordChanged, "deberia avisar de que cambia la contraseña local");
  waitFor([&] { return s.revision("ana") == 2; }, "subir la fusion");
  phone.syncAndWait();
  check(phone.names() == QStringList({"GitHub", "Local"}) && laptop.names() == phone.names(),
        "deberian quedar las dos bovedas juntas");

  laptop.vault->lock();
  check(!laptop.vault->unlock("otra-clave") && laptop.vault->unlock("maestra-1"),
        "ahora vale la contraseña de la cuenta");
}

void testChangePassword() {
  Pair p;
  check(p.phone.vault->changeMasterPassword("maestra-1", "nueva-clave").isEmpty(), "cambiarla");
  waitFor([&] { return p.server.revision("ana") == 2; }, "subirla");
  auto stored = p.server.db.currentVault(1).data;
  check(crusader::openVault(stored, "nueva-clave").has_value() &&
            !crusader::openVault(stored, "maestra-1").has_value(),
        "el servidor deberia tenerla con la nueva");

  // El otro dispositivo, con un cambio propio, la pide una vez y no pierde nada.
  check(p.laptop.vault->addEntry("Steam", "", "b", "", ""), "addEntry");
  waitFor([&] { return p.laptop.sync->needsPassword(); }, "pedir la nueva en el portatil");
  check(!p.laptop.sync->submitPassword("maestra-1") && p.laptop.sync->submitPassword("nueva-clave"),
        "solo deberia aceptar la nueva");
  waitFor([&] { return p.server.revision("ana") == 3; }, "subir lo del portatil");
  p.phone.syncAndWait();
  check(!p.phone.sync->needsPassword() && p.phone.names() == QStringList({"GitHub", "Steam"}),
        "el movil deberia recibirlo sin preguntar");
}

void testChangePasswordOffline() {
  Pair p;
  // El portatil guarda con la contraseña antigua mientras el movil, sin red, la cambia.
  p.server.stop();
  check(p.phone.vault->changeMasterPassword("maestra-1", "nueva-clave").isEmpty(), "sin conexion");
  waitFor([&] { return p.phone.sync->hasError(); }, "fallo sin red");
  p.phone.open();
  p.server.restart();
  check(p.laptop.vault->addEntry("Steam", "", "b", "", ""), "addEntry");
  waitFor([&] { return p.server.revision("ana") == 2; }, "subida del portatil");

  check(p.phone.vault->unlock("nueva-clave"), "unlock tras reiniciar");
  waitFor([&] { return p.server.revision("ana") == 3; }, "subirla con la nueva");
  check(!p.phone.sync->needsPassword() && p.phone.vault->isMasterPassword("nueva-clave") &&
            p.phone.names() == QStringList({"GitHub", "Steam"}),
        "no deberia volver a la antigua, ni perder lo del portatil");
  check(crusader::openVault(p.server.db.currentVault(1).data, "nueva-clave").has_value(), "en el servidor");

  // Una vez subida, algo cifrado con la antigua ya no deberia colarse.
  waitFor([&] { return p.phone.idle(); }, "movil al dia");
  auto old = p.server.db.vaultAt(1, 2).value();
  bool localHasMore = false;
  check(p.phone.vault->mergeRemote(old, localHasMore) == VaultController::MergeResult::WrongKey,
        "deberia rechazar la clave antigua");
  p.phone.vault->lock();
  check(p.phone.vault->unlock("nueva-clave") &&
            p.phone.vault->mergeRemote(old, localHasMore) == VaultController::MergeResult::WrongKey,
        "tambien al volver a abrir");
}

void testDeleteOldVersions() {
  Pair p;
  p.phone.setPassword("GitHub", "b");
  waitFor([&] { return p.server.revision("ana") == 2 && p.phone.idle(); }, "segunda version");
  // El portatil aun no la tiene: lo que cree actual no lo es.
  bool deleted = false;
  for (TestDevice* d : {&p.phone, &p.laptop}) {
    QObject::connect(d->sync.get(), &SyncController::oldVersionsDeleted, d->sync.get(),
                     [&] { deleted = true; });
  }
  p.laptop.failure.clear();
  p.laptop.sync->deleteOldVersions();
  waitFor([&] { return !p.laptop.failure.isEmpty(); }, "rechazarlo");
  check(!deleted && p.server.db.revisions(1).size() == 2, "sin borrar nada");

  p.phone.sync->deleteOldVersions();
  waitFor([&] { return deleted; }, "borrar las antiguas");
  check(p.server.db.revisions(1).size() == 1 && p.server.revision("ana") == 2, "solo la actual");
  p.laptop.syncAndWait();
  check(p.laptop.password("GitHub") == "b", "y todo sigue sincronizando");
}

void testEmptyAccount() {
  TestServer s;
  TestDevice phone;
  bool empty = false;
  QObject::connect(phone.sync.get(), &SyncController::accountHasNoVault, phone.sync.get(),
                   [&] { empty = true; });
  phone.link(s.invite("ana"));
  waitFor([&] { return empty; }, "avisar de que hay que crear la boveda");
  phone.vault->createVault("maestra-1");
  waitFor([&] { return s.revision("ana") == 1; }, "subirla al crearla");
}

void testBadInvitations() {
  TestServer s;
  TestDevice d;
  d.link("hola");
  check(!d.sync->linked() && d.failure.contains("no es una invitación"), "texto cualquiera");

  QString used = s.invite("ana");
  TestDevice first;
  first.link(used);
  check(first.sync->linked(), "la primera vez vale");
  d.link(used);
  check(!d.sync->linked() && d.failure.contains("ya se usó"), "invitacion usada");

  // Un servidor que no es el de la invitacion no deberia recibir ni el codigo.
  QString invite = s.invite("ana");
  QString tampered = invite;
  tampered.replace(tampered.size() - 1, 1, tampered.endsWith('0') ? "1" : "0");
  d.link(tampered);
  check(!d.sync->linked() && d.failure.contains("certificado"), "otro certificado");
  d.link(invite);
  check(d.sync->linked(), "el codigo deberia seguir sin gastar");
}

void testRevokedAndUnlink() {
  Pair p;
  p.phone.sync->refreshDevices();
  waitFor([&] { return p.phone.sync->devices().size() == 2; }, "lista de dispositivos");
  for (const QVariant& device : p.phone.sync->devices()) {
    if (!device.toMap()["current"].toBool()) {
      p.phone.sync->revokeDevice(device.toMap()["id"].toString());
    }
  }
  waitFor([&] { return p.phone.sync->devices().size() == 1; }, "revocar el portatil");
  p.laptop.syncAndWait();
  check(p.laptop.sync->hasError() && p.laptop.names() == QStringList{"GitHub"},
        "revocado: da error pero conserva su copia");

  p.phone.sync->unlink();
  check(!p.phone.sync->linked() && !QFile::exists(p.phone.dir.filePath("sync.json")), "olvidar");
  waitFor([&] { return p.server.db.devices(1).empty(); }, "avisar al servidor");
  check(p.phone.names() == QStringList{"GitHub"}, "la boveda local se queda");
}

void testLockDuringSync() {
  Pair p;
  for (int i = 0; i < 10; ++i) {
    p.phone.sync->syncNow();
    settle(std::chrono::milliseconds(i));
    p.phone.vault->lock();
    settle(20ms);
    check(p.phone.idle() && p.phone.names().isEmpty(), "bloquear deberia cortar la sincronizacion");
    if (i < 9) check(p.phone.vault->unlock("maestra-1"), "unlock");
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  QGuiApplication app(argc, argv);
  // "nombre" para ejecutar solo uno.
  const std::string only = argc > 1 ? argv[1] : "";
  const std::pair<const char*, void (*)()> tests[] = {
      {"ediciones", testNewDeviceAndEdits}, {"conflicto", testOfflineConflict},
      {"simultaneo", testSimultaneousUploads}, {"sondeo", testPolling},
      {"otra-boveda", testJoiningWithAnotherVault}, {"cuenta-vacia", testEmptyAccount},
      {"invitaciones", testBadInvitations}, {"revocar", testRevokedAndUnlink},
      {"bloqueo", testLockDuringSync}, {"cambiar", testChangePassword},
      {"cambiar-sin-red", testChangePasswordOffline}, {"borrar-antiguas", testDeleteOldVersions},
  };
  crusader::init();
  // Schannel, la alternativa en Windows, no tiene TLS 1.3 en Windows 10.
  if (QSslSocket::activeBackend() != "openssl") {
    std::cerr << "Qt no usa OpenSSL para TLS" << std::endl;
    return 1;
  }
  for (const auto& [name, test] : tests) {
    if (!only.empty() && only != name) continue;
    try {
      test();
    } catch (const std::exception& e) {
      std::cerr << name << ": " << e.what() << std::endl;
      return 1;
    }
  }
  std::cout << "OK: todos los tests de sincronizacion pasaron" << std::endl;
  return 0;
}
