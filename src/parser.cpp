#include "keel/json/document.h"

#include "keel/fs.h"
#include "keel/hash.h"
#include "keel/number.h"
#include "keel/small_array.h"
#include "keel/string.h"
#include "keel/utf8.h"

namespace keel::json {

namespace {

inline constexpr usize kObjectIndexThreshold = 16u;

[[nodiscard]] constexpr u32 clamp_offset_u32(usize off) noexcept {
    return off > as<usize>(Limits<u32>::kMax) ? Limits<u32>::kMax : as<u32>(off);
}

[[nodiscard]] constexpr u64 hash_json_key(StringRef key) noexcept {
    return hash_u64(fnv1a64_chars(key.data(), key.size()));
}

[[nodiscard]] constexpr i32 hex_digit_value(char c) noexcept {
    if (c >= '0' && c <= '9') return as<i32>(c - '0');
    if (c >= 'a' && c <= 'f') return as<i32>(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return as<i32>(c - 'A') + 10;
    return -1;
}

[[nodiscard]] constexpr bool is_json_ws(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

const detail::IndexedObject* build_object_index(Arena& arena, ArrayRef<detail::MemberNode> members) {
    usize bucket_count = 32u;
    while (bucket_count < members.size() * 2u) {
        bucket_count <<= 1u;
    }
    const usize mask = bucket_count - 1u;
    MutArrayRef<u32> buckets = arena.alloc_slice<u32>(bucket_count);
    for (usize i = 0u; i < bucket_count; ++i) {
        buckets[i] = detail::kEmptyHashBucket;
    }

    usize unique_count = 0u;
    for (usize i = 0u; i < members.size(); ++i) {
        const StringRef k = members[i].key;
        usize slot = as<usize>(hash_json_key(k)) & mask;
        for (;;) {
            const u32 existing = buckets[slot];
            if (existing == detail::kEmptyHashBucket) {
                buckets[slot] = as<u32>(i);
                ++unique_count;
                break;
            }
            if (members[existing].key == k) {
                buckets[slot] = as<u32>(i); // last-wins overwrite
                break;
            }
            slot = (slot + 1u) & mask;
        }
    }

    detail::IndexedObject* idx = arena.create<detail::IndexedObject>();
    idx->members = members.data();
    idx->buckets = buckets.data();
    idx->bucket_mask = mask;
    idx->unique_count = unique_count;
    return idx;
}

class Parser {
public:
    Parser(Arena& arena, StringRef src, const ParseOptions& opts, Allocator* scratch_alloc) noexcept
        : m_arena(arena),
          m_src(src),
          m_opts(opts),
          m_str_buf(scratch_alloc),
          m_elem_stack(scratch_alloc),
          m_member_stack(scratch_alloc) {}

    [[nodiscard]] Result<detail::Node, JsonError> run() {
        if (m_src.size() >= 3u && as<u8>(m_src[0]) == 0xEFu && as<u8>(m_src[1]) == 0xBBu &&
            as<u8>(m_src[2]) == 0xBFu) {
            if (!m_opts.allow_utf8_bom) {
                return fail(JsonErrorCode::UnexpectedToken, 0u);
            }
            m_pos = 3u;
        }

        if (!skip_ws_and_comments()) {
            return m_err;
        }
        if (m_pos >= m_src.size()) {
            return fail(JsonErrorCode::UnexpectedEof, m_pos);
        }

        detail::Node root{};
        if (!parse_any(root)) {
            return m_err;
        }

        if (!skip_ws_and_comments()) {
            return m_err;
        }
        if (m_pos < m_src.size()) {
            return fail(JsonErrorCode::TrailingContent, m_pos);
        }

        return root;
    }

private:
    [[nodiscard]] JsonError fail(JsonErrorCode code, usize err_offset) noexcept {
        m_err = make_error_at(code, m_src, err_offset);
        return m_err;
    }

    [[nodiscard]] bool set_fail(JsonErrorCode code, usize err_offset) noexcept {
        keel::discard(fail(code, err_offset));
        return false;
    }

    [[nodiscard]] bool skip_ws_and_comments() noexcept {
        const usize n = m_src.size();
        const char* data = m_src.data();
        while (m_pos < n) {
            const char c = data[m_pos];
            if (is_json_ws(c)) {
                ++m_pos;
                continue;
            }
            if (c == '/') {
                if (!m_opts.allow_comments) {
                    return set_fail(JsonErrorCode::CommentsDisallowed, m_pos);
                }
                if (m_pos + 1u >= n) {
                    return set_fail(JsonErrorCode::UnexpectedToken, m_pos);
                }
                const char next = data[m_pos + 1u];
                if (next == '/') {
                    m_pos += 2u;
                    const usize line_start = m_pos;
                    while (m_pos < n && data[m_pos] != '\n' && data[m_pos] != '\r') {
                        ++m_pos;
                    }
                    if (m_opts.validate_utf8 && !utf8_validate(m_src.substr(line_start, m_pos - line_start))) {
                        return set_fail(JsonErrorCode::InvalidUtf8, line_start);
                    }
                    continue;
                }
                if (next == '*') {
                    const usize comment_start = m_pos;
                    const usize body_start = m_pos + 2u;
                    m_pos += 2u;
                    bool closed = false;
                    while (m_pos + 1u < n) {
                        if (data[m_pos] == '*' && data[m_pos + 1u] == '/') {
                            if (m_opts.validate_utf8 && !utf8_validate(m_src.substr(body_start, m_pos - body_start))) {
                                return set_fail(JsonErrorCode::InvalidUtf8, body_start);
                            }
                            m_pos += 2u;
                            closed = true;
                            break;
                        }
                        ++m_pos;
                    }
                    if (!closed) {
                        return set_fail(JsonErrorCode::UnexpectedEof, comment_start);
                    }
                    continue;
                }
                return set_fail(JsonErrorCode::UnexpectedToken, m_pos);
            }
            break;
        }
        return true;
    }

    [[nodiscard]] bool parse_any(detail::Node& out) {
        if (m_pos >= m_src.size()) {
            return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
        }
        const usize token_offset = m_pos;
        out.flags = 0u;
        out.reserved = 0u;
        out.offset = clamp_offset_u32(token_offset);

        const char c = m_src[m_pos];
        switch (c) {
            case 'n':
                return parse_null(out);
            case 't':
                return parse_true(out);
            case 'f':
                return parse_false(out);
            case '"': {
                StringRef s{};
                if (!parse_string(s)) return false;
                out.kind = Kind::String;
                out.count = s.size();
                out.payload.str = s.data();
                return true;
            }
            case '[':
                return parse_array(out);
            case '{':
                return parse_object(out);
            case '-':
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                return parse_number(out);
            case 'N':
            case 'I':
                if (m_opts.allow_nan_inf) {
                    return parse_nan_or_inf(out, false);
                }
                return set_fail(JsonErrorCode::InvalidLiteral, m_pos);
            default:
                return set_fail(JsonErrorCode::UnexpectedToken, m_pos);
        }
    }

    [[nodiscard]] bool parse_null(detail::Node& out) noexcept {
        if (m_src.substr(m_pos, 4u) != "null") {
            if (m_pos + 4u > m_src.size() && StringRef("null").starts_with(m_src.substr(m_pos))) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_src.size());
            }
            return set_fail(JsonErrorCode::InvalidLiteral, m_pos);
        }
        m_pos += 4u;
        out.kind = Kind::Null;
        out.count = 0u;
        out.payload.u = 0u;
        return true;
    }

    [[nodiscard]] bool parse_true(detail::Node& out) noexcept {
        if (m_src.substr(m_pos, 4u) != "true") {
            if (m_pos + 4u > m_src.size() && StringRef("true").starts_with(m_src.substr(m_pos))) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_src.size());
            }
            return set_fail(JsonErrorCode::InvalidLiteral, m_pos);
        }
        m_pos += 4u;
        out.kind = Kind::Bool;
        out.count = 0u;
        out.payload.b = true;
        return true;
    }

    [[nodiscard]] bool parse_false(detail::Node& out) noexcept {
        if (m_src.substr(m_pos, 5u) != "false") {
            if (m_pos + 5u > m_src.size() && StringRef("false").starts_with(m_src.substr(m_pos))) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_src.size());
            }
            return set_fail(JsonErrorCode::InvalidLiteral, m_pos);
        }
        m_pos += 5u;
        out.kind = Kind::Bool;
        out.count = 0u;
        out.payload.b = false;
        return true;
    }

    [[nodiscard]] bool parse_nan_or_inf(detail::Node& out, bool negative) noexcept {
        if (!negative && m_src.substr(m_pos, 3u) == "NaN") {
            m_pos += 3u;
            out.kind = Kind::Double;
            out.count = 0u;
            out.payload.d = kNaN;
            return true;
        }
        if (m_src.substr(m_pos, 8u) == "Infinity") {
            m_pos += 8u;
            out.kind = Kind::Double;
            out.count = 0u;
            out.payload.d = negative ? -kInf : kInf;
            return true;
        }
        return set_fail(JsonErrorCode::InvalidLiteral, negative ? (m_pos - 1u) : m_pos);
    }

    [[nodiscard]] bool parse_hex4(u32& out_val) noexcept {
        if (m_pos + 4u > m_src.size()) {
            return set_fail(JsonErrorCode::UnexpectedEof, m_src.size());
        }
        u32 acc = 0u;
        for (usize k = 0u; k < 4u; ++k) {
            const i32 d = hex_digit_value(m_src[m_pos + k]);
            if (d < 0) {
                return set_fail(JsonErrorCode::InvalidUnicodeEscape, m_pos + k);
            }
            acc = (acc << 4u) | as<u32>(d);
        }
        m_pos += 4u;
        out_val = acc;
        return true;
    }

    [[nodiscard]] bool parse_string(StringRef& out_str) {
        const usize quote_open = m_pos;
        ++m_pos; // skip opening '"'
        const usize n = m_src.size();
        const char* data = m_src.data();

        // Fast scan for unescaped strings
        usize scan = m_pos;
        bool has_non_ascii = false;
        while (scan < n) {
            const u8 b = as<u8>(data[scan]);
            if (b == as<u8>('"')) {
                const StringRef raw(data + m_pos, scan - m_pos);
                if (has_non_ascii && m_opts.validate_utf8 && !utf8_validate(raw)) {
                    return set_fail(JsonErrorCode::InvalidUtf8, m_pos);
                }
                m_pos = scan + 1u;
                out_str = m_arena.alloc_string(raw);
                return true;
            }
            if (b == as<u8>('\\')) {
                break;
            }
            if (b < 0x20u) {
                return set_fail(JsonErrorCode::UnescapedControlChar, scan);
            }
            if (b >= 0x80u) {
                has_non_ascii = true;
            }
            ++scan;
        }

        if (scan >= n) {
            return set_fail(JsonErrorCode::UnexpectedEof, quote_open);
        }

        // Slow path: string contains escape sequences (stack-first SmallString<256>)
        m_str_buf.clear();
        if (scan > m_pos) {
            const StringRef prefix(data + m_pos, scan - m_pos);
            if (has_non_ascii && m_opts.validate_utf8 && !utf8_validate(prefix)) {
                return set_fail(JsonErrorCode::InvalidUtf8, m_pos);
            }
            m_str_buf.append(prefix);
        }
        m_pos = scan;

        while (m_pos < n) {
            const u8 b = as<u8>(data[m_pos]);
            if (b == as<u8>('"')) {
                ++m_pos;
                out_str = m_arena.alloc_string(m_str_buf.as_ref());
                return true;
            }
            if (b < 0x20u) {
                return set_fail(JsonErrorCode::UnescapedControlChar, m_pos);
            }
            if (b != as<u8>('\\')) {
                const usize run_start = m_pos;
                bool run_non_ascii = false;
                while (m_pos < n) {
                    const u8 rb = as<u8>(data[m_pos]);
                    if (rb == as<u8>('"') || rb == as<u8>('\\') || rb < 0x20u) {
                        break;
                    }
                    if (rb >= 0x80u) {
                        run_non_ascii = true;
                    }
                    ++m_pos;
                }
                const StringRef run(data + run_start, m_pos - run_start);
                if (run_non_ascii && m_opts.validate_utf8 && !utf8_validate(run)) {
                    return set_fail(JsonErrorCode::InvalidUtf8, run_start);
                }
                m_str_buf.append(run);
                continue;
            }

            const usize esc_pos = m_pos;
            ++m_pos;
            if (m_pos >= n) {
                return set_fail(JsonErrorCode::UnexpectedEof, esc_pos);
            }
            const char esc = data[m_pos++];
            switch (esc) {
                case '"':
                    m_str_buf.push_back('"');
                    break;
                case '\\':
                    m_str_buf.push_back('\\');
                    break;
                case '/':
                    m_str_buf.push_back('/');
                    break;
                case 'b':
                    m_str_buf.push_back('\b');
                    break;
                case 'f':
                    m_str_buf.push_back('\f');
                    break;
                case 'n':
                    m_str_buf.push_back('\n');
                    break;
                case 'r':
                    m_str_buf.push_back('\r');
                    break;
                case 't':
                    m_str_buf.push_back('\t');
                    break;
                case 'u': {
                    u32 cp = 0u;
                    if (!parse_hex4(cp)) return false;
                    if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                        return set_fail(JsonErrorCode::LoneSurrogate, esc_pos);
                    }
                    if (cp >= 0xD800u && cp <= 0xDBFFu) {
                        if (m_pos + 2u > n || data[m_pos] != '\\' || data[m_pos + 1u] != 'u') {
                            return set_fail(JsonErrorCode::LoneSurrogate, esc_pos);
                        }
                        const usize lo_esc_pos = m_pos;
                        m_pos += 2u;
                        u32 lo = 0u;
                        if (!parse_hex4(lo)) return false;
                        if (lo < 0xDC00u || lo > 0xDFFFu) {
                            return set_fail(JsonErrorCode::LoneSurrogate, lo_esc_pos);
                        }
                        cp = 0x10000u + ((cp - 0xD800u) << 10u) + (lo - 0xDC00u);
                    }
                    if (cp == 0u) {
                        m_str_buf.push_back('\0');
                    } else {
                        char utf8_tmp[4]{};
                        const usize encoded_len = utf8_encode(cp, MutStringRef(utf8_tmp, 4u));
                        m_str_buf.append(StringRef(utf8_tmp, encoded_len));
                    }
                    break;
                }
                default:
                    return set_fail(JsonErrorCode::InvalidStringEscape, esc_pos);
            }
        }

        return set_fail(JsonErrorCode::UnexpectedEof, quote_open);
    }

    [[nodiscard]] bool parse_number(detail::Node& out) noexcept {
        const usize start = m_pos;
        const usize n = m_src.size();
        const char* data = m_src.data();

        bool negative = false;
        if (data[m_pos] == '-') {
            negative = true;
            ++m_pos;
            if (m_pos >= n) {
                return set_fail(JsonErrorCode::InvalidNumber, start);
            }
            if (m_opts.allow_nan_inf && data[m_pos] == 'I') {
                return parse_nan_or_inf(out, true);
            }
        }

        if (!is_ascii_digit(data[m_pos])) {
            return set_fail(JsonErrorCode::InvalidNumber, m_pos);
        }

        if (data[m_pos] == '0') {
            ++m_pos;
            if (m_pos < n && is_ascii_digit(data[m_pos])) {
                return set_fail(JsonErrorCode::InvalidNumber, m_pos);
            }
        } else {
            while (m_pos < n && is_ascii_digit(data[m_pos])) {
                ++m_pos;
            }
        }

        bool is_float = false;
        if (m_pos < n && data[m_pos] == '.') {
            is_float = true;
            ++m_pos;
            if (m_pos >= n || !is_ascii_digit(data[m_pos])) {
                return set_fail(JsonErrorCode::InvalidNumber, m_pos < n ? m_pos : start);
            }
            while (m_pos < n && is_ascii_digit(data[m_pos])) {
                ++m_pos;
            }
        }

        if (m_pos < n && (data[m_pos] == 'e' || data[m_pos] == 'E')) {
            is_float = true;
            ++m_pos;
            if (m_pos < n && (data[m_pos] == '+' || data[m_pos] == '-')) {
                ++m_pos;
            }
            if (m_pos >= n || !is_ascii_digit(data[m_pos])) {
                return set_fail(JsonErrorCode::InvalidNumber, m_pos < n ? m_pos : start);
            }
            while (m_pos < n && is_ascii_digit(data[m_pos])) {
                ++m_pos;
            }
        }

        const StringRef tok(data + start, m_pos - start);
        out.count = 0u;

        if (!is_float) {
            if (negative) {
                const auto ires = parse_i64(tok);
                if (ires.is_ok()) {
                    out.kind = Kind::Int;
                    out.payload.i = ires.value();
                    return true;
                }
            } else {
                const auto ires = parse_i64(tok);
                if (ires.is_ok()) {
                    out.kind = Kind::Int;
                    out.payload.i = ires.value();
                    return true;
                }
                const auto ures = parse_u64(tok);
                if (ures.is_ok()) {
                    out.kind = Kind::Uint;
                    out.payload.u = ures.value();
                    return true;
                }
            }
        }

        const auto fres = parse_f64(tok);
        if (!fres.is_ok()) {
            if (fres.error().code == ErrorCode::Overflow) {
                return set_fail(JsonErrorCode::NumberOverflow, start);
            }
            return set_fail(JsonErrorCode::InvalidNumber, start);
        }
        const f64 dval = fres.value();
        if (!is_finite(dval)) {
            return set_fail(JsonErrorCode::NumberOverflow, start);
        }
        out.kind = Kind::Double;
        out.payload.d = dval;
        return true;
    }

    [[nodiscard]] bool parse_array(detail::Node& out) {
        if (m_depth >= m_opts.max_depth) {
            return set_fail(JsonErrorCode::MaxDepthExceeded, m_pos);
        }
        ++m_depth;
        ++m_pos; // skip '['

        if (!skip_ws_and_comments()) return false;
        if (m_pos >= m_src.size()) {
            return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
        }
        if (m_src[m_pos] == ']') {
            ++m_pos;
            --m_depth;
            out.kind = Kind::Array;
            out.count = 0u;
            out.payload.elems = nullptr;
            return true;
        }

        const usize stack_base = m_elem_stack.size();
        for (;;) {
            detail::Node elem{};
            if (!parse_any(elem)) return false;
            m_elem_stack.push_back(elem);

            if (!skip_ws_and_comments()) return false;
            if (m_pos >= m_src.size()) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
            }
            const char sep = m_src[m_pos];
            if (sep == ']') {
                ++m_pos;
                break;
            }
            if (sep != ',') {
                return set_fail(JsonErrorCode::MissingCommaOrClose, m_pos);
            }
            const usize comma_pos = m_pos;
            ++m_pos;
            if (!skip_ws_and_comments()) return false;
            if (m_pos >= m_src.size()) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
            }
            if (m_src[m_pos] == ']') {
                if (!m_opts.allow_trailing_commas) {
                    return set_fail(JsonErrorCode::TrailingComma, comma_pos);
                }
                ++m_pos;
                break;
            }
        }

        const usize count = m_elem_stack.size() - stack_base;
        const ArrayRef<detail::Node> staged = m_elem_stack.slice(stack_base, count);
        const MutArrayRef<detail::Node> copied = m_arena.copy_slice(staged);
        m_elem_stack.resize(stack_base);
        --m_depth;

        out.kind = Kind::Array;
        out.count = count;
        out.payload.elems = copied.data();
        return true;
    }

    [[nodiscard]] bool parse_object(detail::Node& out) {
        if (m_depth >= m_opts.max_depth) {
            return set_fail(JsonErrorCode::MaxDepthExceeded, m_pos);
        }
        ++m_depth;
        ++m_pos; // skip '{'

        if (!skip_ws_and_comments()) return false;
        if (m_pos >= m_src.size()) {
            return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
        }
        if (m_src[m_pos] == '}') {
            ++m_pos;
            --m_depth;
            out.kind = Kind::Object;
            out.count = 0u;
            out.payload.members = nullptr;
            return true;
        }

        const usize stack_base = m_member_stack.size();
        for (;;) {
            if (m_src[m_pos] != '"') {
                return set_fail(JsonErrorCode::UnexpectedToken, m_pos);
            }
            StringRef key{};
            if (!parse_string(key)) return false;

            if (!skip_ws_and_comments()) return false;
            if (m_pos >= m_src.size()) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
            }
            if (m_src[m_pos] != ':') {
                return set_fail(JsonErrorCode::MissingColon, m_pos);
            }
            ++m_pos;

            if (!skip_ws_and_comments()) return false;
            if (m_pos >= m_src.size()) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
            }

            detail::Node val{};
            if (!parse_any(val)) return false;
            m_member_stack.push_back(detail::MemberNode{key, val});

            if (!skip_ws_and_comments()) return false;
            if (m_pos >= m_src.size()) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
            }
            const char sep = m_src[m_pos];
            if (sep == '}') {
                ++m_pos;
                break;
            }
            if (sep != ',') {
                return set_fail(JsonErrorCode::MissingCommaOrClose, m_pos);
            }
            const usize comma_pos = m_pos;
            ++m_pos;
            if (!skip_ws_and_comments()) return false;
            if (m_pos >= m_src.size()) {
                return set_fail(JsonErrorCode::UnexpectedEof, m_pos);
            }
            if (m_src[m_pos] == '}') {
                if (!m_opts.allow_trailing_commas) {
                    return set_fail(JsonErrorCode::TrailingComma, comma_pos);
                }
                ++m_pos;
                break;
            }
        }

        const usize count = m_member_stack.size() - stack_base;
        const ArrayRef<detail::MemberNode> staged = m_member_stack.slice(stack_base, count);
        const MutArrayRef<detail::MemberNode> copied = m_arena.copy_slice(staged);
        m_member_stack.resize(stack_base);
        --m_depth;

        out.kind = Kind::Object;
        out.count = count;
        if (count >= kObjectIndexThreshold && count < as<usize>(detail::kEmptyHashBucket)) {
            out.flags = detail::kNodeFlagIndexedObject;
            out.payload.indexed_obj = build_object_index(m_arena, copied);
        } else {
            out.flags = 0u;
            out.payload.members = copied.data();
        }
        return true;
    }

    Arena& m_arena;
    StringRef m_src;
    ParseOptions m_opts;
    usize m_pos = 0u;
    u32 m_depth = 0u;
    JsonError m_err{};
    SmallString<256u> m_str_buf;
    SmallArray<detail::Node, 64u> m_elem_stack;
    SmallArray<detail::MemberNode, 64u> m_member_stack;
};

[[nodiscard]] bool numbers_equal_view(const detail::Node& a, const detail::Node& b) noexcept {
    if (a.kind == Kind::Int && b.kind == Kind::Int) return a.payload.i == b.payload.i;
    if (a.kind == Kind::Uint && b.kind == Kind::Uint) return a.payload.u == b.payload.u;
    if (a.kind == Kind::Int && b.kind == Kind::Uint) {
        return a.payload.i >= 0 && as<u64>(a.payload.i) == b.payload.u;
    }
    if (a.kind == Kind::Uint && b.kind == Kind::Int) {
        return b.payload.i >= 0 && a.payload.u == as<u64>(b.payload.i);
    }
    const f64 da = (a.kind == Kind::Double) ? a.payload.d
                                            : ((a.kind == Kind::Int) ? as<f64>(a.payload.i) : as<f64>(a.payload.u));
    const f64 db = (b.kind == Kind::Double) ? b.payload.d
                                            : ((b.kind == Kind::Int) ? as<f64>(b.payload.i) : as<f64>(b.payload.u));
    return da == db;
}

[[nodiscard]] usize effective_unique_count(const ObjectView& obj) noexcept {
    if (const detail::IndexedObject* idx = obj.raw_index()) {
        return idx->unique_count;
    }
    usize count = 0u;
    for (usize i = 0u; i < obj.size(); ++i) {
        const MemberView m = obj.at(i);
        if (obj.find(m.key).raw_node() == m.value.raw_node()) {
            ++count;
        }
    }
    return count;
}

} // namespace

ValueView ObjectView::find(StringRef key) const noexcept {
    if (m_index != nullptr) {
        const usize mask = m_index->bucket_mask;
        usize slot = as<usize>(hash_json_key(key)) & mask;
        for (;;) {
            const u32 idx = m_index->buckets[slot];
            if (idx == detail::kEmptyHashBucket) {
                return ValueView{};
            }
            const detail::MemberNode& m = m_members[idx];
            if (m.key == key) {
                return ValueView(&m.value);
            }
            slot = (slot + 1u) & mask;
        }
    }
    for (usize i = m_count; i > 0u; --i) {
        const detail::MemberNode& m = m_members[i - 1u];
        if (m.key == key) {
            return ValueView(&m.value);
        }
    }
    return ValueView{};
}

ValueView ValueView::operator[](StringRef key) const noexcept {
    if (const Optional<ObjectView> ov = as_object(); ov.has_value()) {
        return ov->find(key);
    }
    return ValueView{};
}

bool ValueView::contains(StringRef key) const noexcept { return (*this)[key].exists(); }

Result<ValueView, JsonError> ValueView::at_pointer(StringRef json_pointer) const noexcept {
    if (!exists()) return ValueView{};
    if (json_pointer.empty()) return *this;
    if (json_pointer[0] != '/') {
        return JsonError(JsonErrorCode::InvalidPointer, 0u, 1u, 1u, 0);
    }

    ValueView cur = *this;
    usize pos = 1u;
    SmallString<128u> unescaped;

    while (pos <= json_pointer.size()) {
        usize slash = json_pointer.find('/', pos);
        if (slash == StringRef::npos) {
            slash = json_pointer.size();
        }
        const StringRef raw_tok = json_pointer.substr(pos, slash - pos);

        StringRef tok = raw_tok;
        if (raw_tok.contains('~')) {
            unescaped.clear();
            unescaped.reserve(raw_tok.size());
            for (usize i = 0u; i < raw_tok.size(); ++i) {
                if (raw_tok[i] == '~') {
                    if (i + 1u >= raw_tok.size()) {
                        return JsonError(JsonErrorCode::InvalidPointer, pos + i, 1u, as<u32>(pos + i + 1u), 0);
                    }
                    const char code = raw_tok[i + 1u];
                    if (code == '0') {
                        unescaped.push_back('~');
                    } else if (code == '1') {
                        unescaped.push_back('/');
                    } else {
                        return JsonError(JsonErrorCode::InvalidPointer, pos + i, 1u, as<u32>(pos + i + 1u), 0);
                    }
                    ++i;
                } else {
                    unescaped.push_back(raw_tok[i]);
                }
            }
            tok = unescaped.as_ref();
        }

        if (cur.is_object()) {
            cur = cur[tok];
        } else if (cur.is_array()) {
            if (tok.empty() || tok == "-") {
                cur = ValueView{};
            } else if (tok.size() > 1u && tok[0] == '0') {
                return JsonError(JsonErrorCode::InvalidPointer, pos, 1u, as<u32>(pos + 1u), 0);
            } else {
                bool all_digits = true;
                for (usize i = 0u; i < tok.size(); ++i) {
                    if (!is_ascii_digit(tok[i])) {
                        all_digits = false;
                        break;
                    }
                }
                if (!all_digits) {
                    return JsonError(JsonErrorCode::InvalidPointer, pos, 1u, as<u32>(pos + 1u), 0);
                }
                const auto idx_res = parse_u64(tok);
                if (!idx_res.is_ok() || idx_res.value() > as<u64>(Limits<usize>::kMax)) {
                    cur = ValueView{};
                } else {
                    cur = cur[as<usize>(idx_res.value())];
                }
            }
        } else {
            cur = ValueView{};
        }

        if (!cur.exists()) {
            return ValueView{};
        }
        if (slash == json_pointer.size()) {
            break;
        }
        pos = slash + 1u;
    }

    return cur;
}

ValueView ValueView::pointer(StringRef json_pointer) const noexcept {
    const auto res = at_pointer(json_pointer);
    return res.is_ok() ? res.value() : ValueView{};
}

bool operator==(ValueView lhs, ValueView rhs) noexcept {
    if (lhs.raw_node() == rhs.raw_node()) return true;
    if (!lhs.exists() || !rhs.exists()) return false;

    if (lhs.is_number() && rhs.is_number()) {
        return numbers_equal_view(*lhs.raw_node(), *rhs.raw_node());
    }
    if (lhs.kind() != rhs.kind()) return false;

    switch (lhs.kind()) {
        case Kind::Absent:
        case Kind::Null:
            return true;
        case Kind::Bool:
            return lhs.raw_node()->payload.b == rhs.raw_node()->payload.b;
        case Kind::String:
            return lhs.str_or() == rhs.str_or();
        case Kind::Array: {
            if (lhs.size() != rhs.size()) return false;
            for (usize i = 0u; i < lhs.size(); ++i) {
                if (lhs[i] != rhs[i]) return false;
            }
            return true;
        }
        case Kind::Object: {
            const ObjectView lo = lhs.object_or_empty();
            const ObjectView ro = rhs.object_or_empty();
            const usize lhs_unique = effective_unique_count(lo);
            const usize rhs_unique = effective_unique_count(ro);
            if (lhs_unique != rhs_unique) return false;

            for (usize i = 0u; i < lo.size(); ++i) {
                const MemberView m = lo.at(i);
                const ValueView effective = lo.find(m.key);
                if (effective.raw_node() != m.value.raw_node()) continue;
                const ValueView rv = ro.find(m.key);
                if (!rv.exists() || effective != rv) return false;
            }
            return true;
        }
        case Kind::Int:
        case Kind::Uint:
        case Kind::Double:
            return numbers_equal_view(*lhs.raw_node(), *rhs.raw_node());
    }
    return false;
}

Result<Document, JsonError> parse(StringRef input, ParseOptions options, Allocator* upstream) {
    const usize min_reserve = 64u * 1024u;
    const usize scaled = input.size() < (Limits<usize>::kMax / 8u) ? (input.size() * 8u) : Arena::kDefaultReserveSize;
    const usize reserve_bytes = clamp(scaled, min_reserve, Arena::kDefaultReserveSize);

    Arena arena(reserve_bytes, upstream);
    Parser parser(arena, input, options, upstream);
    auto root_res = parser.run();
    if (!root_res.is_ok()) {
        return root_res.error();
    }
    return Document(keel::move(arena), root_res.value());
}

Result<ValueView, JsonError> parse_into(Arena& arena, StringRef input, ParseOptions options) {
    const usize saved_offset = arena.used();
    Parser parser(arena, input, options, nullptr);
    auto root_res = parser.run();
    if (!root_res.is_ok()) {
        arena.rewind_to(saved_offset);
        return root_res.error();
    }
    detail::Node* root_ptr = arena.create<detail::Node>(root_res.value());
    return ValueView(root_ptr);
}

Result<Document, JsonError> parse_file(StringRef path, ParseOptions options, Allocator* upstream) {
    auto text_res = fs_read_text(path, upstream);
    if (!text_res.is_ok()) {
        return JsonError(JsonErrorCode::IoError, 0u, 1u, 1u, text_res.error().os_error);
    }
    return parse(text_res.value().as_ref(), options, upstream);
}

} // namespace keel::json
