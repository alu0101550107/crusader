#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace crusader::protocol {

using Bytes = std::vector<unsigned char>;

// Serializacion del contenido de un mensaje: enteros big-endian, y textos y
// blobs precedidos de su longitud (u32).
class Writer {
 public:
  Writer& u8(std::uint8_t v) {
    buf_.push_back(v);
    return *this;
  }
  Writer& u32(std::uint32_t v) { return integer(v); }
  Writer& u64(std::uint64_t v) { return integer(v); }

  Writer& blob(const Bytes& v) {
    u32(static_cast<std::uint32_t>(v.size()));
    buf_.insert(buf_.end(), v.begin(), v.end());
    return *this;
  }
  Writer& str(std::string_view v) {
    u32(static_cast<std::uint32_t>(v.size()));
    buf_.insert(buf_.end(), v.begin(), v.end());
    return *this;
  }

  Bytes take() { return std::move(buf_); }

 private:
  template <typename T>
  Writer& integer(T v) {
    for (int shift = static_cast<int>(sizeof(T)) * 8 - 8; shift >= 0; shift -= 8) {
      buf_.push_back(static_cast<unsigned char>(v >> shift));
    }
    return *this;
  }

  Bytes buf_;
};

struct WireError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Lanza WireError si el mensaje no contiene lo que se le pide. Guarda una
// referencia a data, que tiene que vivir mas que el Reader.
class Reader {
 public:
  explicit Reader(const Bytes& data) : data_(data) {}
  explicit Reader(Bytes&&) = delete;

  std::uint8_t u8() { return integer<std::uint8_t>(); }
  std::uint32_t u32() { return integer<std::uint32_t>(); }
  std::uint64_t u64() { return integer<std::uint64_t>(); }

  Bytes blob() {
    const unsigned char* begin = take(u32());
    return Bytes(begin, data_.data() + pos_);
  }
  std::string str() {
    const unsigned char* begin = take(u32());
    return std::string(begin, static_cast<const unsigned char*>(data_.data() + pos_));
  }

  // Llamar al terminar: los bytes sobrantes tambien son un error.
  void finish() const {
    if (pos_ != data_.size()) throw WireError("mensaje con datos de mas");
  }

 private:
  const unsigned char* take(std::size_t size) {
    if (data_.size() - pos_ < size) throw WireError("mensaje incompleto");
    const unsigned char* begin = data_.data() + pos_;
    pos_ += size;
    return begin;
  }

  template <typename T>
  T integer() {
    const unsigned char* p = take(sizeof(T));
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) v = (v << 8) | p[i];
    return static_cast<T>(v);
  }

  const Bytes& data_;
  std::size_t pos_ = 0;
};

}  // namespace crusader::protocol
