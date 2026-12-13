#include "keel/json.h"

#include "keel/arena.h"
#include "keel/format.h"
#include "keel/fs.h"
#include "keel/math.h"
#include "keel/string.h"

using namespace keel;
using namespace keel::json;

namespace {

i32 g_tests_passed = 0;
i32 g_tests_failed = 0;

#define TEST_CHECK(cond)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            keel::eprintln("FAIL: {} ({}:{})", #cond, __FILE__, __LINE__);                                             \
            ++g_tests_failed;                                                                                          \
        } else {                                                                                                       \
            ++g_tests_passed;                                                                                          \
        }                                                                                                              \
    } while (0)

void test_scalars_and_numbers() {
    {
        auto doc = parse("null");
        TEST_CHECK(doc.is_ok());
        TEST_CHECK(doc->root().is_null());
        TEST_CHECK(doc->root().exists());
        TEST_CHECK(!doc->root().as_bool().has_value());
    }
    {
        auto t = parse("  true \n\t ");
        auto f = parse("false");
        TEST_CHECK(t.is_ok() && t->root().is_bool() && t->root().bool_or(false) == true);
        TEST_CHECK(f.is_ok() && f->root().is_bool() && f->root().bool_or(true) == false);
    }
    {
        auto zero = parse("0");
        auto neg_zero = parse("-0");
        auto neg_zero_flt = parse("-0.0");
        TEST_CHECK(zero.is_ok() && zero->root().is_int() && zero->root().i64_or(-1) == 0);
        TEST_CHECK(neg_zero.is_ok() && neg_zero->root().is_int() && neg_zero->root().i64_or(-1) == 0);
        TEST_CHECK(neg_zero_flt.is_ok() && neg_zero_flt->root().is_double() && neg_zero_flt->root().f64_or(1.0) == 0.0);
    }
    {
        // Exact 64-bit integer boundaries (i64 min, i64 max, u64 max, > u64 max -> f64)
        auto imin = parse("-9223372036854775808");
        auto imax = parse("9223372036854775807");
        auto ubig = parse("18446744073709551615");
        auto huge = parse("100000000000000000000");

        TEST_CHECK(imin.is_ok() && imin->root().is_int());
        TEST_CHECK(imin->root().as_i64() == Limits<i64>::kMin);
        TEST_CHECK(!imin->root().as_u64().has_value());
        TEST_CHECK(!imin->root().as_i32().has_value());

        TEST_CHECK(imax.is_ok() && imax->root().is_int());
        TEST_CHECK(imax->root().as_i64() == Limits<i64>::kMax);
        TEST_CHECK(imax->root().as_u64() == as<u64>(Limits<i64>::kMax));

        TEST_CHECK(ubig.is_ok() && ubig->root().is_uint());
        TEST_CHECK(ubig->root().as_u64() == Limits<u64>::kMax);
        TEST_CHECK(!ubig->root().as_i64().has_value());

        TEST_CHECK(huge.is_ok() && huge->root().is_double());
        TEST_CHECK(abs(huge->root().f64_or() - 1e20) < 1e6);
    }
    {
        // Strict RFC 8259 number rejections
        TEST_CHECK(parse("01").is_err() && parse("01").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("-01").is_err() && parse("-01").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("+1").is_err());
        TEST_CHECK(parse(".5").is_err());
        TEST_CHECK(parse("1.").is_err() && parse("1.").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("-").is_err() && parse("-").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("1e").is_err() && parse("1e").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("1e+").is_err() && parse("1e+").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("1e-").is_err() && parse("1e-").error().code == JsonErrorCode::InvalidNumber);
        TEST_CHECK(parse("1e500").is_err() && parse("1e500").error().code == JsonErrorCode::NumberOverflow);
        TEST_CHECK(parse("-1e500").is_err() && parse("-1e500").error().code == JsonErrorCode::NumberOverflow);
        TEST_CHECK(parse("NaN").is_err());
        TEST_CHECK(parse("Infinity").is_err());
        TEST_CHECK(parse("-Infinity").is_err());

        // Opt-in NaN / Infinity
        ParseOptions nan_opts{};
        nan_opts.allow_nan_inf = true;
        auto nan_doc = parse("[NaN, Infinity, -Infinity]", nan_opts);
        TEST_CHECK(nan_doc.is_ok());
        TEST_CHECK(is_nan(nan_doc->root()[0u].f64_or()));
        TEST_CHECK(is_inf(nan_doc->root()[1u].f64_or()) && nan_doc->root()[1u].f64_or() > 0.0);
        TEST_CHECK(is_inf(nan_doc->root()[2u].f64_or()) && nan_doc->root()[2u].f64_or() < 0.0);
    }
}

void test_strings_and_unicode() {
    {
        auto doc = parse("\"hello \\\"world\\\" \\\\ \\/ \\b \\f \\n \\r \\t end\"");
        TEST_CHECK(doc.is_ok());
        TEST_CHECK(doc->root().str_or() == "hello \"world\" \\ / \b \f \n \r \t end");
    }
    {
        // UTF-16 surrogate pair \uD83D\uDE80 -> U+1F680 (🚀 = F0 9F 9A 80) and Cyrillic \u041F\u0440\u0438\u0432\u0435\u0442
        auto rocket = parse("\"\\uD83D\\uDE80 \\u041F\\u0440\\u0438\\u0432\\u0435\\u0442\"");
        TEST_CHECK(rocket.is_ok());
        TEST_CHECK(rocket->root().str_or() == "\xF0\x9F\x9A\x80 \xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82");
    }
    {
        // Embedded NUL via \u0000
        auto nul_doc = parse("\"a\\u0000b\"");
        TEST_CHECK(nul_doc.is_ok());
        const StringRef s = nul_doc->root().str_or();
        TEST_CHECK(s.size() == 3u && s[0] == 'a' && s[1] == '\0' && s[2] == 'b');
    }
    {
        // Reject lone surrogates, invalid escapes, unescaped control chars, invalid UTF-8
        auto lone_hi = parse("\"\\uD800\"");
        auto lone_hi_followed = parse("\"\\uD800abc\"");
        auto bad_pair = parse("\"\\uD800\\u0041\"");
        auto lone_lo = parse("\"\\uDC00\"");
        TEST_CHECK(lone_hi.is_err() && lone_hi.error().code == JsonErrorCode::LoneSurrogate);
        TEST_CHECK(lone_hi_followed.is_err() && lone_hi_followed.error().code == JsonErrorCode::LoneSurrogate);
        TEST_CHECK(bad_pair.is_err() && bad_pair.error().code == JsonErrorCode::LoneSurrogate);
        TEST_CHECK(lone_lo.is_err() && lone_lo.error().code == JsonErrorCode::LoneSurrogate);

        auto bad_hex = parse("\"\\u12G4\"");
        TEST_CHECK(bad_hex.is_err() && bad_hex.error().code == JsonErrorCode::InvalidUnicodeEscape);

        auto bad_esc = parse("\"\\x41\"");
        TEST_CHECK(bad_esc.is_err() && bad_esc.error().code == JsonErrorCode::InvalidStringEscape);

        auto raw_tab = parse("\"hello\tworld\"");
        auto raw_nl = parse("\"hello\nworld\"");
        TEST_CHECK(raw_tab.is_err() && raw_tab.error().code == JsonErrorCode::UnescapedControlChar);
        TEST_CHECK(raw_nl.is_err() && raw_nl.error().code == JsonErrorCode::UnescapedControlChar);

        const char bad_utf8[] = {'"', '\xFF', '\xFE', '"'};
        auto utf8_err = parse(StringRef(bad_utf8, 4u));
        TEST_CHECK(utf8_err.is_err() && utf8_err.error().code == JsonErrorCode::InvalidUtf8);
    }
}

void test_views_chaining_and_pointer() {
    const StringRef sample = R"({
        "name": "Nord",
        "version": 2,
        "scales": [1.0, 1.25, 1.5],
        "palette": {
            "accent": "#88C0D0",
            "dark": true
        },
        "a/b": "slash_val",
        "m~n": "tilde_val",
        "": "empty_key"
    })";

    auto doc = parse(sample);
    TEST_CHECK(doc.is_ok());

    const ValueView root = doc->root();
    TEST_CHECK(root.is_object());
    TEST_CHECK(root["name"].str_or() == "Nord");
    TEST_CHECK(root["version"].i32_or() == 2);
    TEST_CHECK(root["scales"].size() == 3u);
    TEST_CHECK(abs(root["scales"][1u].f32_or() - 1.25f) < 1e-6f);
    TEST_CHECK(root["palette"]["accent"].str_or() == "#88C0D0");
    TEST_CHECK(root["palette"]["dark"].bool_or() == true);

    // Safe absent chaining — never crashes or throws
    const ValueView missing = root["nonexistent"]["deep"][42u]["leaf"];
    TEST_CHECK(!missing.exists());
    TEST_CHECK(missing.is_absent());
    TEST_CHECK(missing.kind() == Kind::Absent);
    TEST_CHECK(missing.str_or("fallback") == "fallback");
    TEST_CHECK(missing.i32_or(99) == 99);
    TEST_CHECK(missing.f32_or(3.5f) == 3.5f);
    TEST_CHECK(missing.bool_or(true) == true);
    TEST_CHECK(missing.array_or_empty().empty());
    TEST_CHECK(missing.object_or_empty().empty());

    // RFC 6901 JSON Pointer
    TEST_CHECK(doc->at_pointer("").is_ok() && doc->at_pointer("").value() == root);
    TEST_CHECK(doc->at_pointer("/palette/accent").value().str_or() == "#88C0D0");
    TEST_CHECK(doc->at_pointer("/scales/2").value().f64_or() == 1.5);
    TEST_CHECK(doc->at_pointer("/a~1b").value().str_or() == "slash_val");
    TEST_CHECK(doc->at_pointer("/m~0n").value().str_or() == "tilde_val");
    TEST_CHECK(doc->at_pointer("/").value().str_or() == "empty_key");
    TEST_CHECK(!doc->at_pointer("/scales/99").value().exists());
    TEST_CHECK(!doc->at_pointer("/scales/-").value().exists());

    // Invalid RFC 6901 JSON Pointers
    TEST_CHECK(doc->at_pointer("no_leading_slash").is_err());
    TEST_CHECK(doc->at_pointer("/scales/01").is_err());
    TEST_CHECK(doc->at_pointer("/scales/abc").is_err());
    TEST_CHECK(doc->at_pointer("/m~2n").is_err());
    TEST_CHECK(doc->at_pointer("/m~").is_err());

    // Duplicate keys in ObjectView use last-wins semantics
    auto dup = parse(R"({"k": 1, "k": 2, "other": 3})");
    TEST_CHECK(dup.is_ok());
    TEST_CHECK(dup->root()["k"].i32_or() == 2);
}

void test_jsonc_bom_errors_and_depth() {
    const StringRef jsonc_text = "\xEF\xBB\xBF" R"(
        // Leading line comment
        {
            /* Block comment
               spanning lines */
            "accent": "#FF6B6B", // inline comment
            "list": [1, 2, 3,],
        }
    )";

    TEST_CHECK(parse(jsonc_text, ParseOptions::strict()).is_err());

    auto doc = parse(jsonc_text, ParseOptions::jsonc());
    TEST_CHECK(doc.is_ok());
    TEST_CHECK(doc->root()["accent"].str_or() == "#FF6B6B");
    TEST_CHECK(doc->root()["list"].size() == 3u);
    TEST_CHECK(doc->root()["list"][2u].i32_or() == 3);

    // Error line/column reporting
    const StringRef bad_multiline = "{\n  \"a\": 1,\n  \"b\": @\n}";
    auto err_res = parse(bad_multiline);
    TEST_CHECK(err_res.is_err());
    TEST_CHECK(err_res.error().code == JsonErrorCode::UnexpectedToken);
    TEST_CHECK(err_res.error().line == 3u);
    TEST_CHECK(err_res.error().column == 8u);
    TEST_CHECK(!err_res.error().message().empty());

    // Trailing content
    auto trail = parse("{\"a\": 1} extra");
    TEST_CHECK(trail.is_err() && trail.error().code == JsonErrorCode::TrailingContent);

    // Trailing comma rejected in strict mode
    auto tc_arr = parse("[1, 2,]");
    auto tc_obj = parse("{\"a\": 1,}");
    TEST_CHECK(tc_arr.is_err() && tc_arr.error().code == JsonErrorCode::TrailingComma);
    TEST_CHECK(tc_obj.is_err() && tc_obj.error().code == JsonErrorCode::TrailingComma);

    // Max nesting depth guard
    ParseOptions shallow{};
    shallow.max_depth = 4u;
    TEST_CHECK(parse("[[[[]]]]", shallow).is_ok());
    auto deep_err = parse("[[[[[]]]]]", shallow);
    TEST_CHECK(deep_err.is_err() && deep_err.error().code == JsonErrorCode::MaxDepthExceeded);

    // parse_into external Arena rewinds cleanly on failure
    Arena arena(64u * 1024u);
    auto v1 = parse_into(arena, R"({"ok": [10, 20]})");
    TEST_CHECK(v1.is_ok() && v1.value()["ok"][1u].i32_or() == 20);
    const usize used_after_ok = arena.used();
    auto v_fail = parse_into(arena, R"({"broken": [1, 2, )");
    TEST_CHECK(v_fail.is_err());
    TEST_CHECK(arena.used() == used_after_ok);
}

void test_mutable_value_writer_and_files() {
    Value root = Value::object();
    root["theme"] = "Nord";
    root["fontScale"] = 1.125;
    root["dark"] = true;
    root["nothing"] = nullptr;

    Value arr = Value::array();
    arr.push_back(10);
    arr.push_back(20u);
    arr.push_back("hello\nworld");
    root["items"] = keel::move(arr);

    root["nested"]["x"] = -42;
    root["nested"]["y"] = 99;
    TEST_CHECK(root["nested"].contains("x"));
    TEST_CHECK(root["nested"].erase("x") == true);
    TEST_CHECK(!root["nested"].contains("x"));
    TEST_CHECK(root["nested"]["y"].i32_or() == 99);

    const Value cloned = root.clone();
    TEST_CHECK(cloned == root);

    // Compact + Pretty round-trip
    const String compact_str = to_string(root, WriteOptions::compact());
    const String pretty_str = to_string(root, WriteOptions::pretty_print(2u));
    TEST_CHECK(!compact_str.contains('\n'));
    TEST_CHECK(pretty_str.contains("\n  \"theme\": \"Nord\""));

    auto reparsed_doc = parse(pretty_str.as_ref());
    TEST_CHECK(reparsed_doc.is_ok());
    TEST_CHECK(root == reparsed_doc->root());

    auto reparsed_val = parse_value(compact_str.as_ref());
    TEST_CHECK(reparsed_val.is_ok());
    TEST_CHECK(reparsed_val.value() == root);

    // Order-independent object equality
    auto obj_a = parse(R"({"a": 1, "b": 2.0, "c": [true, "x"]})");
    auto obj_b = parse(R"({"c": [true, "x"], "b": 2, "a": 1.0})");
    TEST_CHECK(obj_a.is_ok() && obj_b.is_ok());
    TEST_CHECK(obj_a->root() == obj_b->root());

    // Writer non-ASCII escaping & solidus escaping
    String escaped_out;
    WriteOptions esc_opts{};
    esc_opts.escape_non_ascii = true;
    esc_opts.escape_solidus = true;
    {
        Writer w(escaped_out, esc_opts);
        w.begin_object();
        w.field("path", "a/b");
        w.field("emoji", "\xF0\x9F\x9A\x80");
        w.end_object();
        w.finish();
    }
    TEST_CHECK(escaped_out.contains("\\/"));
    TEST_CHECK(escaped_out.contains("\\ud83d\\ude80"));
    auto esc_roundtrip = parse(escaped_out.as_ref());
    TEST_CHECK(esc_roundtrip.is_ok());
    TEST_CHECK(esc_roundtrip->root()["path"].str_or() == "a/b");
    TEST_CHECK(esc_roundtrip->root()["emoji"].str_or() == "\xF0\x9F\x9A\x80");

    // Atomic file I/O round-trip
    auto tmp_dir = fs_create_temp_dir("keel_json_test_");
    TEST_CHECK(tmp_dir.is_ok());
    if (tmp_dir.is_ok()) {
        const PathBuf file_path = path_join_buf(tmp_dir->as_ref(), "config.json");
        WriteOptions file_opts = WriteOptions::pretty_print(2u);
        file_opts.trailing_newline = true;
        const Error werr = write_file_atomic(file_path.as_ref(), root, file_opts);
        TEST_CHECK(werr.is_ok());

        auto file_doc = parse_file(file_path.as_ref());
        TEST_CHECK(file_doc.is_ok());
        if (file_doc.is_ok()) {
            TEST_CHECK(file_doc->root() == root);
        }
        keel::discard(fs_remove_all(tmp_dir->as_ref()));
    }
}

void test_self_move_indexed_objects_offsets_and_float_types() {
    // 1. Self-subtree move-assignment & self-aliasing safety in mutable Value
    {
        Value root = Value::object();
        root["nested"]["answer"] = 42;
        root["nested"]["text"] = "survived self-subtree move";
        root["other"] = "discarded";

        root = keel::move(root["nested"]);
        TEST_CHECK(root.is_object());
        TEST_CHECK(root["answer"].i32_or() == 42);
        TEST_CHECK(root["text"].str_or() == "survived self-subtree move");

        Value arr = Value::array();
        arr.push_back("first_element_payload_long_enough_to_allocate");
        arr.push_back(99);
        arr.push_back(keel::move(arr[0u]));
        TEST_CHECK(arr.size() == 3u);
        TEST_CHECK(arr[2u].str_or() == "first_element_payload_long_enough_to_allocate");

        arr = keel::move(arr[2u]);
        TEST_CHECK(arr.is_string() && arr.str_or() == "first_element_payload_long_enough_to_allocate");
    }

    // 2. Large object (>= 16 keys) O(1) Arena hash index + duplicate-key last-wins + O(N) reversed equality
    {
        String json_fwd;
        String json_rev;
        {
            Writer wf(json_fwd);
            wf.begin_object();
            for (i32 i = 0; i < 2000; ++i) {
                const FixedString<32u> k = format_fixed<32u>("key_{}", i);
                wf.field(k.as_ref(), i * 3);
            }
            // Duplicate override on an existing indexed key
            wf.field("key_42", 999999);
            wf.end_object();
            wf.finish();

            Writer wr(json_rev);
            wr.begin_object();
            for (i32 i = 1999; i >= 0; --i) {
                const FixedString<32u> k = format_fixed<32u>("key_{}", i);
                wr.field(k.as_ref(), (i == 42) ? 999999 : (i * 3));
            }
            wr.end_object();
            wr.finish();
        }

        auto doc_fwd = parse(json_fwd.as_ref());
        auto doc_rev = parse(json_rev.as_ref());
        TEST_CHECK(doc_fwd.is_ok() && doc_rev.is_ok());

        const ObjectView obj_fwd = doc_fwd->root().object_or_empty();
        TEST_CHECK(obj_fwd.is_indexed());
        TEST_CHECK(obj_fwd["key_0"].i32_or(-1) == 0);
        TEST_CHECK(obj_fwd["key_42"].i32_or(-1) == 999999);
        TEST_CHECK(obj_fwd["key_1999"].i32_or(-1) == 1999 * 3);
        TEST_CHECK(!obj_fwd["key_missing"].exists());
        TEST_CHECK(doc_fwd->root() == doc_rev->root());
    }

    // 3. Exact source_offset(), ValueView::error_at(), and zero-heap JsonError::format()
    {
        const StringRef src = "{\n  \"ok\": 123,\n  \"nested\": {\n    \"badEnum\": \"Sharpp\"\n  }\n}";
        auto doc = parse(src);
        TEST_CHECK(doc.is_ok());
        const ValueView bad_val = doc->root()["nested"]["badEnum"];
        TEST_CHECK(bad_val.exists());
        const JsonError schema_err = bad_val.error_at(JsonErrorCode::InvalidLiteral, src);
        TEST_CHECK(schema_err.line == 4u);
        TEST_CHECK(schema_err.column == 16u);
        const FixedString<128u> formatted_diag = schema_err.format();
        TEST_CHECK(formatted_diag.as_ref() == "line 4, column 16: invalid literal");
    }

    // 4. Strict Kind::Double(14.0) vs Kind::Int(14) type preservation across Writer -> Parser round-trip
    {
        Value typed = Value::object();
        typed["intVal"] = 14;
        typed["fltVal"] = 14.0;
        const String dumped = to_string(typed);
        TEST_CHECK(dumped.contains("\"intVal\":14"));
        TEST_CHECK(dumped.contains("\"fltVal\":14.0"));
        auto reparsed = parse(dumped.as_ref());
        TEST_CHECK(reparsed.is_ok());
        TEST_CHECK(reparsed->root()["intVal"].is_int());
        TEST_CHECK(reparsed->root()["fltVal"].is_double());
    }
}

} // namespace

int main() {
    test_scalars_and_numbers();
    test_strings_and_unicode();
    test_views_chaining_and_pointer();
    test_jsonc_bom_errors_and_depth();
    test_mutable_value_writer_and_files();
    test_self_move_indexed_objects_offsets_and_float_types();

    if (g_tests_failed != 0) {
        keel::eprintln("{} keel::json test check(s) FAILED ({} passed)", g_tests_failed, g_tests_passed);
        return 1;
    }
    keel::println("All {} keel::json test checks passed.", g_tests_passed);
    return 0;
}
