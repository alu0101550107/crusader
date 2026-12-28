#include "AutoLocker.hpp"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <time.h>
#endif

#include <QEvent>
#include <QGuiApplication>
#include <algorithm>

#include "VaultController.hpp"

namespace crusader::gui {

namespace {

// No sirven QElapsedTimer/steady_clock: se pueden parar mientras el
// dispositivo duerme, justo el tiempo que mas interesa contar aqui.
std::chrono::milliseconds now() {
#ifdef Q_OS_WIN
  return std::chrono::milliseconds(GetTickCount64());
#else
  timespec ts{};
  clock_gettime(CLOCK_BOOTTIME, &ts);
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::seconds(ts.tv_sec) + std::chrono::nanoseconds(ts.tv_nsec));
#endif
}

bool isUserActivity(const QObject* watched, QEvent::Type type) {
  switch (type) {
    // El teclado en pantalla escribe directamente en el campo con foco.
    case QEvent::InputMethod:
      return true;
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::KeyPress:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
      return watched->isWindowType();
    default:
      return false;
  }
}

}  // namespace

AutoLocker::AutoLocker(VaultController& vault, std::chrono::milliseconds idleLimit,
                       std::chrono::milliseconds backgroundLimit, QObject* parent)
    : QObject(parent), vault_(vault), idleLimit_(idleLimit), backgroundLimit_(backgroundLimit) {
  checkTimer_.setInterval(std::min(idleLimit_, backgroundLimit_) / 10);
  connect(&checkTimer_, &QTimer::timeout, this, &AutoLocker::lockIfExpired);
  connect(&vault_, &VaultController::isUnlockedChanged, this, &AutoLocker::onUnlockedChanged);
  connect(qGuiApp, &QGuiApplication::applicationStateChanged, this,
          &AutoLocker::onApplicationStateChanged);
  qGuiApp->installEventFilter(this);
}

bool AutoLocker::eventFilter(QObject* watched, QEvent* event) {
  if (vault_.isUnlocked() && isUserActivity(watched, event->type())) {
    // Al despertar el dispositivo, el primer toque puede llegar antes que
    // checkTimer_: no debe contar como actividad ni llegar a la interfaz.
    // El bloqueo va en cola para no destruir paginas a mitad de un evento.
    if (expired()) {
      QMetaObject::invokeMethod(this, &AutoLocker::lockIfExpired, Qt::QueuedConnection);
      return true;
    }
    lastActivity_ = now();
  }
  return QObject::eventFilter(watched, event);
}

void AutoLocker::onUnlockedChanged() {
  if (vault_.isUnlocked()) {
    lastActivity_ = now();
    checkTimer_.start();
  } else {
    checkTimer_.stop();
  }
}

void AutoLocker::onApplicationStateChanged(Qt::ApplicationState state) {
  // Inactive no cuenta: en escritorio es solo perder el foco, y en Android
  // tambien ocurre con un dialogo del sistema encima.
  if (state == Qt::ApplicationSuspended || state == Qt::ApplicationHidden) {
    if (!backgroundSince_) backgroundSince_ = now();
    return;
  }
  // Android puede congelar la app en segundo plano y con ella checkTimer_,
  // asi que al volver hay que comprobarlo antes de olvidar cuando se fue.
  lockIfExpired();
  backgroundSince_.reset();
}

bool AutoLocker::expired() const {
  const auto current = now();
  return current - lastActivity_ >= idleLimit_ ||
         (backgroundSince_ && current - *backgroundSince_ >= backgroundLimit_);
}

void AutoLocker::lockIfExpired() {
  if (vault_.isUnlocked() && expired()) vault_.lock();
}

}  // namespace crusader::gui
