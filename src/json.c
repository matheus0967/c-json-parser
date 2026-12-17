#include "json.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct JsonValue {
    JsonType type;
    union {
        int boolean;
        double number;
        char *string;
        struct {
            JsonValue **items;
            size_t count;
            size_t capacity;
        } array;
        struct {
            char **keys;
            JsonValue **values;
            size_t count;
            size_t capacity;
        } object;
    } u;
};

/* ---------------- parser state ---------------- */

typedef struct {
    const char *start;
    const char *p;
    JsonError *err;
} Parser;

static JsonValue *parse_value(Parser *ps, int depth);

static JsonValue *fail(Parser *ps, const char *message) {
    if (ps->err != NULL) {
        ps->err->offset = (size_t)(ps->p - ps->start);
        ps->err->message = message;
    }
    return NULL;
}

static JsonValue *new_value(JsonType type) {
    JsonValue *v = calloc(1, sizeof(JsonValue));
    if (v != NULL) v->type = type;
    return v;
}

void json_free(JsonValue *v) {
    if (v == NULL) return;
    if (v->type == JSON_STRING) {
        free(v->u.string);
    } else if (v->type == JSON_ARRAY) {
        for (size_t i = 0; i < v->u.array.count; i++) json_free(v->u.array.items[i]);
        free(v->u.array.items);
    } else if (v->type == JSON_OBJECT) {
        for (size_t i = 0; i < v->u.object.count; i++) {
            free(v->u.object.keys[i]);
            json_free(v->u.object.values[i]);
        }
        free(v->u.object.keys);
        free(v->u.object.values);
    }
    free(v);
}

static void skip_ws(Parser *ps) {
    while (*ps->p == ' ' || *ps->p == '\t' || *ps->p == '\n' || *ps->p == '\r')
        ps->p++;
}

/* ---------------- strings ---------------- */

/* Growable byte buffer used while decoding a string. */
typedef struct {
    char *data;
    size_t len;
    size_t capacity;
} Buffer;

static int buf_put(Buffer *b, const char *bytes, size_t n) {
    if (b->len + n + 1 > b->capacity) {
        size_t cap = b->capacity ? b->capacity * 2 : 32;
        while (cap < b->len + n + 1) cap *= 2;
        char *grown = realloc(b->data, cap);
        if (grown == NULL) return 0;
        b->data = grown;
        b->capacity = cap;
    }
    memcpy(b->data + b->len, bytes, n);
    b->len += n;
    b->data[b->len] = '\0';
    return 1;
}

static int buf_put_utf8(Buffer *b, unsigned cp) {
    char out[4];
    size_t n;
    if (cp < 0x80) {
        out[0] = (char)cp; n = 1;
    } else if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F)); n = 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F)); n = 3;
    } else {
        out[0] = (char)(0xF0 | (cp >> 18));
        out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[3] = (char)(0x80 | (cp & 0x3F)); n = 4;
    }
    return buf_put(b, out, n);
}

static int parse_hex4(Parser *ps, unsigned *out) {
    unsigned value = 0;
    for (int i = 0; i < 4; i++) {
        char c = ps->p[i];
        value <<= 4;
        if (c >= '0' && c <= '9') value |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') value |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') value |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    ps->p += 4;
    *out = value;
    return 1;
}

/* Parse a string literal; ps->p points at the opening quote.
 * Returns a malloc'd UTF-8 string or NULL (error recorded). */
static char *parse_string_raw(Parser *ps) {
    Buffer b = {NULL, 0, 0};
    ps->p++; /* opening quote */
    for (;;) {
        unsigned char c = (unsigned char)*ps->p;
        if (c == '"') {
            ps->p++;
            if (b.data == NULL) { /* empty string */
                b.data = malloc(1);
                if (b.data != NULL) b.data[0] = '\0';
            }
            return b.data;
        }
        if (c == '\0') {
            free(b.data);
            fail(ps, "unterminated string");
            return NULL;
        }
        if (c < 0x20) {
            free(b.data);
            fail(ps, "control character in string");
            return NULL;
        }
        if (c != '\\') {
            if (!buf_put(&b, ps->p, 1)) { free(b.data); fail(ps, "out of memory"); return NULL; }
            ps->p++;
            continue;
        }
        ps->p++; /* backslash */
        char esc = *ps->p;
        const char *simple = NULL;
        switch (esc) {
            case '"':  simple = "\""; break;
            case '\\': simple = "\\"; break;
            case '/':  simple = "/";  break;
            case 'b':  simple = "\b"; break;
            case 'f':  simple = "\f"; break;
            case 'n':  simple = "\n"; break;
            case 'r':  simple = "\r"; break;
            case 't':  simple = "\t"; break;
            case 'u': {
                ps->p++;
                unsigned cp;
                if (!parse_hex4(ps, &cp)) {
                    free(b.data); fail(ps, "invalid \\u escape"); return NULL;
                }
                if (cp >= 0xD800 && cp <= 0xDBFF) {
                    /* High surrogate: a low surrogate must follow. */
                    if (ps->p[0] != '\\' || ps->p[1] != 'u') {
                        free(b.data); fail(ps, "unpaired high surrogate"); return NULL;
                    }
                    ps->p += 2;
                    unsigned low;
                    if (!parse_hex4(ps, &low) || low < 0xDC00 || low > 0xDFFF) {
                        free(b.data); fail(ps, "unpaired high surrogate"); return NULL;
                    }
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                    free(b.data); fail(ps, "unpaired low surrogate"); return NULL;
                }
                if (!buf_put_utf8(&b, cp)) { free(b.data); fail(ps, "out of memory"); return NULL; }
                continue;
            }
            default:
                free(b.data);
                fail(ps, "invalid escape sequence");
                return NULL;
        }
        if (!buf_put(&b, simple, 1)) { free(b.data); fail(ps, "out of memory"); return NULL; }
        ps->p++;
    }
}

/* ---------------- numbers ---------------- */

static JsonValue *parse_number(Parser *ps) {
    const char *start = ps->p;
    if (*ps->p == '-') ps->p++;
    if (*ps->p == '0') {
        ps->p++;
        if (isdigit((unsigned char)*ps->p))
            return fail(ps, "leading zeros are not allowed in numbers");
    } else if (*ps->p >= '1' && *ps->p <= '9') {
        while (isdigit((unsigned char)*ps->p)) ps->p++;
    } else {
        return fail(ps, "invalid number");
    }
    if (*ps->p == '.') {
        ps->p++;
        if (!isdigit((unsigned char)*ps->p))
            return fail(ps, "digit required after decimal point");
        while (isdigit((unsigned char)*ps->p)) ps->p++;
    }
    if (*ps->p == 'e' || *ps->p == 'E') {
        ps->p++;
        if (*ps->p == '+' || *ps->p == '-') ps->p++;
        if (!isdigit((unsigned char)*ps->p))
            return fail(ps, "digit required in exponent");
        while (isdigit((unsigned char)*ps->p)) ps->p++;
    }
    char *end = NULL;
    double value = strtod(start, &end);
    if (end != ps->p || !isfinite(value))
        return fail(ps, "number out of range");
    JsonValue *v = new_value(JSON_NUMBER);
    if (v == NULL) return fail(ps, "out of memory");
    v->u.number = value;
    return v;
}

/* ---------------- literals, arrays, objects ---------------- */

static JsonValue *parse_literal(Parser *ps, const char *word, JsonType type, int boolean) {
    size_t n = strlen(word);
    if (strncmp(ps->p, word, n) != 0)
        return fail(ps, "invalid literal");
    ps->p += n;
    JsonValue *v = new_value(type);
    if (v == NULL) return fail(ps, "out of memory");
    v->u.boolean = boolean;
    return v;
}

static int array_push(JsonValue *arr, JsonValue *item) {
    if (arr->u.array.count == arr->u.array.capacity) {
        size_t cap = arr->u.array.capacity ? arr->u.array.capacity * 2 : 8;
        JsonValue **grown = realloc(arr->u.array.items, cap * sizeof(*grown));
        if (grown == NULL) return 0;
        arr->u.array.items = grown;
        arr->u.array.capacity = cap;
    }
    arr->u.array.items[arr->u.array.count++] = item;
    return 1;
}

static int object_push(JsonValue *obj, char *key, JsonValue *value) {
    if (obj->u.object.count == obj->u.object.capacity) {
        size_t cap = obj->u.object.capacity ? obj->u.object.capacity * 2 : 8;
        char **keys = realloc(obj->u.object.keys, cap * sizeof(*keys));
        if (keys == NULL) return 0;
        obj->u.object.keys = keys;
        JsonValue **values = realloc(obj->u.object.values, cap * sizeof(*values));
        if (values == NULL) return 0;
        obj->u.object.values = values;
        obj->u.object.capacity = cap;
    }
    obj->u.object.keys[obj->u.object.count] = key;
    obj->u.object.values[obj->u.object.count] = value;
    obj->u.object.count++;
    return 1;
}

static JsonValue *parse_array(Parser *ps, int depth) {
    JsonValue *arr = new_value(JSON_ARRAY);
    if (arr == NULL) return fail(ps, "out of memory");
    ps->p++; /* [ */
    skip_ws(ps);
    if (*ps->p == ']') { ps->p++; return arr; }
    for (;;) {
        JsonValue *item = parse_value(ps, depth + 1);
        if (item == NULL) { json_free(arr); return NULL; }
        if (!array_push(arr, item)) {
            json_free(item); json_free(arr);
            return fail(ps, "out of memory");
        }
        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == ']') { ps->p++; return arr; }
        json_free(arr);
        return fail(ps, "expected ',' or ']' in array");
    }
}

static JsonValue *parse_object(Parser *ps, int depth) {
    JsonValue *obj = new_value(JSON_OBJECT);
    if (obj == NULL) return fail(ps, "out of memory");
    ps->p++; /* { */
    skip_ws(ps);
    if (*ps->p == '}') { ps->p++; return obj; }
    for (;;) {
        skip_ws(ps);
        if (*ps->p != '"') {
            json_free(obj);
            return fail(ps, "object key must be a string");
        }
        char *key = parse_string_raw(ps);
        if (key == NULL) { json_free(obj); return NULL; }
        skip_ws(ps);
        if (*ps->p != ':') {
            free(key); json_free(obj);
            return fail(ps, "expected ':' after object key");
        }
        ps->p++;
        JsonValue *value = parse_value(ps, depth + 1);
        if (value == NULL) { free(key); json_free(obj); return NULL; }
        if (!object_push(obj, key, value)) {
            free(key); json_free(value); json_free(obj);
            return fail(ps, "out of memory");
        }
        skip_ws(ps);
        if (*ps->p == ',') { ps->p++; continue; }
        if (*ps->p == '}') { ps->p++; return obj; }
        json_free(obj);
        return fail(ps, "expected ',' or '}' in object");
    }
}

static JsonValue *parse_value(Parser *ps, int depth) {
    if (depth > JSON_MAX_DEPTH)
        return fail(ps, "maximum nesting depth exceeded");
    skip_ws(ps);
    switch (*ps->p) {
        case '{': return parse_object(ps, depth);
        case '[': return parse_array(ps, depth);
        case '"': {
            char *s = parse_string_raw(ps);
            if (s == NULL) return NULL;
            JsonValue *v = new_value(JSON_STRING);
            if (v == NULL) { free(s); return fail(ps, "out of memory"); }
            v->u.string = s;
            return v;
        }
        case 't': return parse_literal(ps, "true", JSON_BOOL, 1);
        case 'f': return parse_literal(ps, "false", JSON_BOOL, 0);
        case 'n': return parse_literal(ps, "null", JSON_NULL, 0);
        default:
            if (*ps->p == '-' || isdigit((unsigned char)*ps->p))
                return parse_number(ps);
            return fail(ps, "unexpected character");
    }
}

JsonValue *json_parse(const char *text, JsonError *err) {
    if (err != NULL) { err->offset = 0; err->message = NULL; }
    if (text == NULL) {
        if (err != NULL) err->message = "input is NULL";
        return NULL;
    }
    Parser ps = {text, text, err};
    JsonValue *v = parse_value(&ps, 0);
    if (v == NULL) return NULL;
    skip_ws(&ps);
    if (*ps.p != '\0') {
        json_free(v);
        return fail(&ps, "trailing characters after document");
    }
    return v;
}

/* ---------------- accessors ---------------- */

JsonType json_type(const JsonValue *v) { return v ? v->type : JSON_NULL; }
int json_is_null(const JsonValue *v) { return v == NULL || v->type == JSON_NULL; }
int json_bool(const JsonValue *v) { return (v && v->type == JSON_BOOL) ? v->u.boolean : 0; }
double json_number(const JsonValue *v) { return (v && v->type == JSON_NUMBER) ? v->u.number : 0.0; }
const char *json_string(const JsonValue *v) { return (v && v->type == JSON_STRING) ? v->u.string : NULL; }

size_t json_array_size(const JsonValue *v) {
    return (v && v->type == JSON_ARRAY) ? v->u.array.count : 0;
}

const JsonValue *json_array_get(const JsonValue *v, size_t index) {
    if (!v || v->type != JSON_ARRAY || index >= v->u.array.count) return NULL;
    return v->u.array.items[index];
}

size_t json_object_size(const JsonValue *v) {
    return (v && v->type == JSON_OBJECT) ? v->u.object.count : 0;
}

const JsonValue *json_object_get(const JsonValue *v, const char *key) {
    if (!v || v->type != JSON_OBJECT || key == NULL) return NULL;
    /* Last duplicate key wins, matching most JSON libraries. */
    for (size_t i = v->u.object.count; i-- > 0;)
        if (strcmp(v->u.object.keys[i], key) == 0)
            return v->u.object.values[i];
    return NULL;
}

const char *json_object_key(const JsonValue *v, size_t index) {
    if (!v || v->type != JSON_OBJECT || index >= v->u.object.count) return NULL;
    return v->u.object.keys[index];
}

const JsonValue *json_object_value(const JsonValue *v, size_t index) {
    if (!v || v->type != JSON_OBJECT || index >= v->u.object.count) return NULL;
    return v->u.object.values[index];
}

/* ---------------- stringify ---------------- */

static int write_string(Buffer *b, const char *s) {
    if (!buf_put(b, "\"", 1)) return 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        const char *esc = NULL;
        switch (*p) {
            case '"':  esc = "\\\""; break;
            case '\\': esc = "\\\\"; break;
            case '\b': esc = "\\b"; break;
            case '\f': esc = "\\f"; break;
            case '\n': esc = "\\n"; break;
            case '\r': esc = "\\r"; break;
            case '\t': esc = "\\t"; break;
            default: break;
        }
        if (esc != NULL) {
            if (!buf_put(b, esc, 2)) return 0;
        } else if (*p < 0x20) {
            char tmp[8];
            int n = snprintf(tmp, sizeof(tmp), "\\u%04x", *p);
            if (!buf_put(b, tmp, (size_t)n)) return 0;
        } else {
            if (!buf_put(b, (const char *)p, 1)) return 0;
        }
    }
    return buf_put(b, "\"", 1);
}

static int write_value(Buffer *b, const JsonValue *v) {
    char tmp[40];
    switch (v->type) {
        case JSON_NULL: return buf_put(b, "null", 4);
        case JSON_BOOL: return v->u.boolean ? buf_put(b, "true", 4) : buf_put(b, "false", 5);
        case JSON_NUMBER: {
            /* Integers print without a decimal point; %.17g round-trips doubles. */
            if (v->u.number == (double)(long long)v->u.number &&
                fabs(v->u.number) < 9.0e15)
                snprintf(tmp, sizeof(tmp), "%lld", (long long)v->u.number);
            else {
                /* Shortest form that round-trips: try %.15g, fall back to %.17g. */
                snprintf(tmp, sizeof(tmp), "%.15g", v->u.number);
                if (strtod(tmp, NULL) != v->u.number)
                    snprintf(tmp, sizeof(tmp), "%.17g", v->u.number);
            }
            return buf_put(b, tmp, strlen(tmp));
        }
        case JSON_STRING: return write_string(b, v->u.string);
        case JSON_ARRAY: {
            if (!buf_put(b, "[", 1)) return 0;
            for (size_t i = 0; i < v->u.array.count; i++) {
                if (i > 0 && !buf_put(b, ",", 1)) return 0;
                if (!write_value(b, v->u.array.items[i])) return 0;
            }
            return buf_put(b, "]", 1);
        }
        case JSON_OBJECT: {
            if (!buf_put(b, "{", 1)) return 0;
            for (size_t i = 0; i < v->u.object.count; i++) {
                if (i > 0 && !buf_put(b, ",", 1)) return 0;
                if (!write_string(b, v->u.object.keys[i])) return 0;
                if (!buf_put(b, ":", 1)) return 0;
                if (!write_value(b, v->u.object.values[i])) return 0;
            }
            return buf_put(b, "}", 1);
        }
    }
    return 0;
}

char *json_stringify(const JsonValue *v) {
    if (v == NULL) return NULL;
    Buffer b = {NULL, 0, 0};
    if (!write_value(&b, v)) {
        free(b.data);
        return NULL;
    }
    return b.data;
}
