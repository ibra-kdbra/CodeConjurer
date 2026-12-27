/* Reads a settings file, reports its problems and prints the changed file. */
#include <k2v/k2v.h>

#include <stdio.h>

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "server.k2v";
    k2v_doc *doc;
    k2v_error error;
    k2v_diagnostic problem;
    k2v_status status;
    const char *hosts[8];
    size_t host_count, i;
    char *greeting, *text;
    int port;

    if (k2v_load_file(path, NULL, &doc, &error) != K2V_OK) {
        fprintf(stderr, "%s: %s\n", path, k2v_status_text(error.status));
        return 1;
    }
    for (i = 0; k2v_diagnostic_at(doc, i, &problem) == K2V_OK; i++) {
        char message[128];

        k2v_diagnostic_text(&problem, message, sizeof message);
        fprintf(stderr, "%s:%zu:%zu: %s\n", path, problem.line, problem.column, message);
    }

    /* The exact way: every failure can be told apart. */
    status = k2v_get_int(doc, "port", &port);
    if (status != K2V_OK) {
        fprintf(stderr, "port: %s\n", k2v_status_text(status));
        k2v_doc_free(doc);
        return 1;
    }
    /* The short way: a default for everything that goes wrong. */
    printf("%s on port %d, timeout %g s, %s\n", k2v_string_or(doc, "name", "unnamed"), port,
           k2v_double_or(doc, "timeout", 10.0),
           k2v_bool_or(doc, "verbose", false) ? "verbose" : "quiet");

    if (k2v_get_strings(doc, "allow", hosts, 8, &host_count) == K2V_OK) {
        for (i = 0; i < host_count && i < 8; i++)
            printf("allow %s\n", hosts[i]);
    }
    if (k2v_get_decoded(doc, "greeting", &greeting, NULL) == K2V_OK) {
        printf("%s\n", greeting);
        k2v_free(greeting);
    }

    /* Comments, blank lines and spacing stay as they are. */
    if (k2v_set_int64(doc, "port", port + 1) == K2V_OK && k2v_write(doc, &text, NULL) == K2V_OK) {
        printf("----\n%s", text);
        k2v_free(text);
    }
    k2v_doc_free(doc);
    return 0;
}
