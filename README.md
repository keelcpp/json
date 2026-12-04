# keel::json

Fast, strict RFC 8259 + JSONC C++20 JSON parser, immutable arena-backed DOM (`Document` / `ValueView`), mutable DOM (`Value`), RFC 6901 JSON Pointer, and streaming `Writer` built exclusively on [`keel`](https://github.com/keelcpp/keel).

## SAST Tools

[![PVS-Studio](https://img.shields.io/badge/PVS--Studio-SAST%20Verified-01a8e5?style=for-the-badge)](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source)

[PVS-Studio](https://pvs-studio.com/pvs-studio/?utm_source=website&utm_medium=github&utm_campaign=open_source) - static code analyzer for Enterprise (C, C++, C#, Go, and Java) and Web (JS and TS) development.

## Features

- **Zero STL** in headers and implementation (`keel::*` types, containers, UTF-8, numbers, and filesystem I/O only).
- **Zero exceptions / RTTI required** (`Result<Document, JsonError>` with 1-based `line`, `column`, and byte `offset`; tested under `-fno-exceptions -fno-rtti`).
- **Dual-mode architecture**:
  - `Document` / `parse_into(Arena&, ...)` + `ValueView`: contiguous `keel::Arena` storage with safe absent-value chaining (`doc["theme"]["palette"]["accent"].str_or("#3B82F6")`).
  - `Value`: owned mutable DOM (`Value::object()`, `Value::array()`, `operator[]`, `erase`, `clone`, order-independent `operator==`).
  - `Writer`: zero-overhead streaming serializer (compact & pretty-printed, lossless shortest round-trip floats via `keel::format_f64_to`, UTF-16 surrogate escaping, atomic file writes via `write_file_atomic`).
- **First-class JSONC support**: `ParseOptions::jsonc()` enables `//` and `/* ... */` comments, trailing commas in arrays/objects, and UTF-8 BOM handling for human-edited configuration and theme files.

## Quick Example

```cpp
#include <keel/json.h>

using namespace keel;
using namespace keel::json;

Result<void, JsonError> load_config(StringRef path) {
    auto doc = parse_file(path, ParseOptions::jsonc());
    if (doc.is_err()) return doc.error();

    const ValueView root = doc->root();
    const StringRef preset = root["preset"].str_or("Dark");
    const f32 scale = root["ui"]["fontScale"].f32_or(1.0f);
    (void)preset;
    (void)scale;
    return {};
}
```

## License

Zero-Clause BSD (`0BSD`).
