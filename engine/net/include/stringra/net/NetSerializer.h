#pragma once

// 轻量二进制序列化（M9）：小端、无分支异常、边界检查。
// 所有协议消息复用这里的 Writer/Reader，避免各处手写字节偏移。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace stringra::net {

class NetWriter {
public:
    void WriteU8(std::uint8_t value) { buffer_.push_back(value); }

    void WriteU16(std::uint16_t value) {
        WriteU8(static_cast<std::uint8_t>(value & 0xFFu));
        WriteU8(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
    }

    void WriteU32(std::uint32_t value) {
        for (int i = 0; i < 4; ++i) {
            WriteU8(static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
        }
    }

    void WriteU64(std::uint64_t value) {
        for (int i = 0; i < 8; ++i) {
            WriteU8(static_cast<std::uint8_t>((value >> (i * 8)) & 0xFFu));
        }
    }

    void WriteF32(float value) {
        std::uint32_t bits = 0;
        static_assert(sizeof(bits) == sizeof(value), "float32 required");
        std::memcpy(&bits, &value, sizeof(bits));
        WriteU32(bits);
    }

    void WriteBytes(const void* data, std::size_t size) {
        if (data == nullptr || size == 0) return;
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        buffer_.insert(buffer_.end(), bytes, bytes + size);
    }

    // 字符串长度上限 65535；超长截断（协议字段均为短名称）。
    void WriteString(std::string_view text) {
        const std::size_t length = text.size() > 0xFFFFu ? 0xFFFFu : text.size();
        WriteU16(static_cast<std::uint16_t>(length));
        WriteBytes(text.data(), length);
    }

    [[nodiscard]] const std::vector<std::uint8_t>& Data() const { return buffer_; }
    [[nodiscard]] std::vector<std::uint8_t> Take() { return std::move(buffer_); }
    [[nodiscard]] std::size_t Size() const { return buffer_.size(); }

private:
    std::vector<std::uint8_t> buffer_;
};

class NetReader {
public:
    NetReader(const void* data, std::size_t size)
        : data_(static_cast<const std::uint8_t*>(data)), size_(size) {}

    [[nodiscard]] bool Ok() const { return ok_; }
    [[nodiscard]] bool AtEnd() const { return offset_ >= size_; }
    [[nodiscard]] std::size_t Remaining() const { return ok_ ? size_ - offset_ : 0; }

    std::uint8_t ReadU8() {
        if (!Ensure(1)) return 0;
        return data_[offset_++];
    }

    std::uint16_t ReadU16() {
        std::uint16_t value = 0;
        value = static_cast<std::uint16_t>(value | ReadU8());
        value = static_cast<std::uint16_t>(value | (static_cast<std::uint16_t>(ReadU8()) << 8));
        return value;
    }

    std::uint32_t ReadU32() {
        std::uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            value |= static_cast<std::uint32_t>(ReadU8()) << (i * 8);
        }
        return value;
    }

    std::uint64_t ReadU64() {
        std::uint64_t value = 0;
        for (int i = 0; i < 8; ++i) {
            value |= static_cast<std::uint64_t>(ReadU8()) << (i * 8);
        }
        return value;
    }

    float ReadF32() {
        const std::uint32_t bits = ReadU32();
        float value = 0.0f;
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    bool ReadBytes(void* out, std::size_t size) {
        if (!Ensure(size)) return false;
        if (out != nullptr && size > 0) {
            std::memcpy(out, data_ + offset_, size);
        }
        offset_ += size;
        return true;
    }

    bool ReadString(std::string& out) {
        const std::uint16_t length = ReadU16();
        if (!ok_) return false;
        if (!Ensure(length)) return false;
        out.assign(reinterpret_cast<const char*>(data_ + offset_), length);
        offset_ += length;
        return true;
    }

private:
    bool Ensure(std::size_t count) {
        if (!ok_) return false;
        if (count > size_ - offset_) {
            ok_ = false;
            return false;
        }
        return true;
    }

    const std::uint8_t* data_ = nullptr;
    std::size_t         size_ = 0;
    std::size_t         offset_ = 0;
    bool                ok_ = true;
};

} // namespace stringra::net
