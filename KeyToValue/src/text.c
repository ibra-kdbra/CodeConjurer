/* Texts for people: versions, statuses and diagnostics. */
#include "internal.h"

#include <stdio.h>

const char *k2v_version(void)
{
    return K2V_VERSION;
}

const char *k2v_status_text(k2v_status status)
{
    switch (status) {
    case K2V_OK: return "success";
    case K2V_ERR_ARGUMENT: return "invalid argument";
    case K2V_ERR_MEMORY: return "out of memory";
    case K2V_ERR_NO_KEY: return "key not found";
    case K2V_ERR_KIND: return "the value is of the other kind (scalar or array)";
    case K2V_ERR_NOT_NUMBER: return "the value is not a number";
    case K2V_ERR_NOT_BOOL: return "the value is neither true nor false";
    case K2V_ERR_RANGE: return "the number is out of range";
    case K2V_ERR_INDEX: return "the array has no item with this index";
    case K2V_ERR_BAD_KEY:
        return "a key must not be empty, start with a space or #, end with a space or an "
               "unpaired backslash, or contain a line break or an unescaped = or \"";
    case K2V_ERR_BAD_TEXT:
        return "raw text must not contain a line break, an unescaped \" or an unpaired final "
               "backslash";
    case K2V_ERR_EMPTY_ITEM: return "an array cannot hold empty items";
    case K2V_ERR_SYNTAX: return "malformed line";
    case K2V_ERR_FILE_MISSING: return "no such file";
    case K2V_ERR_FILE_ACCESS: return "permission denied";
    case K2V_ERR_FILE_DIRECTORY: return "is a directory";
    case K2V_ERR_FILE_OPEN: return "cannot open file";
    case K2V_ERR_FILE_READ: return "cannot read file";
    case K2V_ERR_FILE_WRITE: return "cannot write file";
    case K2V_ERR_SIZE: return "the text is larger than allowed";
    }
    return "unknown status";
}

static const char *issue_text(k2v_issue issue)
{
    switch (issue) {
    case K2V_ISSUE_NONE: return "no problem";
    case K2V_ISSUE_NO_EQUALS: return "missing '=' after the key";
    case K2V_ISSUE_EMPTY_KEY: return "missing key before '='";
    case K2V_ISSUE_QUOTE_IN_KEY: return "unescaped '\"' in the key";
    case K2V_ISSUE_NO_VALUE: return "missing value after '='";
    case K2V_ISSUE_UNQUOTED_VALUE: return "the value must start with '\"' or '['";
    case K2V_ISSUE_OPEN_STRING: return "missing closing '\"'";
    case K2V_ISSUE_TRAILING_TEXT: return "unexpected text after the value";
    case K2V_ISSUE_OPEN_ARRAY: return "missing ']'";
    case K2V_ISSUE_UNQUOTED_ITEM: return "array items must be quoted and separated by commas";
    case K2V_ISSUE_NO_COMMA: return "missing ',' between array items";
    case K2V_ISSUE_EMPTY_ITEM: return "empty array item";
    case K2V_ISSUE_EXTRA_COMMA: return "',' without an array item next to it";
    case K2V_ISSUE_NESTED_ARRAY: return "arrays cannot be nested";
    case K2V_ISSUE_NUL_BYTE: return "NUL byte in the line";
    case K2V_ISSUE_REPEATED_KEY: return "repeated key";
    case K2V_ISSUE_TAB_AT_KEY_EDGE: return "key starts or ends with a tab";
    case K2V_ISSUE_ESCAPED_SPACE: return "the key ends with a backslash and a space";
    }
    return "unknown problem";
}

size_t k2v_diagnostic_text(const k2v_diagnostic *diagnostic, char *buffer, size_t capacity)
{
    int length;

    if (diagnostic == NULL)
        length = snprintf(buffer, capacity, "%s", issue_text(K2V_ISSUE_NONE));
    else if (diagnostic->issue == K2V_ISSUE_REPEATED_KEY)
        length = snprintf(buffer, capacity, "repeated key, the entry in line %zu is used",
                          diagnostic->first_line);
    else
        length = snprintf(buffer, capacity, "%s", issue_text(diagnostic->issue));
    return length < 0 ? 0 : (size_t)length;
}

size_t k2v_diagnostic_count(const k2v_doc *doc)
{
    return doc == NULL ? 0 : doc->diagnostic_count;
}

k2v_status k2v_diagnostic_at(const k2v_doc *doc, size_t index, k2v_diagnostic *diagnostic)
{
    if (doc == NULL || diagnostic == NULL)
        return K2V_ERR_ARGUMENT;
    if (index >= doc->diagnostic_count)
        return K2V_ERR_INDEX;
    *diagnostic = doc->diagnostics[index];
    return K2V_OK;
}
