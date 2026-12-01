#pragma once

#include "keel/arena.h"
#include "keel/json/error.h"
#include "keel/json/options.h"
#include "keel/math.h"
#include "keel/optional.h"
#include "keel/result.h"

namespace keel::json {

class ValueView;
class ArrayView;
class ObjectView;
struct MemberView;

namespace detail {

struct MemberNode;

inline constexpr u8 kNodeFlagIndexedObject = 1u << 0u;
inline constexpr u32 kEmptyHashBucket = 0xFFFFFFFFu;

struct IndexedObject {
    const MemberNode* members = nullptr;
    const u32* buckets = nullptr;
    usize bucket_mask = 0u;
    usize unique_count = 0u;
};

struct Node {
    Kind kind = Kind::Null;
    u8 flags = 0u;
    u16 reserved = 0u;
    u32 offset = 0u; // Byte offset in source JSON input (clamped to u32::kMax)
    usize count = 0u;
    union Payload {
        bool b;
        i64 i;
        u64 u;
        f64 d;
        const char* str;
        const Node* elems;
        const MemberNode* members;
        const IndexedObject* indexed_obj;

        constexpr Payload() noexcept : u(0u) {}
    } payload{};
};

static_assert(sizeof(Node) <= 24u, "detail::Node must stay compact (<= 24 bytes)");

struct MemberNode {
    StringRef key{};
    Node value{};
};

} // namespace detail

class ValueView {
public:
    constexpr ValueView() noexcept = default;
    explicit constexpr ValueView(const detail::Node* node) noexcept : m_node(node) {}

    [[nodiscard]] constexpr bool exists() const noexcept { return m_node != nullptr; }
    [[nodiscard]] constexpr bool is_absent() const noexcept { return m_node == nullptr; }
    [[nodiscard]] explicit constexpr operator bool() const noexcept { return m_node != nullptr; }

    [[nodiscard]] constexpr Kind kind() const noexcept { return m_node ? m_node->kind : Kind::Absent; }
    [[nodiscard]] constexpr usize source_offset() const noexcept { return m_node ? as<usize>(m_node->offset) : 0u; }

    [[nodiscard]] constexpr bool is_null() const noexcept { return kind() == Kind::Null; }
    [[nodiscard]] constexpr bool is_bool() const noexcept { return kind() == Kind::Bool; }
    [[nodiscard]] constexpr bool is_int() const noexcept { return kind() == Kind::Int; }
    [[nodiscard]] constexpr bool is_uint() const noexcept { return kind() == Kind::Uint; }
    [[nodiscard]] constexpr bool is_double() const noexcept { return kind() == Kind::Double; }
    [[nodiscard]] constexpr bool is_number() const noexcept {
        const Kind k = kind();
        return k == Kind::Int || k == Kind::Uint || k == Kind::Double;
    }
    [[nodiscard]] constexpr bool is_string() const noexcept { return kind() == Kind::String; }
    [[nodiscard]] constexpr bool is_array() const noexcept { return kind() == Kind::Array; }
    [[nodiscard]] constexpr bool is_object() const noexcept { return kind() == Kind::Object; }

    [[nodiscard]] constexpr usize size() const noexcept {
        if (!m_node) return 0u;
        const Kind k = m_node->kind;
        if (k == Kind::Array || k == Kind::Object || k == Kind::String) {
            return m_node->count;
        }
        return 0u;
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return size() == 0u; }

    [[nodiscard]] constexpr Optional<bool> as_bool() const noexcept {
        if (kind() == Kind::Bool) return m_node->payload.b;
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<i64> as_i64() const noexcept {
        if (!m_node) return kNullOpt;
        if (m_node->kind == Kind::Int) return m_node->payload.i;
        if (m_node->kind == Kind::Uint && m_node->payload.u <= as<u64>(Limits<i64>::kMax)) {
            return as<i64>(m_node->payload.u);
        }
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<i32> as_i32() const noexcept {
        const Optional<i64> v = as_i64();
        if (v.has_value() && *v >= as<i64>(Limits<i32>::kMin) && *v <= as<i64>(Limits<i32>::kMax)) {
            return as<i32>(*v);
        }
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<u64> as_u64() const noexcept {
        if (!m_node) return kNullOpt;
        if (m_node->kind == Kind::Uint) return m_node->payload.u;
        if (m_node->kind == Kind::Int && m_node->payload.i >= 0) {
            return as<u64>(m_node->payload.i);
        }
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<u32> as_u32() const noexcept {
        const Optional<u64> v = as_u64();
        if (v.has_value() && *v <= as<u64>(Limits<u32>::kMax)) {
            return as<u32>(*v);
        }
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<f64> as_f64() const noexcept {
        if (!m_node) return kNullOpt;
        if (m_node->kind == Kind::Double) return m_node->payload.d;
        if (m_node->kind == Kind::Int) return as<f64>(m_node->payload.i);
        if (m_node->kind == Kind::Uint) return as<f64>(m_node->payload.u);
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<f32> as_f32() const noexcept {
        const Optional<f64> v = as_f64();
        if (v.has_value()) return as<f32>(*v);
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<StringRef> as_str() const noexcept {
        if (kind() == Kind::String) {
            return StringRef(m_node->payload.str, m_node->count);
        }
        return kNullOpt;
    }

    [[nodiscard]] constexpr Optional<ArrayView> as_array() const noexcept;
    [[nodiscard]] constexpr Optional<ObjectView> as_object() const noexcept;

    [[nodiscard]] constexpr bool bool_or(bool fallback = false) const noexcept { return as_bool().value_or(fallback); }
    [[nodiscard]] constexpr i64 i64_or(i64 fallback = 0) const noexcept { return as_i64().value_or(fallback); }
    [[nodiscard]] constexpr i32 i32_or(i32 fallback = 0) const noexcept { return as_i32().value_or(fallback); }
    [[nodiscard]] constexpr u64 u64_or(u64 fallback = 0u) const noexcept { return as_u64().value_or(fallback); }
    [[nodiscard]] constexpr u32 u32_or(u32 fallback = 0u) const noexcept { return as_u32().value_or(fallback); }
    [[nodiscard]] constexpr f64 f64_or(f64 fallback = 0.0) const noexcept { return as_f64().value_or(fallback); }
    [[nodiscard]] constexpr f32 f32_or(f32 fallback = 0.0f) const noexcept { return as_f32().value_or(fallback); }
    [[nodiscard]] constexpr StringRef str_or(StringRef fallback = {}) const noexcept {
        return as_str().value_or(fallback);
    }

    [[nodiscard]] constexpr ArrayView array_or_empty() const noexcept;
    [[nodiscard]] constexpr ObjectView object_or_empty() const noexcept;

    [[nodiscard]] constexpr ValueView operator[](usize index) const noexcept {
        if (kind() == Kind::Array && index < m_node->count) {
            return ValueView(m_node->payload.elems + index);
        }
        return ValueView{};
    }

    [[nodiscard]] ValueView operator[](StringRef key) const noexcept;
    [[nodiscard]] bool contains(StringRef key) const noexcept;

    // RFC 6901 JSON Pointer lookup ("" returns *this, "/a/b/0" navigates objects & arrays).
    [[nodiscard]] Result<ValueView, JsonError> at_pointer(StringRef json_pointer) const noexcept;
    [[nodiscard]] ValueView pointer(StringRef json_pointer) const noexcept;

    [[nodiscard]] JsonError error_at(JsonErrorCode code, StringRef original_input) const noexcept {
        return make_error_at(code, original_input, source_offset());
    }

    [[nodiscard]] constexpr const detail::Node* raw_node() const noexcept { return m_node; }

private:
    const detail::Node* m_node = nullptr;
};

class ArrayView {
public:
    class Iterator {
    public:
        constexpr Iterator() noexcept = default;
        explicit constexpr Iterator(const detail::Node* ptr) noexcept : m_ptr(ptr) {}

        [[nodiscard]] constexpr ValueView operator*() const noexcept { return ValueView(m_ptr); }
        constexpr Iterator& operator++() noexcept {
            ++m_ptr;
            return *this;
        }
        constexpr Iterator operator++(i32) noexcept {
            Iterator tmp = *this;
            ++m_ptr;
            return tmp;
        }
        [[nodiscard]] constexpr bool operator==(const Iterator& other) const noexcept = default;

    private:
        const detail::Node* m_ptr = nullptr;
    };

    constexpr ArrayView() noexcept = default;
    constexpr ArrayView(const detail::Node* elems, usize count) noexcept : m_elems(elems), m_count(count) {}

    [[nodiscard]] constexpr usize size() const noexcept { return m_count; }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_count == 0u; }

    [[nodiscard]] constexpr ValueView operator[](usize index) const noexcept {
        return index < m_count ? ValueView(m_elems + index) : ValueView{};
    }

    [[nodiscard]] constexpr Iterator begin() const noexcept { return Iterator(m_elems); }
    [[nodiscard]] constexpr Iterator end() const noexcept { return Iterator(m_elems + m_count); }

private:
    const detail::Node* m_elems = nullptr;
    usize m_count = 0u;
};

struct MemberView {
    StringRef key{};
    ValueView value{};
};

class ObjectView {
public:
    class Iterator {
    public:
        constexpr Iterator() noexcept = default;
        explicit constexpr Iterator(const detail::MemberNode* ptr) noexcept : m_ptr(ptr) {}

        [[nodiscard]] constexpr MemberView operator*() const noexcept {
            return MemberView{m_ptr->key, ValueView(&m_ptr->value)};
        }
        constexpr Iterator& operator++() noexcept {
            ++m_ptr;
            return *this;
        }
        constexpr Iterator operator++(i32) noexcept {
            Iterator tmp = *this;
            ++m_ptr;
            return tmp;
        }
        [[nodiscard]] constexpr bool operator==(const Iterator& other) const noexcept = default;

    private:
        const detail::MemberNode* m_ptr = nullptr;
    };

    constexpr ObjectView() noexcept = default;
    constexpr ObjectView(const detail::MemberNode* members, usize count,
                         const detail::IndexedObject* index = nullptr) noexcept
        : m_members(members), m_index(index), m_count(count) {}

    [[nodiscard]] constexpr usize size() const noexcept { return m_count; }
    [[nodiscard]] constexpr bool empty() const noexcept { return m_count == 0u; }
    [[nodiscard]] constexpr bool is_indexed() const noexcept { return m_index != nullptr; }

    [[nodiscard]] constexpr MemberView at(usize index) const noexcept {
        KEEL_BOUNDS_ASSERT(index < m_count);
        return MemberView{m_members[index].key, ValueView(&m_members[index].value)};
    }

    [[nodiscard]] ValueView find(StringRef key) const noexcept;
    [[nodiscard]] bool contains(StringRef key) const noexcept { return find(key).exists(); }
    [[nodiscard]] ValueView operator[](StringRef key) const noexcept { return find(key); }

    [[nodiscard]] constexpr Iterator begin() const noexcept { return Iterator(m_members); }
    [[nodiscard]] constexpr Iterator end() const noexcept { return Iterator(m_members + m_count); }

    [[nodiscard]] constexpr const detail::IndexedObject* raw_index() const noexcept { return m_index; }

private:
    const detail::MemberNode* m_members = nullptr;
    const detail::IndexedObject* m_index = nullptr;
    usize m_count = 0u;
};

constexpr Optional<ArrayView> ValueView::as_array() const noexcept {
    if (kind() == Kind::Array) {
        return ArrayView(m_node->payload.elems, m_node->count);
    }
    return kNullOpt;
}

constexpr Optional<ObjectView> ValueView::as_object() const noexcept {
    if (kind() == Kind::Object) {
        if ((m_node->flags & detail::kNodeFlagIndexedObject) != 0u) {
            const detail::IndexedObject* idx = m_node->payload.indexed_obj;
            return ObjectView(idx->members, m_node->count, idx);
        }
        return ObjectView(m_node->payload.members, m_node->count, nullptr);
    }
    return kNullOpt;
}

constexpr ArrayView ValueView::array_or_empty() const noexcept {
    if (kind() == Kind::Array) {
        return ArrayView(m_node->payload.elems, m_node->count);
    }
    return ArrayView{};
}

constexpr ObjectView ValueView::object_or_empty() const noexcept {
    if (const Optional<ObjectView> ov = as_object(); ov.has_value()) {
        return *ov;
    }
    return ObjectView{};
}

[[nodiscard]] bool operator==(ValueView lhs, ValueView rhs) noexcept;
[[nodiscard]] inline bool operator!=(ValueView lhs, ValueView rhs) noexcept { return !(lhs == rhs); }

class Document {
public:
    Document() noexcept = default;
    explicit Document(usize reserve_bytes, Allocator* upstream = nullptr) noexcept : m_arena(reserve_bytes, upstream) {}
    Document(Arena&& arena, detail::Node root_node) noexcept : m_arena(keel::move(arena)), m_root(root_node) {}

    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;

    Document(Document&& other) noexcept : m_arena(keel::move(other.m_arena)), m_root(other.m_root) {
        other.m_root = detail::Node{};
    }

    Document& operator=(Document&& other) noexcept {
        if (this != &other) {
            m_arena = keel::move(other.m_arena);
            m_root = other.m_root;
            other.m_root = detail::Node{};
        }
        return *this;
    }

    [[nodiscard]] ValueView root() const noexcept KEEL_LIFETIMEBOUND { return ValueView(&m_root); }
    [[nodiscard]] ValueView operator[](StringRef key) const noexcept KEEL_LIFETIMEBOUND { return root()[key]; }
    [[nodiscard]] ValueView operator[](usize index) const noexcept KEEL_LIFETIMEBOUND { return root()[index]; }

    [[nodiscard]] Result<ValueView, JsonError> at_pointer(StringRef json_pointer) const noexcept KEEL_LIFETIMEBOUND {
        return root().at_pointer(json_pointer);
    }

    [[nodiscard]] Arena& arena() noexcept { return m_arena; }
    [[nodiscard]] const Arena& arena() const noexcept { return m_arena; }

private:
    Arena m_arena;
    detail::Node m_root{};
};

[[nodiscard]] Result<Document, JsonError> parse(StringRef input, ParseOptions options = {},
                                                Allocator* upstream = nullptr);
[[nodiscard]] Result<ValueView, JsonError> parse_into(Arena& arena, StringRef input, ParseOptions options = {});
[[nodiscard]] Result<Document, JsonError> parse_file(StringRef path, ParseOptions options = {},
                                                     Allocator* upstream = nullptr);

} // namespace keel::json
