#include "arguments.h"

#include "number.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

/* Longest part of a value that a message repeats, in bytes. */
#define SHOWN 60

void arguments_start(struct arguments *arguments, int count, char **values,
                     const struct option_form *forms, int form_count)
{
    *arguments = (struct arguments){ count, values, forms, form_count, 1, NULL };
}

/* Characters that change the direction of the text around them. They could make a
 * message read differently from what it says. */
static bool turns_text(wchar_t character)
{
    return character == 0x061C || character == 0x200E || character == 0x200F
        || (character >= 0x202A && character <= 0x202E) || (character >= 0x2066 && character <= 0x2069);
}

void printable_text(const char *text, char *result, int size)
{
    mbstate_t state = { 0 };
    int used = 0;

    while (*text != '\0') {
        wchar_t character;
        size_t length = mbrtowc(&character, text, strlen(text), &state);

        if (length == (size_t)-1 || length == (size_t)-2) {
            memset(&state, 0, sizeof state);
            ++text;
            continue;
        }
        if (iswprint((wint_t)character) && !iswcntrl((wint_t)character) && !turns_text(character)) {
            if (used + (int)length + 4 > size) {
                memcpy(result + used, "...", 3);
                used += 3;
                break;
            }
            memcpy(result + used, text, length);
            used += (int)length;
        }
        text += length;
    }
    result[used] = '\0';
}

void problem_with(struct problem *problem, const struct option_form *form, const char *value,
                  const char *wrong)
{
    char shown[SHOWN + 4];

    printable_text(value, shown, sizeof shown);
    snprintf(problem->text, sizeof problem->text, "--%s: %s %s (%s)", form->name,
             value[0] == '\0'   ? "an empty value"
             : shown[0] == '\0' ? "a value without visible characters"
                                : shown,
             wrong, form->allowed);
}

static void not_expected(struct problem *problem, const char *what, const char *text,
                         const char *reason)
{
    char shown[SHOWN + 4];

    printable_text(text, shown, sizeof shown);
    snprintf(problem->text, sizeof problem->text, "%s%s%s", what, shown, reason);
}

/* The value of an option that has none attached: the next argument. */
static const char *following(struct arguments *arguments)
{
    return arguments->next < arguments->count ? arguments->values[arguments->next++] : NULL;
}

static int missing(const struct option_form *form, struct problem *problem)
{
    snprintf(problem->text, sizeof problem->text, "--%s: the value is missing (%s)", form->name,
             form->allowed);
    return ARGUMENTS_WRONG;
}

static int next_letter(struct arguments *arguments, const char **value, struct problem *problem)
{
    char letter = *arguments->letters++;

    for (int i = 0; i < arguments->form_count; ++i) {
        const struct option_form *form = &arguments->forms[i];
        if (form->letter != letter)
            continue;
        if (form->allowed == NULL) {
            if (*arguments->letters == '\0')
                arguments->letters = NULL;
            return i;
        }
        *value = *arguments->letters != '\0' ? arguments->letters : following(arguments);
        arguments->letters = NULL;
        return *value != NULL ? i : missing(form, problem);
    }
    /* Shown with everything after it, which may be the rest of one character. */
    not_expected(problem, "unknown option -", arguments->letters - 1, "");
    return ARGUMENTS_WRONG;
}

static int next_name(struct arguments *arguments, const char *name, const char **value,
                     struct problem *problem)
{
    size_t length = strcspn(name, "=");

    for (int i = 0; i < arguments->form_count; ++i) {
        const struct option_form *form = &arguments->forms[i];
        if (strlen(form->name) != length || strncmp(form->name, name, length) != 0)
            continue;
        if (form->allowed == NULL) {
            if (name[length] == '\0')
                return i;
            snprintf(problem->text, sizeof problem->text, "--%s: takes no value", form->name);
            return ARGUMENTS_WRONG;
        }
        *value = name[length] == '=' ? name + length + 1 : following(arguments);
        return *value != NULL ? i : missing(form, problem);
    }
    not_expected(problem, "unknown option --", name, "");
    return ARGUMENTS_WRONG;
}

int arguments_next(struct arguments *arguments, const char **value, struct problem *problem)
{
    *value = NULL;
    if (arguments->letters != NULL)
        return next_letter(arguments, value, problem);
    if (arguments->next >= arguments->count)
        return ARGUMENTS_END;

    const char *argument = arguments->values[arguments->next++];
    if (argument[0] == '-' && argument[1] == '-' && argument[2] != '\0')
        return next_name(arguments, argument + 2, value, problem);
    if (argument[0] == '-' && argument[1] != '\0' && argument[1] != '-') {
        arguments->letters = argument + 1;
        return next_letter(arguments, value, problem);
    }
    if (strcmp(argument, "--") == 0) { /* the end of the options; nothing may follow */
        argument = following(arguments);
        if (argument == NULL)
            return ARGUMENTS_END;
    }
    not_expected(problem, "surplus argument ", argument, "; only options are allowed");
    return ARGUMENTS_WRONG;
}

static bool good(enum number_result result, const char *kind, const struct option_form *form,
                 const char *value, struct problem *problem)
{
    switch (result) {
    case NUMBER_GOOD:
        return true;
    case NUMBER_WRONG:
        problem_with(problem, form, value, kind);
        break;
    case NUMBER_TOO_SMALL:
        problem_with(problem, form, value, "is too small");
        break;
    case NUMBER_TOO_LARGE:
        problem_with(problem, form, value, "is too large");
        break;
    }
    return false;
}

bool value_whole(const struct option_form *form, const char *value, uint64_t least, uint64_t most,
                 uint64_t *number, struct problem *problem)
{
    return good(number_whole(value, least, most, number), "is not a whole number", form, value,
                problem);
}

bool value_decimal(const struct option_form *form, const char *value, uint64_t least,
                   uint64_t most, uint64_t *number, struct problem *problem)
{
    return good(number_decimal(value, least, most, number), "is not a number", form, value, problem);
}

/* Copies the part of a value before a separator, so that it can be read alone. */
static bool number_part(const char *text, size_t length, int most, int *result)
{
    char part[24];
    uint64_t number;

    if (length >= sizeof part)
        return false;
    memcpy(part, text, length);
    part[length] = '\0';
    if (number_whole(part, 1, (uint64_t)most, &number) != NUMBER_GOOD)
        return false;
    *result = (int)number;
    return true;
}

bool value_size(const struct option_form *form, const char *value, int most, int *columns,
                int *rows, struct problem *problem)
{
    size_t length = strcspn(value, "x");

    if (value[length] == 'x' && number_part(value, length, most, columns)
        && number_part(value + length + 1, strlen(value + length + 1), most, rows))
        return true;
    problem_with(problem, form, value, "is not a size");
    return false;
}
