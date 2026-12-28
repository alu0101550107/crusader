#include "Crypto.hpp"

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/x509.h>

#include <memory>
#include <stdexcept>

namespace crusader::server {

namespace {

template <auto Free>
struct Deleter {
  template <typename T>
  void operator()(T* p) const {
    Free(p);
  }
};
using KeyPtr = std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY_free>>;
using CertPtr = std::unique_ptr<X509, Deleter<X509_free>>;
using NamePtr = std::unique_ptr<X509_NAME, Deleter<X509_NAME_free>>;
// BIO y no FILE*: en Windows, OpenSSL no puede usar los FILE* del programa.
using BioPtr = std::unique_ptr<BIO, Deleter<BIO_free_all>>;

void require(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(std::string("Certificado TLS: ") + what);
}

// Escribe en un temporal y renombra, para no dejar nunca un PEM a medias.
template <typename WriteFn>
void writePem(const std::filesystem::path& path, WriteFn write) {
  std::filesystem::path tmp = path;
  tmp += ".tmp";
  BioPtr file(BIO_new_file(tmp.string().c_str(), "w"));
  require(file != nullptr, "no se pudo crear el archivo");
  bool ok = write(file.get()) == 1 && BIO_flush(file.get()) == 1;
  file.reset();
  require(ok, "no se pudo escribir el archivo");
  std::filesystem::rename(tmp, path);
}

}  // namespace

Bytes randomBytes(std::size_t size) {
  Bytes out(size);
  if (RAND_bytes(out.data(), static_cast<int>(size)) != 1) {
    throw std::runtime_error("No se pudieron generar bytes aleatorios");
  }
  return out;
}

Bytes sha256(const void* data, std::size_t size) {
  Bytes digest(SHA256_DIGEST_LENGTH);
  if (EVP_Digest(data, size, digest.data(), nullptr, EVP_sha256(), nullptr) != 1) {
    throw std::runtime_error("No se pudo calcular SHA-256");
  }
  return digest;
}

std::string toHex(const Bytes& bytes) {
  constexpr char kDigits[] = "0123456789abcdef";
  std::string hex;
  hex.reserve(bytes.size() * 2);
  for (unsigned char b : bytes) {
    hex += kDigits[b >> 4];
    hex += kDigits[b & 0x0f];
  }
  return hex;
}

CertificatePaths ensureCertificate(const std::filesystem::path& dataDir) {
  CertificatePaths paths{dataDir / "cert.pem", dataDir / "key.pem"};
  bool hasCert = std::filesystem::exists(paths.certificate);
  bool hasKey = std::filesystem::exists(paths.privateKey);
  if (hasCert && hasKey) return paths;
  // Con el certificado pero sin su clave (se escribe antes la clave), alguien
  // la ha borrado. Crear otro dejaria fuera a todos los dispositivos.
  require(!hasCert, "falta key.pem, y sin ella cert.pem no sirve");

  KeyPtr key(EVP_EC_gen("P-256"));
  require(key != nullptr, "no se pudo generar la clave");

  CertPtr cert(X509_new());
  NamePtr name(X509_NAME_new());
  std::unique_ptr<BIGNUM, Deleter<BN_free>> serial(BN_new());
  require(cert && name && serial, "sin memoria");
  require(BN_rand(serial.get(), 127, BN_RAND_TOP_ANY, BN_RAND_BOTTOM_ANY) == 1 &&
              BN_to_ASN1_INTEGER(serial.get(), X509_get_serialNumber(cert.get())) != nullptr &&
              X509_set_version(cert.get(), X509_VERSION_3) == 1 &&
              X509_NAME_add_entry_by_txt(
                  name.get(), "CN", MBSTRING_ASC,
                  reinterpret_cast<const unsigned char*>("crusader-server"), -1, -1, 0) == 1 &&
              X509_set_subject_name(cert.get(), name.get()) == 1 &&
              X509_set_issuer_name(cert.get(), name.get()) == 1 &&
              X509_gmtime_adj(X509_getm_notBefore(cert.get()), -24 * 3600) != nullptr &&
              X509_time_adj_ex(X509_getm_notAfter(cert.get()), 365 * 30, 0, nullptr) != nullptr &&
              X509_set_pubkey(cert.get(), key.get()) == 1 &&
              X509_sign(cert.get(), key.get(), EVP_sha256()) > 0,
          "no se pudo generar");

  writePem(paths.privateKey, [&](BIO* f) {
    return PEM_write_bio_PrivateKey(f, key.get(), nullptr, nullptr, 0, nullptr, nullptr);
  });
  writePem(paths.certificate, [&](BIO* f) { return PEM_write_bio_X509(f, cert.get()); });
  return paths;
}

std::string certificateFingerprint(const std::filesystem::path& certificate) {
  BioPtr file(BIO_new_file(certificate.string().c_str(), "r"));
  require(file != nullptr, "no se pudo abrir");
  CertPtr cert(PEM_read_bio_X509(file.get(), nullptr, nullptr, nullptr));
  Bytes digest(SHA256_DIGEST_LENGTH);
  require(cert && X509_digest(cert.get(), EVP_sha256(), digest.data(), nullptr) == 1,
          "no se pudo leer");
  return toHex(digest);
}

}  // namespace crusader::server
