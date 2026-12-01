#include "keel/json/error.h"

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

} // namespace keel::json
