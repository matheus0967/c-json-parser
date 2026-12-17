#include "json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0;
static int failures = 0;

#define CHECK(cond, name) do { \
    checks++; \
    if (cond) { printf("ok %d - %s\n", checks, name); } \
    else { failures++; printf("FAIL %d - %s (line %d)\n", checks, name, __LINE__); } \
} while (0)

static int approx(double a, double b) { return fabs(a - b) < 1e-9; }

static void expect_invalid(const char *text, const char *name) {
    JsonError err;
    JsonValue *v = json_parse(text, &err);
    CHECK(v == NULL && err.message != NULL, name);
    json_free(v);
}

int main(void) {
    JsonError err;

    /* --- scalars --- */
    JsonValue *v = json_parse("null", &err);
    CHECK(v && json_is_null(v), "parse null");
    json_free(v);

    v = json_parse("true", &err);
    CHECK(v && json_type(v) == JSON_BOOL && json_bool(v) == 1, "parse true");
    json_free(v);

    v = json_parse("  -12.5e2  ", &err);
    CHECK(v && approx(json_number(v), -1250.0), "parse number with exponent and whitespace");
    json_free(v);

    v = json_parse("0", &err);
    CHECK(v && approx(json_number(v), 0.0), "parse zero");
    json_free(v);

    /* --- strings --- */
    v = json_parse("\"a\\nb\\t\\\"c\\\\d\\/e\"", &err);
    CHECK(v && strcmp(json_string(v), "a\nb\t\"c\\d/e") == 0, "string escapes");
    json_free(v);

    v = json_parse("\"caf\\u00e9\"", &err); /* café */
    CHECK(v && strcmp(json_string(v), "caf\xc3\xa9") == 0, "unicode escape to UTF-8");
    json_free(v);

    v = json_parse("\"\\ud83d\\ude00\"", &err); /* 😀 surrogate pair */
    CHECK(v && strcmp(json_string(v), "\xf0\x9f\x98\x80") == 0, "surrogate pair to UTF-8");
    json_free(v);

    v = json_parse("\"\"", &err);
    CHECK(v && strcmp(json_string(v), "") == 0, "empty string");
    json_free(v);

    /* --- arrays and objects --- */
    v = json_parse("[1, \"two\", 3.0, null, [5]]", &err);
    CHECK(v && json_array_size(v) == 5, "array size");
    CHECK(v && approx(json_number(json_array_get(v, 0)), 1.0), "array element number");
    CHECK(v && strcmp(json_string(json_array_get(v, 1)), "two") == 0, "array element string");
    CHECK(v && json_array_get(v, 99) == NULL, "array out-of-range returns NULL");
    CHECK(v && approx(json_number(json_array_get(json_array_get(v, 4), 0)), 5.0), "nested array access");
    json_free(v);

    const char *doc =
        "{\"name\":\"Matheus\",\"age\":17,\"skills\":[\"C\",\"Python\",\"SQL\"],"
        "\"address\":{\"city\":\"Maracai\",\"country\":\"Brazil\"},\"active\":true}";
    v = json_parse(doc, &err);
    CHECK(v && json_object_size(v) == 5, "object size");
    CHECK(v && strcmp(json_string(json_object_get(v, "name")), "Matheus") == 0, "object string field");
    CHECK(v && approx(json_number(json_object_get(v, "age")), 17.0), "object number field");
    CHECK(v && json_array_size(json_object_get(v, "skills")) == 3, "object array field");
    CHECK(v && strcmp(json_string(json_object_get(json_object_get(v, "address"), "city")), "Maracai") == 0,
          "nested object access");
    CHECK(v && json_object_get(v, "missing") == NULL, "missing key returns NULL");

    /* --- stringify round-trip --- */
    char *out = v ? json_stringify(v) : NULL;
    CHECK(out && strcmp(out, doc) == 0, "stringify round-trip is byte-identical");
    JsonValue *v2 = out ? json_parse(out, &err) : NULL;
    CHECK(v2 && strcmp(json_string(json_object_get(v2, "name")), "Matheus") == 0,
          "re-parsed stringify output");
    free(out);
    json_free(v2);
    json_free(v);

    v = json_parse("{\"a\":1,\"a\":2}", &err);
    CHECK(v && approx(json_number(json_object_get(v, "a")), 2.0), "duplicate key: last wins");
    json_free(v);

    v = json_parse("[]", &err);
    CHECK(v && json_array_size(v) == 0, "empty array");
    json_free(v);

    v = json_parse("{}", &err);
    CHECK(v && json_object_size(v) == 0, "empty object");
    json_free(v);

    /* --- error position --- */
    v = json_parse("[1, x]", &err);
    CHECK(v == NULL && err.offset == 4, "error offset points at bad character");
    json_free(v);

    /* --- invalid inputs --- */
    expect_invalid("[1,2,]", "trailing comma in array rejected");
    expect_invalid("{\"a\":1,}", "trailing comma in object rejected");
    expect_invalid("0123", "leading zero rejected");
    expect_invalid("\"unterminated", "unterminated string rejected");
    expect_invalid("{} garbage", "trailing garbage rejected");
    expect_invalid("\"bad \\x escape\"", "bad escape rejected");
    expect_invalid("NaN", "NaN literal rejected");
    expect_invalid("Infinity", "Infinity literal rejected");
    expect_invalid("1e999", "number overflow rejected");
    expect_invalid("{a:1}", "unquoted key rejected");
    expect_invalid("{\"a\" 1}", "missing colon rejected");
    expect_invalid("[1 2]", "missing comma rejected");
    expect_invalid("\"line\nbreak\"", "raw control character in string rejected");
    expect_invalid("\"\\ud83d alone\"", "unpaired surrogate rejected");
    expect_invalid("", "empty input rejected");
    expect_invalid(NULL, "NULL input rejected");

    /* depth limit: 200 nested arrays must fail cleanly, not crash */
    char deep[512];
    memset(deep, '[', 200);
    memset(deep + 200, ']', 200);
    deep[400] = '\0';
    expect_invalid(deep, "nesting beyond depth limit rejected");

    /* moderate nesting still works */
    char ok_deep[256];
    memset(ok_deep, '[', 100);
    ok_deep[100] = '7';
    memset(ok_deep + 101, ']', 100);
    ok_deep[201] = '\0';
    v = json_parse(ok_deep, &err);
    CHECK(v != NULL, "100-deep nesting parses");
    json_free(v);

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
