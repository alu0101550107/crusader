#include "SyncConnection.hpp"

#include <QCryptographicHash>
#include <QPointer>
#include <QSslCertificate>
#include <QSslConfiguration>

namespace crusader::gui {

using namespace crusader::protocol;

SyncConnection::SyncConnection(const ServerAddress& server, QObject* parent)
    : QObject(parent), expectedFingerprint_(server.fingerprint) {
  QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
  tls.setProtocol(QSsl::TlsV1_3OrLater);
  // El certificado es autofirmado: no hay CA que valga. onEncrypted() exige en
  // su lugar que sea exactamente el de la invitacion.
  tls.setPeerVerifyMode(QSslSocket::VerifyNone);
  socket_.setSslConfiguration(tls);

  connect(&socket_, &QSslSocket::encrypted, this, &SyncConnection::onEncrypted);
  connect(&socket_, &QSslSocket::readyRead, this, &SyncConnection::onReadyRead);
  connect(&socket_, &QSslSocket::errorOccurred, this, &SyncConnection::onSocketError);

  timeout_.setSingleShot(true);
  connect(&timeout_, &QTimer::timeout, this,
          [this] { fail("El servidor no responde."); });
  timeout_.start(kTimeout);
  socket_.connectToHostEncrypted(server.host, server.port);
}

void SyncConnection::send(MessageType type, const Bytes& payload, Handler onReply) {
  if (finished_) return;
  Bytes frame = encodeFrame(type, payload);
  QByteArray data(reinterpret_cast<const char*>(frame.data()),
                  static_cast<qsizetype>(frame.size()));
  handlers_.push(std::move(onReply));
  timeout_.start(kTimeout);
  if (ready_) {
    socket_.write(data);
  } else {
    outgoing_ += data;
  }
}

void SyncConnection::failUnexpected() { fail("Respuesta inesperada del servidor."); }

void SyncConnection::onEncrypted() {
  if (socket_.peerCertificate().digest(QCryptographicHash::Sha256) != expectedFingerprint_) {
    fail("El certificado del servidor no es el de la invitación. No se ha enviado nada.");
    return;
  }
  ready_ = true;
  socket_.write(outgoing_);
  outgoing_.clear();
}

void SyncConnection::onReadyRead() {
  // Un handler puede destruir este objeto.
  QPointer<SyncConnection> self(this);
  while (self && ready_ && !finished_ &&
         socket_.bytesAvailable() >= static_cast<qint64>(kHeaderBytes)) {
    const QByteArray peeked = socket_.peek(static_cast<qint64>(kHeaderBytes));
    const Bytes header(peeked.begin(), peeked.end());
    Reader in(header);
    const std::size_t length = in.u32();
    const auto type = static_cast<MessageType>(in.u8());
    if (length == 0 || length > kMaxFrameBytes) {
      failUnexpected();
      return;
    }
    const auto total = static_cast<qint64>(kHeaderBytes + length - 1);
    if (socket_.bytesAvailable() < total) return;

    const QByteArray frame = socket_.read(total);
    const Bytes payload(frame.begin() + static_cast<qsizetype>(kHeaderBytes), frame.end());
    if (type == MessageType::Error) {
      handleError(payload);
      return;
    }
    if (handlers_.empty()) {
      failUnexpected();
      return;
    }
    Handler handler = std::move(handlers_.front());
    handlers_.pop();
    if (handlers_.empty()) timeout_.stop();
    try {
      handler(type, payload);
    } catch (const WireError&) {
      if (self) failUnexpected();
      return;
    }
  }
}

void SyncConnection::handleError(const Bytes& payload) {
  auto code = payload.empty() ? ErrorCode::Internal : static_cast<ErrorCode>(payload[0]);
  switch (code) {
    case ErrorCode::InvalidCode:
      return fail("La invitación no es válida, ya se usó o ha caducado.");
    case ErrorCode::Unauthorized:
      return fail("El servidor ya no da acceso a este dispositivo.", true);
    case ErrorCode::TooManyDevices:
      return fail("La cuenta tiene demasiados dispositivos. Quita alguno primero.");
    case ErrorCode::UnsupportedVersion:
      return fail("La app y el servidor son de versiones incompatibles. Actualízalos.");
    default:
      return fail("El servidor no ha podido atender la petición.");
  }
}

void SyncConnection::onSocketError() {
  // Lo que llego antes del cierre (un Error, por ejemplo) explica mejor.
  QPointer<SyncConnection> self(this);
  onReadyRead();
  if (self) fail("No se pudo conectar con el servidor.");
}

void SyncConnection::fail(const QString& message, bool unauthorized) {
  if (finished_) return;
  finished_ = true;
  timeout_.stop();
  socket_.abort();
  emit failed(message, unauthorized);
}

}  // namespace crusader::gui
