/* Texts for people: versions, names and messages. */
#include "internal.h"

const char *tok_version(void)
{
    return TOK_VERSION;
}

const char *tok_status_text(tok_status status)
{
    switch (status) {
    case TOK_OK: return "success";
    case TOK_NOT_FOUND: return "nothing found";
    case TOK_ERR_ARGUMENT: return "invalid argument";
    case TOK_ERR_MEMORY: return "out of memory";
    case TOK_ERR_RULES: return "mistake in the language table";
    case TOK_ERR_INDEX: return "index out of range";
    case TOK_ERR_TYPE: return "unknown token type";
    case TOK_ERR_EMPTY: return "a token cannot be empty";
    case TOK_ERR_BUFFER: return "the buffer is too small";
    case TOK_ERR_OUTPUT: return "cannot write to the stream";
    }
    return "unknown status";
}

const char *tok_type_name(int type)
{
    static const char *const names[TOK_TYPE_COUNT] = {
        "comment",   "preprocessor", "operator", "number",   "string",
        "separator", "type",         "keyword",  "function", "variable",
    };

    return type >= 0 && type < TOK_TYPE_COUNT ? names[type] : NULL;
}

const char *problem_text(tok_problem problem)
{
    switch (problem) {
    case TOK_PROBLEM_NONE: break;
    case TOK_UNTERMINATED_STRING: return "unterminated string";
    case TOK_UNTERMINATED_COMMENT: return "unterminated comment";
    case TOK_UNTERMINATED_RAW_STRING: return "unterminated raw string";
    case TOK_UNTERMINATED_TEMPLATE: return "unterminated template";
    case TOK_UNTERMINATED_REGEX: return "unterminated regular expression";
    case TOK_UNKNOWN_CHARACTER: return "unknown character";
    case TOK_MALFORMED_NUMBER: return "malformed number";
    }
    return "no problem";
}

static const char *group_name(tok_rule_group group)
{
    switch (group) {
    case TOK_RULES_NONE: break;
    case TOK_RULES_COMMENTS: return "comments";
    case TOK_RULES_DIRECTIVES: return "directives";
    case TOK_RULES_STRINGS: return "strings";
    case TOK_RULES_PATTERNS: return "patterns";
    case TOK_RULES_NUMBERS: return "numbers";
    case TOK_RULES_EXCEPTIONS: return "exceptions";
    case TOK_RULES_OPERATORS: return "operators";
    case TOK_RULES_SEPARATORS: return "separators";
    case TOK_RULES_TYPES: return "types";
    case TOK_RULES_KEYWORDS: return "keywords";
    case TOK_RULES_REGEX: return "regex";
    }
    return "rules";
}

static const char *reason_text(tok_rule_reason reason)
{
    switch (reason) {
    case TOK_RULE_FINE: break;
    case TOK_RULE_MISSING_LIST: return "there is a count but no list";
    case TOK_RULE_EMPTY_ENTRY: return "empty entry";
    case TOK_RULE_SPACE_FIRST: return "white space at the start can never match";
    case TOK_RULE_NOT_A_NAME: return "not a whole name";
    case TOK_RULE_BAD_TYPE: return "unknown token type";
    case TOK_RULE_NO_CLOSE: return "string without closing mark";
    case TOK_RULE_NO_PREFIX: return "a prefix is required but none is listed";
    case TOK_RULE_BAD_CODE_OPEN:
        return "the opening of code must end with {, and { and } must be separators";
    case TOK_RULE_NOT_LISTED: return "the text is no listed operator or separator";
    case TOK_RULE_OPEN_CLASS: return "[ without ]";
    case TOK_RULE_BAD_RANGE: return "bad range in [ ]";
    case TOK_RULE_OPEN_GROUP: return "( without )";
    case TOK_RULE_CLOSED_GROUP: return ") without (";
    case TOK_RULE_NO_OPERAND: return "nothing to repeat";
    case TOK_RULE_BAD_COUNT: return "bad repeat count";
    case TOK_RULE_BAD_ESCAPE: return "unknown escape";
    case TOK_RULE_MATCHES_EMPTY: return "the pattern matches the empty text";
    case TOK_RULE_TOO_LARGE: return "the pattern is too large";
    }
    return "no mistake";
}

size_t tok_rule_error_text(const tok_rule_error *error, char *buffer, size_t capacity)
{
    int length;

    if (error == NULL)
        length = snprintf(buffer, capacity, "%s", reason_text(TOK_RULE_FINE));
    else if (error->in_pattern)
        length = snprintf(buffer, capacity, "%s[%zu], position %zu: %s", group_name(error->group),
                          error->index, error->position, reason_text(error->reason));
    else
        length = snprintf(buffer, capacity, "%s[%zu]: %s", group_name(error->group), error->index,
                          reason_text(error->reason));
    return length < 0 ? 0 : (size_t)length;
}
