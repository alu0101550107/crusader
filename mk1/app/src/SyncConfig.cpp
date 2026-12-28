#include "SyncConfig.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <QUrlQuery>

namespace crusader::gui {

namespace {

constexpr qsizetype kFingerprintBytes = 32;
constexpr qsizetype kTokenBytes = 32;

bool isValid(const ServerAddress& server) {
  return !server.host.isEmpty() && server.port != 0 &&
         server.fingerprint.size() == kFingerprintBytes;
}

}  // namespace

std::optional<Invitation> Invitation::parse(const QString& text) {
  static const QRegularExpression pattern(
      R"((crusader://[^\s/?#]+)/([0-9a-f]{32})\?fp=([0-9a-f]{64})(?![0-9a-f]))",
      QRegularExpression::CaseInsensitiveOption);
  QRegularExpressionMatch match = pattern.match(text);
  if (!match.hasMatch()) return std::nullopt;

  QUrl url(match.captured(1), QUrl::StrictMode);
  if (!url.isValid() || !url.userInfo().isEmpty()) return std::nullopt;
  Invitation invitation{{url.host(), static_cast<quint16>(url.port(0)),
                         QByteArray::fromHex(match.captured(3).toLatin1())},
                        match.captured(2).toLower()};
  if (!isValid(invitation.server)) return std::nullopt;
  return invitation;
}

QString Invitation::toString() const {
  QUrl url;
  url.setScheme("crusader");
  url.setHost(server.host);
  url.setPort(server.port);
  url.setPath("/" + code);
  url.setQuery("fp=" + QString::fromLatin1(server.fingerprint.toHex()));
  return url.toString(QUrl::FullyEncoded);
}

std::optional<SyncConfig> SyncConfig::load(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
  QJsonObject json = QJsonDocument::fromJson(file.readAll()).object();

  SyncConfig config;
  config.server.host = json["host"].toString();
  config.server.port = static_cast<quint16>(json["port"].toInt());
  config.server.fingerprint = QByteArray::fromHex(json["fingerprint"].toString().toLatin1());
  config.account = json["account"].toString();
  config.deviceId = json["deviceId"].toString().toULongLong();
  config.token = QByteArray::fromHex(json["token"].toString().toLatin1());
  if (!isValid(config.server) || config.token.size() != kTokenBytes) return std::nullopt;
  return config;
}

bool SyncConfig::save(const QString& path) const {
  QJsonObject json{
      {"host", server.host},
      {"port", server.port},
      {"fingerprint", QString::fromLatin1(server.fingerprint.toHex())},
      {"account", account},
      // Como texto: los numeros de JSON no llegan a 64 bits exactos.
      {"deviceId", QString::number(deviceId)},
      {"token", QString::fromLatin1(token.toHex())},
  };
  QSaveFile file(path);
  return file.open(QIODevice::WriteOnly) &&
         file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner) &&
         file.write(QJsonDocument(json).toJson()) > 0 && file.commit();
}

}  // namespace crusader::gui
