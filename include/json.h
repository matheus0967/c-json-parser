#ifndef JSON_H
#define JSON_H

#include <stddef.h>

/* A small JSON parser in pure C11. No dependencies.
 *
 * Parse a document with json_parse(), read values through the accessors,
 * serialize back with json_stringify(), and release everything with
 * json_free(). Nesting deeper than JSON_MAX_DEPTH is rejected so hostile
 * input cannot overflow the stack.
 */

#define JSON_MAX_DEPTH 128

typedef enum {
    JSON_NULL,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT
} JsonType;

typedef struct JsonValue JsonValue;

typedef struct {
    size_t offset;          /* byte offset where parsing failed */
    const char *message;    /* static description of the error */
} JsonError;

/* Parse a NUL-terminated JSON document. Returns NULL on error and, when
 * err is not NULL, fills it with the failure offset and message. */
JsonValue *json_parse(const char *text, JsonError *err);

void json_free(JsonValue *value);

/* Serialize back to a malloc'd JSON string (caller frees). Compact form.
 * Returns NULL on allocation failure. */
char *json_stringify(const JsonValue *value);

JsonType json_type(const JsonValue *value);
int json_is_null(const JsonValue *value);

/* Scalar accessors: return the value, or a neutral default (0 / NULL)
 * when the type does not match. */
int json_bool(const JsonValue *value);
double json_number(const JsonValue *value);
const char *json_string(const JsonValue *value);

/* Array accessors. */
size_t json_array_size(const JsonValue *value);
const JsonValue *json_array_get(const JsonValue *value, size_t index);

/* Object accessors. Duplicate keys: the last one wins on lookup. */
size_t json_object_size(const JsonValue *value);
const JsonValue *json_object_get(const JsonValue *value, const char *key);
const char *json_object_key(const JsonValue *value, size_t index);
const JsonValue *json_object_value(const JsonValue *value, size_t index);

#endif
