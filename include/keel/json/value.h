#pragma once

#include "keel/array.h"
#include "keel/json/document.h"
#include "keel/string.h"

namespace keel::json {

class Value {
public:
    struct Member;

    Value() noexcept = default;
    Value(decltype(nullptr)) noexcept : m_kind(Kind::Null) {}

    template <typename B>
        requires SameAs<B, bool>
    Value(B v) noexcept : m_kind(Kind::Bool) {
        m_storage.b = v;
    }

    Value(i32 v) noexcept : m_kind(Kind::Int) { m_storage.i = as<i64>(v); }
    Value(i64 v) noexcept : m_kind(Kind::Int) { m_storage.i = v; }
    Value(u32 v) noexcept : m_kind(Kind::Uint) { m_storage.u = as<u64>(v); }
    Value(u64 v) noexcept : m_kind(Kind::Uint) { m_storage.u = v; }
    Value(f32 v) noexcept : m_kind(Kind::Double) { m_storage.d = as<f64>(v); }
    Value(f64 v) noexcept : m_kind(Kind::Double) { m_storage.d = v; }

    Value(StringRef v, Allocator* alloc = nullptr);
    Value(const char* cstr, Allocator* alloc = nullptr);
    Value(String&& v) noexcept;

    [[nodiscard]] static Value null() noexcept { return Value{}; }
    [[nodiscard]] static Value array(Allocator* alloc = nullptr) noexcept;
    [[nodiscard]] static Value object(Allocator* alloc = nullptr) noexcept;
    [[nodiscard]] static Value from_view(ValueView view, Allocator* alloc = nullptr);

    ~Value() noexcept { destroy(); }

    Value(const Value&) = delete;
    Value& operator=(const Value&) = delete;

    Value(Value&& other) noexcept;
    Value& operator=(Value&& other) noexcept;

    [[nodiscard]] Value clone(Allocator* alloc = nullptr) const;

    [[nodiscard]] constexpr Kind kind() const noexcept { return m_kind; }
    [[nodiscard]] constexpr bool is_null() const noexcept { return m_kind == Kind::Null; }
    [[nodiscard]] constexpr bool is_bool() const noexcept { return m_kind == Kind::Bool; }
    [[nodiscard]] constexpr bool is_int() const noexcept { return m_kind == Kind::Int; }
    [[nodiscard]] constexpr bool is_uint() const noexcept { return m_kind == Kind::Uint; }
    [[nodiscard]] constexpr bool is_double() const noexcept { return m_kind == Kind::Double; }
    [[nodiscard]] constexpr bool is_number() const noexcept {
        return m_kind == Kind::Int || m_kind == Kind::Uint || m_kind == Kind::Double;
    }
    [[nodiscard]] constexpr bool is_string() const noexcept { return m_kind == Kind::String; }
    [[nodiscard]] constexpr bool is_array() const noexcept { return m_kind == Kind::Array; }
    [[nodiscard]] constexpr bool is_object() const noexcept { return m_kind == Kind::Object; }

    [[nodiscard]] usize size() const noexcept;
    [[nodiscard]] bool empty() const noexcept { return size() == 0u; }

    [[nodiscard]] Optional<bool> as_bool() const noexcept;
    [[nodiscard]] Optional<i64> as_i64() const noexcept;
    [[nodiscard]] Optional<i32> as_i32() const noexcept;
    [[nodiscard]] Optional<u64> as_u64() const noexcept;
    [[nodiscard]] Optional<u32> as_u32() const noexcept;
    [[nodiscard]] Optional<f64> as_f64() const noexcept;
    [[nodiscard]] Optional<f32> as_f32() const noexcept;
    [[nodiscard]] Optional<StringRef> as_str() const noexcept KEEL_LIFETIMEBOUND;

    [[nodiscard]] bool bool_or(bool fallback = false) const noexcept { return as_bool().value_or(fallback); }
    [[nodiscard]] i64 i64_or(i64 fallback = 0) const noexcept { return as_i64().value_or(fallback); }
    [[nodiscard]] i32 i32_or(i32 fallback = 0) const noexcept { return as_i32().value_or(fallback); }
    [[nodiscard]] u64 u64_or(u64 fallback = 0u) const noexcept { return as_u64().value_or(fallback); }
    [[nodiscard]] u32 u32_or(u32 fallback = 0u) const noexcept { return as_u32().value_or(fallback); }
    [[nodiscard]] f64 f64_or(f64 fallback = 0.0) const noexcept { return as_f64().value_or(fallback); }
    [[nodiscard]] f32 f32_or(f32 fallback = 0.0f) const noexcept { return as_f32().value_or(fallback); }
    [[nodiscard]] StringRef str_or(StringRef fallback = {}) const noexcept { return as_str().value_or(fallback); }

    [[nodiscard]] const Array<Value>* as_array() const noexcept KEEL_LIFETIMEBOUND;
    [[nodiscard]] Array<Value>* as_array_mut() noexcept KEEL_LIFETIMEBOUND;
    [[nodiscard]] const Array<Member>* as_object() const noexcept KEEL_LIFETIMEBOUND;
    [[nodiscard]] Array<Member>* as_object_mut() noexcept KEEL_LIFETIMEBOUND;

    // Array operations
    void reserve(usize min_cap);
    void push_back(Value&& elem);
    [[nodiscard]] Value& operator[](usize index) noexcept;
    [[nodiscard]] const Value& operator[](usize index) const noexcept;
    [[nodiscard]] const Value* try_at(usize index) const noexcept;
    [[nodiscard]] Value* try_at(usize index) noexcept;

    // Object operations (`operator[]` promotes a Null Value into an Object and inserts missing keys as Null)
    void set(StringRef key, Value&& val);
    [[nodiscard]] Value& operator[](StringRef key);
    [[nodiscard]] const Value* find(StringRef key) const noexcept;
    [[nodiscard]] Value* find(StringRef key) noexcept;
    [[nodiscard]] bool contains(StringRef key) const noexcept { return find(key) != nullptr; }
    bool erase(StringRef key) noexcept;
    void clear() noexcept;

private:
    Array<Value>& arr_ref() noexcept;
    const Array<Value>& arr_ref() const noexcept;
    Array<Member>& obj_ref() noexcept;
    const Array<Member>& obj_ref() const noexcept;
    void destroy() noexcept;

    Kind m_kind = Kind::Null;
    union Storage {
        bool b;
        i64 i;
        u64 u;
        f64 d;
        String s;
        alignas(void*) u8 raw_container[4u * sizeof(void*)];

        Storage() noexcept : u(0u) {}
        ~Storage() noexcept {}
    } m_storage;
};

struct Value::Member {
    String key;
    Value value;

    Member() noexcept = default;
    Member(String&& k, Value&& v) noexcept : key(keel::move(k)), value(keel::move(v)) {}

    Member(const Member&) = delete;
    Member& operator=(const Member&) = delete;
    Member(Member&&) noexcept = default;
    Member& operator=(Member&&) noexcept = default;
    ~Member() noexcept = default;

    [[nodiscard]] Member clone(Allocator* alloc = nullptr) const {
        return Member(key.clone(alloc), value.clone(alloc));
    }
};

[[nodiscard]] bool operator==(const Value& lhs, const Value& rhs) noexcept;
[[nodiscard]] inline bool operator!=(const Value& lhs, const Value& rhs) noexcept { return !(lhs == rhs); }

[[nodiscard]] bool operator==(const Value& lhs, ValueView rhs) noexcept;
[[nodiscard]] inline bool operator!=(const Value& lhs, ValueView rhs) noexcept { return !(lhs == rhs); }
[[nodiscard]] inline bool operator==(ValueView lhs, const Value& rhs) noexcept { return rhs == lhs; }
[[nodiscard]] inline bool operator!=(ValueView lhs, const Value& rhs) noexcept { return !(rhs == lhs); }

[[nodiscard]] Result<Value, JsonError> parse_value(StringRef input, ParseOptions options = {},
                                                   Allocator* alloc = nullptr);

} // namespace keel::json
