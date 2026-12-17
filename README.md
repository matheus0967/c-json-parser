# c-json-parser

A JSON parser from scratch in **pure C11** — no dependencies, two files
(`include/json.h` + `src/json.c`, ~560 lines total).

It parses the full JSON spec: null, booleans, numbers (with exponent),
strings (all escapes, `\uXXXX` including surrogate pairs decoded to UTF-8),
arrays, and nested objects. It also serializes back with `json_stringify()`
for round-trips.

## Quick start

```bash
make          # builds ./demo and ./test_json
./demo        # parse a document, read fields, stringify it back
make test     # 43 checks
```

On Windows with MinGW/MSYS2 the same Makefile works; or compile directly:

```powershell
gcc -Iinclude -std=c11 -O2 -Wall -Wextra examples\demo.c src\json.c -o demo.exe
.\demo.exe
```

## API example

```c
#include "json.h"
#include <stdio.h>
#include <stdlib.h>

int main(void) {
    JsonError err;
    JsonValue *root = json_parse("{\"name\":\"Matheus\",\"skills\":[\"C\",\"Python\"]}", &err);
    if (root == NULL) {
        printf("Parse error at byte %zu: %s\n", err.offset, err.message);
        return 1;
    }
    printf("Name: %s\n", json_string(json_object_get(root, "name")));
    const JsonValue *skills = json_object_get(root, "skills");
    for (size_t i = 0; i < json_array_size(skills); i++)
        printf("Skill: %s\n", json_string(json_array_get(skills, i)));

    char *out = json_stringify(root);   /* serialize back */
    printf("%s\n", out);
    free(out);
    json_free(root);                    /* frees the whole tree */
    return 0;
}
```

## What it rejects (with byte offset + message)

Trailing commas, leading zeros (`0123`), `NaN`/`Infinity` literals, numbers
that overflow double (`1e999`), unterminated strings, raw control characters
in strings, invalid escapes, unpaired surrogates, unquoted keys, missing
commas/colons, trailing garbage after the document, and nesting deeper than
128 levels (so hostile input can't overflow the stack).

## Design decisions

- **Recursive descent** — one function per grammar rule; the code mirrors
  the JSON spec (RFC 8259) and is meant to be read.
- **Depth limit 128** — checked before recursing, so `[[[[...` attacks fail
  with a clean error instead of a stack overflow.
- **Strings stored as UTF-8** — `\uXXXX` escapes and surrogate pairs are
  decoded at parse time; `json_string()` returns ready-to-print UTF-8.
- **Numbers as `double`** — validated against the JSON grammar first
  (leading zeros, bare `.`, empty exponents are rejected), then converted
  with `strtod`; non-finite results are rejected.
- **Error reporting** — `json_parse` returns `NULL` and fills a `JsonError`
  with the exact byte offset and a message.
- **Duplicate keys** — kept in order; lookup returns the last one, matching
  most JSON libraries.
- **Stringify** — compact output, proper escaping, integers without a
  decimal point, shortest round-tripping form for doubles.

## Honest limitations

- Numbers are `double` only — integers above 2^53 lose precision, and there
  is no arbitrary-precision or int64 mode.
- The whole document is parsed into a tree in memory; no streaming/SAX mode.
- Input must be a NUL-terminated string; embedded `\u0000` in strings is
  decoded but will truncate C-string accessors.
- Object lookup is linear scan — fine for config-sized documents, not for
  objects with tens of thousands of keys.
- Invalid UTF-8 bytes inside strings are passed through, not validated.

## Tests

43 checks covering scalars, escapes, unicode + surrogate pairs, nested
access, byte-identical stringify round-trip, error offsets, 16 invalid
inputs, and the depth limit. Verified with:

```bash
gcc -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror   # clean
# 43 checks, 0 failures
gcc -fsanitize=address,undefined ...                # clean, no leaks
```

## License

MIT — see [LICENSE](LICENSE).
