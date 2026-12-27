/* Token boundaries, types, positions and problems, in all languages. See
 * check.h for the short notation of the expected tokens. */
#include "check.h"

typedef struct token_row {
    const char *source, *expected;
} token_row;

static void check_rows(const char *language, const token_row *rows, size_t count)
{
    tok_rules *rules = rules_of(tok_language_by_name(language));
    size_t i;

    for (i = 0; i < count; i++)
        check_tokens(rules, rows[i].source, rows[i].expected);
    tok_rules_free(&rules);
}

#define CHECK_ROWS(language, rows) check_rows(language, rows, TOK_COUNT(rows))

/* ---- Where tokens begin and end ---- */

static const token_row boundaries[] = {
    { "a1=b2;", "V:a1 O:= V:b2 X:;" },
    { "int x = 5", "T:int _ V:x _ O:= _ N:5" },
    { "a-1;", "V:a O:- N:1 X:;" },
    { "x.5;", "V:x N:.5 X:;" },
    { "a=-1;", "V:a O:= O:- N:1 X:;" },
    { "a&&!b", "V:a O:&& O:! V:b" },
    { "a*(b+c)", "V:a O:* X:( V:b O:+ V:c X:)" },
    { "if (x) (y)", "K:if _ X:( V:x X:) _ X:( V:y X:)" },
    { "f(a, b) ;", "F:f X:( V:a X:, _ V:b X:) _ X:;" },
    { "a[i];", "V:a X:[ V:i X:] X:;" },
    { "/*a*//*b*/c", "C:/*a*/ C:/*b*/ V:c" },
    { "IF Int", "V:IF _ V:Int" },
    { "/*open a", "C!:/*open~a" },
    { "1e5;", "N:1e5 X:;" },
    { "\"a\"\"b\"", "S:\"a\" S:\"b\"" },
    { "\"open\nint x;", "S!:\"open _ T:int _ V:x X:;" },
    /* Whole names only. */
    { "int myint inty int_ _int int1", "T:int _ V:myint _ V:inty _ V:int_ _ V:_int _ V:int1" },
    /* Functions: white space, line breaks and comments may come before "(". */
    { "f(1)", "F:f X:( N:1 X:)" },
    { "f  (1)", "F:f _ X:( N:1 X:)" },
    { "f/*c*/(1)", "F:f C:/*c*/ X:( N:1 X:)" },
    { "f // c\n (1)", "F:f _ C://~c _ X:( N:1 X:)" },
    { "f)(", "V:f X:) X:(" },
    { "f[0](1)", "V:f X:[ N:0 X:] X:( N:1 X:)" },
    { "f", "V:f" },
    { "sizeof(int)", "K:sizeof X:( T:int X:)" },
    { "int(x)", "T:int X:( V:x X:)" },
    { "a\n#if (b)", "V:a _ P:#if~(b)" },
    /* The longest operator wins. */
    { "a>>=b>>c>d>=e", "V:a O:>>= V:b O:>> V:c O:> V:d O:>= V:e" },
    { "a+++b", "V:a O:++ O:+ V:b" },
    { "a->b...", "V:a O:-> V:b O:..." },
    { "a..b", "V:a O:. O:. V:b" },
    { "x=!~y", "V:x O:= O:! O:~ V:y" },
    { "((", "X:( X:(" },
    { "{};,", "X:{ X:} X:; X:," },
    /* White space of all six kinds is one token. */
    { "a \t\r\n\f\vb", "V:a _ V:b" },
    { "  ", "_" },
    /* Bytes above 0x7F are part of names, valid UTF-8 or not. */
    { "\xC3\xA9t\xC3\xA9=\xFF\xFE;", "V:\xC3\xA9t\xC3\xA9 O:= V:\xFF\xFE X:;" },
    { "\xEF\xBB\xBFint", "X:\xEF\xBB\xBF T:int" },
    { "a\xEF\xBB\xBF", "V:a\xEF\xBB\xBF" },
    { "\xEF\xBB", "V:\xEF\xBB" },
    /* What fits no rule; neighbours are one token. */
    { "a @ b", "V:a _ V!:@ _ V:b" },
    { "@$`;", "V!:@$` X:;" },
    { "$f(1)", "V!:$ F:f X:( N:1 X:)" },
    { "", "" },
};

/* ---- C ---- */

static const token_row c_rows[] = {
    { "u8\"x\" 'a'", "S:u8\"x\" _ S:'a'" },
    { "#define N 2 // two", "P:#define~N~2~ C://~two" },
    { "x #y", "V:x _ V!:# V:y" },
    /* Strings and characters. */
    { "L\"a\" u\"b\" U\"c\" L'd' u'e' U'f' u8'g'",
      "S:L\"a\" _ S:u\"b\" _ S:U\"c\" _ S:L'd' _ S:u'e' _ S:U'f' _ S:u8'g'" },
    { "\"\"", "S:\"\"" },
    { "''", "S:''" },
    { "\"a\\\"b\" '\\'' '\\\\' \"\\\\\"", "S:\"a\\\"b\" _ S:'\\'' _ S:'\\\\' _ S:\"\\\\\"" },
    { "\"/*\" '\"' \"'\" \"//\"", "S:\"/*\" _ S:'\"' _ S:\"'\" _ S:\"//\"" },
    { "\"a\\\nb\";", "S:\"a\\|b\" X:;" },
    { "\"a\\\r\nb\";", "S:\"a\\\r|b\" X:;" },
    { "x\"a\" R\"a\"", "V:x S:\"a\" _ V:R S:\"a\"" },
    { "\"a", "S!:\"a" },
    { "\"a\\", "S!:\"a\\" },
    { "\"a\\\n", "S!:\"a\\|" },
    { "'", "S!:'" },
    { "'a\r\nb", "S!:'a _ V:b" },
    /* Comments. */
    { "// a\\\nb\nc", "C://~a\\|b _ V:c" },
    { "// a\\\r\nb\rc", "C://~a\\\r|b _ V:c" },
    { "// a\\ \nb", "C://~a\\~ _ V:b" },
    { "//", "C://" },
    { "/**/a/*/b*/c", "C:/**/ V:a C:/*/b*/ V:c" },
    { "/*\n*\n/", "C!:/*|*|/" },
    { "/* // */ // /*\n*/", "C:/*~//~*/ _ C://~/* _ O:* O:/" },
    { "a/ /b", "V:a O:/ _ O:/ V:b" },
    { "/*a/*b*/c*/", "C:/*a/*b*/ V:c O:* O:/" },
    /* Numbers. */
    { "0x1F 1'000 3.14f 1e-5 0x1.8p-3 10ULL",
      "N:0x1F _ N:1'000 _ N:3.14f _ N:1e-5 _ N:0x1.8p-3 _ N:10ULL" },
    { "0 07 1. .5 1.e+3 0b101 0XAp1L 1u 2lu 3wb 1.5df 0x1p+4",
      "N:0 _ N:07 _ N:1. _ N:.5 _ N:1.e+3 _ N:0b101 _ N:0XAp1L _ N:1u _ N:2lu _ N:3wb _ "
      "N:1.5df _ N:0x1p+4" },
    { "1+2 1e+2 0x1e+2", "N:1 O:+ N:2 _ N:1e+2 _ N!:0x1e+2" },
    { "12abc 0x 0b2 08 1.2.3 1e 0x1.8 1''0 5lul",
      "N!:12abc _ N!:0x _ N!:0b2 _ N!:08 _ N!:1.2.3 _ N!:1e _ N!:0x1.8 _ N:1 S:'' N:0 _ "
      "N!:5lul" },
    { "1...2", "N!:1...2" },
    /* Directives. */
    { "#include <a//b.h> // c", "P:#include~<a//b.h>~ C://~c" },
    { "#include \"a//b.h\" /* c */", "P:#include~\"a//b.h\"~ C:/*~c~*/" },
    { "# include<a/*b.h>\nx", "P:#~include<a/*b.h> _ V:x" },
    { "#include <a // c", "P:#include~<a~ C://~c" },
    { "#if __has_include(<a//b>) // c", "P:#if~__has_include(<a//b>)~ C://~c" },
    { "#if a <b // c>", "P:#if~a~<b~ C://~c>" },
    { "#define A /* x\ny */ 2 // z\nb", "P:#define~A~ C:/*~x|y~*/ P:~2~ C://~z _ V:b" },
    { "#define A /*x*/ /*y*/\nb", "P:#define~A~ C:/*x*/ _ C:/*y*/ _ V:b" },
    { "#define A /*x*/ \nb", "P:#define~A~ C:/*x*/ _ V:b" },
    { "#define A \\\n 1\\\r\n + 2\nb", "P:#define~A~\\|~1\\\r|~+~2 _ V:b" },
    { "  #define A", "_ P:#define~A" },
    { "/* c */ #define A", "C:/*~c~*/ _ P:#define~A" },
    { "/*\n*/#define A", "C:/*|*/ P:#define~A" },
    { "a /*\n*/ #b", "V:a _ C:/*|*/ _ V!:# V:b" },
    { "#", "P:#" },
    { "#\n#\n", "P:# _ P:# _" },
    { "#define A '//' // c", "P:#define~A~'//'~ C://~c" },
    { "#error don't // c", "P:#error~don't~//~c" },
    { "#define A 1'000 // c", "P:#define~A~1'000~ C://~c" },
    { "#define A \"x\\\ny\" // c", "P:#define~A~\"x\\|y\"~ C://~c" },
    { "#define F(x) #x ## 1", "P:#define~F(x)~#x~##~1" },
    { "#a /*b", "P:#a~ C!:/*b" },
    /* A backslash joins lines outside of directives, too. */
    { "f \\\n (1)", "F:f _ X:\\| _ X:( N:1 X:)" },
    { "a \\\n #b", "V:a _ X:\\| _ V!:# V:b" },
    { "\\\r\n#b", "X:\\\r| P:#b" },
    { "a \\ b", "V:a _ V!:\\ _ V:b" },
    /* Names. */
    { "\\U0000e9 x", "V!:\\ V:U0000e9 _ V:x" },
    { "caf\\u00e9 \\U000000e9t(1) \\u00e", "V:caf\\u00e9 _ F:\\U000000e9t X:( N:1 X:) _ V!:\\ V:u00e" },
    /* Types and keywords. */
    { "size_t uint8_t _Bool static_assert typeof nullptr",
      "T:size_t _ T:uint8_t _ T:_Bool _ K:static_assert _ K:typeof _ K:nullptr" },
    { "class [[a::b]]", "V:class _ X:[ X:[ V:a O::: V:b X:] X:]" },
};

/* ---- C++ ---- */

static const token_row cpp_rows[] = {
    { "R\"(a\"b)\" std::max(1,2)",
      "S:R\"(a\"b)\" _ V:std O::: F:max X:( N:1 X:, N:2 X:)" },
    { "R\"x()\" )y\" )x\" 1", "S:R\"x()\"~)y\"~)x\" _ N:1" },
    { "LR\"(a)\" uR\"(a)\" UR\"(a)\" u8R\"(a\\)\"",
      "S:LR\"(a)\" _ S:uR\"(a)\" _ S:UR\"(a)\" _ S:u8R\"(a\\)\"" },
    { "R\"(a\nb)\"_s;", "S:R\"(a|b)\"_s X:;" },
    { "R\"(open)x\" a", "S!:R\"(open)x\"~a" },
    { "R\"a b(c\";\nd", "S!:R\"a~b(c\" X:; _ V:d" },
    { "R\"12345678901234567(a\"\nd", "S!:R\"12345678901234567(a\" _ V:d" },
    { "R\"1234567890123456(a)1234567890123456\"",
      "S:R\"1234567890123456(a)1234567890123456\"" },
    { "\"a\"s \"b\"_x 'c'_y 12_km 1.5e3_z 0x1F_q 5min 2.0if",
      "S:\"a\"s _ S:\"b\"_x _ S:'c'_y _ N:12_km _ N:1.5e3_z _ N:0x1F_q _ N:5min _ N:2.0if" },
    { "1'000'000uz 1.0bf16", "N:1'000'000uz _ N:1.0bf16" },
    { "a::b.*c->*d<=>e", "V:a O::: V:b O:.* V:c O:->* V:d O:<=> V:e" },
    { "co_await not_eq concept override",
      "K:co_await _ K:not_eq _ K:concept _ V:override" },
    { "#include <x> // y", "P:#include~<x>~ C://~y" },
    { "#define A R\"(//\n)\" // c", "P:#define~A~R\"(//|)\"~ C://~c" },
    { "#define A R\"(//\nx", "P!:#define~A~R\"(//|x" },
    { "v<int>>1", "V:v O:< T:int O:>> N:1" },
};

/* ---- Python ---- */

static const token_row python_rows[] = {
    { "\"\"\"a \"b\" c\"\"\"", "S:\"\"\"a~\"b\"~c\"\"\"" },
    { "rb'\\'' 0b1_0 3j", "S:rb'\\'' _ N:0b1_0 _ N:3j" },
    { "'''a\n''b''' x", "S:'''a|''b''' _ V:x" },
    { "\"\" ''", "S:\"\" _ S:''" },
    { "'a''b'", "S:'a' S:'b'" },
    { "Rb'a' BR\"b\" f'{x}' T'''c''' u'd' rF\"e\"",
      "S:Rb'a' _ S:BR\"b\" _ S:f'{x}' _ S:T'''c''' _ S:u'd' _ S:rF\"e\"" },
    { "ub'a'", "V:ub S:'a'" },
    { "r'\\' x", "S!:r'\\'~x" },
    { "'a\\\nb' c", "S:'a\\|b' _ V:c" },
    { "'a\nb", "S!:'a _ V:b" },
    { "'''a\nb", "S!:'''a|b" },
    { "\"\"\"a\\\"\"\"", "S!:\"\"\"a\\\"\"\"" },
    { "x = 1 # c\ny", "V:x _ O:= _ N:1 _ C:#~c _ V:y" },
    { "# a\\\nb", "C:#~a\\ _ V:b" },
    { "1_000 0xFF_ff 0o17 0B1 1.5e-3J 1. .5 00 0_0 1_0.0_1 007j 09.5",
      "N:1_000 _ N:0xFF_ff _ N:0o17 _ N:0B1 _ N:1.5e-3J _ N:1. _ N:.5 _ N:00 _ N:0_0 _ "
      "N:1_0.0_1 _ N:007j _ N:09.5" },
    { "012 1__0 1_ 0b12 0x 1a", "N!:012 _ N!:1__0 _ N!:1_ _ N!:0b12 _ N!:0x _ N!:1a" },
    { "1if x else y", "N:1 K:if _ V:x _ K:else _ V:y" },
    { "0xfor x", "N:0xf K:or _ V:x" },
    { "a**b//c**=d//=e:=f->g...", "V:a O:** V:b O:// V:c O:**= V:d O://= V:e O::= V:f O:-> V:g O:..." },
    { "@a.b(c)[1:2]", "O:@ V:a O:. F:b X:( V:c X:) X:[ N:1 X:: N:2 X:]" },
    { "a@=b<<=c>>=d!=e", "V:a O:@= V:b O:<<= V:c O:>>= V:d O:!= V:e" },
    { "match x: case type", "V:match _ V:x X:: _ V:case _ V:type" },
    { "int str list dict print(None)",
      "T:int _ T:str _ T:list _ T:dict _ F:print X:( K:None X:)" },
    { "x = f \\\n (1)", "V:x _ O:= _ F:f _ X:\\| _ X:( N:1 X:)" },
    { "a ? $ `", "V:a _ V!:? _ V!:$ _ V!:`" },
    { "lambda x: x if not x in y", "K:lambda _ V:x X:: _ V:x _ K:if _ K:not _ V:x _ K:in _ V:y" },
    { "1.real 1..real", "N!:1.real _ N:1. O:. V:real" },
    { "\xEF\xBB\xBF# c", "X:\xEF\xBB\xBF C:#~c" },
};

/* ---- JavaScript ---- */

static const token_row javascript_rows[] = {
    { "`a ${f(`b`)} c`", "S:`a~${ F:f X:( S:`b` X:) S:}~c`" },
    { "a?.5:1", "V:a O:? N:.5 O:: N:1" },
    { "a?.b?.[0]?.(1)", "V:a O:?. V:b O:?. X:[ N:0 X:] O:?. X:( N:1 X:)" },
    /* Regular expressions and divisions. */
    { "a / b / c", "V:a _ O:/ _ V:b _ O:/ _ V:c" },
    { "x = /ab+c/g", "V:x _ O:= _ S:/ab+c/g" },
    { "return /x/", "K:return _ S:/x/" },
    { "/a[/]b\\/c/.test(s)", "S:/a[/]b\\/c/ O:. F:test X:( V:s X:)" },
    { "/[\\]/]/i", "S:/[\\]/]/i" },
    { "a /= b / 2", "V:a _ O:/= _ V:b _ O:/ _ N:2" },
    { "x = /=a/", "V:x _ O:= _ S:/=a/" },
    { "f(/a/, [/b/], !/c/)", "F:f X:( S:/a/ X:, _ X:[ S:/b/ X:] X:, _ O:! S:/c/ X:)" },
    { "(a) / 2 / b", "X:( V:a X:) _ O:/ _ N:2 _ O:/ _ V:b" },
    { "a[0] / 2 / b", "V:a X:[ N:0 X:] _ O:/ _ N:2 _ O:/ _ V:b" },
    { "if (a) /b/.test(c)", "K:if _ X:( V:a X:) _ S:/b/ O:. F:test X:( V:c X:)" },
    { "if ({ ( }) /a/", "K:if _ X:( X:{ _ X:( _ X:} X:) _ S:/a/" },
    { "while ((a)) /b/", "K:while _ X:( X:( V:a X:) X:) _ S:/b/" },
    { "a.if(b) / c / d", "V:a O:. K:if X:( V:b X:) _ O:/ _ V:c _ O:/ _ V:d" },
    { "a.return / b / c", "V:a O:. K:return _ O:/ _ V:b _ O:/ _ V:c" },
    { "this / 2 / a", "K:this _ O:/ _ N:2 _ O:/ _ V:a" },
    { "i++ / 2 / a", "V:i O:++ _ O:/ _ N:2 _ O:/ _ V:a" },
    { "++/a/.x", "O:++ S:/a/ O:. V:x" },
    { "'s' / 2 / `t` / 3", "S:'s' _ O:/ _ N:2 _ O:/ _ S:`t` _ O:/ _ N:3" },
    { "{} /a/", "X:{ X:} _ S:/a/" },
    { "x = {} / a / b", "V:x _ O:= _ X:{ X:} _ O:/ _ V:a _ O:/ _ V:b" },
    { "f(function() {} / 1 / 2)",
      "F:f X:( K:function X:( X:) _ X:{ X:} _ S:/~1~/ _ N:2 X:)" }, /* a documented limit */
    { "if (a) { b } /c/", "K:if _ X:( V:a X:) _ X:{ _ V:b _ X:} _ S:/c/" },
    { "for (;;) {} /c/", "K:for _ X:( X:; X:; X:) _ X:{ X:} _ S:/c/" },
    { "f(a) {} /c/", "F:f X:( V:a X:) _ X:{ X:} _ S:/c/" },
    { "f((a) / 2, {} / 3)",
      "F:f X:( X:( V:a X:) _ O:/ _ N:2 X:, _ X:{ X:} _ O:/ _ N:3 X:)" },
    { "else /a/", "K:else _ S:/a/" },
    { "try {} /a/", "K:try _ X:{ X:} _ S:/a/" },
    { "finally {} /a/", "K:finally _ X:{ X:} _ S:/a/" },
    { "else {} /a/", "K:else _ X:{ X:} _ S:/a/" },
    { "do {} /a/", "K:do _ X:{ X:} _ S:/a/" },
    { "do { a } while (b)\n/c/",
      "K:do _ X:{ _ V:a _ X:} _ K:while _ X:( V:b X:) _ S:/c/" },
    { "() => { a } /b/", "X:( X:) _ O:=> _ X:{ _ V:a _ X:} _ S:/b/" },
    { "() => /b/", "X:( X:) _ O:=> _ S:/b/" },
    { "a /* c */ / b / 2", "V:a _ C:/*~c~*/ _ O:/ _ V:b _ O:/ _ N:2" },
    { "x = /a\ny", "V:x _ O:= _ S!:/a _ V:y" },
    { "/[/\n", "S!:/[/ _" },
    { "/a\\", "S!:/a\\" },
    { ")/a/", "X:) O:/ V:a O:/" },
    /* Templates. */
    { "`a`", "S:`a`" },
    { "`\\`$a$${b}`", "S:`\\`$a$${ V:b S:}`" },
    { "`a\nb${1}\nc${2}`", "S:`a|b${ N:1 S:}|c${ N:2 S:}`" },
    { "`${{a:1}.a}`", "S:`${ X:{ V:a O:: N:1 X:} O:. V:a S:}`" },
    { "`${`${`x`}`}`;", "S:`${ S:`${ S:`x` S:}` S:}` X:;" },
    { "`${/}/}`", "S:`${ S:/}/ S:}`" },
    { "`${a}` / 2 / b", "S:`${ V:a S:}` _ O:/ _ N:2 _ O:/ _ V:b" },
    { "tag`a${b}`", "V:tag S:`a${ V:b S:}`" },
    { "`a", "S!:`a" },
    { "`a${b", "S!:`a${ V:b" },
    { "`a${b}c", "S:`a${ V:b S!:}c" },
    { "`a${(b}`)", "S:`a${ X:( V:b S:}` X:)" },
    { "}`a`}", "X:} S:`a` X:}" },
    /* Numbers. */
    { "0xFFn 0o17 0b1_0 1_000n 1.5e+3 .5 5. 017 0n",
      "N:0xFFn _ N:0o17 _ N:0b1_0 _ N:1_000n _ N:1.5e+3 _ N:.5 _ N:5. _ N:017 _ N:0n" },
    { "1..toFixed() 1.toFixed 0x 1__0 1.5n",
      "N:1. O:. F:toFixed X:( X:) _ N!:1.toFixed _ N!:0x _ N!:1__0 _ N!:1.5n" },
    /* Names. */
    { "$a_$ this.#x #y #1 \\u0061b\\u{62}(1)",
      "V:$a_$ _ K:this O:. V:#x _ V:#y _ V!:# N:1 _ F:\\u0061b\\u{62} X:( N:1 X:)" },
    { "async of get enum", "V:async _ V:of _ V:get _ K:enum" },
    /* Operators and comments. */
    { "a?\?=b||=c&&=d>>>=e**=f===g!==h>>>i",
      "V:a O:?\?= V:b O:||= V:c O:&&= V:d O:>>>= V:e O:**= V:f O:=== V:g O:!== V:h O:>>> V:i" },
    { "f(...a)", "F:f X:( O:... V:a X:)" },
    { "#!/bin/node\na", "C:#!/bin/node _ V:a" },
    { "\xEF\xBB\xBF#!x\na", "X:\xEF\xBB\xBF C:#!x _ V:a" },
    { " #!x", "_ V!:# O:! V:x" },
    { "abc#!x", "V:abc V!:# O:! V:x" }, /* 3 bytes, but no byte order mark */
    { "// a\\\nb", "C://~a\\ _ V:b" },
    { "'a\\\nb' \"c", "S:'a\\|b' _ S!:\"c" },
};

/* ---- Problems ---- */

typedef struct problem_row {
    const char *language, *source;
    tok_problem problem;
    size_t line, column;
    const char *message;
} problem_row;

static const problem_row problems[] = {
    { "c", "a\n \"open", TOK_UNTERMINATED_STRING, 2, 2, "unterminated string" },
    { "c", "a\r/*open\n\n", TOK_UNTERMINATED_COMMENT, 2, 1, "unterminated comment" },
    { "cpp", "a\r\n\r\nR\"(open)", TOK_UNTERMINATED_RAW_STRING, 3, 1, "unterminated raw string" },
    { "javascript", "a = `open", TOK_UNTERMINATED_TEMPLATE, 1, 5, "unterminated template" },
    { "javascript", "a = `x${ b", TOK_UNTERMINATED_TEMPLATE, 1, 5, "unterminated template" },
    { "javascript", "a = /open\n/", TOK_UNTERMINATED_REGEX, 1, 5, "unterminated regular expression" },
    { "c", "int a @ b", TOK_UNKNOWN_CHARACTER, 1, 7, "unknown character" },
    { "c", "int a = 0xZ;", TOK_MALFORMED_NUMBER, 1, 9, "malformed number" },
    { "python", "\n'''open\n\n", TOK_UNTERMINATED_STRING, 2, 1, "unterminated string" },
};

static void test_problems(void)
{
    size_t i;

    for (i = 0; i < TOK_COUNT(problems); i++) {
        const problem_row *row = &problems[i];
        tok_rules *rules = rules_of(tok_language_by_name(row->language));
        tok_list *list = tokenize_bytes(rules, row->source, strlen(row->source));
        tok_diagnostic d = { TOK_PROBLEM_NONE, 0, 0, 0, "" };

        CONTEXT(row->source);
        check_invariants(list, row->source, strlen(row->source));
        CHECK(tok_diagnostic_count(list) >= 1);
        CHECK_STATUS(tok_diagnostic_at(list, 0, &d), TOK_OK);
        CHECK_SIZE(d.problem, row->problem);
        CHECK_SIZE(d.line, row->line);
        CHECK_SIZE(d.column, row->column);
        CHECK_TEXT(d.message, row->message);
        CHECK_STATUS(tok_diagnostic_at(list, tok_diagnostic_count(list), &d), TOK_ERR_INDEX);
        tok_list_free(&list);
        tok_rules_free(&rules);
    }
    CONTEXT("");
    CHECK_SIZE(tok_diagnostic_count(NULL), 0);
}

/* ---- Input ---- */

/* A NUL is an ordinary byte, and nothing beyond the length counts. */
static void test_input(void)
{
    static const char nul[] = "a\0b \"x\0y\" /*\0*/\0";
    tok_rules *rules = rules_of(tok_language_by_name("c"));
    tok_list *list = tokenize_bytes(rules, nul, sizeof nul - 1);
    tok_token t;

    CHECK_SIZE(tok_count(list), 8);
    check_invariants(list, nul, sizeof nul - 1);
    CHECK_STATUS(tok_get(list, 1, &t), TOK_OK);
    CHECK(t.malformed && t.length == 1 && t.text[0] == '\0');
    CHECK_STATUS(tok_get(list, 4, &t), TOK_OK);
    CHECK(t.type == TOK_STRING && t.length == 5);
    tok_list_free(&list);

    /* A string must not go on behind the given length. */
    CHECK_STATUS(tok_tokenize(rules, "\"ab cd\" e", 4, NULL, &list), TOK_OK);
    CHECK_SIZE(tok_count(list), 1);
    CHECK_STATUS(tok_get(list, 0, &t), TOK_OK);
    CHECK_TEXT(t.text, "\"ab ");
    CHECK(t.malformed);
    tok_list_free(&list);

    CHECK_STATUS(tok_tokenize(rules, "a b", TOK_ZERO_TERMINATED, NULL, &list), TOK_OK);
    CHECK_SIZE(tok_count(list), 3);
    tok_list_free(&list);

    /* Empty text is fine, with and without a pointer. */
    CHECK_STATUS(tok_tokenize(rules, "", TOK_ZERO_TERMINATED, NULL, &list), TOK_OK);
    CHECK(list != NULL && tok_count(list) == 0);
    tok_list_free(&list);
    CHECK_STATUS(tok_tokenize(rules, NULL, 0, NULL, &list), TOK_OK);
    CHECK(list != NULL && tok_count(list) == 0);
    tok_list_free(&list);
    CHECK(list == NULL);
    tok_list_free(&list);
    tok_list_free(NULL);

    list = (tok_list *)&t;
    CHECK_STATUS(tok_tokenize(rules, NULL, 1, NULL, &list), TOK_ERR_ARGUMENT);
    CHECK(list == NULL);
    list = (tok_list *)&t;
    CHECK_STATUS(tok_tokenize(NULL, "a", 1, NULL, &list), TOK_ERR_ARGUMENT);
    CHECK(list == NULL);
    CHECK_STATUS(tok_tokenize(rules, "a", 1, NULL, NULL), TOK_ERR_ARGUMENT);
    tok_rules_free(&rules);
}

/* ---- Finding a language ---- */

static void test_languages(void)
{
    static const struct {
        const char *path, *name;
    } files[] = {
        { "a.c", "c" },          { "x/y.h", "c" },        { "a.cpp", "cpp" },   { "a.C", "cpp" },
        { "a.CPP", "cpp" },      { ".hpp", "cpp" },       { "a.b.py", "python" }, { "A.PY", "python" },
        { "a.pyi", "python" },   { "a.js", "javascript" }, { "a.mjs", "javascript" },
        { "a.cjs", "javascript" }, { "a", NULL },          { "", NULL },          { "a.txt", NULL },
        { "a.c/b", NULL },       { "a.", NULL },
    };
    static const struct {
        const char *alias, *name;
    } names[] = { { "c", "c" }, { "C++", "cpp" }, { "cpp", "cpp" }, { "py", "python" },
                  { "Python", "python" }, { "js", "javascript" }, { "", NULL }, { "cobol", NULL } };
    size_t i;

    CHECK_SIZE(tok_language_count(), 4);
    CHECK(tok_language_at(4) == NULL);
    for (i = 0; i < tok_language_count(); i++)
        CHECK(tok_language_by_name(tok_language_at(i)->name) == tok_language_at(i));
    for (i = 0; i < TOK_COUNT(files); i++) {
        const tok_language *found = tok_language_by_file(files[i].path);

        CONTEXT(files[i].path);
        CHECK_TEXT(found == NULL ? "none" : found->name,
                   files[i].name == NULL ? "none" : files[i].name);
    }
    for (i = 0; i < TOK_COUNT(names); i++) {
        const tok_language *found = tok_language_by_name(names[i].alias);

        CONTEXT(names[i].alias);
        CHECK_TEXT(found == NULL ? "none" : found->name,
                   names[i].name == NULL ? "none" : names[i].name);
    }
    CONTEXT("");
    CHECK(tok_language_by_name(NULL) == NULL);
    CHECK(tok_language_by_file(NULL) == NULL);
}

int main(void)
{
    CHECK_ROWS("c", boundaries);
    CHECK_ROWS("c", c_rows);
    CHECK_ROWS("cpp", cpp_rows);
    CHECK_ROWS("python", python_rows);
    CHECK_ROWS("javascript", javascript_rows);
    test_problems();
    test_input();
    test_languages();
    return check_result();
}
