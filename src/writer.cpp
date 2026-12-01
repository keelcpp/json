#include "keel/json/writer.h"

#include "keel/fs.h"
#include "keel/math.h"
#include "keel/number.h"
#include "keel/utf8.h"

namespace keel::json {

namespace {

constexpr char kHexDigits[16] = {
    '0', '1', '2', '3', '4', '5', '6', '7',
    '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'
};

void append_u16_escape(String& out, u32 unit) {
    char seq[6] = {'\\',
                   'u',
                   kHexDigits[(unit >> 12u) & 0xFu],
                   kHexDigits[(unit >> 8u) & 0xFu],
                   kHexDigits[(unit >> 4u) & 0xFu],
                   kHexDigits[unit & 0xFu]};
    out.append(StringRef(seq, 6u));
}

} // namespace

void Writer::write_indent(usize depth) {
    m_out->push_back('\n');
    const usize total_spaces = depth * as<usize>(m_options.indent_spaces);
    if (total_spaces == 0u) return;
    static constexpr StringRef kSpaces32 = "                                ";
    usize rem = total_spaces;
    while (rem >= 32u) {
        m_out->append(kSpaces32);
        rem -= 32u;
    }
    if (rem > 0u) {
        m_out->append(kSpaces32.substr(0u, rem));
    }
}

void Writer::prepare_value() {
    if (m_stack.empty()) {
        KEEL_ASSERT(!m_has_root);
        m_has_root = true;
        return;
    }

    ScopeKind& top = m_stack.back();
    switch (top) {
        case ScopeKind::ObjectExpectValue:
            top = ScopeKind::ObjectNonEmpty;
            break;
        case ScopeKind::ArrayEmpty:
            top = ScopeKind::ArrayNonEmpty;
            if (m_options.pretty) {
                write_indent(m_stack.size());
            }
            break;
        case ScopeKind::ArrayNonEmpty:
            m_out->push_back(',');
            if (m_options.pretty) {
                write_indent(m_stack.size());
            }
            break;
        case ScopeKind::ObjectEmpty:
        case ScopeKind::ObjectNonEmpty:
            KEEL_ASSERT(false && "Writer::key() must be called before writing a value inside an object");
            break;
    }
}

void Writer::begin_object() {
    prepare_value();
    m_out->push_back('{');
    m_stack.push_back(ScopeKind::ObjectEmpty);
}

void Writer::end_object() {
    KEEL_ASSERT(!m_stack.empty());
    const ScopeKind top = m_stack.back();
    KEEL_ASSERT(top == ScopeKind::ObjectEmpty || top == ScopeKind::ObjectNonEmpty);
    m_stack.pop_back();
    if (top == ScopeKind::ObjectNonEmpty && m_options.pretty) {
        write_indent(m_stack.size());
    }
    m_out->push_back('}');
}

void Writer::begin_array() {
    prepare_value();
    m_out->push_back('[');
    m_stack.push_back(ScopeKind::ArrayEmpty);
}

void Writer::end_array() {
    KEEL_ASSERT(!m_stack.empty());
    const ScopeKind top = m_stack.back();
    KEEL_ASSERT(top == ScopeKind::ArrayEmpty || top == ScopeKind::ArrayNonEmpty);
    m_stack.pop_back();
    if (top == ScopeKind::ArrayNonEmpty && m_options.pretty) {
        write_indent(m_stack.size());
    }
    m_out->push_back(']');
}

void Writer::key(StringRef name) {
    KEEL_ASSERT(!m_stack.empty());
    ScopeKind& top = m_stack.back();
    KEEL_ASSERT(top == ScopeKind::ObjectEmpty || top == ScopeKind::ObjectNonEmpty);
    if (top == ScopeKind::ObjectNonEmpty) {
        m_out->push_back(',');
    }
    if (m_options.pretty) {
        write_indent(m_stack.size());
    }
    write_escaped_string(name);
    if (m_options.pretty) {
        m_out->append(": ");
    } else {
        m_out->push_back(':');
    }
    top = ScopeKind::ObjectExpectValue;
}

void Writer::null_value() {
    prepare_value();
    m_out->append("null");
}

void Writer::bool_value(bool v) {
    prepare_value();
    m_out->append(v ? StringRef("true") : StringRef("false"));
}

void Writer::int_value(i64 v) {
    prepare_value();
    char buf[32]{};
    m_out->append(format_i64_to(v, MutStringRef(buf, sizeof(buf))));
}

void Writer::uint_value(u64 v) {
    prepare_value();
    char buf[32]{};
    m_out->append(format_u64_to(v, MutStringRef(buf, sizeof(buf))));
}

void Writer::double_value(f64 v) {
    if (!is_finite(v)) {
        null_value();
        return;
    }
    prepare_value();
    char buf[64]{};
    if (m_options.float_precision >= 0) {
        m_out->append(format_f64_fixed_to(v, m_options.float_precision, MutStringRef(buf, sizeof(buf))));
    } else {
        const StringRef formatted = format_f64_to(v, MutStringRef(buf, sizeof(buf)));
        m_out->append(formatted);
        if (m_options.preserve_float_type && !formatted.contains('.') && !formatted.contains('e') &&
            !formatted.contains('E')) {
            m_out->append(".0");
        }
    }
}

void Writer::float_value(f32 v) {
    if (!is_finite(v)) {
        null_value();
        return;
    }
    prepare_value();
    char buf[64]{};
    if (m_options.float_precision >= 0) {
        m_out->append(format_f64_fixed_to(as<f64>(v), m_options.float_precision, MutStringRef(buf, sizeof(buf))));
    } else {
        const StringRef formatted = format_f32_to(v, MutStringRef(buf, sizeof(buf)));
        m_out->append(formatted);
        if (m_options.preserve_float_type && !formatted.contains('.') && !formatted.contains('e') &&
            !formatted.contains('E')) {
            m_out->append(".0");
        }
    }
}

void Writer::write_escaped_string(StringRef str) {
    m_out->push_back('"');
    const char* data = str.data();
    const usize n = str.size();
    usize run_start = 0u;
    usize i = 0u;

    while (i < n) {
        const u8 b = as<u8>(data[i]);
        const bool needs_escape = b == as<u8>('"') || b == as<u8>('\\') || b < 0x20u ||
                                  (m_options.escape_solidus && b == as<u8>('/')) ||
                                  (m_options.escape_non_ascii && b >= 0x80u);
        if (!needs_escape) {
            ++i;
            continue;
        }

        if (i > run_start) {
            m_out->append(StringRef(data + run_start, i - run_start));
        }

        if (b < 0x80u) {
            switch (as<char>(b)) {
                case '"':
                    m_out->append("\\\"");
                    break;
                case '\\':
                    m_out->append("\\\\");
                    break;
                case '/':
                    m_out->append("\\/");
                    break;
                case '\b':
                    m_out->append("\\b");
                    break;
                case '\f':
                    m_out->append("\\f");
                    break;
                case '\n':
                    m_out->append("\\n");
                    break;
                case '\r':
                    m_out->append("\\r");
                    break;
                case '\t':
                    m_out->append("\\t");
                    break;
                default:
                    append_u16_escape(*m_out, as<u32>(b));
                    break;
            }
            ++i;
        } else {
            const u32 cp = utf8_decode_next(str, i);
            if (cp <= 0xFFFFu) {
                append_u16_escape(*m_out, cp);
            } else {
                const u32 adj = cp - 0x10000u;
                const u32 hi = 0xD800u + (adj >> 10u);
                const u32 lo = 0xDC00u + (adj & 0x3FFu);
                append_u16_escape(*m_out, hi);
                append_u16_escape(*m_out, lo);
            }
        }
        run_start = i;
    }

    if (n > run_start) {
        m_out->append(StringRef(data + run_start, n - run_start));
    }
    m_out->push_back('"');
}

void Writer::string_value(StringRef v) {
    prepare_value();
    write_escaped_string(v);
}

void Writer::raw_json(StringRef raw) {
    prepare_value();
    m_out->append(raw);
}

void Writer::value(ValueView v) {
    switch (v.kind()) {
        case Kind::Absent:
        case Kind::Null:
            null_value();
            break;
        case Kind::Bool:
            bool_value(v.bool_or());
            break;
        case Kind::Int:
            int_value(v.i64_or());
            break;
        case Kind::Uint:
            uint_value(v.u64_or());
            break;
        case Kind::Double:
            double_value(v.f64_or());
            break;
        case Kind::String:
            string_value(v.str_or());
            break;
        case Kind::Array:
            begin_array();
            for (ValueView item : v.array_or_empty()) {
                value(item);
            }
            end_array();
            break;
        case Kind::Object:
            begin_object();
            for (MemberView m : v.object_or_empty()) {
                key(m.key);
                value(m.value);
            }
            end_object();
            break;
    }
}

void Writer::value(const Value& v) {
    switch (v.kind()) {
        case Kind::Absent:
        case Kind::Null:
            null_value();
            break;
        case Kind::Bool:
            bool_value(v.bool_or());
            break;
        case Kind::Int:
            int_value(v.i64_or());
            break;
        case Kind::Uint:
            uint_value(v.u64_or());
            break;
        case Kind::Double:
            double_value(v.f64_or());
            break;
        case Kind::String:
            string_value(v.str_or());
            break;
        case Kind::Array:
            begin_array();
            if (const Array<Value>* arr = v.as_array()) {
                for (usize i = 0u; i < arr->size(); ++i) {
                    value((*arr)[i]);
                }
            }
            end_array();
            break;
        case Kind::Object:
            begin_object();
            if (const Array<Value::Member>* obj = v.as_object()) {
                for (usize i = 0u; i < obj->size(); ++i) {
                    key((*obj)[i].key.as_ref());
                    value((*obj)[i].value);
                }
            }
            end_object();
            break;
    }
}

void Writer::finish() {
    KEEL_ASSERT(m_stack.empty());
    if (m_options.trailing_newline) {
        m_out->push_back('\n');
    }
}

void write_to(ValueView view, String& out, WriteOptions options) {
    Writer w(out, options);
    w.value(view);
    w.finish();
}

String to_string(ValueView view, WriteOptions options, Allocator* alloc) {
    String out(alloc);
    write_to(view, out, options);
    return out;
}

void write_to(const Value& val, String& out, WriteOptions options) {
    Writer w(out, options);
    w.value(val);
    w.finish();
}

String to_string(const Value& val, WriteOptions options, Allocator* alloc) {
    String out(alloc);
    write_to(val, out, options);
    return out;
}

Error write_file(StringRef path, ValueView view, WriteOptions options) noexcept {
    const String text = to_string(view, options);
    return fs_write_text(path, text.as_ref());
}

Error write_file_atomic(StringRef path, ValueView view, WriteOptions options) noexcept {
    const String text = to_string(view, options);
    return fs_write_text_atomic(path, text.as_ref());
}

Error write_file(StringRef path, const Value& val, WriteOptions options) noexcept {
    const String text = to_string(val, options);
    return fs_write_text(path, text.as_ref());
}

Error write_file_atomic(StringRef path, const Value& val, WriteOptions options) noexcept {
    const String text = to_string(val, options);
    return fs_write_text_atomic(path, text.as_ref());
}

} // namespace keel::json
