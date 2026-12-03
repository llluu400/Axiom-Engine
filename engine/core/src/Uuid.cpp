#include "stringra/core/Uuid.h"

#include <charconv>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>

namespace {

std::mt19937_64& IdEngine() {
    static thread_local std::mt19937_64 engine = [] {
        std::random_device device;
        std::seed_seq seed{
            static_cast<std::uint64_t>(device()),
            static_cast<std::uint64_t>(device()),
            static_cast<std::uint64_t>(
                std::chrono::high_resolution_clock::now().time_since_epoch().count()),
        };
        return std::mt19937_64(seed);
    }();
    return engine;
}

bool IsHexDigit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

} // namespace

namespace stringra {

EntityId GenerateEntityId() {
    EntityId id = 0;
    while (id == kInvalidEntityId) {
        id = IdEngine()();
    }
    return id;
}

std::string ToHexId(std::uint64_t id) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "0x%016llx",
                  static_cast<unsigned long long>(id));
    return std::string(buffer);
}

Result<std::uint64_t> ParseHexId(std::string_view text) {
    if (text.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "empty id string");
    }

    std::string_view digits = text;
    if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
        digits.remove_prefix(2);
    }

    if (digits.empty() || digits.size() > 16) {
        return MakeError(ErrorCode::ParseError,
                         "id must contain 1..16 hexadecimal digits",
                         std::string(text));
    }

    for (char c : digits) {
        if (!IsHexDigit(c)) {
            return MakeError(ErrorCode::ParseError, "id contains non-hexadecimal character",
                             std::string(text));
        }
    }

    std::uint64_t value = 0;
    const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
    if (result.ec != std::errc{} || result.ptr != digits.data() + digits.size()) {
        return MakeError(ErrorCode::ParseError, "failed to parse id", std::string(text));
    }

    return value;
}

} // namespace stringra
