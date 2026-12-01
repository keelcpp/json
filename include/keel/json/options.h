#pragma once

#include "keel/core.h"

namespace keel::json {

enum class Kind : u8 {
    Absent = 0u,
    Null,
    Bool,
    Int,
    Uint,
    Double,
    String,
    Array,
    Object
};

inline constexpr u32 kDefaultMaxDepth = 512u;

struct ParseOptions {
    bool allow_comments = false;
    bool allow_trailing_commas = false;
    bool allow_utf8_bom = true;
    bool validate_utf8 = true;
    bool allow_nan_inf = false;
    u32 max_depth = kDefaultMaxDepth;

    [[nodiscard]] static constexpr ParseOptions strict() noexcept {
        ParseOptions opts{};
        opts.allow_comments = false;
        opts.allow_trailing_commas = false;
        opts.allow_utf8_bom = false;
        opts.validate_utf8 = true;
        opts.allow_nan_inf = false;
        return opts;
    }

    [[nodiscard]] static constexpr ParseOptions jsonc() noexcept {
        ParseOptions opts{};
        opts.allow_comments = true;
        opts.allow_trailing_commas = true;
        opts.allow_utf8_bom = true;
        opts.validate_utf8 = true;
        opts.allow_nan_inf = false;
        return opts;
    }
};

struct WriteOptions {
    bool pretty = false;
    u8 indent_spaces = 2u;
    bool escape_solidus = false;
    bool escape_non_ascii = false;
    bool trailing_newline = false;
    bool preserve_float_type = true; // Appends ".0" to whole-number Double values so Kind::Double round-trips strictly
    i32 float_precision = -1;

    [[nodiscard]] static constexpr WriteOptions compact() noexcept { return WriteOptions{}; }

    [[nodiscard]] static constexpr WriteOptions pretty_print(u8 indent = 2u) noexcept {
        WriteOptions opts{};
        opts.pretty = true;
        opts.indent_spaces = indent;
        return opts;
    }
};

} // namespace keel::json
