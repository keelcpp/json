#include "keel/json/error.h"

#include "keel/format.h"

namespace keel::json {

StringRef error_message(JsonErrorCode code) noexcept {
    switch (code) {
        case JsonErrorCode::Ok:
            return "ok";
        case JsonErrorCode::UnexpectedEof:
            return "unexpected end of JSON input";
        case JsonErrorCode::UnexpectedToken:
            return "unexpected token";
        case JsonErrorCode::InvalidLiteral:
            return "invalid literal";
        case JsonErrorCode::InvalidNumber:
            return "invalid number";
        case JsonErrorCode::NumberOverflow:
            return "number out of representable range";
        case JsonErrorCode::InvalidStringEscape:
            return "invalid string escape sequence";
        case JsonErrorCode::InvalidUnicodeEscape:
            return "invalid \\uXXXX unicode escape sequence";
        case JsonErrorCode::LoneSurrogate:
            return "unpaired UTF-16 surrogate in string escape";
        case JsonErrorCode::UnescapedControlChar:
            return "unescaped control character in string";
        case JsonErrorCode::InvalidUtf8:
            return "invalid UTF-8 byte sequence";
        case JsonErrorCode::MissingColon:
            return "expected ':' after object member key";
        case JsonErrorCode::MissingCommaOrClose:
            return "expected ',' or closing bracket/brace";
        case JsonErrorCode::TrailingComma:
            return "trailing comma is not allowed in strict JSON";
        case JsonErrorCode::CommentsDisallowed:
            return "comments are not allowed in strict JSON";
        case JsonErrorCode::TrailingContent:
            return "unexpected trailing characters after root JSON value";
        case JsonErrorCode::MaxDepthExceeded:
            return "maximum JSON nesting depth exceeded";
        case JsonErrorCode::InvalidPointer:
            return "invalid RFC 6901 JSON Pointer";
        case JsonErrorCode::IoError:
            return "file I/O error";
    }
    return "unknown JSON error";
}

LineColumn compute_line_column(StringRef input, usize byte_offset) noexcept {
    const usize limit = min(byte_offset, input.size());
    u32 line = 1u;
    usize line_start = 0u;
    usize i = 0u;
    while (i < limit) {
        const char c = input[i];
        if (c == '\r') {
            ++line;
            if (i + 1u < limit && input[i + 1u] == '\n') {
                i += 2u;
            } else {
                ++i;
            }
            line_start = i;
        } else if (c == '\n') {
            ++line;
            ++i;
            line_start = i;
        } else {
            ++i;
        }
    }
    const usize col_bytes = limit - line_start + 1u;
    const u32 col = col_bytes > as<usize>(Limits<u32>::kMax) ? Limits<u32>::kMax : as<u32>(col_bytes);
    return LineColumn{line, col};
}

FixedString<128u> JsonError::format() const noexcept {
    if (is_ok()) {
        return format_fixed<128u>("ok");
    }
    if (code == JsonErrorCode::IoError) {
        return format_fixed<128u>("{}: os_error={}", message(), os_error);
    }
    return format_fixed<128u>("line {}, column {}: {}", line, column, message());
}

} // namespace keel::json
