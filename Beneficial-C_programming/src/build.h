/* Compiles and links a request, and finds out what the result depends on. */
#ifndef BUILD_H
#define BUILD_H

#include "place.h"
#include "record.h"
#include "request.h"

/* Returns the path of the program in the private directory, or null if the compiler or the linker found an error. */
char *build_program(const struct request *request, const struct place *place, struct record *record);

/* The name under which the program of a request is stored: a digest of everything that is known before compiling. */
void request_key(const struct request *request, char key[41]);

#endif
