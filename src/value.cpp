#include "keel/json/value.h"

namespace keel::json {

using ValueArray = Array<Value>;
using MemberArray = Array<Value::Member>;

static_assert(sizeof(ValueArray) <= sizeof(void*) * 4u && alignof(ValueArray) <= alignof(void*),
              "Value::Storage::raw_container must fit Array<Value>");
static_assert(sizeof(MemberArray) <= sizeof(void*) * 4u && alignof(MemberArray) <= alignof(void*),
              "Value::Storage::raw_container must fit Array<Value::Member>");

ValueArray& Value::arr_ref() noexcept { return *reinterpret_cast<ValueArray*>(m_storage.raw_container); }

const ValueArray& Value::arr_ref() const noexcept {
    return *reinterpret_cast<const ValueArray*>(m_storage.raw_container);
}

MemberArray& Value::obj_ref() noexcept { return *reinterpret_cast<MemberArray*>(m_storage.raw_container); }

const MemberArray& Value::obj_ref() const noexcept {
    return *reinterpret_cast<const MemberArray*>(m_storage.raw_container);
}

Value::Value(StringRef v, Allocator* alloc) : m_kind(Kind::String) { ::new (&m_storage.s) String(v, alloc); }

Value::Value(const char* cstr, Allocator* alloc) : m_kind(Kind::String) {
    ::new (&m_storage.s) String(StringRef(cstr), alloc);
}

Value::Value(String&& v) noexcept : m_kind(Kind::String) { ::new (&m_storage.s) String(keel::move(v)); }

Value Value::array(Allocator* alloc) noexcept {
    Value v;
    v.m_kind = Kind::Array;
    ::new (v.m_storage.raw_container) ValueArray(alloc);
    return v;
}

Value Value::object(Allocator* alloc) noexcept {
    Value v;
    v.m_kind = Kind::Object;
    ::new (v.m_storage.raw_container) MemberArray(alloc);
    return v;
}

Value Value::from_view(ValueView view, Allocator* alloc) {
    switch (view.kind()) {
        case Kind::Absent:
        case Kind::Null:
            return Value::null();
        case Kind::Bool:
            return Value(view.bool_or());
        case Kind::Int:
            return Value(view.i64_or());
        case Kind::Uint:
            return Value(view.u64_or());
        case Kind::Double:
            return Value(view.f64_or());
        case Kind::String:
            return Value(view.str_or(), alloc);
        case Kind::Array: {
            const ArrayView av = view.array_or_empty();
            Value out = Value::array(alloc);
            out.reserve(av.size());
            for (ValueView item : av) {
                out.push_back(Value::from_view(item, alloc));
            }
            return out;
        }
        case Kind::Object: {
            const ObjectView ov = view.object_or_empty();
            Value out = Value::object(alloc);
            out.reserve(ov.size());
            for (MemberView m : ov) {
                out.set(m.key, Value::from_view(m.value, alloc));
            }
            return out;
        }
    }
    return Value::null();
}

void Value::destroy() noexcept {
    switch (m_kind) {
        case Kind::String:
            m_storage.s.~String();
            break;
        case Kind::Array:
            arr_ref().~ValueArray();
            break;
        case Kind::Object:
            obj_ref().~MemberArray();
            break;
        default:
            break;
    }
    m_kind = Kind::Null;
}

Value::Value(Value&& other) noexcept : m_kind(other.m_kind) {
    switch (m_kind) {
        case Kind::Bool:
            m_storage.b = other.m_storage.b;
            break;
        case Kind::Int:
            m_storage.i = other.m_storage.i;
            break;
        case Kind::Uint:
            m_storage.u = other.m_storage.u;
            break;
        case Kind::Double:
            m_storage.d = other.m_storage.d;
            break;
        case Kind::String:
            ::new (&m_storage.s) String(keel::move(other.m_storage.s));
            other.m_storage.s.~String();
            break;
        case Kind::Array:
            ::new (m_storage.raw_container) ValueArray(keel::move(other.arr_ref()));
            other.arr_ref().~ValueArray();
            break;
        case Kind::Object:
            ::new (m_storage.raw_container) MemberArray(keel::move(other.obj_ref()));
            other.obj_ref().~MemberArray();
            break;
        case Kind::Absent:
        case Kind::Null:
            m_storage.u = 0u;
            break;
    }
    other.m_kind = Kind::Null;
}

Value& Value::operator=(Value&& other) noexcept {
    if (this != &other) {
        destroy();
        m_kind = other.m_kind;
        switch (m_kind) {
            case Kind::Bool:
                m_storage.b = other.m_storage.b;
                break;
            case Kind::Int:
                m_storage.i = other.m_storage.i;
                break;
            case Kind::Uint:
                m_storage.u = other.m_storage.u;
                break;
            case Kind::Double:
                m_storage.d = other.m_storage.d;
                break;
            case Kind::String:
                ::new (&m_storage.s) String(keel::move(other.m_storage.s));
                other.m_storage.s.~String();
                break;
            case Kind::Array:
                ::new (m_storage.raw_container) ValueArray(keel::move(other.arr_ref()));
                other.arr_ref().~ValueArray();
                break;
            case Kind::Object:
                ::new (m_storage.raw_container) MemberArray(keel::move(other.obj_ref()));
                other.obj_ref().~MemberArray();
                break;
            case Kind::Absent:
            case Kind::Null:
                m_storage.u = 0u;
                break;
        }
        other.m_kind = Kind::Null;
    }
    return *this;
}

Value Value::clone(Allocator* alloc) const {
    switch (m_kind) {
        case Kind::Absent:
        case Kind::Null:
            return Value::null();
        case Kind::Bool:
            return Value(m_storage.b);
        case Kind::Int:
            return Value(m_storage.i);
        case Kind::Uint:
            return Value(m_storage.u);
        case Kind::Double:
            return Value(m_storage.d);
        case Kind::String:
            return Value(m_storage.s.clone(alloc));
        case Kind::Array: {
            Value out = Value::array(alloc ? alloc : arr_ref().allocator());
            out.arr_ref() = arr_ref().clone(alloc);
            return out;
        }
        case Kind::Object: {
            Value out = Value::object(alloc ? alloc : obj_ref().allocator());
            out.obj_ref() = obj_ref().clone(alloc);
            return out;
        }
    }
    return Value::null();
}

usize Value::size() const noexcept {
    if (m_kind == Kind::String) return m_storage.s.size();
    if (m_kind == Kind::Array) return arr_ref().size();
    if (m_kind == Kind::Object) return obj_ref().size();
    return 0u;
}

Optional<bool> Value::as_bool() const noexcept {
    if (m_kind == Kind::Bool) return m_storage.b;
    return kNullOpt;
}

Optional<i64> Value::as_i64() const noexcept {
    if (m_kind == Kind::Int) return m_storage.i;
    if (m_kind == Kind::Uint && m_storage.u <= as<u64>(Limits<i64>::kMax)) {
        return as<i64>(m_storage.u);
    }
    return kNullOpt;
}

Optional<i32> Value::as_i32() const noexcept {
    const Optional<i64> v = as_i64();
    if (v.has_value() && *v >= as<i64>(Limits<i32>::kMin) && *v <= as<i64>(Limits<i32>::kMax)) {
        return as<i32>(*v);
    }
    return kNullOpt;
}

Optional<u64> Value::as_u64() const noexcept {
    if (m_kind == Kind::Uint) return m_storage.u;
    if (m_kind == Kind::Int && m_storage.i >= 0) return as<u64>(m_storage.i);
    return kNullOpt;
}

Optional<u32> Value::as_u32() const noexcept {
    const Optional<u64> v = as_u64();
    if (v.has_value() && *v <= as<u64>(Limits<u32>::kMax)) {
        return as<u32>(*v);
    }
    return kNullOpt;
}

Optional<f64> Value::as_f64() const noexcept {
    if (m_kind == Kind::Double) return m_storage.d;
    if (m_kind == Kind::Int) return as<f64>(m_storage.i);
    if (m_kind == Kind::Uint) return as<f64>(m_storage.u);
    return kNullOpt;
}

Optional<f32> Value::as_f32() const noexcept {
    const Optional<f64> v = as_f64();
    if (v.has_value()) return as<f32>(*v);
    return kNullOpt;
}

Optional<StringRef> Value::as_str() const noexcept {
    if (m_kind == Kind::String) return m_storage.s.as_ref();
    return kNullOpt;
}

const ValueArray* Value::as_array() const noexcept { return m_kind == Kind::Array ? &arr_ref() : nullptr; }

ValueArray* Value::as_array_mut() noexcept { return m_kind == Kind::Array ? &arr_ref() : nullptr; }

const MemberArray* Value::as_object() const noexcept { return m_kind == Kind::Object ? &obj_ref() : nullptr; }

MemberArray* Value::as_object_mut() noexcept { return m_kind == Kind::Object ? &obj_ref() : nullptr; }

void Value::reserve(usize min_cap) {
    if (m_kind == Kind::Array) {
        arr_ref().reserve(min_cap);
    } else if (m_kind == Kind::Object) {
        obj_ref().reserve(min_cap);
    }
}

void Value::push_back(Value&& elem) {
    if (m_kind == Kind::Null) {
        *this = Value::array();
    }
    KEEL_ASSERT(m_kind == Kind::Array);
    arr_ref().push_back(keel::move(elem));
}

Value& Value::operator[](usize index) noexcept {
    KEEL_ASSERT(m_kind == Kind::Array);
    return arr_ref()[index];
}

const Value& Value::operator[](usize index) const noexcept {
    KEEL_ASSERT(m_kind == Kind::Array);
    return arr_ref()[index];
}

const Value* Value::try_at(usize index) const noexcept {
    if (m_kind == Kind::Array && index < arr_ref().size()) {
        return &arr_ref()[index];
    }
    return nullptr;
}

Value* Value::try_at(usize index) noexcept {
    if (m_kind == Kind::Array && index < arr_ref().size()) {
        return &arr_ref()[index];
    }
    return nullptr;
}

void Value::set(StringRef key, Value&& val) {
    if (m_kind == Kind::Null) {
        *this = Value::object();
    }
    KEEL_ASSERT(m_kind == Kind::Object);
    MemberArray& obj = obj_ref();
    for (usize i = 0u; i < obj.size(); ++i) {
        if (obj[i].key.as_ref() == key) {
            obj[i].value = keel::move(val);
            return;
        }
    }
    Allocator* alloc = obj.allocator();
    obj.push_back(Member(String(key, alloc), keel::move(val)));
}

Value& Value::operator[](StringRef key) {
    if (m_kind == Kind::Null) {
        *this = Value::object();
    }
    KEEL_ASSERT(m_kind == Kind::Object);
    MemberArray& obj = obj_ref();
    for (usize i = 0u; i < obj.size(); ++i) {
        if (obj[i].key.as_ref() == key) {
            return obj[i].value;
        }
    }
    Allocator* alloc = obj.allocator();
    obj.push_back(Member(String(key, alloc), Value::null()));
    return obj.back().value;
}

const Value* Value::find(StringRef key) const noexcept {
    if (m_kind != Kind::Object) return nullptr;
    const MemberArray& obj = obj_ref();
    for (usize i = obj.size(); i > 0u; --i) {
        if (obj[i - 1u].key.as_ref() == key) {
            return &obj[i - 1u].value;
        }
    }
    return nullptr;
}

Value* Value::find(StringRef key) noexcept {
    if (m_kind != Kind::Object) return nullptr;
    MemberArray& obj = obj_ref();
    for (usize i = obj.size(); i > 0u; --i) {
        if (obj[i - 1u].key.as_ref() == key) {
            return &obj[i - 1u].value;
        }
    }
    return nullptr;
}

bool Value::erase(StringRef key) noexcept {
    if (m_kind != Kind::Object) return false;
    MemberArray& obj = obj_ref();
    for (usize i = 0u; i < obj.size(); ++i) {
        if (obj[i].key.as_ref() == key) {
            const usize last = obj.size() - 1u;
            for (usize j = i; j < last; ++j) {
                obj[j] = keel::move(obj[j + 1u]);
            }
            obj.resize(last);
            return true;
        }
    }
    return false;
}

void Value::clear() noexcept {
    if (m_kind == Kind::String) {
        m_storage.s.clear();
    } else if (m_kind == Kind::Array) {
        arr_ref().clear();
    } else if (m_kind == Kind::Object) {
        obj_ref().clear();
    }
}

namespace {

[[nodiscard]] bool numbers_equal_val(const Value& a, const Value& b) noexcept {
    if (a.is_int() && b.is_int()) return a.i64_or() == b.i64_or();
    if (a.is_uint() && b.is_uint()) return a.u64_or() == b.u64_or();
    if (a.is_int() && b.is_uint()) {
        const i64 ai = a.i64_or();
        return ai >= 0 && as<u64>(ai) == b.u64_or();
    }
    if (a.is_uint() && b.is_int()) {
        const i64 bi = b.i64_or();
        return bi >= 0 && a.u64_or() == as<u64>(bi);
    }
    return a.f64_or() == b.f64_or();
}

} // namespace

bool operator==(const Value& lhs, const Value& rhs) noexcept {
    if (&lhs == &rhs) return true;
    if (lhs.is_number() && rhs.is_number()) {
        return numbers_equal_val(lhs, rhs);
    }
    if (lhs.kind() != rhs.kind()) return false;

    switch (lhs.kind()) {
        case Kind::Absent:
        case Kind::Null:
            return true;
        case Kind::Bool:
            return lhs.bool_or() == rhs.bool_or();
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
            const MemberArray* lo = lhs.as_object();
            const MemberArray* ro = rhs.as_object();
            if (!lo || !ro) return lo == ro;
            if (lo->size() != ro->size()) return false;
            for (usize i = 0u; i < lo->size(); ++i) {
                const Value* rv = rhs.find((*lo)[i].key.as_ref());
                if (!rv || (*lo)[i].value != *rv) return false;
            }
            return true;
        }
        case Kind::Int:
        case Kind::Uint:
        case Kind::Double:
            return numbers_equal_val(lhs, rhs);
    }
    return false;
}

bool operator==(const Value& lhs, ValueView rhs) noexcept {
    if (!rhs.exists()) return false;
    if (lhs.is_number() && rhs.is_number()) {
        if (lhs.is_int() && rhs.is_int()) return lhs.i64_or() == rhs.i64_or();
        if (lhs.is_uint() && rhs.is_uint()) return lhs.u64_or() == rhs.u64_or();
        if (lhs.is_int() && rhs.is_uint()) {
            const i64 li = lhs.i64_or();
            return li >= 0 && as<u64>(li) == rhs.u64_or();
        }
        if (lhs.is_uint() && rhs.is_int()) {
            const i64 ri = rhs.i64_or();
            return ri >= 0 && lhs.u64_or() == as<u64>(ri);
        }
        return lhs.f64_or() == rhs.f64_or();
    }
    if (lhs.kind() != rhs.kind()) return false;

    switch (lhs.kind()) {
        case Kind::Absent:
        case Kind::Null:
            return true;
        case Kind::Bool:
            return lhs.bool_or() == rhs.bool_or();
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
            const MemberArray* lo = lhs.as_object();
            const ObjectView ro = rhs.object_or_empty();
            if (!lo) return false;
            for (usize i = 0u; i < lo->size(); ++i) {
                const ValueView rv = ro.find((*lo)[i].key.as_ref());
                if (!rv.exists() || (*lo)[i].value != rv) return false;
            }
            usize rhs_unique = 0u;
            for (usize i = 0u; i < ro.size(); ++i) {
                const MemberView m = ro.at(i);
                if (ro.find(m.key).raw_node() == m.value.raw_node()) {
                    ++rhs_unique;
                }
            }
            return lo->size() == rhs_unique;
        }
        case Kind::Int:
        case Kind::Uint:
        case Kind::Double:
            return lhs.f64_or() == rhs.f64_or();
    }
    return false;
}

Result<Value, JsonError> parse_value(StringRef input, ParseOptions options, Allocator* alloc) {
    auto doc_res = parse(input, options, alloc);
    if (!doc_res.is_ok()) {
        return doc_res.error();
    }
    return Value::from_view(doc_res.value().root(), alloc);
}

} // namespace keel::json
