#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <chrono>

namespace crusader::gui {

// Copia contraseñas al portapapeles y las borra de ahi al cabo de un rato.
// En Android lo hace ClipboardHelper.java.
class SecretClipboard : public QObject {
  Q_OBJECT
  Q_PROPERTY(int clearAfterSeconds READ clearAfterSeconds CONSTANT)

 public:
  static constexpr std::chrono::milliseconds kClearAfter = std::chrono::seconds(30);

  explicit SecretClipboard(std::chrono::milliseconds clearAfter = kClearAfter,
                           QObject* parent = nullptr);

  int clearAfterSeconds() const {
    return static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(clearAfter_).count());
  }

  Q_INVOKABLE void copy(const QString& secret);

 private:
  void clearIfUnchanged();

  std::chrono::milliseconds clearAfter_;
  QTimer clearTimer_;
  QString copied_;
};

}  // namespace crusader::gui
