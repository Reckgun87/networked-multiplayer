#pragma once

#include <cstdint>
#include <vector>
#include <string>
#include <span>
#include <cstring>
#include <bit>
#include <concepts>

namespace net_mp {

// Fixed-width integer types for network serialization
using u8  = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;
using i8  = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;
using f32 = float;
using f64 = double;

// Endianness handling (network byte order = big-endian)
constexpr bool is_little_endian() noexcept {
    const uint16_t test = 0x0001;
    return *reinterpret_cast<const uint8_t*>(&test) == 1;
}

// Manual byte swap for C++20 compatibility
inline u16 bswap16(u16 x) noexcept {
    return static_cast<u16>((x >> 8) | (x << 8));
}
inline u32 bswap32(u32 x) noexcept {
    return ((x >> 24) & 0xFF) | ((x >> 8) & 0xFF00) |
           ((x << 8) & 0xFF0000) | ((x << 24) & 0xFF000000);
}
inline u64 bswap64(u64 x) noexcept {
    return ((x >> 56) & 0xFF) | ((x >> 40) & 0xFF00) |
           ((x >> 24) & 0xFF0000) | ((x >> 8) & 0xFF000000) |
           ((x << 8) & 0xFF00000000) | ((x << 24) & 0xFF0000000000) |
           ((x << 40) & 0xFF000000000000) | ((x << 56) & 0xFF00000000000000);
}

inline u16 hton16(u16 x) noexcept {
    return is_little_endian() ? bswap16(x) : x;
}

inline u32 hton32(u32 x) noexcept {
    return is_little_endian() ? bswap32(x) : x;
}

inline u64 hton64(u64 x) noexcept {
    return is_little_endian() ? bswap64(x) : x;
}

inline u16 ntoh16(u16 x) noexcept { return hton16(x); }
inline u32 ntoh32(u32 x) noexcept { return hton32(x); }
inline u64 ntoh64(u64 x) noexcept { return hton64(x); }

// Floating point
inline u32 htonf32(f32 x) noexcept {
    u32 bits;
    std::memcpy(&bits, &x, sizeof(f32));
    return hton32(bits);
}

inline f32 ntohf32(u32 x) noexcept {
    u32 bits = ntoh32(x);
    f32 val;
    std::memcpy(&val, &bits, sizeof(f32));
    return val;
}

inline u64 htonf64(f64 x) noexcept {
    u64 bits;
    std::memcpy(&bits, &x, sizeof(f64));
    return hton64(bits);
}

inline f64 ntohf64(u64 x) noexcept {
    u64 bits = ntoh64(x);
    f64 val;
    std::memcpy(&val, &bits, sizeof(f64));
    return val;
}

// Buffer for serialization
class ByteBuffer {
    std::vector<u8> data_;
    size_t read_pos_ = 0;

public:
    ByteBuffer() = default;
    explicit ByteBuffer(size_t capacity) { data_.reserve(capacity); }
    explicit ByteBuffer(std::span<const u8> bytes) { write_bytes(bytes); }
    
    ByteBuffer(const ByteBuffer&) = default;
    ByteBuffer& operator=(const ByteBuffer&) = default;
    ByteBuffer(ByteBuffer&&) = default;
    ByteBuffer& operator=(ByteBuffer&&) = default;

    // Write operations
    void write_u8(u8 v) { data_.push_back(v); }
    
    void write_u16(u16 v) {
        v = hton16(v);
        data_.insert(data_.end(), 
            reinterpret_cast<u8*>(&v), reinterpret_cast<u8*>(&v) + 2);
    }
    
    void write_u32(u32 v) {
        v = hton32(v);
        data_.insert(data_.end(), 
            reinterpret_cast<u8*>(&v), reinterpret_cast<u8*>(&v) + 4);
    }
    
    void write_u64(u64 v) {
        v = hton64(v);
        data_.insert(data_.end(), 
            reinterpret_cast<u8*>(&v), reinterpret_cast<u8*>(&v) + 8);
    }
    
    void write_f32(f32 v) { write_u32(htonf32(v)); }
    void write_f64(f64 v) { write_u64(htonf64(v)); }
    
    void write_bytes(std::span<const u8> bytes) {
        data_.insert(data_.end(), bytes.begin(), bytes.end());
    }
    
    void write_string(const std::string& s) {
        write_u32(static_cast<u32>(s.size()));
        write_bytes(std::span<const u8>(
            reinterpret_cast<const u8*>(s.data()), s.size()));
    }
    
    void write_string(const char* s) {
        write_string(std::string(s));
    }

    // Read operations
    bool read_u8(u8& out) {
        if (read_pos_ + 1 > data_.size()) return false;
        out = data_[read_pos_++];
        return true;
    }
    
    bool read_u16(u16& out) {
        if (read_pos_ + 2 > data_.size()) return false;
        u16 v;
        std::memcpy(&v, &data_[read_pos_], 2);
        read_pos_ += 2;
        out = ntoh16(v);
        return true;
    }
    
    bool read_u32(u32& out) {
        if (read_pos_ + 4 > data_.size()) return false;
        u32 v;
        std::memcpy(&v, &data_[read_pos_], 4);
        read_pos_ += 4;
        out = ntoh32(v);
        return true;
    }
    
    bool read_u64(u64& out) {
        if (read_pos_ + 8 > data_.size()) return false;
        u64 v;
        std::memcpy(&v, &data_[read_pos_], 8);
        read_pos_ += 8;
        out = ntoh64(v);
        return true;
    }
    
    bool read_f32(f32& out) {
        u32 v;
        if (!read_u32(v)) return false;
        out = ntohf32(v);
        return true;
    }
    
    bool read_f64(f64& out) {
        u64 v;
        if (!read_u64(v)) return false;
        out = ntohf64(v);
        return true;
    }
    
    bool read_bytes(std::span<u8> out) {
        if (read_pos_ + out.size() > data_.size()) return false;
        std::memcpy(out.data(), &data_[read_pos_], out.size());
        read_pos_ += out.size();
        return true;
    }
    
    bool read_string(std::string& out) {
        u32 len;
        if (!read_u32(len)) return false;
        if (read_pos_ + len > data_.size()) return false;
        out.assign(reinterpret_cast<const char*>(&data_[read_pos_]), len);
        read_pos_ += len;
        return true;
    }

    // Access
    std::span<const u8> data() const noexcept { return data_; }
    std::span<u8> data() noexcept { return data_; }
    size_t size() const noexcept { return data_.size(); }
    size_t read_position() const noexcept { return read_pos_; }
    void set_read_position(size_t pos) noexcept { read_pos_ = pos; }
    size_t remaining() const noexcept { return data_.size() - read_pos_; }
    bool empty() const noexcept { return data_.empty(); }
    
    void clear() { data_.clear(); read_pos_ = 0; }
    void reserve(size_t n) { data_.reserve(n); }
    
    // For sending
    const u8* cdata() const noexcept { return data_.data(); }
    u8* cdata() noexcept { return data_.data(); }
};

// Type traits for serializable types
template<typename T>
concept TriviallySerializable = std::is_trivially_copyable_v<T> && 
    (sizeof(T) == 1 || sizeof(T) == 2 || sizeof(T) == 4 || sizeof(T) == 8);

// Generic write/read for trivially serializable types
template<TriviallySerializable T>
void write_pod(ByteBuffer& buf, T value) {
    if constexpr (sizeof(T) == 1) buf.write_u8(value);
    else if constexpr (sizeof(T) == 2) buf.write_u16(value);
    else if constexpr (sizeof(T) == 4) buf.write_u32(value);
    else if constexpr (sizeof(T) == 8) buf.write_u64(value);
}

template<TriviallySerializable T>
bool read_pod(ByteBuffer& buf, T& out) {
    if constexpr (sizeof(T) == 1) return buf.read_u8(out);
    else if constexpr (sizeof(T) == 2) return buf.read_u16(out);
    else if constexpr (sizeof(T) == 4) return buf.read_u32(out);
    else if constexpr (sizeof(T) == 8) return buf.read_u64(out);
    return false;
}

// Vector serialization
template<typename T>
void write_vector(ByteBuffer& buf, const std::vector<T>& vec) 
    requires TriviallySerializable<T> {
    buf.write_u32(static_cast<u32>(vec.size()));
    if (!vec.empty()) {
        buf.write_bytes(std::span<const u8>(
            reinterpret_cast<const u8*>(vec.data()), 
            vec.size() * sizeof(T)));
    }
}

template<typename T>
bool read_vector(ByteBuffer& buf, std::vector<T>& vec) 
    requires TriviallySerializable<T> {
    u32 size;
    if (!buf.read_u32(size)) return false;
    vec.resize(size);
    if (size > 0) {
        return buf.read_bytes(std::span<u8>(
            reinterpret_cast<u8*>(vec.data()), 
            size * sizeof(T)));
    }
    return true;
}

} // namespace net_mp