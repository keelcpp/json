#pragma once

#include "keel/ref.h"
#include "keel/string.h"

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

struct LineColumn {
    u32 line = 1u;
    u32 column = 1u;

    [[nodiscard]] constexpr bool operator==(const LineColumn&) const noexcept = default;
};

[[nodiscard]] StringRef error_message(JsonErrorCode code) noexcept;
[[nodiscard]] LineColumn compute_line_column(StringRef input, usize byte_offset) noexcept;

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

    // Formats a human-readable diagnostic (e.g. "line 4, column 15: invalid literal") with zero heap allocation.
    [[nodiscard]] FixedString<128u> format() const noexcept;

    [[nodiscard]] constexpr bool operator==(const JsonError& other) const noexcept = default;
};

[[nodiscard]] inline JsonError make_error_at(JsonErrorCode code, StringRef input, usize byte_offset) noexcept {
    const LineColumn lc = compute_line_column(input, byte_offset);
    return JsonError(code, byte_offset, lc.line, lc.column, 0);
}

} // namespace keel::json
