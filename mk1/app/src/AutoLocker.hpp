#pragma once

#include <QObject>
#include <QTimer>
#include <chrono>
#include <optional>

namespace crusader::gui {

class VaultController;

// Bloquea la boveda sola tras un rato sin usarla, o tras un rato (mas corto)
// con la app en segundo plano.
class AutoLocker : public QObject {
  Q_OBJECT

 public:
  static constexpr std::chrono::milliseconds kIdleLimit = std::chrono::minutes(5);
  static constexpr std::chrono::milliseconds kBackgroundLimit = std::chrono::minutes(1);

  explicit AutoLocker(VaultController& vault, std::chrono::milliseconds idleLimit = kIdleLimit,
                      std::chrono::milliseconds backgroundLimit = kBackgroundLimit,
                      QObject* parent = nullptr);

  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  void onUnlockedChanged();
  void onApplicationStateChanged(Qt::ApplicationState state);
  bool expired() const;
  void lockIfExpired();

  VaultController& vault_;
  std::chrono::milliseconds idleLimit_;
  std::chrono::milliseconds backgroundLimit_;
  std::chrono::milliseconds lastActivity_{0};
  std::optional<std::chrono::milliseconds> backgroundSince_;
  QTimer checkTimer_;
};

}  // namespace crusader::gui
