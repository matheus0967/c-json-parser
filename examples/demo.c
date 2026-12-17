#include "json.h"

#include <stdio.h>
#include <stdlib.h>

int main(void) {
    const char *doc =
        "{\"name\":\"Matheus Garcia\",\"role\":\"AI student\","
        "\"skills\":[\"C\",\"Python\",\"SQL\",\"n8n\"],"
        "\"projects\":[{\"name\":\"MACSE\",\"agents\":8},"
        "{\"name\":\"neural-network-c\",\"accuracy\":98.17}],"
        "\"available\":true,\"note\":\"caf\\u00e9 \\ud83d\\ude00\"}";

    JsonError err;
    JsonValue *root = json_parse(doc, &err);
    if (root == NULL) {
        printf("Parse error at byte %zu: %s\n", err.offset, err.message);
        return 1;
    }

    printf("Name:  %s\n", json_string(json_object_get(root, "name")));
    printf("Role:  %s\n", json_string(json_object_get(root, "role")));

    const JsonValue *skills = json_object_get(root, "skills");
    printf("Skills (%zu):", json_array_size(skills));
    for (size_t i = 0; i < json_array_size(skills); i++)
        printf(" %s", json_string(json_array_get(skills, i)));
    printf("\n");

    const JsonValue *projects = json_object_get(root, "projects");
    for (size_t i = 0; i < json_array_size(projects); i++) {
        const JsonValue *p = json_array_get(projects, i);
        printf("Project: %s\n", json_string(json_object_get(p, "name")));
    }
    const JsonValue *nn = json_array_get(projects, 1);
    printf("neural-network-c accuracy: %.2f%%\n",
           json_number(json_object_get(nn, "accuracy")));
    printf("Note (UTF-8): %s\n", json_string(json_object_get(root, "note")));

    char *round_trip = json_stringify(root);
    printf("\nStringified back:\n%s\n", round_trip);
    free(round_trip);
    json_free(root);

    /* Error reporting demo */
    JsonValue *bad = json_parse("{\"a\": [1, 2,]}", &err);
    printf("\nInvalid input rejected: %s (byte %zu)\n",
           bad ? "NOT REJECTED (bug)" : err.message, err.offset);
    json_free(bad);
    return 0;
}
