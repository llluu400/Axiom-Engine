#pragma once

#include "stringra/core/Types.h"

#include <cassert>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace stringra {

// 可预期失败的分类。数值稳定，可用于日志/测试断言。
enum class ErrorCode : std::uint16_t {
    None = 0,
    InvalidArgument,
    NotFound,
    AlreadyExists,
    IoError,
    ParseError,
    Unsupported,
    OutOfMemory,
    GpuError,
    ModuleLoadError,
    Unknown,
};

[[nodiscard]] constexpr std::string_view ToString(ErrorCode code) noexcept {
    switch (code) {
    case ErrorCode::None: return "None";
    case ErrorCode::InvalidArgument: return "InvalidArgument";
    case ErrorCode::NotFound: return "NotFound";
    case ErrorCode::AlreadyExists: return "AlreadyExists";
    case ErrorCode::IoError: return "IoError";
    case ErrorCode::ParseError: return "ParseError";
    case ErrorCode::Unsupported: return "Unsupported";
    case ErrorCode::OutOfMemory: return "OutOfMemory";
    case ErrorCode::GpuError: return "GpuError";
    case ErrorCode::ModuleLoadError: return "ModuleLoadError";
    case ErrorCode::Unknown: return "Unknown";
    }
    return "Unknown";
}

struct Error {
    ErrorCode code = ErrorCode::None;
    std::string message;
    std::string context;

    Error() = default;

    Error(ErrorCode c, std::string msg, std::string ctx = {})
        : code(c), message(std::move(msg)), context(std::move(ctx)) {}

    [[nodiscard]] bool ok() const noexcept { return code == ErrorCode::None; }
};

[[nodiscard]] inline Error MakeError(ErrorCode code, std::string message, std::string context = {}) {
    return Error{code, std::move(message), std::move(context)};
}

namespace detail {

[[noreturn]] inline void ResultViolation() noexcept {
    assert(false && "Result accessed without checking ok()");
    std::abort();
}

inline void EnsureResult(bool condition) noexcept {
    if (!condition) {
        ResultViolation();
    }
}

} // namespace detail

// Result<T>：成功持有 T，失败持有 Error。不抛异常。
template <typename T>
class Result {
public:
    using ValueType = T;

    Result(T value) : storage_(std::in_place_index<0>, std::move(value)) {}
    Result(Error error) : storage_(std::in_place_index<1>, std::move(error)) {}

    Result(const Result&) = default;
    Result(Result&&) noexcept = default;
    Result& operator=(const Result&) = default;
    Result& operator=(Result&&) noexcept = default;
    ~Result() = default;

    [[nodiscard]] bool ok() const noexcept { return storage_.index() == 0; }
    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] T& value() & {
        detail::EnsureResult(ok());
        return std::get<0>(storage_);
    }
    [[nodiscard]] const T& value() const& {
        detail::EnsureResult(ok());
        return std::get<0>(storage_);
    }
    [[nodiscard]] T&& value() && {
        detail::EnsureResult(ok());
        return std::get<0>(std::move(storage_));
    }

    [[nodiscard]] const Error& error() const& {
        detail::EnsureResult(!ok());
        return std::get<1>(storage_);
    }

private:
    std::variant<T, Error> storage_;
};

template <>
class Result<void> {
public:
    Result() noexcept = default;
    Result(Error error) : error_(std::move(error)), ok_(false) {}

    [[nodiscard]] bool ok() const noexcept { return ok_; }
    explicit operator bool() const noexcept { return ok_; }

    [[nodiscard]] const Error& error() const {
        detail::EnsureResult(!ok_);
        return error_;
    }

private:
    Error error_{};
    bool ok_ = true;
};

} // namespace stringra
