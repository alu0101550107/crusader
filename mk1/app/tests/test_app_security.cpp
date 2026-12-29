#include <QAbstractItemModel>
#include <QClipboard>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QTemporaryDir>
#include <QThread>
#include <QWindow>
#include <iostream>
#include <stdexcept>
#include <string>

#include "AutoLocker.hpp"
#include "SecretClipboard.hpp"
#include "VaultController.hpp"
#include "crusader/VaultCrypto.hpp"
#include "crusader/VaultFile.hpp"

using namespace crusader::gui;
using namespace std::chrono_literals;

namespace {

void check(bool cond, const char* what) {
  if (!cond) throw std::runtime_error(std::string("FALLO: ") + what);
}

void runEventsFor(std::chrono::milliseconds duration) {
  QDeadlineTimer deadline(duration);
  while (!deadline.hasExpired()) {
    QCoreApplication::processEvents();
    QThread::msleep(5);
  }
}

void pressKey(QWindow& window) {
  QKeyEvent event(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, "a");
  QCoreApplication::sendEvent(&window, &event);
}

void testMasterPasswordCheck(VaultController& vault) {
  check(vault.isMasterPassword("maestra-1"), "deberia aceptar la contraseña correcta");
  check(!vault.isMasterPassword("otra-clave"), "deberia rechazar una incorrecta");
  vault.lock();
  check(!vault.isMasterPassword("maestra-1"), "bloqueada, nunca deberia aceptar");
  check(!vault.isMasterPassword(""), "bloqueada, tampoco la vacia");
}

void testEditAndRemove(VaultController& vault) {
  check(vault.unlock("maestra-1"), "unlock");
  auto* model = qobject_cast<QAbstractItemModel*>(vault.entriesModel());
  check(vault.addEntry("GitHub", "yo", "vieja", "", "") && model->rowCount() == 1, "addEntry");
  QString id = model->index(0, 0).data(PasswordEntryListModel::IdRole).toString();
  check(vault.updateEntry(id, "GitHub", "yo", "nueva-clave", "", ""), "updateEntry");

  vault.lock();
  check(model->rowCount() == 0 && vault.unlock("maestra-1"), "bloquear y volver a abrir");
  check(vault.entryPassword(id) == "nueva-clave", "la edicion deberia persistir");

  check(vault.removeEntry(id), "removeEntry");
  check(model->rowCount() == 0 && vault.entryDetails(id).isEmpty() &&
            vault.entryPassword(id).isEmpty() && !vault.removeEntry(id),
        "una entrada borrada no deberia verse");
  vault.lock();
  check(vault.unlock("maestra-1") && model->rowCount() == 0, "tampoco al volver a abrir");
  vault.lock();
}

void testChangeMasterPassword(const QString& dataDir) {
  VaultController vault(dataDir);
  check(!vault.createVault("1234567") && !vault.vaultExists() && vault.errorMessage().contains("8"),
        "menos de 8 caracteres no deberia valer");
  check(vault.createVault("debil-clave") && vault.addEntry("GitHub", "", "a", "", ""), "createVault");
  int changes = 0;
  QObject::connect(&vault, &VaultController::masterPasswordChanged, [&] { ++changes; });

  check(!vault.changeMasterPassword("otra-clave", "fuerte-clave").isEmpty(), "actual incorrecta");
  check(!vault.changeMasterPassword("debil-clave", "").isEmpty(), "nueva vacia");
  check(!vault.changeMasterPassword("debil-clave", "ñññññññ").isEmpty(), "nueva corta");
  check(!vault.changeMasterPassword("debil-clave", "debil-clave").isEmpty(), "la misma");
  check(changes == 0 && vault.isMasterPassword("debil-clave"), "los fallos no deberian cambiar nada");

  check(vault.changeMasterPassword("debil-clave", "fuerte-clave").isEmpty() && changes == 1, "cambiarla");
  check(vault.isMasterPassword("fuerte-clave") && !vault.isMasterPassword("debil-clave"), "ya vale la nueva");
  check(vault.addEntry("Steam", "", "b", "", ""), "seguir usandola");
  vault.lock();
  check(!vault.changeMasterPassword("fuerte-clave", "x").isEmpty(), "bloqueada no se puede");
  check(!vault.unlock("debil-clave") && vault.unlock("fuerte-clave"), "solo deberia abrirse con la nueva");
  check(qobject_cast<QAbstractItemModel*>(vault.entriesModel())->rowCount() == 2, "sin perder nada");
}

void testShortPasswordStillOpens(const QString& dataDir) {
  const std::filesystem::path path = (dataDir + "/crusader.vault").toStdU16String();
  check(crusader::saveVault(path, crusader::createVaultKey("a"), {}), "boveda anterior al minimo");
  VaultController vault(dataDir);
  check(vault.unlock("a"), "deberia seguir abriendose");
  check(vault.changeMasterPassword("a", "ocho-ocho").isEmpty(), "y poder cambiarla");
}

void testIdleLock(VaultController& vault) {
  AutoLocker locker(vault, 600ms, 10s);
  QWindow window;
  check(vault.unlock("maestra-1"), "unlock");

  for (int i = 0; i < 4; ++i) {
    runEventsFor(250ms);
    pressKey(window);
  }
  check(vault.isUnlocked(), "con actividad no deberia bloquearse");
  runEventsFor(900ms);
  check(!vault.isUnlocked(), "sin actividad deberia bloquearse");
}

void testLateTouchDoesNotRevive(VaultController& vault) {
  AutoLocker locker(vault, 300ms, 10s);
  QWindow window;
  check(vault.unlock("maestra-1"), "unlock");
  QThread::msleep(400);  // Sin procesar eventos: como un dispositivo dormido.
  pressKey(window);
  QCoreApplication::processEvents();
  check(!vault.isUnlocked(), "el primer toque tras caducar no deberia contar");
}

void testBackgroundLock(VaultController& vault) {
  AutoLocker locker(vault, 10s, 300ms);
  check(vault.unlock("maestra-1"), "unlock");

  emit qGuiApp->applicationStateChanged(Qt::ApplicationSuspended);
  QThread::msleep(50);
  emit qGuiApp->applicationStateChanged(Qt::ApplicationActive);
  runEventsFor(500ms);
  check(vault.isUnlocked(), "una salida corta no deberia bloquear");

  emit qGuiApp->applicationStateChanged(Qt::ApplicationInactive);
  runEventsFor(500ms);
  check(vault.isUnlocked(), "perder el foco no deberia bloquear");

  emit qGuiApp->applicationStateChanged(Qt::ApplicationSuspended);
  QThread::msleep(400);  // App congelada: el temporizador no corre.
  emit qGuiApp->applicationStateChanged(Qt::ApplicationActive);
  check(!vault.isUnlocked(), "al volver tarde deberia estar bloqueada");
}

void testClipboard() {
  QClipboard* clipboard = QGuiApplication::clipboard();
  SecretClipboard secrets(200ms);

  secrets.copy("s3cr3t");
  check(clipboard->text() == "s3cr3t", "deberia copiar la contraseña");
  runEventsFor(400ms);
  check(clipboard->text().isEmpty(), "deberia borrarse sola");

  secrets.copy("s3cr3t");
  clipboard->setText("otra cosa");
  runEventsFor(400ms);
  check(clipboard->text() == "otra cosa", "no deberia borrar lo que no es suyo");
}

}  // namespace

int main(int argc, char* argv[]) {
  QTemporaryDir dataDir;
  QGuiApplication app(argc, argv);

  try {
    check(dataDir.isValid() && crusader::init(), "preparacion");
    VaultController vault(dataDir.path());
    check(vault.createVault("maestra-1"), "createVault");
    testMasterPasswordCheck(vault);
    testEditAndRemove(vault);
    testIdleLock(vault);
    testLateTouchDoesNotRevive(vault);
    testBackgroundLock(vault);
    testClipboard();
    QTemporaryDir otherDir;
    testChangeMasterPassword(otherDir.path());
    QTemporaryDir oldDir;
    testShortPasswordStillOpens(oldDir.path());
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }

  std::cout << "OK: todos los tests de seguridad de la app pasaron" << std::endl;
  return 0;
}
