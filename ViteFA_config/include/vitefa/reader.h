/* Reading settings that a vitefa agent keeps in shared memory on this machine.
 *
 * No function here talks to an agent or a server, takes a lock that another process could hold, or writes to the
 * shared memory. All functions can be used from several threads with the same handle, except the ones that close or
 * release it. A child process can go on using the handles after fork(), also if other threads were reading at that
 * moment. Texts are UTF-8 and end with a zero byte that is not counted in their length.
 */
#ifndef VITEFA_READER_H
#define VITEFA_READER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(__GNUC__)
#define VITEFA_API __attribute__((visibility("default")))
#else
#define VITEFA_API
#endif

typedef enum vitefa_result {
  VITEFA_OK = 0,
  VITEFA_NOT_FOUND = 1,   /* there is no such setting */
  VITEFA_UNREADABLE = 2,  /* the shared memory file is missing, damaged or not from an agent */
  VITEFA_NO_FIT = 3,      /* the text is not a number or boolean, or the buffer is too small */
  VITEFA_TIMEOUT = 4,     /* nothing has changed */
  VITEFA_INVALID = 5,     /* wrong argument */
  VITEFA_NO_MEMORY = 6
} vitefa_result;

typedef enum vitefa_type { VITEFA_STRING = 0, VITEFA_JSON = 1, VITEFA_LIST = 2, VITEFA_MAP = 3 } vitefa_type;

typedef struct vitefa_reader vitefa_reader;
typedef struct vitefa_snapshot vitefa_snapshot;

typedef struct vitefa_value {
  const char* text;
  size_t length;
  vitefa_type type;
  uint64_t revision; /* of the environment when this setting was changed for the last time */
} vitefa_value;

typedef struct vitefa_state {
  char environment[129];
  int exists;             /* 0: the environment was deleted or not created yet; there are no settings then */
  uint64_t identity;      /* differs if an environment was deleted and created again under the same name */
  uint64_t revision;
  size_t settings;
  int connected;          /* whether the agent has a server; one that was killed leaves the last answer, see contact_age */
  int64_t last_contact;   /* milliseconds since 1970 (UTC) of the last sign of life of a server, 0: never */
  int64_t contact_age;    /* milliseconds since then, not disturbed by changes of the clock, -1: never */
} vitefa_state;

/* Text for a result, and the details of the last failure in this thread. */
VITEFA_API const char* vitefa_result_text(vitefa_result result);
VITEFA_API const char* vitefa_last_error(void);

/* Opens /dev/shm/vitefa-ENVIRONMENT or the given file. The agent must have published something already.
 * In a directory where other users can put files, which /dev/shm is, the file must belong to root, to the user `vitefa`
 * or to the user of this program; otherwise the result is VITEFA_UNREADABLE. */
VITEFA_API vitefa_result vitefa_open(const char* environment, vitefa_reader** reader);
VITEFA_API vitefa_result vitefa_open_file(const char* path, vitefa_reader** reader);
VITEFA_API void vitefa_close(vitefa_reader* reader);

/* Copies the newest value of one setting into the buffer. `value` may be null; otherwise it describes the setting and
 * its text points to the buffer. If the buffer is too small, the result is VITEFA_NO_FIT, value->length tells how many
 * bytes are needed without the zero byte, and the buffer is empty. */
VITEFA_API vitefa_result vitefa_get(vitefa_reader* reader, const char* name, char* buffer, size_t size, vitefa_value* value);

/* Newest value as integer, floating point number or boolean ("true", "false"). In every case except VITEFA_OK the
 * target gets the given default value, and the result tells why. Nothing may stand before or after the number. */
VITEFA_API vitefa_result vitefa_get_int(vitefa_reader* reader, const char* name, int64_t fallback, int64_t* target);
VITEFA_API vitefa_result vitefa_get_double(vitefa_reader* reader, const char* name, double fallback, double* target);
VITEFA_API vitefa_result vitefa_get_bool(vitefa_reader* reader, const char* name, int fallback, int* target);

/* A snapshot shows one revision for as long as it is held, whatever the agent does meanwhile. Names and texts from it
 * stay valid until it is released, also after the reader was closed. */
VITEFA_API vitefa_result vitefa_snapshot_take(vitefa_reader* reader, vitefa_snapshot** snapshot);
VITEFA_API void vitefa_snapshot_release(vitefa_snapshot* snapshot);
VITEFA_API uint64_t vitefa_snapshot_revision(const vitefa_snapshot* snapshot);
VITEFA_API size_t vitefa_snapshot_count(const vitefa_snapshot* snapshot);
VITEFA_API vitefa_result vitefa_snapshot_get(const vitefa_snapshot* snapshot, const char* name, vitefa_value* value);
/* The settings in the order of their names. */
VITEFA_API vitefa_result vitefa_snapshot_at(const vitefa_snapshot* snapshot, size_t index, const char** name, vitefa_value* value);

/* 1 if the newest revision is not this one, otherwise 0. Opens no file and makes no system call while nothing has
 * changed. An environment that was deleted and created again starts with revision 0; compare vitefa_state.identity if
 * that matters. */
VITEFA_API int vitefa_changed_since(vitefa_reader* reader, uint64_t revision);
/* Sleeps until the newest revision is not this one (VITEFA_OK) or the time is over (VITEFA_TIMEOUT). A negative time
 * waits without limit. */
VITEFA_API vitefa_result vitefa_wait(vitefa_reader* reader, uint64_t revision, int milliseconds);

VITEFA_API vitefa_result vitefa_get_state(vitefa_reader* reader, vitefa_state* state);

#ifdef __cplusplus
}
#endif

#endif
