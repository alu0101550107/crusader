#pragma once

#include <QByteArray>
#include <QObject>
#include <QSslSocket>
#include <QTimer>
#include <chrono>
#include <functional>
#include <queue>

#include "SyncConfig.hpp"
#include "crusader/protocol/Protocol.hpp"

namespace crusader::gui {

// Una conexion con el servidor (ver crusader/protocol/Protocol.hpp). Conecta
// al crearse y no envia nada hasta comprobar la huella del certificado.
//
// Si algo falla emite failed() una sola vez y no vuelve a llamar a ningun
// handler. Se puede destruir en cualquier momento, tambien con deleteLater()
// desde un handler.
class SyncConnection : public QObject {
  Q_OBJECT

 public:
  using Handler = std::function<void(protocol::MessageType, const protocol::Bytes&)>;

  static constexpr std::chrono::milliseconds kTimeout = std::chrono::seconds(15);

  explicit SyncConnection(const ServerAddress& server, QObject* parent = nullptr);

  // Las peticiones se responden en el orden en que se envian.
  void send(protocol::MessageType type, const protocol::Bytes& payload, Handler onReply);

  // Para respuestas que no encajan con lo pedido.
  void failUnexpected();

 signals:
  // unauthorized: el servidor ya no acepta este dispositivo.
  void failed(const QString& message, bool unauthorized);

 private:
  void onEncrypted();
  void onReadyRead();
  void onSocketError();
  void handleError(const protocol::Bytes& payload);
  void fail(const QString& message, bool unauthorized = false);

  QByteArray expectedFingerprint_;
  QSslSocket socket_;
  QTimer timeout_;
  QByteArray outgoing_;
  std::queue<Handler> handlers_;
  bool ready_ = false;
  bool finished_ = false;
};

}  // namespace crusader::gui
