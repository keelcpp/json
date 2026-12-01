#pragma once

#include "keel/ref.h"

namespace keel::json {

enum class JsonErrorCode : u16 {
    Ok = 0u,
    UnexpectedEof,
    UnexpectedToken,
    InvalidLiteral,
    InvalidNumber,
    NumberOverflow,
    InvalidStringEscape,
    InvalidUnicodeEscape,
    LoneSurrogate,
    UnescapedControlChar,
    InvalidUtf8,
    MissingColon,
    MissingCommaOrClose,
    TrailingComma,
    CommentsDisallowed,
    TrailingContent,
    MaxDepthExceeded,
    InvalidPointer,
    IoError
};

[[nodiscard]] StringRef error_message(JsonErrorCode code) noexcept;

struct [[nodiscard]] JsonError {
    JsonErrorCode code = JsonErrorCode::Ok;
    usize offset = 0u;
    u32 line = 1u;
    u32 column = 1u;
    i32 os_error = 0;

    constexpr JsonError() noexcept = default;
    constexpr JsonError(JsonErrorCode c, usize off = 0u, u32 ln = 1u, u32 col = 1u, i32 os = 0) noexcept
        : code(c), offset(off), line(ln), column(col), os_error(os) {}

    [[nodiscard]] static constexpr JsonError ok() noexcept { return JsonError{}; }

    [[nodiscard]] constexpr bool is_ok() const noexcept { return code == JsonErrorCode::Ok; }
    [[nodiscard]] constexpr bool is_err() const noexcept { return code != JsonErrorCode::Ok; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return is_ok(); }

    [[nodiscard]] StringRef message() const noexcept { return error_message(code); }

    [[nodiscard]] constexpr bool operator==(const JsonError& other) const noexcept = default;
};

} // namespace keel::json
