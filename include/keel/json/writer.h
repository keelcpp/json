#pragma once

#include "keel/error.h"
#include "keel/json/document.h"
#include "keel/json/options.h"
#include "keel/json/value.h"
#include "keel/small_array.h"
#include "keel/string.h"

namespace keel::json {

class Writer {
public:
    explicit Writer(String& out, WriteOptions options = {}) noexcept : m_out(&out), m_options(options) {}

    void begin_object();
    void end_object();
    void begin_array();
    void end_array();

    void key(StringRef name);

    void null_value();
    void bool_value(bool v);
    void int_value(i64 v);
    void uint_value(u64 v);
    void double_value(f64 v);
    void float_value(f32 v);
    void string_value(StringRef v);
    void raw_json(StringRef raw);

    void value(decltype(nullptr)) { null_value(); }

    template <typename B>
        requires SameAs<B, bool>
    void value(B v) {
        bool_value(v);
    }

    void value(i32 v) { int_value(as<i64>(v)); }
    void value(i64 v) { int_value(v); }
    void value(u32 v) { uint_value(as<u64>(v)); }
    void value(u64 v) { uint_value(v); }
    void value(f32 v) { float_value(v); }
    void value(f64 v) { double_value(v); }
    void value(StringRef v) { string_value(v); }
    void value(const char* cstr) { string_value(StringRef(cstr)); }
    void value(const String& v) { string_value(v.as_ref()); }
    void value(ValueView v);
    void value(const Value& v);

    template <typename T> void field(StringRef name, const T& v) {
        key(name);
        value(v);
    }

    void finish();

    [[nodiscard]] String& output() noexcept { return *m_out; }
    [[nodiscard]] const WriteOptions& options() const noexcept { return m_options; }

private:
    enum class ScopeKind : u8 {
        ObjectEmpty = 0u,
        ObjectNonEmpty,
        ObjectExpectValue,
        ArrayEmpty,
        ArrayNonEmpty
    };

    void prepare_value();
    void write_indent(usize depth);
    void write_escaped_string(StringRef str);

    String* m_out = nullptr;
    WriteOptions m_options{};
    SmallArray<ScopeKind, 64u> m_stack;
    bool m_has_root = false;
};

void write_to(ValueView view, String& out, WriteOptions options = {});
[[nodiscard]] String to_string(ValueView view, WriteOptions options = {}, Allocator* alloc = nullptr);

void write_to(const Value& val, String& out, WriteOptions options = {});
[[nodiscard]] String to_string(const Value& val, WriteOptions options = {}, Allocator* alloc = nullptr);

[[nodiscard]] Error write_file(StringRef path, ValueView view, WriteOptions options = {}) noexcept;
[[nodiscard]] Error write_file_atomic(StringRef path, ValueView view, WriteOptions options = {}) noexcept;

[[nodiscard]] Error write_file(StringRef path, const Value& val, WriteOptions options = {}) noexcept;
[[nodiscard]] Error write_file_atomic(StringRef path, const Value& val, WriteOptions options = {}) noexcept;

} // namespace keel::json
