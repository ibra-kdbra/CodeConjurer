#include "words.h"

#define K FACE_KEYWORD
#define T FACE_TYPE
#define F FACE_FUNCTION
#define NUMBER_TYPES \
    "int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t intptr_t uintptr_t " \
    "intmax_t uintmax_t size_t ssize_t ptrdiff_t max_align_t "

static const struct word_group c_words[] = {
    {K, "break case continue default do else for goto if return switch while "
        "alignas alignof inline sizeof static_assert typeof typeof_unqual "
        "_Alignas _Alignof _Generic _Noreturn _Static_assert "
        "true false nullptr NULL"},
    {T, "auto bool char const constexpr double enum extern float int long register restrict short "
        "signed static struct thread_local typedef union unsigned void volatile "
        "_Atomic _BitInt _Bool _Complex _Decimal32 _Decimal64 _Decimal128 _Imaginary "
        "_Thread_local wchar_t char8_t char16_t char32_t FILE " NUMBER_TYPES},
    {0, NULL}};

static const struct word_group cpp_words[] = {
    {K, "break case catch co_await co_return co_yield continue default do else for goto if return "
        "switch throw try while "
        "alignas alignof and and_eq asm bitand bitor compl const_cast decltype delete dynamic_cast "
        "export false final import inline module new noexcept not not_eq nullptr operator or or_eq "
        "override private protected public reinterpret_cast requires sizeof static_assert "
        "static_cast this true typeid using xor xor_eq NULL"},
    {T, "auto bool char char8_t char16_t char32_t class concept const consteval constexpr "
        "constinit double enum explicit extern float friend int long mutable namespace register "
        "short signed static struct template thread_local typedef typename union unsigned virtual "
        "void volatile wchar_t " NUMBER_TYPES},
    {0, NULL}};

static const struct word_group csharp_words[] = {
    {K, "as await base break case catch checked continue default do else finally fixed for foreach "
        "goto if in is lock nameof new operator out params ref return sizeof stackalloc switch "
        "this throw try typeof unchecked unsafe using when while yield true false null "
        "abstract async explicit extern get implicit init internal override partial private "
        "protected public readonly required sealed set virtual volatile with where"},
    {T, "bool byte char class const decimal delegate double dynamic enum event file float int "
        "interface long namespace nint nuint object record sbyte short static string struct uint "
        "ulong ushort var void"},
    {0, NULL}};

static const struct word_group java_words[] = {
    {K, "assert break case catch continue default do else finally for goto if import instanceof "
        "new package return super switch this throw throws try when while yield true false null "
        "abstract extends implements native non-sealed permits private protected public sealed "
        "strictfp synchronized transient volatile"},
    {T, "boolean byte char class const double enum final float int interface long record short "
        "static var void _"},
    {0, NULL}};

/* Shared by JavaScript and TypeScript. */
#define JS_KEYWORDS \
    "as async await break case catch continue debugger default delete do else export extends " \
    "finally for from get if implements import in instanceof new of package private protected " \
    "public return set super switch this throw try typeof void while with yield " \
    "true false null undefined NaN Infinity "
#define JS_TYPES "class const enum function interface let static var "

static const struct word_group js_words[] = {{K, JS_KEYWORDS}, {T, JS_TYPES}, {0, NULL}};

static const struct word_group ts_words[] = {
    {K, JS_KEYWORDS "abstract accessor asserts infer is keyof out override readonly require "
                    "satisfies unique using"},
    {T, JS_TYPES "any bigint boolean declare global module namespace never number object string "
                 "symbol type unknown"},
    {0, NULL}};

static const struct word_group json_words[] = {{K, "true false null"}, {0, NULL}};

static const struct word_group make_words[] = {
    {K, "define else endef endif export ifdef ifeq ifndef ifneq include load override private "
        "sinclude undefine unexport vpath -include"},
    {0, NULL}};

static const struct word_group python_words[] = {
    {K, "and as assert async await break continue del elif else except finally for from if import "
        "in is not or pass raise return try while with yield None True False"},
    {T, "class def global lambda nonlocal "
        "bool bytearray bytes complex dict float frozenset int list memoryview object range set "
        "slice str tuple type"},
    {0, NULL}};

static const struct word_group shell_words[] = {
    {K, "case coproc do done elif else esac fi for function if in select then time until while "
        "break continue exit return shift"},
    {T, "alias declare export local readonly set typeset unset"},
    {0, NULL}};

/* Words that SQL:2016 reserves, and those of the statements that people write every day. */
static const struct word_group sql_words[] = {
    {K, "all allocate alter and any are as asensitive asymmetric at atomic authorization begin "
        "begin_frame begin_partition between both by call called cascaded case check close "
        "collate column commit condition connect constraint contains copy corresponding create "
        "cross cube current current_catalog current_default_transform_group current_path "
        "current_role current_row current_schema current_transform_group_for_type current_user "
        "cursor cycle day deallocate declare default define delete deref describe deterministic "
        "disconnect distinct drop dynamic each element else empty end end_frame end_partition "
        "equals escape except exec execute exists external false fetch filter for foreign "
        "frame_row free from full function get global grant group grouping groups having hold hour "
        "identity in indicator initial inner inout insensitive insert intersect into is join "
        "language large lateral leading left like like_regex local match match_number "
        "match_recognize matches member merge method minute modifies module month natural new no "
        "none not null of offset old omit on one only open or order out outer over overlaps "
        "parameter partition pattern per percent period portion precedes prepare primary "
        "procedure ptf range reads recursive ref references referencing release result return "
        "returns revoke right rollback rollup rows running savepoint scope scroll search second "
        "seek select sensitive session_user set show similar skip some specific specifictype sql "
        "sqlexception sqlstate sqlwarning start static submultiset subset succeeds symmetric "
        "system system_time system_user table tablesample then timezone_hour timezone_minute to "
        "trailing trigger true uescape union unique unknown update user using value values "
        "versioning when whenever where window with within without year "
        "add asc cascade desc explain first if index isolation key last level limit next nulls "
        "option read replace restrict role schema temporary transaction view work write"},
    {T, "array bigint binary blob boolean char character clob date dec decfloat decimal double "
        "float int integer interval json multiset national nchar nclob numeric precision real row "
        "smallint text time timestamp varbinary varchar varying"},
    {F, "abs acos array_agg array_max_cardinality asin atan avg cardinality cast ceil ceiling "
        "char_length character_length classifier coalesce collect convert corr cos cosh count "
        "covar_pop covar_samp cume_dist current_date current_time current_timestamp dense_rank "
        "every exp extract first_value floor fusion intersection json_array json_arrayagg "
        "json_exists json_object json_objectagg json_query json_table json_table_primitive "
        "json_value lag last_value lead listagg ln localtime localtimestamp log log10 lower max "
        "min mod normalize nth_value ntile nullif occurrences_regex octet_length overlay "
        "percent_rank percentile_cont percentile_disc position position_regex power rank "
        "regr_avgx regr_avgy regr_count regr_intercept regr_r2 regr_slope regr_sxx regr_sxy "
        "regr_syy row_number sin sinh sqrt stddev_pop stddev_samp substring substring_regex sum "
        "tan tanh translate translate_regex translation treat trim trim_array truncate unnest "
        "upper value_of var_pop var_samp width_bucket"},
    {0, NULL}};

static const struct word_group no_words[] = {{0, NULL}};

const struct word_group *words_of(enum dialect d)
{
    switch (d) {
    case LANG_C: return c_words;
    case LANG_CPP: return cpp_words;
    case LANG_CSHARP: return csharp_words;
    case LANG_JAVA: return java_words;
    case LANG_JS: return js_words;
    case LANG_JSON: return json_words;
    case LANG_MAKE: return make_words;
    case LANG_PYTHON: return python_words;
    case LANG_SHELL: return shell_words;
    case LANG_SQL: return sql_words;
    case LANG_TS: return ts_words;
    case LANG_MARKDOWN:
    case LANG_COUNT: break;
    }
    return no_words;
}
