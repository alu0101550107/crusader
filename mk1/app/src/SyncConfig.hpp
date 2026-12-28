#pragma once

#include <QByteArray>
#include <QString>
#include <optional>

namespace crusader::gui {

struct ServerAddress {
  QString host;
  quint16 port = 0;
  // SHA-256 del certificado del servidor. Es lo que demuestra que es el de la
  // invitacion y no otro que se hace pasar por el.
  QByteArray fingerprint;
};

// crusader://host:puerto/codigo?fp=huella
struct Invitation {
  ServerAddress server;
  QString code;

  // Admite texto alrededor (un mensaje pegado entero).
  static std::optional<Invitation> parse(const QString& text);
  QString toString() const;
};

// Union de este dispositivo con una cuenta del servidor.
struct SyncConfig {
  ServerAddress server;
  QString account;
  quint64 deviceId = 0;
  // Da acceso a la boveda cifrada, no a su contenido.
  QByteArray token;

  static std::optional<SyncConfig> load(const QString& path);
  // Solo legible por el usuario.
  bool save(const QString& path) const;
};

}  // namespace crusader::gui
