#include "SecretClipboard.hpp"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>
#else
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#endif

namespace crusader::gui {

SecretClipboard::SecretClipboard(std::chrono::milliseconds clearAfter, QObject* parent)
    : QObject(parent), clearAfter_(clearAfter) {
  clearTimer_.setSingleShot(true);
  connect(&clearTimer_, &QTimer::timeout, this, &SecretClipboard::clearIfUnchanged);
}

void SecretClipboard::copy(const QString& secret) {
#ifdef Q_OS_ANDROID
  QJniObject jSecret = QJniObject::fromString(secret);
  QJniObject::callStaticMethod<void>("com/crusader/app/ClipboardHelper", "copySecret",
                                     "(Landroid/content/Context;Ljava/lang/String;J)V",
                                     QNativeInterface::QAndroidApplication::context(),
                                     jSecret.object(), static_cast<jlong>(clearAfter_.count()));
#else
  auto* mime = new QMimeData;
  mime->setText(secret);
  // Klipper y otros historiales de portapapeles respetan esta marca y no
  // guardan el contenido.
  mime->setData("x-kde-passwordManagerHint", "secret");
  QGuiApplication::clipboard()->setMimeData(mime);
  copied_ = secret;
  clearTimer_.start(clearAfter_);
#endif
}

void SecretClipboard::clearIfUnchanged() {
#ifndef Q_OS_ANDROID
  // Si mientras tanto se copio otra cosa, no es nuestra y no se toca.
  QClipboard* clipboard = QGuiApplication::clipboard();
  if (clipboard->text() == copied_) clipboard->clear();
  copied_.clear();
#endif
}

}  // namespace crusader::gui
