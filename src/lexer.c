#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pwd.h>
#include <unistd.h>
#include <fcntl.h>
#include <assert.h>
#include <limits.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include "aostr.h"
#include "ast.h"
#include "arena.h"
#include "cctrl.h"
#include "containers.h"
#include "lexer.h"
#include "list.h"
#include "prslib.h"
#include "prsutil.h"
#include "util.h"

typedef struct {
    char *name;
    int kind;
} LexerType;

void vecLexemeToString(AoStr *buf, void *tok) {
    char *lexeme_str = lexemeToString(tok);
    aoStrCatPrintf(buf, "%s\n", lexeme_str);
}

int vecLexemeRelease(void *_tok) {
    (void)_tok;
    return 1;
}

VecType vec_lexeme_type = {
    .stringify = vecLexemeToString,
    .match     = NULL,
    .release   = vecLexemeRelease,
    .type_str  = "Lexeme *",
};

Vec *lexemeVecNew(void) {
    return vecNew(&vec_lexeme_type);
}

AoStr *mapLexerTypeToString(void *ltype) {
    LexerType *t = (LexerType *)ltype;
    return aoStrPrintf("\"%s\" %d", t->name, t->kind);
}

MapType map_cstring_builtin_lexer_type = {
    .match           = mapCStringEq,
    .hash            = mapCStringHash,
    .get_key_len     = mapCStringLen,
    .key_to_string   = mapCStringToString,
    .key_release     = NULL,
    .value_to_string = mapLexerTypeToString,
    .value_release   = NULL,
    .key_type        = "char *",
    .value_type      = "LexerType *",
};

/* prototypes */

static int lexInC(Lexer *l);
static Arena lexeme_arena;
static int lexeme_arena_init = 0;

void lexemeMemoryInit(void) {
    if (!lexeme_arena_init) {
        lexeme_arena_init = 1;
        arenaInit(&lexeme_arena, sizeof(Lexeme) * 1000);
    }
}

void lexemeMemoryRelease(void) {
    if (lexeme_arena_init) {
        lexeme_arena_init = 0;
        arenaClear(&lexeme_arena);
    }
}

void lexemeMemoryStats(void) {
    printf("Lexeme Arena:\n");
    arenaPrintStats(&lexeme_arena);
}

u64 lexemeArenaBytes(void) {
    if (!lexeme_arena_init) return 0;
    return (u64)lexeme_arena.used;
}

Lexeme *lexerAllocLexeme(void) {
    return (Lexeme *)arenaAlloc(&lexeme_arena, sizeof(Lexeme));
}

char *lexerAllocateBuffer(u32 size) {
    return (char *)arenaAlloc(&lexeme_arena, size);
}

char *lexerReAllocBuffer(char *ptr, u32 old_size, u32 new_size) {
    (void)ptr;
    char *buffer = lexerAllocateBuffer(new_size);
    memcpy(buffer,ptr,old_size);
    return buffer;
}

/* Name, kind, size, issigned */
static LexerType lexer_types[] = {
    /* Holyc Types, this language is semi interoperable */
    {"U0",   KW_U0},
    {"Bool", KW_BOOL},
    {"I8",   KW_I8},
    {"U8",   KW_U8},
    {"I16",  KW_I16},
    {"U16",  KW_U16},
    {"I32",  KW_I32},
    {"U32",  KW_U32},
    {"I64",  KW_I64},
    {"U64",  KW_U64},
    {"F32",  KW_F32},
    {"F64",  KW_F64},

    {"auto", KW_AUTO},

    {"_extern", KW_ASM_EXTERN},
    {"extern",  KW_EXTERN},
    {"asm",     KW_ASM},

    {"switch",   KW_SWITCH},
    {"case",     KW_CASE},
    {"break",    KW_BREAK},
    {"continue", KW_CONTINUE},
    {"while",    KW_WHILE},
    {"do",       KW_DO},
    {"for",      KW_FOR},
    {"goto",     KW_GOTO},
    {"default",  KW_DEFAULT},
    {"return",   KW_RETURN},
    {"try",      KW_TRY},
    {"catch",    KW_CATCH},
    {"throw",    KW_THROW},
    {"reg",      KW_REG},
    {"noreg",    KW_NOREG},

    {"if",      KW_IF},
    {"else",    KW_ELSE},
    {"define",  KW_DEFINE},
    {"ifndef",  KW_IF_NDEF},
    {"ifdef",   KW_IF_DEF},
    {"elifdef", KW_ELIF_DEF},
    {"endif",   KW_ENDIF},
    {"elif",    KW_ELIF},
    {"defined", KW_DEFINED},
    {"undef",   KW_UNDEF},

    {"#if",      KW_PP_IF},
    {"#else",    KW_PP_ELSE},
    {"#define",  KW_PP_DEFINE},
    {"#ifndef",  KW_PP_IF_NDEF},
    {"#ifdef",   KW_PP_IF_DEF},
    {"#elifdef", KW_PP_ELIF_DEF},
    {"#endif",   KW_PP_ENDIF},
    {"#elif",    KW_PP_ELIF},
    {"#defined", KW_PP_DEFINED},
    {"#undef",   KW_PP_UNDEF},
    {"#error",   KW_PP_ERROR},
    {"#include", KW_PP_INCLUDE},
    {"#link",    KW_PP_LINK},
    {"#ifjit",   KW_PP_IF_JIT},
    {"#ifaot",   KW_PP_IF_AOT},
    {"#elifndef", KW_PP_ELIF_NDEF},
    {"#pragma",  KW_PP_PRAGMA},
    {"#line",    KW_PP_LINE},
    {"#warning", KW_PP_WARNING},
    {"#include_next", KW_PP_INCLUDE},

    {"sizeof",   KW_SIZEOF},
    {"alignof",  KW_ALIGNOF},
    {"typeof",   KW_TYPEOF},
    {"inline",   KW_INLINE},
    {"atomic",   KW_ATOMIC},
    {"volatile", KW_VOLATILE},

    {"public",  KW_PUBLIC},
    {"private", KW_PRIVATE},
    {"class",   KW_CLASS},
    {"union",   KW_UNION},

    {"static",  KW_STATIC},

    /* C: `struct` is a HolyC `class` */
    {"struct",  KW_CLASS},
    {"typedef", KW_TYPEDEF},
    {"enum",    KW_ENUM},
    {"_Alignof",       KW_ALIGNOF},
    {"__alignof__",    KW_ALIGNOF},
    {"_Static_assert", KW_STATIC_ASSERT},
    {"static_assert",  KW_STATIC_ASSERT},
    {"__inline",   KW_INLINE},
    {"__inline__", KW_INLINE},
    {"__volatile__", KW_VOLATILE},
    {"__volatile", KW_VOLATILE},
    /* GNU spellings of C's typeof: uthash's DECLTYPE is `(__typeof(x))` */
    {"__typeof",   KW_C_TYPEOF},
    {"__typeof__", KW_C_TYPEOF},
};


#define isNum(ch) ((ch) >= '0' && (ch) <= '9')
#define isHex(ch) \
    (isNum(ch) || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F'))
#define isNumTerminator(ch) (!isNum(ch) && !isHex(ch) && ch != '.' && ch != 'x' \
        && ch != 'X' && ch != '\\')

Lexeme *lexemeNew(char *start, int len) {
    Lexeme *le = lexerAllocLexeme();
    le->start = start;
    le->len = len;
    le->line = -1;
    le->col = 0;
    le->tk_type = -1;
    return le;
}

Lexeme *lexemeSentinal(void) {
    Lexeme *le = lexerAllocLexeme();
    le->start = "(-sentinal-)";
    le->len = 12;
    le->line = 1;
    le->col = 0;
    le->tk_type = -1;
    return le;
}

void lexemeAssignOp(Lexeme *le, char *start, int len, s64 op, int line) {
    le->tk_type = TK_PUNCT;
    le->line = line;
    /* Column is filled in by the `lex()` wrapper for tokens that
     * come from the main lexer loop; constructors used elsewhere
     * (e.g. macro expansion) leave it at 0 and the diagnostic
     * renderer falls back to its line-only path. */
    le->col = 0;
    le->start = start;
    le->len = len;
    le->i64 = op; /* instead of 'char'*/
}

Lexeme *lexemeTokNew(char *start, int len, int line, s64 ch) {
    Lexeme *copy = lexerAllocLexeme();
    copy->tk_type = TK_PUNCT;
    copy->start = start;
    copy->len = len;
    copy->line = line;
    copy->col = 0;
    copy->i64 = ch;
    return copy;
}

Lexeme *lexemeCopy(Lexeme *le) {
    Lexeme *copy = lexerAllocLexeme();
    memcpy(copy,le,sizeof(Lexeme));
    return copy;
}

Lexeme *lexemeNewOp(char *start, int len, s64 op, int line) {
    Lexeme *le = lexemeNew(start,len);
    lexemeAssignOp(le,start,len,op,line);
    return le;
}

static Cctrl *macro_proccessor = NULL;

/* Forget the cached stub so the next lexInit builds a new one.
 *
 * It caches interned strings (`cc->strs`) that point into the AST
 * arena, so it cannot outlive a `memoryRecycleArenas`. Its own maps
 * are small and malloc'd; abandoning them costs a few hundred bytes
 * per recycle, against the megabytes a recycle reclaims. */
void lexerForgetMacroProcessor(void) {
    macro_proccessor = NULL;
}

/* User-visible lex error. Routes through the diagnostic
 * accumulator when the lexer has a Cctrl back-pointer; otherwise
 * falls back to the loggerPanic-style stderr print + exit for
 * standalone lexer instances (re-lexer, macro stub). */
__noreturn static void lexRaise(Lexer *l, const char *fmt, ...) {
    va_list ap;
    if (l && l->cc) {
        va_start(ap, fmt);
        char *body = mprintVa((char *)fmt, ap, NULL);
        va_end(ap);

        AoStr *bold = aoStrNew();
        aoStrCatColoured(bold, ESC_BOLD, body);

        s64 line = l->tok_start_line > 0 ? l->tok_start_line : l->lineno;
        s64 col  = l->tok_start_col;
        s64 len  = (l->start && l->ptr && l->ptr > l->start)
                   ? (s64)(l->ptr - l->start) : 1;

        AoStr *buf = cctrlCreateErrorLineAt(l->cc, line, col, len,
                                            bold->data, CCTRL_ERROR, NULL);
        aoStrRelease(bold);

        /* cctrlMakeDiag fills line/col from cctrlTokenPeek by
         * default; override with the lexer's view since peek will
         * be holding a stale token from before the broken lexeme. */
        CctrlDiagnostic *d = cctrlMakeDiag(l->cc, CCTRL_ERROR, buf, NULL);
        d->line = (int)line;
        d->col = (int)col;
        d->end_line = (int)line;
        d->end_col = (int)(col + len);
        cctrlDiagPush(l->cc, d);
        cctrlTerminate(l->cc);
    }
    fprintf(stderr, "\033[0;31mERROR: \033[0m");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    /* No Cctrl to render a diagnostic: still say where */
    if (l && l->cur_file && l->cur_file->filename) {
        fprintf(stderr, " at %s:%ld", l->cur_file->filename->data,
                (long)l->lineno);
    }
    if (l && l->start && l->ptr && l->ptr > l->start && l->ptr - l->start < 80) {
        fprintf(stderr, " near `%.*s`", (int)(l->ptr - l->start), l->start);
    }
    fprintf(stderr, "\n");
    exit(EXIT_FAILURE);
}

void lexInit(Lexer *l, char *source, int flags) {
    l->ptr = source;
    l->line_start_ptr = source;
    l->cur_ch = -1;
    l->lineno = 1;
    l->cur_f64 = 0;
    l->cur_i64 = 0;
    l->cur_str = NULL;
    l->cur_strlen = 0;
    l->cur_file = NULL;
    l->ishex = 0;
    l->flags = flags;
    l->files = listNew();
    l->all_source = listNew();
    l->symbol_table = mapNew(32, &map_cstring_builtin_lexer_type);
    l->seen_files = setNew(32, &set_cstring_type);
    l->collecting = 1;
    l->skip_else = 1;
    l->pp_pending = NULL;
    l->pp_active = NULL;
    l->pp_cond = NULL;
    /* Default: no diagnostic engine wired up; lex errors fall
     * back to loggerPanic. cctrlInitParse plugs the real Cctrl
     * in when this lexer is being driven by a real parse. */
    l->cc = NULL;
    l->pp_log = NULL;
    l->pp_log_file = NULL;
    l->pp_log_lines = NULL;
    l->pp_log_paths = NULL;
    if (macro_proccessor == NULL) {
        macro_proccessor = ccMacroProcessor(NULL);
    }

    if (!lexeme_arena_init) {
        lexemeMemoryInit();
    }

    /* XXX: create one symbol table for the whole application ;
     * hoist to 'compile.c'*/
    for (int i = 0; i < (int)static_size(lexer_types); ++i) {
        LexerType *bilt = &lexer_types[i]; 
        mapAddLen(l->symbol_table, bilt->name, strlen(bilt->name), bilt);
    }
}

void lexerRelease(Lexer *l) {
    if (!l) return;
    lexReleaseAllFiles(l);
    mapRelease(l->symbol_table);
    setRelease(l->seen_files);
    free(l);
}

void lexSetBuiltinRoot(Lexer *l, char *root) {
    l->builtin_root = root;
}

/* Is the lexeme both of type TK_PUNCT and does 'ch' match */
int tokenIsFieldName(Lexeme *tok) {
    if (!tok) return 0;
    if (tok->tk_type == TK_IDENT) return 1;
    return tok->tk_type == TK_KEYWORD && tok->len > 0 &&
           (isalpha((unsigned char)tok->start[0]) || tok->start[0] == '_');
}

int tokenPunctIs(Lexeme *tok, s64 ch) {
    return tok && (tok->tk_type == TK_PUNCT || tok->tk_type == TK_EOF) && tok->i64 == ch;
}

int tokenKwIs(Lexeme *tok, s64 kw) {
    return tok && (tok->tk_type == TK_KEYWORD) && tok->i64 == kw;
}

/* Is the token an identifier and does the string match */
int tokenIdentIs(Lexeme *tok, char *ident, int len) {
    return tok && tok->tk_type == TK_IDENT 
               && tok->len == len 
               && !memcmp(tok->start,ident,len);
}

char *lexemeTypeToString(int tk_type) {
    switch (tk_type) {
    case TK_IDENT:      return "identifier";
    case TK_PUNCT:      return "character";
    case TK_I64:        return "integer";
    case TK_F64:        return "float";
    case TK_EOF:        return "end of file";
    case TK_STR:        return "string";
    case TK_KEYWORD:    return "keyword";
    case TK_CHAR_CONST: return "character constant";
    }
    return "UNKNOWN";
}

/* This is for something that will play nicely with HTML or GraphViz*/
char *lexemePunctToEncodedString(s64 op) {
    static char buf[4];
    switch(op) {
    case '\\':               return "\\";
    case '\n':               return "\\n";
    case '\t':               return "\\t";
    case '\r':               return "\\r";
    case '\"':               return "&#34;";
    case '\'':               return "&#39;";
    case ' ':                return "&#32;";
    case '>':                return "&#62;";
    case '<':                return "&#60;";
    case '&':                return "&#38;";
    case '|':                return "&#124;";
    case ';':                return "&#59;";
    case '@':                return "&#64;";
    case '=':                return "&#61;";
    case '(':                return "&#40;";
    case ')':                return "&#41;";
    case '~':                return "&#126;";
    case '^':                return "&#94;";
    case '_':                return "&#65;";
    case '!':                return "&#33;";
    case '{':                return "&#123;";
    case '}':                return "&#125;";
    case '[':                return "&#91;";
    case ']':                return "&#93;";
    case '`':                return "&#96;";
    case '*':                return "&#42;";
    case '+':                return "&#43;";
    case '-':                return "&#45;";
    case '/':                return "&#47;";
    case '%':                return "&#37;";
    case '$':                return "&#36;";
    case '#':                return "&#35;";
    case ',':                return "&#44;";
    case '.':                return "&#46;";
    case '?':                return "&#63;";
    case ':':                return "&#48;";

    case TK_EQU_EQU:         return "&#61;&#61;";
    case TK_NOT_EQU:         return "&#33;&#61;";
    case TK_LESS_EQU:        return "&#60;&#61;";
    case TK_GREATER_EQU:     return "&#62;&#61;";      
    case TK_AND_AND:         return "&#38;&#38;";
    case TK_OR_OR:           return "&#124;&#124;";
    case TK_SHL:             return "&#60;&#60;";
    case TK_SHL_EQU:         return "&#60;&#60;&#61;";
    case TK_SHR:             return "&#62;&#62;";
    case TK_SHR_EQU:         return "&#62;&#62;&#61;";
    case TK_MUL_EQU:         return "&#42;&#61;";
    case TK_DIV_EQU:         return "&#47;&#61;";
    case TK_OR_EQU:          return "&#124;&#61;";
    case TK_XOR_EQU:         return "&#94;&#61;";
    case TK_AND_EQU:         return "&#38;&#61;";
    case TK_SUB_EQU:         return "&#45;&#61;";
    case TK_ADD_EQU:         return "&#43;&#61;";
    case TK_MOD_EQU:         return "&#37;&#61;";
    case TK_ELLIPSIS:        return "&#48;&#48;&#48;";
    case TK_ARROW:           return "&#45;&#62;";
    case TK_PRE_PLUS_PLUS:   return "&#43;&#43;";
    case TK_PLUS_PLUS:       return "&#43;&#43;";
    case TK_PRE_MINUS_MINUS: return "&#45;&#45;";
    case TK_MINUS_MINUS:     return "&#45;&#45;";
    default: {
        int len = snprintf(buf,sizeof(buf),"%c",(char)op);
        buf[len] = '\0';
        return buf;
    }
    }
}

/* Convert all of this to a massive lookup table */
char *lexemePunctToString(s64 op) {
    static char buf[4];
    switch (op) {
    case '\\':               return "\\";
    case '\n':               return "\\n";
    case '\t':               return "\\t";
    case '\r':               return "\\r";
    case '\"':               return "\\\"";
    case '\'':               return "\\\'";
    case '\0':               return "\\0'";
    case TK_AND_AND:         return "&&";
    case TK_OR_OR:           return "||";
    case TK_EQU_EQU:         return "==";
    case TK_NOT_EQU:         return "!=";
    case TK_LESS_EQU:        return "<=";
    case TK_GREATER_EQU:     return ">=";
    case TK_PLUS_PLUS:       return "++";
    case TK_MINUS_MINUS:     return "--";
    case TK_SHL:             return "<<";
    case TK_SHR:             return ">>";
    case TK_ARROW:           return "->";
    case TK_DBL_COLON:       return "::";
    case TK_ELLIPSIS:        return "...";
    case TK_SHL_EQU:         return "<<=";
    case TK_SHR_EQU:         return ">>=";
    case TK_MUL_EQU:         return "*=";
    case TK_DIV_EQU:         return "/=";
    case TK_OR_EQU:          return "|=";
    case TK_XOR_EQU:         return "^=";
    case TK_AND_EQU:         return "&=";
    case TK_SUB_EQU:         return "-=";
    case TK_ADD_EQU:         return "+=";
    case TK_MOD_EQU:         return "%=";
    case TK_PRE_PLUS_PLUS:   return "++";
    case TK_PRE_MINUS_MINUS: return "--";
    default: {
        int len = snprintf(buf,sizeof(buf),"%c",(char)op);
        buf[len] = '\0';
        return buf;
    }
    }
}

char *lexemePunctToStringWithFlags(s64 op, u64 flags) {
    if (flags & LEXEME_ENCODE_PUNCT) return lexemePunctToEncodedString(op);
    else                             return lexemePunctToString(op);
}

AoStr *lexemeToAoStr(Lexeme *tok) {
    if (!tok) {
        return aoStrPrintf("(null)");
    }
    AoStr *str = aoStrNew();
    char *tmp;
    switch (tok->tk_type) {
        case TK_COMMENT: {
            aoStrCatPrintf(str,"TK_COMMENT    %.*s",tok->len,tok->start);
            return str;
        }
        case TK_IDENT:
            aoStrCatPrintf(str,"TK_IDENT      %.*s",tok->len,tok->start);
            return str;
        case TK_CHAR_CONST:
            aoStrCatPrintf(str,"TK_CHAR_CONST %x",tok->i64);
            return str;
        case TK_PUNCT: {
            tmp = lexemePunctToString(tok->i64);
            aoStrCatPrintf(str,"TK_PUNCT      %s", tmp);
            return str;
        }
        case TK_I64:
            aoStrCatPrintf(str,"TK_I64        %lld",tok->i64);
            return str;
        case TK_F64:
            aoStrCatPrintf(str,"TK_F64        %g",tok->f64);
            return str;
        case TK_STR:
            aoStrCatPrintf(str,"TK_STR        \"%.*s\"",tok->len,tok->start);
            return str;
        case TK_EOF:
            aoStrCatPrintf(str,"TK_EOF");
            return str;
        case TK_KEYWORD: {
            aoStrCatPrintf(str,"TK_KEYWORD    ");
            switch (tok->i64) {
                case KW_CLASS:       aoStrCatPrintf(str,"class");   break;
                case KW_UNION:       aoStrCatPrintf(str,"union");   break;
                case KW_U0:          aoStrCatPrintf(str,"U0");      break;
                case KW_BOOL:        aoStrCatPrintf(str,"Bool");    break;
                case KW_I8:          aoStrCatPrintf(str,"I8");      break;
                case KW_U8:          aoStrCatPrintf(str,"U8");      break;
                case KW_I16:         aoStrCatPrintf(str,"I16");     break;
                case KW_U16:         aoStrCatPrintf(str,"U16");     break;
                case KW_I32:         aoStrCatPrintf(str,"I32");     break;
                case KW_U32:         aoStrCatPrintf(str,"U32");     break;
                case KW_I64:         aoStrCatPrintf(str,"I64");     break;
                case KW_U64:         aoStrCatPrintf(str,"U64");     break;
                case KW_F32:         aoStrCatPrintf(str,"F32");     break;
                case KW_F64:         aoStrCatPrintf(str,"F64");     break;
                case KW_PUBLIC:      aoStrCatPrintf(str,"public");  break;
                case KW_ATOMIC:      aoStrCatPrintf(str,"atomic");  break;
                case KW_DEFINE:      aoStrCatPrintf(str,"define");  break;
                case KW_SIZEOF:      aoStrCatPrintf(str,"sizeof");  break;
                case KW_ALIGNOF:     aoStrCatPrintf(str,"alignof"); break;
                case KW_TYPEOF:      aoStrCatPrintf(str,"typeof");  break;
                case KW_C_TYPEOF:    aoStrCatPrintf(str,"typeof");  break;
                case KW_RETURN:      aoStrCatPrintf(str,"return");  break;
                case KW_TRY:         aoStrCatPrintf(str,"try");     break;
                case KW_CATCH:       aoStrCatPrintf(str,"catch");   break;
                case KW_THROW:       aoStrCatPrintf(str,"throw");   break;
                case KW_REG:         aoStrCatPrintf(str,"reg");     break;
                case KW_NOREG:       aoStrCatPrintf(str,"noreg");   break;
                case KW_SWITCH:      aoStrCatPrintf(str,"switch");  break;
                case KW_CASE:        aoStrCatPrintf(str,"case");    break;
                case KW_BREAK:       aoStrCatPrintf(str,"break");   break;
                case KW_CONTINUE:    aoStrCatPrintf(str,"continue"); break;
                case KW_ASM:         aoStrCatPrintf(str,"asm");     break;
                case KW_ASM_EXTERN:  aoStrCatPrintf(str,"_extern"); break;
                case KW_EXTERN:      aoStrCatPrintf(str,"extern");  break;
                case KW_PRIVATE:     aoStrCatPrintf(str,"private");  break;
                case KW_INLINE:      aoStrCatPrintf(str,"inline");  break;
                case KW_FOR:         aoStrCatPrintf(str,"for");     break;
                case KW_WHILE:       aoStrCatPrintf(str,"while");   break;
                case KW_VOLATILE:    aoStrCatPrintf(str,"volatile"); break;
                case KW_GOTO:        aoStrCatPrintf(str,"goto");    break;
                case KW_IF:          aoStrCatPrintf(str,"if");      break;
                case KW_ELSE:        aoStrCatPrintf(str,"else");    break;
                case KW_ELIF:        aoStrCatPrintf(str,"elif");    break;
                case KW_IF_NDEF:     aoStrCatPrintf(str,"ifndef");  break;
                case KW_IF_DEF:      aoStrCatPrintf(str,"ifdef");   break;
                case KW_ELIF_DEF:    aoStrCatPrintf(str,"elifdef");   break;
                case KW_ENDIF:       aoStrCatPrintf(str,"endif");   break;
                case KW_UNDEF:       aoStrCatPrintf(str,"undef");   break;
                case KW_AUTO:        aoStrCatPrintf(str,"auto");    break;
                case KW_DEFAULT:     aoStrCatPrintf(str,"default"); break;
                case KW_DO:          aoStrCatPrintf(str,"do");      break;
                case KW_STATIC:      aoStrCatPrintf(str,"static");  break;
                case KW_DEFINED:     aoStrCatPrintf(str,"defined"); break;

                case KW_PP_INCLUDE:  aoStrCatPrintf(str,"#include"); break;
                case KW_PP_IF:       aoStrCatPrintf(str,"#if"); break;   
                case KW_PP_ELSE:     aoStrCatPrintf(str,"#else"); break;   
                case KW_PP_DEFINE:   aoStrCatPrintf(str,"#define"); break;  
                case KW_PP_IF_NDEF:  aoStrCatPrintf(str,"#ifndef"); break; 
                case KW_PP_IF_DEF:   aoStrCatPrintf(str,"#ifdef"); break;
                case KW_PP_ELIF_DEF: aoStrCatPrintf(str,"#elifdef"); break;
                case KW_PP_ENDIF:    aoStrCatPrintf(str,"#endif"); break;   
                case KW_PP_ELIF:     aoStrCatPrintf(str,"#elif"); break;    
                case KW_PP_DEFINED:  aoStrCatPrintf(str,"#defined"); break; 
                case KW_PP_UNDEF:    aoStrCatPrintf(str,"#undef"); break;  
                case KW_PP_ERROR:    aoStrCatPrintf(str,"#error"); break;
                case KW_PP_LINK:     aoStrCatPrintf(str,"#link"); break;
                case KW_PP_IF_JIT:   aoStrCatPrintf(str,"#ifjit"); break;
                case KW_PP_IF_AOT:   aoStrCatPrintf(str,"#ifaot"); break;

                default:
                    loggerPanic("line %d: Keyword %.*s: is not defined\n",
                            tok->line,tok->len,tok->start);
            }
            return str;
        }
    }
    /* The token ring's sentinel, or a type with no spelling: describing
     * a token is only ever for a diagnostic, which must still print */
    aoStrCatPrintf(str, "%.*s", tok->len, tok->start ? tok->start : "?");
    return str;
}

char *lexemeToString(Lexeme *tok) {
    return aoStrMove(lexemeToAoStr(tok));
}

/* Print one lexeme */
void lexemePrint(Lexeme *le) {
    if (le) {
        char *str = lexemeToString(le);
        printf("%d: %s\n", le->line, str);
      //  free(str);
    }
}

static char lexNextChar(Lexer *l) {
    l->start = l->ptr;
    LexFile *lex_file;
    char ch = '\0';
    if (l->ptr) {
        ch = *l->ptr;
    }
    if (ch == '\0') {
        if (listEmpty(l->files)) return '\0';
        if ((lex_file = listPop(l->files)) == NULL) {
            return '\0';
        }
        l->cur_file = lex_file;
        l->ptr = lex_file->ptr;
        l->lineno = lex_file->lineno;
        l->line_start_ptr = lex_file->line_start_ptr;
        ch = *l->ptr;
        l->cur_ch = ch;
        l->start = l->ptr;
        l->ptr++;
        return ch;
    } else {
        l->cur_ch = ch;
        l->start = l->ptr;
        l->ptr++;
    }
    return ch;
}

static void lexRewindChar(Lexer *l) {
    l->ptr--;
}

/* Doese the next character match the expected character */
static int lexPeekMatch(Lexer *l, char expected) {
    return *l->ptr == expected;
}

static char lexPeek(Lexer *l) {
    return *l->ptr;
}

/* Read an entire file to a mallocated buffer */
char *lexReadfile(char *path, s64 *_len) {
    int fd;
    if ((fd = open(path, O_RDONLY, 0644)) == -1) {
        loggerPanic("Failed to open file: %s\n", path);
    }
 
    int len = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);

    /* Add a `+1` for `\0` */
    char *buf = (char *)malloc((sizeof(char) * len)+1);
    int size = 0;
    int rbytes = 0;
    while ((rbytes = read(fd,buf,len)) != 0) {
        size += rbytes;
    }

    if (size != len) {
        loggerPanic("Failed to read whole file\n");
    }

    *_len = len;
    buf[len] = '\0';
    close(fd);

    /* Allow the file to be run as a script via a shebang, e.g.
     * `#!/usr/bin/env -S hcc -jit`. `#!` ... Jsut skip the line */
    if (len >= 2 && buf[0] == '#' && buf[1] == '!') {
        for (int i = 0; i < len && buf[i] != '\n'; ++i) {
            buf[i] = ' ';
        }
    }

    return buf;
}

void lexPushFile(Lexer *l, AoStr *filename) {
    /* We need to save what we are currently lexing and 
     * make the file we've just seen the file we want to lex */
    LexFile *f = (LexFile *)malloc(sizeof(LexFile));
    s64 file_len = 0;
    char *src = lexReadfile(filename->data, &file_len);
    AoStr *src_code = aoStrNew();
    src_code->data = src;
    src_code->len = file_len;
    src_code->capacity = 0;

    f->ptr = src_code->data;
    f->src = src_code;
    f->lineno = 1;
    f->line_start_ptr = src_code->data;
    f->filename = filename;
    f->file_id = 0; /* registered lazily by cctrlTokenGet */
    setAdd(l->seen_files,filename->data);
    if (l->cur_file) {
        /* Snapshot the outgoing file's cursor state so column maths
         * still works when we pop back to it after an `#include`. */
        l->cur_file->ptr = l->ptr;
        l->cur_file->lineno = l->lineno;
        l->cur_file->line_start_ptr = l->line_start_ptr;
        listAppend(l->files,l->cur_file);
    }
    l->cur_file = f;
    l->ptr = f->ptr;
    l->lineno = f->lineno;
    l->line_start_ptr = f->line_start_ptr;
    l->start = f->ptr;
}

/* Push an in-memory buffer as if it were a file. The REPL lexes each
 * input through here rather than lexInit(l, source, ...) because a
 * bare string source has no LexFile - and the diagnostic renderer
 * (and `#include` save/restore) both need `l->cur_file` to be real.
 * `src` is borrowed; it must outlive the parse of this buffer. */
void lexPushString(Lexer *l, char *name, char *src, s64 len) {
    LexFile *f = (LexFile *)malloc(sizeof(LexFile));
    AoStr *src_code = aoStrNew();
    src_code->data = src;
    src_code->len = len;
    src_code->capacity = 0;

    f->ptr = src_code->data;
    f->src = src_code;
    f->lineno = 1;
    f->line_start_ptr = src_code->data;
    f->filename = aoStrDupRaw(name, strlen(name));
    f->file_id = 0; /* registered lazily by cctrlTokenGet */
    if (l->cur_file) {
        l->cur_file->ptr = l->ptr;
        l->cur_file->lineno = l->lineno;
        l->cur_file->line_start_ptr = l->line_start_ptr;
        listAppend(l->files,l->cur_file);
    }
    l->cur_file = f;
    l->ptr = f->ptr;
    l->lineno = f->lineno;
    l->line_start_ptr = f->line_start_ptr;
    l->start = f->ptr;
}

static void lexSkipCodeComment(Lexer *l) {
    if (*l->ptr == '/') {
        while (*l->ptr != '\0') {
            if (*l->ptr == '\n') {
                break;
            }
            l->ptr++;
        }
    } else if (*l->ptr == '*') {
        int start_line = l->lineno;
        while (*l->ptr != '\0') {
            if (*l->ptr == '*' && *(l->ptr + 1) == '/') {
                l->ptr += 2;
                return;
            }
            if (*l->ptr == '\n') {
                l->lineno++;
                l->line_start_ptr = l->ptr + 1;
            }
            l->ptr++;
        }
        /* Walked off EOF without seeing the closing delimiter: treat
         * the comment as running to EOF and keep going. This is the
         * editor reality (the user just typed the opener) - and
         * raising here proved fatal to embedders: the raise can fire
         * during token PREFILL when no recovery point is armed, and
         * cctrlTerminate's fallback is exit(). The parser reports the
         * truncated input on its own. */
        (void)start_line;
    }
}

static int countNumberLen(Lexer *l, char *ptr, int *isfloat, int *ishex,
                          int *err) {
    char *start = ptr;
    int seen_e = 0;

    /* `1e-5`: a sign straight after a decimal exponent belongs to it */
    while (!isNumTerminator(*ptr) ||
           ((*ptr == '-' || *ptr == '+') && ptr > start &&
            (ptr[-1] == 'e' || ptr[-1] == 'E') && !*ishex &&
            !(start[0] == '0' && (start[1] == 'x' || start[1] == 'X')))) {
        switch (*ptr) {
        case 'e':
        case 'E':
            if (!*ishex) {
                if (seen_e) {
                    loggerWarning("line %d: Hex and seen e\n", l->lineno);
                    *err = 1;
                    return -1;
                }
                seen_e = 1;
            }
            break;
        case 'x':
        case 'X':
            if (*ishex) {
                loggerWarning("line %d: seen x\n", l->lineno);
                *err = 1;
                return -1;
            }
            *ishex = 1;
            break;
        case '-':
        case '+':
            break;

        case '.':
            /* `case 4...7:` - the number ends at the `...` */
            if (ptr[1] == '.' && ptr[2] == '.') goto number_done;
            if (*isfloat) {
                *err = 1;
                return -1;
            }
            *isfloat = 1;
            break;
        /* Anything else is invalid */
        default:
            /* `f32`/`f64` end a float; in hex they are digits:
             * 0x9f64e2a1 */
            if (*ptr == 'f' && !*ishex) {
                if (*(ptr+1) != '\0' && *(ptr+1) == '3' && 
                   *(ptr+2) != '\0' && *(ptr+2) == '2') {
                    ptr += 2;
                    *isfloat = 1;
                    break;
                } else if (*(ptr+1) != '\0' && *(ptr+1) == '6' && 
                           *(ptr+2) != '\0' && *(ptr+2) == '4') {
                    ptr += 2;
                    *isfloat = 1;
                    break;
                }
            } else if (!isHex(*ptr)) {
                loggerWarning("line %d: Number errored with char: '%c'\n",l->lineno,*ptr);
                *err = 1;
                return -1;
            }
            break;
        }
        ptr++;
    }
number_done:

    /* `1e-5` is a float even without a `.` */
    if (seen_e && !*ishex) {
        *isfloat = 1;
    }

    /* Floating point hex does not exist */
    if (*isfloat && *ishex) {
        *err = 1;
        loggerWarning("line %d: LEX error is float and ishex\n",l->lineno);
        return -1;
    }

    /* Exponent hex does not exist */
    if (*ishex && seen_e) {
        *err = 1;
        loggerWarning("line %d: lexer seen_e and ishex\n", l->lineno);
        return -1;
    }

    return ptr - start;
}

int lexIdentifier(Lexer *l, char ch) {
    int i = 0;
    while (ch && (isalnum(ch) || ch == '_' ||  ch == '$')) {
        i++;
        ch = lexNextChar(l);
    }

    l->cur_strlen = i;
    if (ch != '\0') {
        lexRewindChar(l);
    }
    return TK_IDENT;
}

/* As this function escapes strings we pass in `_real_len` to be able 
 * to capture the length of the string minus escape sequences. 
 * The string is allocated from the lexers arean not the global allocator */
char *lexString(Lexer *l, char terminator, s64 *_real_len, int *_buffer_len) {
    u32 capacity = 64;
    int len = 0;
    s64 real_len = 0;

    char *buffer = lexerAllocateBuffer(64);
    char ch = '\0';

    while ((ch = lexNextChar(l)) != terminator) {
        real_len++;
        if (ch == '\n') {
            l->lineno++;
            l->line_start_ptr = l->ptr;
        }

        if ((unsigned int)(len + 3) >= capacity) {
            buffer = lexerReAllocBuffer(buffer, len, capacity * 2);
            capacity *= 2;
        }

        if (!ch || ch == terminator) {
            goto done;
        } else if (ch == '\\') {
            ch = lexNextChar(l);

            buffer[len++] = '\\';
            /* Anything that is not a plain letter escape is written as
             * exactly three octal digits: the assembler and the JIT both
             * read `\ooo` the same way, where `\x` in an assembler takes
             * every hex digit that follows and would eat the next char. */
            int byte = -1;
            switch (ch) {
                case '\\': buffer[len++] = '\\'; break;
                case '\'': buffer[len++] = '\''; break;
                case '`':  buffer[len++] = '`' ; break;
                case '"':  buffer[len++] = '"' ; break;
                case 'n':  buffer[len++] = 'n' ; break;
                case 'r':  buffer[len++] = 'r' ; break;
                case 't':  buffer[len++] = 't' ; break;
                case 'b':  buffer[len++] = 'b' ; break;
                case 'f':  buffer[len++] = 'f' ; break;
                case 'v':  byte = 0x0B; break;
                case 'a':  byte = 0x07; break;
                case 'e':  byte = 0x1B; break; /* GNU: ESC */
                case '?':  len--; buffer[len++] = '?'; break;
                case '0': case '1': case '2': case '3':
                case '4': case '5': case '6': case '7': {
                    int v = ch - '0';
                    for (int d = 1; d < 3; ++d) {
                        char o = lexPeek(l);
                        if (o < '0' || o > '7') break;
                        lexNextChar(l);
                        v = v * 8 + (o - '0');
                    }
                    byte = v & 0xFF;
                    break;
                }
                case 'x':
                case 'X': {
                    int v = 0, d = 0;
                    for (; d < 2; ++d) {
                        char h = lexPeek(l);
                        if (!isxdigit((unsigned char)h)) break;
                        lexNextChar(l);
                        v = v * 16 + (isdigit((unsigned char)h)
                                      ? h - '0' : (tolower(h) - 'a' + 10));
                    }
                    if (d == 0 && !(l->flags & CCF_PERMISSIVE)) {
                        lexRaise(l, "`\\x` needs at least one hex digit");
                    }
                    byte = v;
                    break;
                }
            default:
                if (l->flags & CCF_PERMISSIVE) {
                    /* Absorb literally - the renderer just wants
                     * a syntax-coloured echo, not validation. */
                    buffer[len++] = (char)ch;
                    break;
                }
                lexRaise(l, "Invalid escape character: '\\%c'", (char)ch);
            }
            if (byte >= 0) {
                buffer[len++] = '0' + ((byte >> 6) & 3);
                buffer[len++] = '0' + ((byte >> 3) & 7);
                buffer[len++] = '0' + (byte & 7);
            }
        } else {
            /* Because HC can have multi line strings, tabs or other escaped 
             * characters which are typeable we need to escape them. */
            switch (ch) {
                case '\n':
                    buffer[len++] = '\\';
                    buffer[len++] = 'n';
                    break;
                case '\t':
                    buffer[len++] = '\\';
                    buffer[len++] = 't';
                    break;
                case '\r':
                    buffer[len++] = '\\';
                    buffer[len++] = 'r';
                    break;
                case '\f':
                    buffer[len++] = '\\';
                    buffer[len++] = 'f';
                    break;
                case '\v':
                    buffer[len++] = '\\';
                    buffer[len++] = '0';
                    buffer[len++] = '1';
                    buffer[len++] = '3';
                    break;
                default:
                    buffer[len++] = ch;
                    break;
            }
        }
    }

done:
    /* XXX: Should raise exception if we run out of tokens as it is 
     * an unterminated string. */
    real_len++; /* the NUL */
    buffer[len] = '\0';
    *_real_len = real_len;
    *_buffer_len = len;
    return buffer;
}

/* Length of the char const is returned, it OR's in at max 8 characters. 
 * A s64 being 64 bits and 64/8 = 8. */
u64 lexCharConst(Lexer *l) {
    u64 char_const = 0, idx;
    s64 hex_num = 0;
    s64 len, overflowed = 0;
    char ch;

    for (len = 0; ; ++len) {
        ch = lexNextChar(l);
        if (!ch || ch == '\'') {
            break;
        }
        if (len >= LEX_CHAR_CONST_LEN) {
            /* Absorb through to the closing quote so the raise below
             * (or the CCF_PERMISSIVE renderer, which only wants a
             * syntax-coloured echo) resumes after the constant rather
             * than in the middle of it. Skip the escaped character so
             * `\'` cannot end the constant early. */
            overflowed = 1;
            if (ch == '\\') lexNextChar(l);
            continue;
        }
        idx = len * 8;
        if (ch == '\\') {
            ch = lexNextChar(l);
            switch (ch) {
                case '0': case '1': case '2': case '3':
                case '4': case '5': case '6': case '7': {
                    unsigned long v = ch - '0';
                    for (int d = 1; d < 3; ++d) {
                        char o = lexPeek(l);
                        if (o < '0' || o > '7') break;
                        lexNextChar(l);
                        v = v * 8 + (o - '0');
                    }
                    char_const |= (v & 0xFF) << ((unsigned long)idx);
                    break;
                }
                case '\\': char_const |= (unsigned long)'\\' << ((unsigned long)idx); break;
                case 'a':  char_const |= (unsigned long)'\a' << ((unsigned long)idx); break;
                case 'b':  char_const |= (unsigned long)'\b' << ((unsigned long)idx); break;
                case 'e':  char_const |= (unsigned long)0x1B << ((unsigned long)idx); break;
                case '?':  char_const |= (unsigned long)'?' << ((unsigned long)idx); break;
                case '\'': char_const |= (unsigned long)'\'' << ((unsigned long)idx); break;
                case '`':  char_const |= (unsigned long)'`'  << ((unsigned long)idx); break;
                case '\"': char_const |= (unsigned long)'\"' << ((unsigned long)idx); break;
                case 'd':  char_const |= (unsigned long)'$'  << ((unsigned long)idx); break;
                case 'n':  {
                    char_const |= (unsigned long)'\n' << ((unsigned long)idx);
                    break;
                }
                case 'r':  char_const |= (unsigned long)'\r' << ((unsigned long)idx); break;
                case 't':  char_const |= (unsigned long)'\t' << ((unsigned long)idx); break;
                case 'v':  char_const |= (unsigned long)'\v' << ((unsigned long)idx); break;
                case 'f':  char_const |= (unsigned long)'\f' << ((unsigned long)idx); break;
                case 'x':
                case 'X':
                    hex_num = 0;
                    for (int i = 0; i < 2; ++i) {
                        ch = toupper(lexPeek(l));
                        if (!isHex(ch)) {
                            break;
                        }
                        lexNextChar(l);
                        if (ch <= '9') {
                            hex_num = (hex_num<<4)+ch-'0';
                        } else {
                            hex_num = (hex_num<<4)+ch-'A'+10;
                        }
                    }
                    char_const |= (unsigned long)hex_num << (unsigned long)(idx);
                    break;
                default:
                    char_const |= (unsigned long)'\\' << (unsigned long)(idx);
                    break;
            }
        } else {
            char_const |= (unsigned long)(((unsigned long)ch) << ((unsigned long)(idx)));
        }
    }

    if (!(l->flags & CCF_PERMISSIVE)) {
        if (overflowed) {
            lexRaise(l, "Char const limited to %d characters",
                     LEX_CHAR_CONST_LEN);
        }
        if (!ch) {
            lexRaise(l, "Unterminated char const");
        }
    }

    l->cur_i64 = char_const;
    l->cur_strlen = len;
    return TK_CHAR_CONST;
}

static int isOctal(char *p, int len) {
    for (int i = 0; i < len; ++i) if (p[i] < '0' || p[i] > '7') return 0;
    return 1;
}

int lexNumeric(Lexer *l, int _isfloat) {
    int ishex, isfloat, err, numlen;
    char *endptr;

    isfloat = _isfloat;

    ishex = isfloat = err = 0;
    char *start = l->ptr - 1;
    numlen = countNumberLen(l, start, &isfloat, &ishex, &err);
    if (err) {
        return -1;
    }

    /* C suffixes: 10u 10UL 10ll 1.5f. The value is the same; `u` makes
     * the literal unsigned, which C's conversions depend on. */
    int suffix = 0;
    l->num_suffix = 0;
    while (start[numlen + suffix] == 'u' || start[numlen + suffix] == 'U' ||
           start[numlen + suffix] == 'l' || start[numlen + suffix] == 'L' ||
           (isfloat && (start[numlen + suffix] == 'f' ||
                        start[numlen + suffix] == 'F'))) {
        char sc = start[numlen + suffix];
        if (!isfloat && (sc == 'u' || sc == 'U')) l->num_suffix |= LEX_NUM_UNSIGNED;
        if (!isfloat && (sc == 'l' || sc == 'L')) l->num_suffix |= LEX_NUM_LONG;
        suffix++;
    }

    l->cur_strlen = numlen + suffix;
    l->ptr += numlen + suffix - 1;
    if (isfloat) {
        l->cur_f64 = strtold(start, &endptr);
        return TK_F64;
    } else if (ishex) {
        l->cur_i64 = strtoull(start, &endptr, 16);
        l->ishex = ishex;
        return TK_I64;
    } else if (start[0] == '0' && (start[1] == 'b' || start[1] == 'B')) {
        l->cur_i64 = strtoull(start + 2, &endptr, 2);
        return TK_I64;
    } else if (start[0] == '0' && numlen > 1 && isOctal(start, numlen) &&
               !(l->flags & CCF_ASM_BLOCK)) {
        /* C octal: 0755 */
        l->cur_i64 = strtoull(start, &endptr, 8);
        return TK_I64;
    } else {
        l->cur_i64 = strtoull(start, &endptr, 10);
        return TK_I64;
    }
}

/* This hcc's own path, to run a `#exe` block with */
static char *lexSelfPath(void) {
    static char path[PATH_MAX];
    if (path[0]) return path;
#ifdef __APPLE__
    char raw[PATH_MAX];
    uint32_t size = sizeof(raw);
    if (_NSGetExecutablePath(raw, &size) != 0) return NULL;
    if (!realpath(raw, path)) return NULL;
#else
    ssize_t n = readlink("/proc/self/exe", path, sizeof(path) - 1);
    if (n <= 0) return NULL;
    path[n] = '\0';
#endif
    return path;
}

/* `'...'` for the shell */
static void lexShellQuote(AoStr *out, const char *s) {
    aoStrPutChar(out, '\'');
    for (; *s; s++) {
        if (*s == '\'') aoStrCat(out, "'\\''");
        else aoStrPutChar(out, *s);
    }
    aoStrPutChar(out, '\'');
}

/* The text of a `{ ... }` block from l->ptr, braces in strings, character
 * constants and comments not counted. l->ptr ends past the `}`. */
static AoStr *lexTakeBracedBlock(Lexer *l) {
    while (*l->ptr == ' ' || *l->ptr == '\t' || *l->ptr == '\n' ||
           *l->ptr == '\r') {
        if (*l->ptr == '\n') l->lineno++;
        l->ptr++;
    }
    if (*l->ptr != '{') lexRaise(l, "`#exe` needs a `{` block");
    char *start = ++l->ptr;
    int depth = 1;
    while (*l->ptr && depth > 0) {
        char c = *l->ptr;
        if (c == '"' || c == '\'') {
            l->ptr++;
            while (*l->ptr && *l->ptr != c) {
                if (*l->ptr == '\\' && l->ptr[1]) l->ptr++;
                if (*l->ptr == '\n') l->lineno++;
                l->ptr++;
            }
        } else if (c == '/' && l->ptr[1] == '/') {
            while (*l->ptr && *l->ptr != '\n') l->ptr++;
            continue;
        } else if (c == '/' && l->ptr[1] == '*') {
            l->ptr += 2;
            while (*l->ptr && !(*l->ptr == '*' && l->ptr[1] == '/')) {
                if (*l->ptr == '\n') l->lineno++;
                l->ptr++;
            }
            if (*l->ptr) l->ptr++;
        } else if (c == '{') {
            depth++;
        } else if (c == '}') {
            depth--;
        } else if (c == '\n') {
            l->lineno++;
        }
        if (*l->ptr) l->ptr++;
    }
    if (depth != 0) lexRaise(l, "`#exe` block has no closing `}`");
    return aoStrDupRaw(start, (l->ptr - 1) - start);
}

/* TempleOS `#exe { ... }`: run the block now, as a program of its own
 * under the JIT, and compile what it StreamPrint()s in its place. Its
 * other output goes to stderr, as compile time messages. The block sees
 * the standard library, not what this file defined before it. */
int lex_exe_enabled = 1;

static void lexRunExeBlock(Lexer *l) {
    /* A block that failed: error recovery can lex it again, and running
     * it again would only repeat its errors */
    static AoStr *failed = NULL;
    AoStr *body = lexTakeBracedBlock(l);
    /* In a branch #if leaves out: skipped, never run */
    if ((l->flags & CCF_PERMISSIVE) || !lex_exe_enabled) return;
    if (failed && failed->len == body->len &&
        !memcmp(failed->data, body->data, body->len)) {
        lexRaise(l, "`#exe` block failed");
    }
    char *self = lexSelfPath();
    if (!self) lexRaise(l, "`#exe`: cannot find this hcc to run the block");

    const char *depth_env = getenv("HCC_EXE_DEPTH");
    int depth = depth_env ? atoi(depth_env) : 0;
    if (depth >= 8) lexRaise(l, "`#exe` blocks nested more than 8 deep");

    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp";
    char src_path[PATH_MAX], out_path[PATH_MAX];
    snprintf(src_path, sizeof(src_path), "%s/hcc-exe-XXXXXX", tmp);
    snprintf(out_path, sizeof(out_path), "%s/hcc-exe-out-XXXXXX", tmp);
    int src_fd = mkstemp(src_path);
    int out_fd = mkstemp(out_path);
    if (src_fd < 0 || out_fd < 0) lexRaise(l, "`#exe`: no temporary file");
    close(out_fd);
    if (write(src_fd, body->data, body->len) != (ssize_t)body->len ||
        write(src_fd, "\n", 1) != 1) {
        close(src_fd);
        lexRaise(l, "`#exe`: cannot write the block");
    }
    close(src_fd);
    /* hcc picks the language by extension */
    char hc_path[PATH_MAX + 4];
    snprintf(hc_path, sizeof(hc_path), "%s.HC", src_path);
    rename(src_path, hc_path);

    AoStr *cmd = aoStrNew();
    aoStrCatFmt(cmd, "HCC_EXE_STREAM=1 HCC_EXE_DEPTH=%i ", depth + 1);
    lexShellQuote(cmd, self);
    if (l->cc && l->cc->install_dir) {
        aoStrCat(cmd, " ");
        AoStr *opt = aoStrPrintf("--install-dir=%s", l->cc->install_dir);
        lexShellQuote(cmd, opt->data);
    }
    aoStrCat(cmd, " -jit ");
    lexShellQuote(cmd, hc_path);
    aoStrCat(cmd, " 3>");
    lexShellQuote(cmd, out_path);
    aoStrCat(cmd, " 1>&2");

    fflush(stdout);
    int status = system(cmd->data);
    unlink(hc_path);

    FILE *fp = fopen(out_path, "rb");
    char *text = NULL;
    long len = 0;
    if (fp) {
        fseek(fp, 0, SEEK_END);
        len = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        text = (char *)malloc(len + 1);
        if (len > 0 && fread(text, 1, len, fp) != (size_t)len) len = 0;
        text[len] = '\0';
        fclose(fp);
    }
    unlink(out_path);
    if (status == -1 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        failed = body;
        lexRaise(l, "`#exe` block failed (exit %d)",
                 WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
    if (text && len > 0) {
        lexPushString(l, "<#exe>", text, len);
    } else {
        free(text);
    }
}

LexerType *lexPreProcDirective(Lexer *l) {
    Lexeme le;
    if (!lex(l,&le)) return 0;

    /* TempleOS documentation/assertion directives: `#help_index "..."`,
     * `#help_file "..."` and `#assert <expr>` have no meaning here -
     * consume to end of line so TempleOS-origin sources parse. NULL
     * tells the caller to keep lexing. */
    if ((le.len == 10 && !memcmp(le.start, str_lit("help_index"))) ||
        (le.len == 9  && !memcmp(le.start, str_lit("help_file")))  ||
        (le.len == 6  && !memcmp(le.start, str_lit("assert"))))
    {
        while (*l->ptr != '\0' && *l->ptr != '\n') l->ptr++;
        return NULL;
    }

    if (le.len == 3 && !memcmp(le.start, "exe", 3)) {
        lexRunExeBlock(l);
        return NULL;
    }

    /* `# 12 "file.c"` line markers (as `cc -E` writes them) */
    if (le.tk_type == TK_I64) {
        while (*l->ptr != '\0' && *l->ptr != '\n') l->ptr++;
        return NULL;
    }

    char buffer[64];
    s64 len = snprintf(buffer,sizeof(buffer),"#%.*s",le.len,le.start);
    LexerType *type = mapGetLen(l->symbol_table,buffer,len);
    if (!type && (l->flags & CCF_PERMISSIVE)) {
        /* Unknown directives inside skipped #if regions are ignored */
        while (*l->ptr != '\0' && *l->ptr != '\n') l->ptr++;
        return NULL;
    }
    if (!type) {
        lexRaise(l, "invalid preprocessor directive '%s'", buffer);
    }
    return type;
}

static int lexCore(Lexer *l, Lexeme *le) {
    char ch, *start;
    int tk_type;
    LexerType *type;

    while (1) {
        ch = lexNextChar(l);
        start = l->start;

        /* Capture the *start* position of the token. Most iterations are
         * ignored like whitespace or comments but the iteration that returns a
         * lexeme will have the right values here. Multi-line tokens like strings
         * still report the opening line/column even after `lexString` bumps
         * `lineno` and line_start_ptr past the embedded newlines. */
        l->tok_start_line = l->lineno;
        if (start >= l->line_start_ptr) {
            l->tok_start_col = (int)(start - l->line_start_ptr) + 1;
        } else {
            l->tok_start_col = 1;
        }

        switch (ch) {
            case '\r':
            case '\n':
                l->lineno++;
                l->line_start_ptr = l->ptr;
                if (l->flags & (CCF_ACCEPT_NEWLINES|CCF_ACCEPT_WHITESPACE)) {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                    return 1;
                }
                break;

            case '\t':
            case ' ':
                if (l->flags & (CCF_ACCEPT_WHITESPACE)) {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                    return 1;
                }
                break;


            case '\0':
                return 0;

            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                if ((tk_type = lexNumeric(l,0)) == -1) {
                    /* In a directive any pp-number is a token, used or
                     * not: `#define UTHASH_VERSION 2.3.0`. It stays one
                     * word, so `#` spells it back and code that uses
                     * it as a number gets an error there. */
                    if (l->flags & CCF_PP_BODY) {
                        char *p = start + 1;
                        while (isalnum((unsigned char)*p) || *p == '_' ||
                               *p == '.' ||
                               ((*p == '+' || *p == '-') &&
                                (p[-1] == 'e' || p[-1] == 'E' ||
                                 p[-1] == 'p' || p[-1] == 'P'))) {
                            p++;
                        }
                        l->ptr = p;
                        le->tk_type = TK_IDENT;
                        le->start = start;
                        le->len = (int)(p - start);
                        le->line = l->lineno;
                        return 1;
                    }
                    lexRaise(l, "malformed numeric literal");
                }
                le->len = l->cur_strlen;
                le->tk_type = tk_type;
                le->line = l->lineno;
                le->start = start;
                if (tk_type == TK_F64) {
                    le->f64 = l->cur_f64;
                } else {
                    le->i64 = l->cur_i64;
                }
                le->ishex = l->ishex;
                le->num_suffix = l->num_suffix;
                l->ishex = 0;
                l->num_suffix = 0;
                return 1;

            case '\"': {
                le->len = 0;
                le->i64 = 0;
                le->start = lexString(l,'"',&le->i64,&le->len);
                le->tk_type = TK_STR;
                le->line = l->lineno;
                l->cur_str = NULL;
                l->cur_strlen = 0;
                return 1;
            }

            case '\'':
                lexCharConst(l);
                le->start = start+1;
                le->len = l->cur_strlen;
                le->i64 = l->cur_i64;
                le->tk_type = TK_CHAR_CONST;
                l->cur_str = NULL;
                l->cur_strlen = 0;
                le->line = l->lineno;
                return 1;

            case '/':
                if (*l->ptr == '/' || *l->ptr == '*') {
                    start = l->ptr-1;
                    lexSkipCodeComment(l);
                    s64 lineno = l->lineno;
                    if (l->flags & CCF_ACCEPT_COMMENTS) {
                        s64 len = l->ptr-start;
                        le->start = start;
                        le->len = len;
                        le->line = lineno;
                        le->tk_type = TK_COMMENT;
                        return 1;
                    }
                } else {
                    if (lexPeekMatch(l,'=')) {
                        lexNextChar(l);
                        lexemeAssignOp(le,start,2,TK_DIV_EQU,l->lineno);
                        return 1;
                    } else {
                    /* Divide */
                        lexemeAssignOp(le,start,1,ch,l->lineno);
                        return 1;
                    }
                }
                break;

            case '=':
                /* Check for equality */
                if (lexPeekMatch(l,'=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_EQU_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;
            
            case '<':
                if (lexPeekMatch(l,'=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_LESS_EQU,l->lineno);
                } else if (lexPeekMatch(l, '<')) {
                    lexNextChar(l);
                    if (lexPeekMatch(l, '=')) {
                        lexNextChar(l);
                        lexemeAssignOp(le,start,3,TK_SHL_EQU,l->lineno);
                    } else {
                        lexemeAssignOp(le,start,2,TK_SHL,l->lineno);
                    }
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;
            
            case '>':
                if (lexPeekMatch(l,'=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_GREATER_EQU,l->lineno);
                } else if (lexPeekMatch(l, '>')) {
                    lexNextChar(l);
                    if (lexPeekMatch(l, '=')) {
                        lexNextChar(l);
                        lexemeAssignOp(le,start,3,TK_SHR_EQU,l->lineno);
                    } else {
                        lexemeAssignOp(le,start,2,TK_SHR,l->lineno);
                    }
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '+':
                if (lexPeekMatch(l,'+')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_PLUS_PLUS,l->lineno);
                } else if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_ADD_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '-':
                if (lexPeekMatch(l,'-')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_MINUS_MINUS,l->lineno);
                } else if (lexPeekMatch(l, '>')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_ARROW,l->lineno);
                } else if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_SUB_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;
            
            case '!':
                if (lexPeekMatch(l,'=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_NOT_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '&':
                if (lexPeekMatch(l,'&')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_AND_AND,l->lineno);
                } else if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_AND_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '|':
                if (lexPeekMatch(l,'|')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_OR_OR,l->lineno);
                } else if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_OR_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '*':
                if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_MUL_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '%':
                if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_MOD_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;
            
            case '^':
                if (lexPeekMatch(l, '=')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_XOR_EQU,l->lineno);
                } else {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                }
                return 1;

            case '$':
            case '@':
                if (l->flags & CCF_ASM_BLOCK) {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                    return 1;
                }
                break;
            case '.':
                if (isNum(lexPeek(l))) {
                    if ((tk_type = lexNumeric(l,0)) == -1) {
                        lexRaise(l, "malformed numeric literal");
                    }
                    le->len = l->ptr - start;
                    le->tk_type = tk_type;
                    le->line = l->lineno;
                    if (tk_type == TK_F64) {
                        le->f64 = l->cur_f64;
                    } else {
                        le->i64 = l->cur_i64;
                    }
                    le->ishex = l->ishex;
                    le->num_suffix = l->num_suffix;
                    l->ishex = 0;
                    l->num_suffix = 0;
                    return 1;
                } else if (lexPeekMatch(l,'.')) {
                    lexNextChar(l);
                    if (lexPeekMatch(l,'.')) {
                        lexNextChar(l);
                        lexemeAssignOp(le,start,3,TK_ELLIPSIS,l->lineno);
                        return 1;
                    }
                    lexRaise(l, "`..` is an invalid token sequence");
                }
                
                lexemeAssignOp(le,start,1,ch,l->lineno);
                return 1;

            case '\\':
                /* A line splice in ordinary code joins the lines, as in
                 * a macro: http-parser continues an initialiser with
                 * `(1<<UF_QUERY) |\` */
                if (!(l->flags & (CCF_ACCEPT_NEWLINES|CCF_ACCEPT_WHITESPACE)) &&
                    (*l->ptr == '\n' ||
                     (*l->ptr == '\r' && l->ptr[1] == '\n'))) {
                    if (*l->ptr == '\r') lexNextChar(l);
                    lexNextChar(l);
                    l->lineno++;
                    l->line_start_ptr = l->ptr;
                    break;
                }
                lexemeAssignOp(le,start,1,'\\',l->lineno);
                return 1;

            case '#': {
                /* Inside an asm{} block `#` could be the immediate
                 * marker preprocessor directives can't appear there anyway,
                 * so surface it as a plain punctuation token. */
                if (l->flags & CCF_ASM_BLOCK) {
                    lexemeAssignOp(le,start,1,ch,l->lineno);
                    return 1;
                }
                /* Inside a #define body `#` stringifies and `##` pastes */
                if (l->flags & CCF_PP_BODY) {
                    if (lexPeekMatch(l,'#')) {
                        lexNextChar(l);
                        lexemeAssignOp(le,start,2,TK_HASH_HASH,l->lineno);
                    } else {
                        lexemeAssignOp(le,start,1,ch,l->lineno);
                    }
                    return 1;
                }
                type = lexPreProcDirective(l);
                if (type == NULL) {
                    /* Skipped directive (#help_index et al) - the
                     * line is consumed; hand back the next token. */
                    return lex(l, le);
                }
                le->tk_type = TK_KEYWORD;
                le->i64 = type->kind;
                /* A diagnostic re-lexes its source line to print it */
                le->start = start;
                le->len = l->ptr - start;
                return 1;
            }

            case ':': {
                if (l->flags & CCF_MULTI_COLON && lexPeekMatch(l,':')) {
                    lexNextChar(l);
                    lexemeAssignOp(le,start,2,TK_DBL_COLON,l->lineno);
                    return 1;
                }
                lexemeAssignOp(le,start,1,ch,l->lineno);
                return 1;
            }
            case '?':
            case '~':
            case '`': /* TempleOS's power operator */
            case '(':
            case ')':
            case ',':
            case ';':
            case '[':
            case ']':
            case '{':
            case '}':
                lexemeAssignOp(le,start,1,ch,l->lineno);
                return 1;
            
            default: {
                if (isalpha(ch) || ch == '_') {
                    if ((tk_type = lexIdentifier(l, ch)) == -1) {
                        lexRaise(l, "malformed identifier");
                    }

                    le->start = start;
                    le->len = l->cur_strlen;
                    le->tk_type = tk_type;
                    le->line = l->lineno;

                    if ((type = mapGetLen(l->symbol_table,le->start,le->len)) != NULL) {
                        le->tk_type = TK_KEYWORD;
                        le->i64 = type->kind;
                        type = NULL;
                    }
                    return 1;
                }
                break;
            }
        }
    }
    lexRaise(l, "Lexer error");
    return 0;
}

static int lexSource(Lexer *l, Lexeme *le) {
    le->pp_flags = 0;
    le->num_suffix = 0;
    int rc = lexCore(l, le);
    if (rc != 1) return rc;
    le->line = l->tok_start_line;
    le->col = l->tok_start_col;
    return rc;
}

/* The `-I` search path, shared by every lexer the compiler makes (the
 * JIT, the REPL and the LSP all spin up their own) */
#define LEX_MAX_INCLUDE_DIRS 64
static char *lex_include_dirs[LEX_MAX_INCLUDE_DIRS];
static int lex_include_dir_count = 0;

void lexAddIncludeDir(char *dir) {
    if (lex_include_dir_count >= LEX_MAX_INCLUDE_DIRS) {
        loggerPanic("Too many -I directories, the limit is %d\n",
                LEX_MAX_INCLUDE_DIRS);
    }
    lex_include_dirs[lex_include_dir_count++] = dir;
}

/* `-idirafter`: searched last, after hcc's own C headers, so a system
 * include dir can supply a library's headers (zlib.h) while its libc
 * headers stay shadowed by hcc-c's */
static char *lex_include_dirs_after[LEX_MAX_INCLUDE_DIRS];
static int lex_include_dir_after_count = 0;

void lexAddIncludeDirAfter(char *dir) {
    if (lex_include_dir_after_count >= LEX_MAX_INCLUDE_DIRS) {
        loggerPanic("Too many -idirafter directories, the limit is %d\n",
                LEX_MAX_INCLUDE_DIRS);
    }
    lex_include_dirs_after[lex_include_dir_after_count++] = dir;
}

static AoStr *lexSearchDirList(char **dirs, int count, const char *name) {
    for (int i = 0; i < count; ++i) {
        AoStr *path = aoStrPrintf("%s/%s", dirs[i], name);
        if (access(path->data, R_OK) == 0) return path;
        aoStrRelease(path);
    }
    return NULL;
}

/* First readable `<dir>/<name>` over the -I directories, or NULL */
static AoStr *lexSearchIncludeDirs(const char *name) {
    return lexSearchDirList(lex_include_dirs, lex_include_dir_count, name);
}

static AoStr *lexSearchIncludeDirsAfter(const char *name) {
    return lexSearchDirList(lex_include_dirs_after,
                            lex_include_dir_after_count, name);
}

/* `__has_include("x")` / `__has_include(<x>)`: would #include find it,
 * searching in the same order lexInclude does */
static int lexIncludeExists(Lexer *l, const char *name, int quoted) {
    AoStr *p = NULL;
    if (name[0] == '/') return access(name, R_OK) == 0;
    if (quoted && l->cur_file && l->cur_file->filename) {
        char *base = l->cur_file->filename->data;
        char *slash = strrchr(base, '/');
        p = slash ? aoStrPrintf("%.*s/%s", (int)(slash - base), base, name)
                  : aoStrPrintf("%s", name);
        int ok = access(p->data, R_OK) == 0;
        aoStrRelease(p);
        if (ok) return 1;
    }
    if ((p = lexSearchIncludeDirs(name))) { aoStrRelease(p); return 1; }
    if (l->builtin_root) {
        p = aoStrPrintf("%s/%s", l->builtin_root, name);
        int ok = access(p->data, R_OK) == 0;
        aoStrRelease(p);
        if (ok) return 1;
        p = aoStrPrintf("%s/hcc-c/%s", l->builtin_root, name);
        ok = access(p->data, R_OK) == 0;
        aoStrRelease(p);
        if (ok) return 1;
    }
    if ((p = lexSearchIncludeDirsAfter(name))) { aoStrRelease(p); return 1; }
    return 0;
}

/* The `__has_*` operators of #if. Their operand is not macro-expanded. */
static int ppIsHasOperator(Lexeme *t) {
    static const char *const names[] = {
        "__has_include", "__has_include_next", "__has_attribute",
        "__has_c_attribute", "__has_cpp_attribute", "__has_builtin",
        "__has_feature", "__has_extension", "__has_warning",
        "__has_declspec_attribute",
    };
    for (u64 i = 0; i < sizeof(names)/sizeof(names[0]); ++i) {
        u64 n = strlen(names[i]);
        if ((u64)t->len == n && !memcmp(t->start, names[i], n)) return 1;
    }
    return 0;
}

void lexInclude(Lexer *l) {
    AoStr *ident, *include_path;
    Lexeme next;

    lex(l, &next);
    if (tokenPunctIs(&next, '<')) {
        lex(l, &next);
        ident = aoStrNew();
        do {
            aoStrCatPrintf(ident, "%.*s", next.len, next.start);
            lex(l, &next);
        } while (next.i64 != '>');
        /* `<x>`: the -I directories come first, as in C */
        include_path = lexSearchIncludeDirs(ident->data);
        if (include_path) {
            aoStrRelease(ident);
            goto push;
        }
        include_path = aoStrNew();
        aoStrCatPrintf(include_path, "%s/%s",
                l->builtin_root, ident->data);
        if (access(include_path->data, R_OK) != 0) {
            /* C's standard headers are hcc's own, kept apart from
             * tos.HH so no other compiler can pick them up */
            AoStr *c_path = aoStrPrintf("%s/hcc-c/%s",
                    l->builtin_root, ident->data);
            if (access(c_path->data, R_OK) == 0) {
                aoStrRelease(include_path);
                include_path = c_path;
            } else {
                aoStrRelease(c_path);
                AoStr *after = lexSearchIncludeDirsAfter(ident->data);
                if (after) {
                    aoStrRelease(include_path);
                    include_path = after;
                }
            }
        }
        aoStrRelease(ident);
    } else if (next.tk_type == TK_STR) {
        include_path = aoStrDupRaw(next.start, next.len);
        /* Resolve a relative include against the INCLUDING file's
         * directory, not the process cwd - and record the joined path
         * so consumers (LSP uris, diagnostics) get a real location.
         * Absolute includes pass through untouched. */
        if (include_path->data[0] != '/' && l->cur_file &&
            l->cur_file->filename)
        {
            char *base = l->cur_file->filename->data;
            char *slash = strrchr(base, '/');
            if (slash) {
                const char *rel = include_path->data;
                if (rel[0] == '.' && rel[1] == '/') rel += 2;
                AoStr *joined = aoStrPrintf("%.*s/%s",
                        (int)(slash - base), base, rel);
                aoStrRelease(include_path);
                include_path = joined;
            }
        }
        /* `"x"` not beside the including file: try the -I directories.
         * Ask whether the name as WRITTEN is relative - the join above
         * has made include_path absolute whenever the includer has a
         * directory. */
        if (next.start[0] != '/' &&
            access(include_path->data, R_OK) != 0)
        {
            AoStr *rel = aoStrDupRaw(next.start, next.len);
            AoStr *found = lexSearchIncludeDirs(rel->data);
            /* then where `<x>` looks, as C says: hcc's own headers
             * (`#include "limits.h"` in sds.c means <limits.h>) */
            if (!found) {
                AoStr *own[2] = {
                    aoStrPrintf("%s/%s", l->builtin_root, rel->data),
                    aoStrPrintf("%s/hcc-c/%s", l->builtin_root, rel->data),
                };
                for (int k = 0; k < 2; ++k) {
                    if (!found && access(own[k]->data, R_OK) == 0) found = own[k];
                    else aoStrRelease(own[k]);
                }
            }
            if (!found) found = lexSearchIncludeDirsAfter(rel->data);
            aoStrRelease(rel);
            if (found) {
                aoStrRelease(include_path);
                include_path = found;
            }
        }
    } else {
        lexRaise(l,
                "Syntax is: #include \"<value>\" got: %s",
                lexemeToString(&next));
    }

push:
    /* The file an #include of the logged file opened, see pp_log_paths */
    if (l->pp_log_paths && l->pp_log_paths->size && l->cur_file &&
        !strcmp(l->cur_file->filename->data, l->pp_log_file))
    {
        AoStr *last = l->pp_log_paths->entries[l->pp_log_paths->size - 1];
        if (last->len == 0) aoStrCatLen(last, include_path->data, include_path->len);
    }
    /* HolyC includes a file once. C reads a header every time it is
     * included and leaves it to the header's own guards: lz4hc.h includes
     * lz4.h again after `#define LZ4_STATIC_LINKING_ONLY`, for the part of
     * it that only then applies */
    int c_header = lexInC(l) && include_path->len >= 2 &&
                   include_path->data[include_path->len - 2] == '.' &&
                   (include_path->data[include_path->len - 1] == 'h' ||
                    include_path->data[include_path->len - 1] == 'c');
    if (c_header || !setHas(l->seen_files,include_path->data)) {
        lexPushFile(l,include_path);
    } else {
        aoStrRelease(include_path);
    }
}

static int listContainsAoStr(List *ll, AoStr *needle) {
    if (listEmpty(ll)) return 0;
    listForEach(ll) {
        if (aoStrEq((AoStr *)it->value, needle)) return 1;
    }
    return 0;
}

/* `#link` records a shared library dependency in the source itself:
 *   #link "./file.so"   - literal path; spliced into the AOT link
 *                         command verbatim, dlopen'd by the JIT.
 *   #link <name>        - library name; `-lname` for the AOT linker,
 *                         dlopen("lib<name>.{dylib,so}") for the JIT.
 * Duplicates are dropped so headers can #link freely. */
static void lexLink(Lexer *l) {
    Lexeme next;
    AoStr *name;
    int is_path = 0;

    if (!lex(l, &next)) {
        lexRaise(l, "Syntax is: #link \"<path>\" or #link <libname>");
    }
    if (tokenPunctIs(&next, '<')) {
        name = aoStrNew();
        for (;;) {
            if (!lex(l, &next)) {
                lexRaise(l, "Unterminated #link <...>");
            }
            if (tokenPunctIs(&next, '>')) break;
            aoStrCatPrintf(name, "%.*s", next.len, next.start);
        }
    } else if (next.tk_type == TK_STR) {
        name = aoStrDupRaw(next.start, next.len);
        is_path = 1;
    } else {
        lexRaise(l,
                "Syntax is: #link \"<path>\" or #link <libname> got: %s",
                lexemeToString(&next));
    }

    /* Standalone lexers (e.g. the `-tokens` dump) have nothing to
     * link against; parse and drop. */
    if (!l->cc) {
        aoStrRelease(name);
        return;
    }

    /* Paths ride the existing shared-object plumbing (same list the
     * CLI's positional `.so` arguments land in); names get their own
     * list as they need `-l`/dlopen-probe treatment downstream. */
    List **libs = is_path ? &l->cc->shared_object_files
                          : &l->cc->link_libs;
    if (*libs == NULL) {
        *libs = listNew();
    }
    if (!listContainsAoStr(*libs, name)) {
        listAppend(*libs, name);
    } else {
        aoStrRelease(name);
    }
}

/* ==========================================================================
 * The preprocessor.
 *
 * TempleOS' HolyC treats #define as plain text substitution. This
 * implementation used to fold every #define down to one constant
 * token. Both behaviours are kept:
 *
 *  - An object-like macro whose body is a constant expression (numbers,
 *    strings, operators and other constant macros) is still folded to a
 *    single literal, exactly as before.
 *  - Everything else (function-like macros, variadic macros, macros
 *    whose bodies name types/keywords/identifiers) is stored as a token
 *    list and expanded the way a C preprocessor expands it: `#`
 *    stringification, `##` pasting, `__VA_ARGS__`, GNU `, ## __VA_ARGS__`
 *    and `name...`, and the "painted blue" rule that stops a macro from
 *    expanding inside its own expansion.
 *
 * Conditionals nest properly through a stack, so a `#if` inside a
 * skipped `#if 0` stays skipped.
 * ========================================================================== */

#define PP_NOEXPAND (1<<0)

/* Bits of a conditional-stack entry */
#define PP_COND_TAKEN  (1<<0) /* Some branch of this #if has been taken */
#define PP_COND_ELSE   (1<<1) /* #else has been seen */

typedef struct PPMacro {
    char *name;
    int is_func;
    int variadic;     /* the last parameter collects the remaining args */
    int nparams;
    char **params;
    int *param_lens;
    Vec *body;        /* Lexeme * */
} PPMacro;

static Lexeme *ppMarker(int tk_type, void *payload) {
    Lexeme *le = lexemeNew("", 0);
    le->tk_type = tk_type;
    le->i64 = (s64)payload;
    le->pp_flags = 0;
    le->num_suffix = 0;
    return le;
}

static void ppEnsureState(Lexer *l) {
    if (!l->pp_pending) l->pp_pending = lexemeVecNew();
    if (!l->pp_active)  l->pp_active  = lexemeVecNew();
    if (!l->pp_cond)    l->pp_cond    = vecNew(&vec_long_type);
}

static int ppIsActive(Lexer *l, PPMacro *m) {
    for (u64 i = 0; i < l->pp_active->size; ++i) {
        if (l->pp_active->entries[i] == (void *)m) return 1;
    }
    return 0;
}

static void ppDeactivate(Lexer *l, PPMacro *m) {
    for (s64 i = (s64)l->pp_active->size - 1; i >= 0; --i) {
        if (l->pp_active->entries[i] == (void *)m) {
            vecRemoveAt(l->pp_active, (u64)i);
            return;
        }
    }
}

static PPMacro *ppLookup(Map *defs, Lexeme *t) {
    if (t->tk_type != TK_IDENT || (t->pp_flags & PP_NOEXPAND)) return NULL;
    Lexeme *m = mapGetLen(defs, t->start, t->len);
    if (m && m->tk_type == TK_PP_MACRO) return (PPMacro *)m->i64;
    return NULL;
}

/* Is the lexer reading C: a C program, or a .c / .h file included
 * into a HolyC one */
static int lexInC(Lexer *l) {
    if (l->flags & CCF_C_SOURCE) return 1;
    if (!l->cur_file || !l->cur_file->filename) return 0;
    AoStr *name = l->cur_file->filename;
    return name->len >= 2 && name->data[name->len - 2] == '.' &&
           (name->data[name->len - 1] == 'c' ||
            name->data[name->len - 1] == 'h');
}

int lexIsTokenMacro(Lexeme *le) {
    return le && le->tk_type == TK_PP_MACRO;
}

/* Next token: whatever an expansion left pending, else the source. */
static Lexeme *ppRaw(Lexer *l) {
    int ok = 0;
    while (l->pp_pending->size) {
        Lexeme *t = vecPop(l->pp_pending, &ok);
        if (t->tk_type == TK_PP_END) {
            ppDeactivate(l, (PPMacro *)t->i64);
            continue;
        }
        return t;
    }
    Lexeme le;
    memset(&le, 0, sizeof(le));
    if (!lex(l, &le)) return NULL;
    return lexemeCopy(&le);
}

static int ppIsPaste(Lexeme *t) {
    return t->tk_type == TK_PUNCT && t->i64 == TK_HASH_HASH;
}

static int ppParamIndex(PPMacro *m, Lexeme *t) {
    if (!m->is_func) return -1;
    if (t->tk_type != TK_IDENT && t->tk_type != TK_KEYWORD) return -1;
    for (int i = 0; i < m->nparams; ++i) {
        if (m->param_lens[i] == t->len &&
            !memcmp(m->params[i], t->start, t->len)) return i;
    }
    return -1;
}

/* The spelling of a token as it appeared in the source. */
static void ppTokText(AoStr *buf, Lexeme *t) {
    switch (t->tk_type) {
        case TK_STR:
            aoStrCatPrintf(buf, "\"%.*s\"", t->len, t->start);
            break;
        case TK_CHAR_CONST:
            aoStrCatPrintf(buf, "'%.*s'", t->len, t->start);
            break;
        default:
            aoStrCatLen(buf, t->start, t->len);
            break;
    }
}

static Lexeme *ppCopyAt(Lexeme *t, Lexeme *site) {
    Lexeme *c = lexemeCopy(t);
    c->line = site->line;
    c->col = site->col;
    return c;
}

/* `#arg` */
static Lexeme *ppStringify(Vec *arg, Lexeme *site) {
    AoStr *raw = aoStrNew();
    for (u64 i = 0; i < arg->size; ++i) {
        Lexeme *t = arg->entries[i];
        if (i > 0) {
            Lexeme *p = arg->entries[i-1];
            if (p->start + p->len != t->start) aoStrCatLen(raw, " ", 1);
        }
        ppTokText(raw, t);
    }
    AoStr *esc = aoStrNew();
    s64 real_len = 0;
    for (u64 i = 0; i < raw->len; ++i) {
        char ch = raw->data[i];
        if (ch == '"' || ch == '\\') aoStrCatLen(esc, "\\", 1);
        aoStrCatLen(esc, &ch, 1);
        real_len++;
    }
    Lexeme *le = lexemeNew(strndup(esc->data, esc->len), (int)esc->len);
    le->tk_type = TK_STR;
    le->i64 = real_len;
    le->line = site->line;
    le->col = site->col;
    le->pp_flags = 0;
    le->num_suffix = 0;
    aoStrRelease(raw);
    aoStrRelease(esc);
    return le;
}

/* `a ## b`: glue the spellings together and lex the result again. */
static int lexInHolyCFile(Lexer *l);

/* `a ## b`, read as source of the kind being expanded: in C, a pasted
 * `class` is a name */
static void ppPaste(Lexer *l, Lexeme *a, Lexeme *b, Lexeme *site, Vec *out) {
    AoStr *buf = aoStrNew();
    ppTokText(buf, a);
    ppTokText(buf, b);
    char *src = strndup(buf->data, buf->len);
    aoStrRelease(buf);

    Lexer tmp;
    memset(&tmp, 0, sizeof(tmp));
    lexInit(&tmp, src, CCF_PRE_PROC |
            (lexInC(l) && !lexInHolyCFile(l) ? CCF_C_SOURCE : 0));
    Lexeme le;
    while (1) {
        memset(&le, 0, sizeof(le));
        if (!lex(&tmp, &le)) break;
        Lexeme *c = lexemeCopy(&le);
        c->line = site->line;
        c->col = site->col;
        vecPush(out, c);
    }
}

static Vec *ppExpandList(Lexer *l, Map *defs, Vec *in);
static int ppTryExpand(Lexer *l, Map *defs, PPMacro *m, Lexeme *name);

/* Collect `( a, b, ... )` after a function-like macro's name. Returns
 * NULL - with the lookahead pushed back - when the name is not followed
 * by `(`, in which case it is not an invocation. */
static Vec *ppCollectArgs(Lexer *l, PPMacro *m, Lexeme *name, int *end_line) {
    Lexeme *t = ppRaw(l);
    if (!t || !tokenPunctIs(t, '(')) {
        if (t) vecPush(l->pp_pending, t);
        return NULL;
    }

    Vec *args = lexemeVecNew();
    Vec *cur = lexemeVecNew();
    int depth = 0;

    for (;;) {
        t = ppRaw(l);
        if (!t || t->tk_type == TK_PP_EOA) {
            lexRaise(l, "Unterminated call to macro `%s` started on line %d",
                     m->name, name->line);
        }
        if (tokenPunctIs(t, '(')) {
            depth++;
        } else if (tokenPunctIs(t, ')')) {
            if (depth == 0) {
                vecPush(args, cur);
                *end_line = t->line;
                break;
            }
            depth--;
        } else if (tokenPunctIs(t, ',') && depth == 0 &&
                   !(m->variadic && (int)args->size == m->nparams - 1)) {
            vecPush(args, cur);
            cur = lexemeVecNew();
            continue;
        }
        vecPush(cur, t);
    }

    /* `F()` for a macro without parameters passes no arguments */
    if (m->nparams == 0 && args->size == 1 &&
        ((Vec *)args->entries[0])->size == 0) {
        args->size = 0;
    }
    /* The variadic part may be left off entirely: `LOG("x")` */
    if (m->variadic && (int)args->size == m->nparams - 1) {
        vecPush(args, lexemeVecNew());
    }
    if ((int)args->size != m->nparams) {
        lexRaise(l, "Macro `%s` expects %d argument%s but got %d",
                 m->name, m->nparams, m->nparams == 1 ? "" : "s",
                 (int)args->size);
    }
    return args;
}

static void ppPushAll(Vec *out, Vec *in, Lexeme *site) {
    for (u64 i = 0; i < in->size; ++i) {
        vecPush(out, ppCopyAt(in->entries[i], site));
    }
}

/* end_line: where the call's `)` is. As in cc, __LINE__ in the body of
 * a call spread over lines is that line, not the macro name's. */
static void ppSubstitute(Lexer *l, Map *defs, PPMacro *m, Vec *args,
                         Lexeme *site, int end_line, Vec *out)
{
    Vec *body = m->body;
    u64 n = body->size;
    Vec **expanded = NULL;
    Lexeme *placemarker = ppMarker(TK_PP_PLACEMARKER, NULL);

    if (m->nparams) expanded = calloc(m->nparams, sizeof(Vec *));

    for (u64 i = 0; i < n; ++i) {
        Lexeme *t = body->entries[i];
        int idx;

        /* #param */
        if (m->is_func && tokenPunctIs(t, '#') && i + 1 < n &&
            (idx = ppParamIndex(m, body->entries[i+1])) >= 0)
        {
            vecPush(out, ppStringify(args->entries[idx], site));
            i++;
            continue;
        }

        /* lhs ## rhs */
        if (ppIsPaste(t) && i + 1 < n) {
            int ok = 0;
            Lexeme *lhs = out->size ? vecPop(out, &ok) : placemarker;
            Lexeme *r = body->entries[++i];
            int ridx = ppParamIndex(m, r);
            Vec *rtoks;
            if (ridx >= 0) {
                rtoks = args->entries[ridx];
            } else {
                rtoks = lexemeVecNew();
                vecPush(rtoks, r);
            }

            /* GNU: `, ## __VA_ARGS__` drops the comma when there is
             * nothing to pass on */
            if (tokenPunctIs(lhs, ',') && ridx >= 0 && m->variadic &&
                ridx == m->nparams - 1)
            {
                if (rtoks->size == 0) continue;
                vecPush(out, lhs);
                ppPushAll(out, rtoks, site);
                continue;
            }

            if (rtoks->size == 0) {
                vecPush(out, lhs);
                continue;
            }
            if (lhs->tk_type == TK_PP_PLACEMARKER) {
                ppPushAll(out, rtoks, site);
                continue;
            }
            ppPaste(l, lhs, rtoks->entries[0], site, out);
            for (u64 j = 1; j < rtoks->size; ++j) {
                vecPush(out, ppCopyAt(rtoks->entries[j], site));
            }
            continue;
        }

        idx = ppParamIndex(m, t);
        if (idx >= 0) {
            Vec *a = args->entries[idx];
            int next_is_paste = i + 1 < n && ppIsPaste(body->entries[i+1]);
            if (next_is_paste) {
                /* Operands of ## are not macro-expanded first */
                if (a->size == 0) vecPush(out, placemarker);
                else              ppPushAll(out, a, site);
            } else {
                if (!expanded[idx]) expanded[idx] = ppExpandList(l, defs, a);
                ppPushAll(out, expanded[idx], site);
            }
            continue;
        }

        Lexeme *c = ppCopyAt(t, site);
        if (end_line > 0 && t->tk_type == TK_IDENT && t->len == 8 &&
            !memcmp(t->start, "__LINE__", 8)) {
            c->line = end_line;
        }
        vecPush(out, c);
    }

    /* Drop placemarkers that nothing was pasted onto */
    u64 w = 0;
    for (u64 i = 0; i < out->size; ++i) {
        Lexeme *t = out->entries[i];
        if (t->tk_type != TK_PP_PLACEMARKER) out->entries[w++] = t;
    }
    out->size = w;
    free(expanded);
}

/* Expand `name` (already known to be an inactive token macro). The
 * expansion is pushed back onto the pending stack so it is rescanned
 * together with whatever follows it. */
static int ppTryExpand(Lexer *l, Map *defs, PPMacro *m, Lexeme *name) {
    Vec *args = NULL;
    int end_line = 0;
    if (m->is_func) {
        args = ppCollectArgs(l, m, name, &end_line);
        if (!args) return 0;
    }
    Vec *out = lexemeVecNew();
    ppSubstitute(l, defs, m, args, name, end_line, out);

    vecPush(l->pp_pending, ppMarker(TK_PP_END, m));
    for (s64 i = (s64)out->size - 1; i >= 0; --i) {
        vecPush(l->pp_pending, out->entries[i]);
    }
    vecPush(l->pp_active, m);
    return 1;
}

/* A folded constant macro as a token with a spelling of its own, so it
 * can be stringified or pasted after substitution. */
static Lexeme *ppConstToken(Lexeme *macro, Lexeme *site) {
    Lexeme *c = lexemeCopy(macro);
    char buf[64];
    int len = 0;
    switch (macro->tk_type) {
        case TK_I64:
            len = snprintf(buf, sizeof(buf), "%lld", (long long)macro->i64);
            break;
        case TK_F64:
            len = snprintf(buf, sizeof(buf), "%.17g", macro->f64);
            break;
        default:
            break;
    }
    if (len > 0) {
        c->start = strndup(buf, len);
        c->len = len;
        c->ishex = 0;
    }
    c->line = site->line;
    c->col = site->col;
    c->pp_flags = 0;
    return c;
}

/* Fully macro-expand a token list in isolation (macro arguments and
 * `#if` lines). */
static Vec *ppExpandList(Lexer *l, Map *defs, Vec *in) {
    Vec *saved = l->pp_pending;
    l->pp_pending = lexemeVecNew();
    vecPush(l->pp_pending, ppMarker(TK_PP_EOA, NULL));
    for (s64 i = (s64)in->size - 1; i >= 0; --i) {
        vecPush(l->pp_pending, lexemeCopy(in->entries[i]));
    }

    Vec *out = lexemeVecNew();
    for (;;) {
        Lexeme *t = ppRaw(l);
        if (!t || t->tk_type == TK_PP_EOA) break;
        PPMacro *pm = ppLookup(defs, t);
        if (pm) {
            if (ppIsActive(l, pm)) {
                t->pp_flags |= PP_NOEXPAND;
            } else if (ppTryExpand(l, defs, pm, t)) {
                continue;
            }
        } else if (t->tk_type == TK_IDENT && !(t->pp_flags & PP_NOEXPAND)) {
            Lexeme *cm = mapGetLen(defs, t->start, t->len);
            if (cm && (cm->tk_type == TK_I64 || cm->tk_type == TK_F64 ||
                       cm->tk_type == TK_STR || cm->tk_type == TK_CHAR_CONST)) {
                t = ppConstToken(cm, t);
            }
        }
        vecPush(out, t);
    }
    l->pp_pending = saved;
    return out;
}

/* Can an object-like body be folded to one constant? Only if it is made
 * of literals, operators and other constant macros. */
static int ppBodyIsConstant(Map *macro_defs, Vec *tokens) {
    int saw_literal = 0;
    for (u64 i = 0; i < tokens->size; ++i) {
        Lexeme *t = tokens->entries[i];
        switch (t->tk_type) {
            case TK_I64: case TK_F64: case TK_STR: case TK_CHAR_CONST:
                saw_literal = 1;
                break;
            case TK_IDENT: {
                Lexeme *m = mapGetLen(macro_defs, t->start, t->len);
                if (!m) return 0;
                switch (m->tk_type) {
                    case TK_I64: case TK_F64: case TK_STR: case TK_CHAR_CONST:
                        saw_literal = 1;
                        break;
                    default:
                        return 0;
                }
                break;
            }
            case TK_PUNCT:
                switch (t->i64) {
                    case '#': case TK_HASH_HASH: case '{': case '}':
                    case ';': case '[': case ']': case ',': case '=':
                    case '.': case TK_ARROW: case TK_PLUS_PLUS:
                    case TK_MINUS_MINUS: case TK_ADD_EQU: case TK_SUB_EQU:
                    case TK_MUL_EQU: case TK_DIV_EQU: case TK_MOD_EQU:
                    case TK_AND_EQU: case TK_OR_EQU: case TK_XOR_EQU:
                    case TK_SHL_EQU: case TK_SHR_EQU:
                        return 0;
                }
                break;
            default:
                return 0;
        }
    }
    return saw_literal;
}

/* Read the rest of a directive line, joining `\`-continued lines. */
static Vec *ppReadLine(Lexer *l) {
    Vec *tokens = lexemeVecNew();
    Lexeme next;
    int saved = l->flags;
    l->flags |= CCF_ACCEPT_NEWLINES | CCF_PP_BODY;
    for (;;) {
        memset(&next, 0, sizeof(next));
        if (!lex(l, &next)) break;
        if (tokenPunctIs(&next, '\n') || tokenPunctIs(&next, '\r')) break;
        if (tokenPunctIs(&next, '\\')) {
            memset(&next, 0, sizeof(next));
            if (!lex(l, &next)) break;
            if (tokenPunctIs(&next, '\r')) {
                memset(&next, 0, sizeof(next));
                if (!lex(l, &next)) break;
            }
            if (!tokenPunctIs(&next, '\n')) {
                l->flags = saved;
                lexRaise(l, "Expected a newline after `\\` in a directive");
            }
            continue;
        }
        vecPush(tokens, lexemeCopy(&next));
    }
    l->flags = saved;
    return tokens;
}

static void ppAddTokenMacro(Map *macro_defs, PPMacro *m) {
    Lexeme *entry = lexemeNew(m->name, (int)strlen(m->name));
    entry->tk_type = TK_PP_MACRO;
    entry->i64 = (s64)m;
    entry->pp_flags = 0;
    mapRemove(macro_defs, m->name);
    mapAdd(macro_defs, m->name, entry);
}

Lexeme *lexDefine(Map *macro_defs, Lexer *l) {
    Lexeme next, *start, *end, *expanded, *macro;
    AoStr *ident;
    Vec *tokens;
    int tk_type = -1;

    memset(&next, 0, sizeof(next));
    lex(l, &next);
    if (next.tk_type != TK_IDENT && next.tk_type != TK_KEYWORD) {
        lexRaise(l,
                "Syntax is: #define <TK_IDENT> <value> got %s",
                lexemeToString(&next));
    }
    ident = aoStrDupRaw(next.start, next.len);

    /* The `(` has to touch the name: `#define X (1 + 2)` is a value. */
    if (lexPeekMatch(l, '(')) {
        PPMacro *m = calloc(1, sizeof(PPMacro));
        int cap = 8;
        m->name = ident->data;
        m->is_func = 1;
        m->params = malloc(sizeof(char *) * cap);
        m->param_lens = malloc(sizeof(int) * cap);

        lex(l, &next); /* ( */
        for (;;) {
            memset(&next, 0, sizeof(next));
            if (!lex(l, &next)) lexRaise(l, "Unterminated macro parameter list");
            if (tokenPunctIs(&next, ')')) break;
            if (m->nparams == cap) {
                cap *= 2;
                m->params = realloc(m->params, sizeof(char *) * cap);
                m->param_lens = realloc(m->param_lens, sizeof(int) * cap);
            }
            if (next.tk_type == TK_PUNCT && next.i64 == TK_ELLIPSIS) {
                m->params[m->nparams] = "__VA_ARGS__";
                m->param_lens[m->nparams] = 11;
                m->nparams++;
                m->variadic = 1;
            } else if (next.tk_type == TK_IDENT || next.tk_type == TK_KEYWORD) {
                m->params[m->nparams] = strndup(next.start, next.len);
                m->param_lens[m->nparams] = next.len;
                m->nparams++;
            } else {
                lexRaise(l, "Invalid parameter in macro `%s`: %s",
                         ident->data, lexemeToString(&next));
            }
            memset(&next, 0, sizeof(next));
            lex(l, &next);
            /* GNU named variadic: `#define LOG(fmt, args...)` */
            if (next.tk_type == TK_PUNCT && next.i64 == TK_ELLIPSIS) {
                m->variadic = 1;
                memset(&next, 0, sizeof(next));
                lex(l, &next);
            }
            if (tokenPunctIs(&next, ')')) break;
            if (!tokenPunctIs(&next, ',')) {
                lexRaise(l, "Expected `,` or `)` in parameters of macro `%s`",
                         ident->data);
            }
        }
        m->body = ppReadLine(l);
        ppAddTokenMacro(macro_defs, m);
        return NULL;
    }

    tokens = ppReadLine(l);

    if (tokens->size == 0) {
        /* `#define NAME` then newline/EOF: a bare flag define. */
        mapAdd(macro_defs, ident->data, lexemeSentinal());
        vecRelease(tokens);
        return NULL;
    }

    /* C: a body of several tokens is text, `#define X 1 + 2` gives
     * `X * 3` == 7, so it is not folded to one value */
    if (!ppBodyIsConstant(macro_defs, tokens) ||
        (lexInC(l) && tokens->size > 1)) {
        PPMacro *m = calloc(1, sizeof(PPMacro));
        m->name = ident->data;
        m->body = tokens;
        ppAddTokenMacro(macro_defs, m);
        return NULL;
    }

    /* Constant body: substitute constant macros and fold. */
    Vec *folded = lexemeVecNew();
    for (u64 i = 0; i < tokens->size; ++i) {
        Lexeme *t = tokens->entries[i];
        if (t->tk_type == TK_IDENT &&
            (macro = mapGetLen(macro_defs, t->start, t->len)) != NULL)
        {
            vecPush(folded, lexemeCopy(macro));
            if (tk_type == -1) tk_type = macro->tk_type;
            continue;
        }
        if (tk_type == -1) {
            switch (t->tk_type) {
                case TK_F64: case TK_I64: case TK_STR: case TK_CHAR_CONST:
                    tk_type = t->tk_type;
                    break;
            }
        }
        vecPush(folded, t);
    }
    vecRelease(tokens);
    tokens = folded;

    start = tokens->entries[0];
    end = tokens->entries[tokens->size - 1];

    if (start == end) {
        expanded = lexemeCopy(start);
        mapAdd(macro_defs,ident->data,expanded);
    } else {
        /* XXX: this is a hack as sometimes the number of tokens in a macro
         * will exceed what is allowed in our ring buffer. Conveniently Vec
         * has some fields we can use. */
        cctrlInitMacroProcessor(macro_proccessor);
        macro_proccessor->token_buffer->entries = (Lexeme **)tokens->entries;
        macro_proccessor->token_buffer->size = tokens->size;
        macro_proccessor->token_buffer->capacity = roundUpToNextPowerOf2(tokens->size);

        Ast *ast = parseExpr(macro_proccessor,16);
        expanded = lexemeNew(start->start,end->len-start->len);
        expanded->tk_type = tk_type;
        expanded->pp_flags = 0;
        if (tk_type == TK_STR) {
            if (!ast && start->tk_type == TK_STR) {
                expanded->start = strndup(start->start,start->len);
                expanded->len = start->len;
            } else if (ast && ast->kind != TK_STR && ast->kind != AST_STRING) {
                lexRaise(l, "#define %s expected string but got: %s",
                        ident->data, astKindToString(ast->kind));
            } else if (ast && ast->kind == AST_STRING) {
                /* Copy as we will free the AST which will free the string*/
                expanded->start = strndup(ast->sval->data,ast->sval->len);
                expanded->len = ast->sval->len;
            } else {
                lexRaise(l, "failed to parse #define %s", ident->data);
            }
        } else if (tk_type == TK_F64) {
            expanded->f64 = (f64)evalFloatExpr(ast);
            expanded->line = start->line;
        } else if (tk_type == TK_I64 || tk_type == TK_CHAR_CONST) {
            if (ast) {
                expanded->i64 = evalIntConstExpr(ast);
            } else {
                printf("Failed to expand: %s\n",ident->data);
                expanded->i64 = -1;
            }
            expanded->line = start->line;
        }
        mapAdd(macro_defs,ident->data,expanded);
    }
    vecRelease(tokens);
    return expanded;
}

/* `#pragma push_macro("X")` saves X's definition (or that it has none),
 * `#pragma pop_macro("X")` puts the last one saved back. Every other
 * pragma means nothing to hcc. */
#define PP_MACRO_STACK_MAX 256
static struct { char *name; void *value; } pp_macro_stack[PP_MACRO_STACK_MAX];
static int pp_macro_stack_len = 0;

static void ppPragma(Map *macro_defs, Vec *toks) {
    if (toks->size < 4) return;
    Lexeme *op = toks->entries[0];
    Lexeme *open = toks->entries[1];
    Lexeme *str = toks->entries[2];
    if (op->tk_type != TK_IDENT || !tokenPunctIs(open, '(') ||
        str->tk_type != TK_STR) {
        return;
    }
    char *name = strndup(str->start, str->len);
    if (op->len == 10 && !memcmp(op->start, "push_macro", 10)) {
        if (pp_macro_stack_len < PP_MACRO_STACK_MAX) {
            pp_macro_stack[pp_macro_stack_len].name = name;
            pp_macro_stack[pp_macro_stack_len].value =
                mapGet(macro_defs, name);
            pp_macro_stack_len++;
        }
        return;
    }
    if (op->len == 9 && !memcmp(op->start, "pop_macro", 9)) {
        for (int i = pp_macro_stack_len - 1; i >= 0; --i) {
            if (strcmp(pp_macro_stack[i].name, name)) continue;
            void *value = pp_macro_stack[i].value;
            for (int j = i; j + 1 < pp_macro_stack_len; ++j) {
                pp_macro_stack[j] = pp_macro_stack[j + 1];
            }
            pp_macro_stack_len--;
            mapRemove(macro_defs, name);
            if (value) mapAdd(macro_defs, name, value);
            return;
        }
    }
    free(name);
}

void lexUndef(Map *macro_defs, Lexer *l) {
    Lexeme next;
    char tmp[256];
    int tmp_len = 0;

    memset(&next, 0, sizeof(next));
    lex(l, &next);
    if (next.tk_type != TK_IDENT && next.tk_type != TK_KEYWORD) {
        lexRaise(l, "Syntax is: #undef <TK_IDENT>");
    }
    tmp_len = snprintf(tmp,sizeof(tmp),"%.*s",
            next.len,next.start);
    tmp[tmp_len] = '\0';
    mapRemove(macro_defs,tmp);
}

/* Evaluate the expression of an `#if` / `#elif`. */
static int ppEvalIf(Map *macro_defs, Lexer *l) {
    Vec *raw = ppReadLine(l);
    Vec *pre = lexemeVecNew();
    int tk_type = TK_I64;

    if (raw->size == 0) {
        lexRaise(l, "a #if must evaluate some expression");
    }

    /* `defined X` / `defined(X)` and `__has_include(...)` first: their
     * operands must not be macro-expanded. */
    for (u64 i = 0; i < raw->size; ++i) {
        Lexeme *t = raw->entries[i];
        int is_defined = (t->tk_type == TK_KEYWORD && t->i64 == KW_DEFINED) ||
                         (t->tk_type == TK_IDENT && t->len == 7 &&
                          !memcmp(t->start, "defined", 7));
        int is_has = t->tk_type == TK_IDENT && ppIsHasOperator(t);
        /* Not __has_include_next: #include_next is plain #include
         * here, so claiming a next header would send the header down a
         * branch hcc cannot follow */
        int is_has_include = is_has && t->len == 13 &&
                             !memcmp(t->start, "__has_include", 13);
        if (is_defined) {
            int paren = 0;
            Lexeme *name = NULL;
            if (i + 1 < raw->size && tokenPunctIs(raw->entries[i+1], '(')) {
                paren = 1;
                i++;
            }
            if (i + 1 < raw->size) name = raw->entries[++i];
            if (paren && i + 1 < raw->size &&
                tokenPunctIs(raw->entries[i+1], ')')) i++;
            Lexeme *lit = lexemeCopy(t);
            lit->tk_type = TK_I64;
            lit->i64 = name && mapGetLen(macro_defs, name->start, name->len) != NULL;
            vecPush(pre, lit);
            continue;
        }
        if (is_has) {
            /* No feature, builtin or attribute is claimed; an include
             * exists if the search #include would do finds it. Skip the
             * balanced operand either way. */
            int depth = 0;
            AoStr *inc = is_has_include ? aoStrNew() : NULL;
            int angle = 0, quoted = 0;
            while (i + 1 < raw->size) {
                Lexeme *n = raw->entries[++i];
                if (tokenPunctIs(n, '(')) { if (depth++ == 0) continue; }
                else if (tokenPunctIs(n, ')') && --depth == 0) break;
                if (!inc || depth != 1) continue;
                if (n->tk_type == TK_STR && inc->len == 0 && !angle) {
                    quoted = 1;
                    aoStrCatPrintf(inc, "%.*s", n->len, n->start);
                } else if (tokenPunctIs(n, '<') && !angle && !quoted) {
                    angle = 1;
                } else if (tokenPunctIs(n, '>') && angle) {
                    angle = 2;
                } else if (angle == 1) {
                    aoStrCatPrintf(inc, "%.*s", n->len, n->start);
                }
            }
            Lexeme *lit = lexemeCopy(t);
            lit->tk_type = TK_I64;
            lit->i64 = 0;
            if (inc) {
                if (inc->len) lit->i64 = lexIncludeExists(l, inc->data, quoted);
                aoStrRelease(inc);
            }
            vecPush(pre, lit);
            continue;
        }
        vecPush(pre, t);
    }

    Vec *expanded = ppExpandList(l, macro_defs, pre);
    Vec *macro_tokens = lexemeVecNew();
    for (u64 i = 0; i < expanded->size; ++i) {
        Lexeme *t = expanded->entries[i];
        if (t->tk_type == TK_IDENT && t->len == 8 &&
            !memcmp(t->start, "__LINE__", 8)) {
            Lexeme *lit = lexemeCopy(t);
            lit->tk_type = TK_I64;
            lit->i64 = t->line;
            vecPush(macro_tokens, lit);
        } else if (t->tk_type == TK_IDENT) {
            Lexeme *macro = mapGetLen(macro_defs, t->start, t->len);
            if (macro && (macro->tk_type == TK_I64 || macro->tk_type == TK_F64 ||
                          macro->tk_type == TK_CHAR_CONST)) {
                Lexeme *c = lexemeCopy(macro);
                if (c->tk_type == TK_F64) tk_type = TK_F64;
                vecPush(macro_tokens, c);
            } else {
                /* Flag macros count as 1; anything unknown is 0 */
                Lexeme *lit = lexemeCopy(t);
                lit->tk_type = TK_I64;
                lit->i64 = macro != NULL;
                vecPush(macro_tokens, lit);
            }
            continue;
        }
        if (t->tk_type == TK_F64) tk_type = TK_F64;
        vecPush(macro_tokens, t);
    }

    if (macro_tokens->size == 0) {
        lexRaise(l, "a #if must evaluate some expression");
    }

    cctrlInitMacroProcessor(macro_proccessor);
    /* Hand the parser a ring padded out with sentinels: parsePrimary
     * rewinds one slot to inspect the token preceding an expression
     * (and error paths rewind further), so every slot the ring can
     * reach must hold a valid lexeme. */
    u64 ring_cap = roundUpToNextPowerOf2(macro_tokens->size + 1);
    Lexeme **ring = (Lexeme **)malloc(ring_cap * sizeof(Lexeme *));
    for (u64 i = 0; i < ring_cap; ++i) {
        ring[i] = i < macro_tokens->size
                  ? (Lexeme *)macro_tokens->entries[i]
                  : lexemeSentinal();
    }
    macro_proccessor->token_buffer->entries = ring;
    macro_proccessor->token_buffer->size = macro_tokens->size;
    macro_proccessor->token_buffer->capacity = ring_cap;

    Ast *ast = parseExpr(macro_proccessor,16);
    free(ring);
    vecRelease(macro_tokens);

    if (!ast) return 0;
    if (tk_type == TK_F64) return evalFloatExpr(ast) != 0;
    return evalIntConstExpr(ast) != 0;
}

/* `#ifdef X` / `#ifndef X`: is X defined. */
static int ppIsDefinedNext(Map *macro_defs, Lexer *l) {
    Vec *line = ppReadLine(l);
    if (line->size == 0) lexRaise(l, "Expected a name after #ifdef/#ifndef");
    Lexeme *name = line->entries[0];
    return mapGetLen(macro_defs, name->start, name->len) != NULL;
}

static int ppIsOpeningConditional(s64 kw) {
    return kw == KW_PP_IF || kw == KW_PP_IF_DEF || kw == KW_PP_IF_NDEF ||
           kw == KW_PP_IF_JIT || kw == KW_PP_IF_AOT;
}

/* Skip source until the branch of the innermost conditional that should
 * be compiled, or its #endif. Nested conditionals are skipped whole. */
static void ppSkipBranch(Map *macro_defs, Lexer *l, int start_line) {
    int depth = 0;
    int saved = l->flags;
    Lexeme le;
    l->flags |= CCF_PERMISSIVE;

    for (;;) {
        memset(&le, 0, sizeof(le));
        if (!lex(l, &le)) {
            l->flags = saved;
            l->lineno = start_line;
            lexRaise(l, "Unterminated #if");
        }
        if (le.tk_type != TK_KEYWORD) continue;

        switch (le.i64) {
            case KW_PP_DEFINE: case KW_PP_UNDEF: case KW_PP_ERROR:
            case KW_PP_WARNING: case KW_PP_INCLUDE: case KW_PP_LINK:
            case KW_PP_PRAGMA: case KW_PP_LINE:
                /* Dead directive: its line means nothing */
                while (*l->ptr != '\0' && *l->ptr != '\n') {
                    if (*l->ptr == '\\' && l->ptr[1] == '\n') {
                        l->ptr++;
                        l->lineno++;
                    }
                    l->ptr++;
                }
                continue;
        }

        if (ppIsOpeningConditional(le.i64)) {
            depth++;
            continue;
        }
        if (le.i64 == KW_PP_ENDIF) {
            if (depth == 0) {
                int ok = 0;
                vecPop(l->pp_cond, &ok);
                l->flags = saved;
                return;
            }
            depth--;
            continue;
        }
        if (depth > 0) continue;

        s64 *top = (s64 *)&l->pp_cond->entries[l->pp_cond->size - 1];
        if (le.i64 == KW_PP_ELSE) {
            if (*top & PP_COND_ELSE) {
                l->flags = saved;
                lexRaise(l, "#else after #else");
            }
            *top |= PP_COND_ELSE;
            if (!(*top & PP_COND_TAKEN)) {
                *top |= PP_COND_TAKEN;
                l->flags = saved;
                return;
            }
        } else if (le.i64 == KW_PP_ELIF || le.i64 == KW_PP_ELIF_DEF ||
                   le.i64 == KW_PP_ELIF_NDEF) {
            if (*top & PP_COND_TAKEN) continue;
            l->flags = saved;
            int ok;
            if (le.i64 == KW_PP_ELIF) {
                ok = ppEvalIf(macro_defs, l);
            } else {
                ok = ppIsDefinedNext(macro_defs, l);
                if (le.i64 == KW_PP_ELIF_NDEF) ok = !ok;
            }
            if (ok) {
                /* entries may have moved */
                top = (s64 *)&l->pp_cond->entries[l->pp_cond->size - 1];
                *top |= PP_COND_TAKEN;
                return;
            }
            l->flags |= CCF_PERMISSIVE;
        }
    }
}

/* Open a conditional whose condition is `cond`. */
static void ppOpen(Map *macro_defs, Lexer *l, int cond, int line) {
    vecPushInt(l->pp_cond, cond ? PP_COND_TAKEN : 0);
    if (!cond) ppSkipBranch(macro_defs, l, line);
}

void lexSetAsmFlags(Lexer *l) {
    l->flags |= (CCF_MULTI_COLON|CCF_ACCEPT_NEWLINES|CCF_ASM_BLOCK);
}

void lexUnSetAsmFlags(Lexer *l) {
    l->flags &= ~(CCF_MULTI_COLON|CCF_ACCEPT_WHITESPACE|CCF_ACCEPT_NEWLINES|CCF_ASM_BLOCK);
}

static void ppMessage(Lexer *l, int is_error) {
    Vec *line = ppReadLine(l);
    AoStr *msg = aoStrNew();
    for (u64 i = 0; i < line->size; ++i) {
        Lexeme *t = line->entries[i];
        if (i) aoStrCatLen(msg, " ", 1);
        if (t->tk_type == TK_STR) aoStrCatLen(msg, t->start, t->len);
        else ppTokText(msg, t);
    }
    if (is_error) lexRaise(l, "#error %s", msg->data);
    fprintf(stderr, "\033[0;33mwarning: \033[0m#warning %s\n", msg->data);
    aoStrRelease(msg);
}

/* Record the directive line being executed, see Lexer.pp_log */
static void ppLogLine(Lexer *l) {
    if (!l->pp_log || !l->cur_file || !l->line_start_ptr ||
        strcmp(l->cur_file->filename->data, l->pp_log_file)) return;
    AoStr *text = aoStrNew();
    int in_comment = 0;
    char quote = 0;
    for (char *p = l->line_start_ptr; *p; ++p) {
        if (*p == '\\' && p[1] == '\n') { aoStrCatLen(text, "\\\n", 2); p++; continue; }
        if (*p == '\n' && !in_comment) break;
        if (in_comment) {
            if (*p == '*' && p[1] == '/') { aoStrCatLen(text, "*/", 2); p++; in_comment = 0; continue; }
        } else if (quote) {
            if (*p == '\\' && p[1]) { aoStrPutChar(text, *p++); }
            else if (*p == quote) quote = 0;
        } else if (*p == '"' || *p == '\'') {
            quote = *p;
        } else if (*p == '/' && p[1] == '*') {
            aoStrCatLen(text, "/*", 2); p++; in_comment = 1; continue;
        } else if (*p == '/' && p[1] == '/') {
            break;
        }
        aoStrPutChar(text, *p);
    }
    vecPush(l->pp_log, text);
    if (l->pp_log_lines) vecPush(l->pp_log_lines, (void *)(long)l->lineno);
    if (l->pp_log_paths) vecPush(l->pp_log_paths, aoStrNew());
}

static Lexeme *lexTokenExpanded(Map *macro_defs, Lexer *l) {
    macro_proccessor->macro_defs = macro_defs;
    ppEnsureState(l);

    while (1) {
        Lexeme *t = ppRaw(l);
        if (!t) {
            if (l->pp_cond->size) {
                lexRaise(l, "Unterminated #if at end of input");
            }
            return NULL;
        }

        if (l->flags & (CCF_ASM_BLOCK) && tokenPunctIs(t, '}')) {
            /* turn off assembly lexing */
            lexUnSetAsmFlags(l);
            return t;
        }

        if (t->tk_type == TK_KEYWORD) {
            int line = t->line;
            switch (t->i64) {
                case KW_ASM:
                    lexSetAsmFlags(l);
                    return t;

                case KW_PP_INCLUDE:
                    ppLogLine(l);
                    lexInclude(l);
                    continue;

                case KW_PP_LINK:
                    lexLink(l);
                    continue;

                case KW_PP_DEFINE:
                    ppLogLine(l);
                    lexDefine(macro_defs,l);
                    continue;

                case KW_PP_UNDEF:
                    ppLogLine(l);
                    lexUndef(macro_defs, l);
                    continue;

                case KW_PP_PRAGMA: {
                    Vec *toks = ppReadLine(l);
                    ppPragma(macro_defs, toks);
                    vecRelease(toks);
                    continue;
                }

                case KW_PP_LINE: {
                    /* `#line N ["file"]`: the next line is line N. N may
                     * be a macro; the file name is ignored */
                    Vec *toks = ppReadLine(l);
                    Lexeme *n = toks->size ? toks->entries[0] : NULL;
                    if (n && n->tk_type == TK_IDENT) {
                        Lexeme *m = mapGetLen(macro_defs, n->start, n->len);
                        n = m;
                    }
                    if (!n || n->tk_type != TK_I64) {
                        vecRelease(toks);
                        lexRaise(l, "#line expects a line number");
                    }
                    l->lineno = (int)n->i64;
                    vecRelease(toks);
                    continue;
                }

                case KW_PP_WARNING:
                    ppMessage(l, 0);
                    continue;

                case KW_PP_ERROR:
                    ppMessage(l, 1);
                    continue;

                case KW_PP_IF:
                    ppOpen(macro_defs, l, ppEvalIf(macro_defs, l), line);
                    continue;

                case KW_PP_IF_DEF:
                    ppOpen(macro_defs, l, ppIsDefinedNext(macro_defs, l), line);
                    continue;

                case KW_PP_IF_NDEF:
                    ppOpen(macro_defs, l, !ppIsDefinedNext(macro_defs, l), line);
                    continue;

                case KW_PP_IF_JIT:
                case KW_PP_IF_AOT: {
                    /* `#ifdef` with an implicit identifier: main() defines
                     * exactly one of __HCC_JIT__ / __HCC_AOT__. */
                    char *flag = t->i64 == KW_PP_IF_JIT ? "__HCC_JIT__"
                                                        : "__HCC_AOT__";
                    int cond = mapGetLen(macro_defs,flag,(s64)strlen(flag)) != NULL;
                    ppOpen(macro_defs, l, cond, line);
                    continue;
                }

                case KW_PP_ELIF_DEF:
                case KW_PP_ELIF_NDEF:
                case KW_PP_ELIF:
                case KW_PP_ELSE: {
                    /* We were compiling the branch that was taken: skip
                     * every remaining branch. */
                    if (l->pp_cond->size == 0) {
                        lexRaise(l, "#else/#elif without #if");
                    }
                    if (t->i64 == KW_PP_ELSE) {
                        s64 *top = (s64 *)&l->pp_cond->entries[l->pp_cond->size - 1];
                        *top |= PP_COND_ELSE;
                    }
                    ppSkipBranch(macro_defs, l, line);
                    continue;
                }

                case KW_PP_ENDIF: {
                    int ok = 0;
                    if (l->pp_cond->size == 0) {
                        lexRaise(l, "#endif without #if");
                    }
                    vecPop(l->pp_cond, &ok);
                    continue;
                }

                default:
                    return t;
            }
        }

        if (t->tk_type == TK_IDENT) {
            if (t->len == 8 && !memcmp(t->start, "__LINE__", 8)) {
                t->tk_type = TK_I64;
                t->i64 = t->line;
                t->ishex = 0;
                return t;
            }
            if (t->len == 8 && !memcmp(t->start, "__FILE__", 8)) {
                char *name = l->cur_file && l->cur_file->filename
                             ? l->cur_file->filename->data : "<input>";
                t->tk_type = TK_STR;
                t->start = name;
                t->len = (int)strlen(name);
                t->i64 = t->len;
                return t;
            }
            PPMacro *m = ppLookup(macro_defs, t);
            if (m) {
                if (ppIsActive(l, m)) {
                    t->pp_flags |= PP_NOEXPAND;
                } else if (ppTryExpand(l, macro_defs, m, t)) {
                    continue;
                }
            } else if (!(t->pp_flags & PP_NOEXPAND)) {
                /* `#define API` then `API int f(void);`: a macro with an
                 * empty body expands to nothing */
                Lexeme *flag = mapGetLen(macro_defs, t->start, t->len);
                if (flag && flag->tk_type == -1) continue;
                if (flag && lexInC(l) &&
                    flag->tk_type != TK_PP_MACRO)
                {
                    /* Its value now, at the place it is used */
                    int line = t->line, col = t->col;
                    *t = *flag;
                    t->line = line;
                    t->col = col;
                    t->pp_flags = 0;
                }
            }
        }
        return t;
    }
    return NULL;
}


/* ==========================================================================
 * C compatibility at the token level.
 *
 * C spells its basic types with several words (`unsigned long long int`).
 * They are fused here into the one HolyC type they mean, so the parser
 * only ever sees `U64`. Qualifiers that change nothing about the code a
 * HolyC compiler generates (`const`, `restrict`, `register`, nullability
 * annotations, ...) are dropped, as are GNU `__attribute__((...))` and
 * `__asm__("label")` decorations on declarations.
 * ========================================================================== */

#define CT_SIGNED   (1<<0)
#define CT_UNSIGNED (1<<1)
#define CT_SHORT    (1<<2)
#define CT_LONG     (1<<3)
#define CT_LONGLONG (1<<4)
#define CT_INT      (1<<5)
#define CT_CHAR     (1<<6)
#define CT_FLOAT    (1<<7)
#define CT_DOUBLE   (1<<8)
#define CT_VOID     (1<<9)
#define CT_BOOL     (1<<10)

static int ctWordFlag(Lexeme *t) {
    if (t->tk_type != TK_IDENT) return 0;
#define CT_IS(s) (t->len == (int)sizeof(s) - 1 && !memcmp(t->start, s, sizeof(s) - 1))
    if (CT_IS("int"))      return CT_INT;
    if (CT_IS("char"))     return CT_CHAR;
    if (CT_IS("unsigned")) return CT_UNSIGNED;
    if (CT_IS("signed"))   return CT_SIGNED;
    if (CT_IS("__signed")) return CT_SIGNED;
    if (CT_IS("__signed__")) return CT_SIGNED;
    if (CT_IS("long"))     return CT_LONG;
    if (CT_IS("short"))    return CT_SHORT;
    if (CT_IS("float"))    return CT_FLOAT;
    if (CT_IS("double"))   return CT_DOUBLE;
    if (CT_IS("void"))     return CT_VOID;
    if (CT_IS("_Bool"))    return CT_BOOL;
    if (CT_IS("bool"))     return CT_BOOL;
    return 0;
}

/* Words that are simply ignored */
static int ctIsDropped(Lexeme *t) {
    if (t->tk_type != TK_IDENT) return 0;
    switch (t->len) {
        case 5:  return CT_IS("const");
        case 7:  return CT_IS("__const");
        case 8:  return CT_IS("restrict") || CT_IS("register") ||
                        CT_IS("_Noreturn") || CT_IS("_Nonnull") ||
                        CT_IS("__unused");
        case 9:  return CT_IS("_Nullable") || CT_IS("__nonnull") ||
                        CT_IS("__const__") || CT_IS("__wur");
        case 10: return CT_IS("__restrict") || CT_IS("__nullable") ||
                        CT_IS("_Thread_local");
        case 11: return CT_IS("__thread");
        case 12: return CT_IS("__restrict__") || CT_IS("__extension__") ||
                        CT_IS("_Nonnull");
        case 13: return CT_IS("__extension__") || CT_IS("__THROW") ||
                        CT_IS("__null_unspecified");
        case 17: return CT_IS("_Null_unspecified");
        default: break;
    }
    return CT_IS("__THROW") || CT_IS("__wur") || CT_IS("__unused") ||
           CT_IS("__thread") || CT_IS("_Nonnull") || CT_IS("__nonnull") ||
           CT_IS("__strong") || CT_IS("__weak") || CT_IS("__kindof") ||
           CT_IS("__deprecated") || CT_IS("__dead2") || CT_IS("__pure2") ||
           CT_IS("_Atomic") || CT_IS("__cdecl") || CT_IS("__stdcall");
}

/* Words followed by a parenthesised operand, both ignored */
static int ctIsDroppedCall(Lexeme *t) {
    if (t->tk_type != TK_IDENT) return 0;
    return CT_IS("__attribute__") || CT_IS("__attribute") ||
           CT_IS("__asm__") || CT_IS("__asm") || CT_IS("__declspec") ||
           CT_IS("_Alignas") || CT_IS("alignas") ||
           CT_IS("__has_attribute_unused") || CT_IS("__deprecated_msg") ||
           CT_IS("__API_AVAILABLE") || CT_IS("__OSX_AVAILABLE") ||
           CT_IS("__API_DEPRECATED") || CT_IS("__API_UNAVAILABLE") ||
           CT_IS("__swift_name") || CT_IS("__printflike") ||
           CT_IS("__scanflike") || CT_IS("__DARWIN_ALIAS") ||
           CT_IS("__DARWIN_ALIAS_C") || CT_IS("__DARWIN_INODE64") ||
           CT_IS("__DARWIN_EXTSN") || CT_IS("__DARWIN_EXTSN_C") ||
           CT_IS("__AVAILABILITY_INTERNAL") || CT_IS("__attribute_deprecated");
#undef CT_IS
}

static char *ctTypeName(int f, s64 *kw, int char_unsigned) {
    if (f & CT_VOID)   { *kw = KW_U0;   return "U0"; }
    if (f & CT_BOOL)   { *kw = KW_BOOL; return "Bool"; }
    if (f & CT_FLOAT)  { *kw = KW_F32;  return "F32"; }
    if (f & CT_DOUBLE) { *kw = KW_F64;  return "F64"; }
    if (f & CT_CHAR) {
        /* Plain `char` takes the target's signedness */
        if ((f & CT_UNSIGNED) || (char_unsigned && !(f & CT_SIGNED))) {
            *kw = KW_U8;
            return "U8";
        }
        *kw = KW_I8;
        return "I8";
    }
    if (f & CT_SHORT) {
        if (f & CT_UNSIGNED) { *kw = KW_U16; return "U16"; }
        *kw = KW_I16;
        return "I16";
    }
    if (f & (CT_LONG | CT_LONGLONG)) {
        if (f & CT_UNSIGNED) { *kw = KW_U64; return "U64"; }
        *kw = KW_I64;
        return "I64";
    }
    if (f & CT_UNSIGNED) { *kw = KW_U32; return "U32"; }
    *kw = KW_I32;
    return "I32";
}

static Lexeme *lexTokenInner(Map *macro_defs, Lexer *l);

Lexeme *lexToken(Map *macro_defs, Lexer *l) {
    Lexeme *t = lexTokenInner(macro_defs, l);
    if (t && l->c_packed_pending) {
        /* a copy: a macro's lexemes are handed out again */
        l->c_packed_pending = 0;
        t = lexemeCopy(t);
        t->pp_flags |= LEXEME_C_PACKED;
    }
    if (t) {
        /* Assigned both ways: a macro body's lexemes may be handed out
         * again, from a file of the other kind */
        if (lexInC(l)) t->pp_flags |= LEXEME_FROM_C;
        else t->pp_flags &= ~LEXEME_FROM_C;
        /* In C, typeof is C23's type specifier; HolyC's names a type
         * as a string. A copy: a macro's lexemes are handed out again */
        if (lexInC(l) && t->tk_type == TK_KEYWORD && t->i64 == KW_TYPEOF) {
            t = lexemeCopy(t);
            t->i64 = KW_C_TYPEOF;
            t->pp_flags |= LEXEME_FROM_C;
        }
    }
    return t;
}

/* HolyC's own words, which C leaves free for names: `int class;`,
 * `struct U8 {...}`, `void reg(void)` */
static int lexIsHolyCOnlyWord(Lexeme *t) {
    static const char *words[] = {
        "U0", "Bool", "I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64",
        "F32", "F64", "class", "public", "private", "reg", "noreg", "try",
        "catch", "throw", "_extern", "atomic",
    };
    if (t->tk_type != TK_KEYWORD) return 0;
    for (u64 i = 0; i < sizeof(words) / sizeof(words[0]); ++i) {
        if ((int)strlen(words[i]) == t->len &&
            !memcmp(words[i], t->start, t->len)) {
            return 1;
        }
    }
    return 0;
}

/* Reading a .HC / .HH file - tos.HH in a C program, say */
static int lexInHolyCFile(Lexer *l) {
    if (!l->cur_file || !l->cur_file->filename) return 0;
    AoStr *name = l->cur_file->filename;
    return name->len >= 3 && name->data[name->len - 3] == '.' &&
           (name->data[name->len - 2] == 'H' ||
            name->data[name->len - 2] == 'h') &&
           (name->data[name->len - 1] == 'C' ||
            name->data[name->len - 1] == 'H' ||
            name->data[name->len - 1] == 'c' ||
            name->data[name->len - 1] == 'h');
}

/* A HolyC-only word read from C source is a name: `int class;`.
 * Decided where the token is read, so a macro keeps the meaning of
 * the file that defined it wherever it is expanded */
int lex(Lexer *l, Lexeme *le) {
    int ok = lexSource(l, le);
    if (ok && lexIsHolyCOnlyWord(le) && lexInC(l) && !lexInHolyCFile(l)) {
        le->tk_type = TK_IDENT;
        le->i64 = 0;
    }
    return ok;
}

static Lexeme *lexTokenInner(Map *macro_defs, Lexer *l) {
    while (1) {
        Lexeme *t = lexTokenExpanded(macro_defs, l);
        if (!t || (l->flags & CCF_ASM_BLOCK)) return t;

        if (ctIsDropped(t)) continue;

        if (ctIsDroppedCall(t)) {
            int is_attr = t->len >= 11 && !memcmp(t->start, "__attribute", 11);
            Lexeme *n = lexTokenExpanded(macro_defs, l);
            if (n && tokenPunctIs(n, '(')) {
                int depth = 1;
                while (depth > 0 && (n = lexTokenExpanded(macro_defs, l))) {
                    if (tokenPunctIs(n, '(')) depth++;
                    else if (tokenPunctIs(n, ')')) depth--;
                    else if (is_attr && n->tk_type == TK_IDENT &&
                             ((n->len == 6 && !memcmp(n->start, "packed", 6)) ||
                              (n->len == 10 && !memcmp(n->start, "__packed__", 10))))
                        l->c_packed_pending = 1;
                }
            } else if (n) {
                vecPush(l->pp_pending, n);
            }
            continue;
        }

        int flags = ctWordFlag(t);
        if (!flags) return t;

        /* Fuse the run of C type words */
        Lexeme *n;
        while ((n = lexTokenExpanded(macro_defs, l)) != NULL) {
            if (ctIsDropped(n)) continue;
            int f = ctWordFlag(n);
            if (!f) {
                vecPush(l->pp_pending, n);
                break;
            }
            if (f == CT_LONG && (flags & CT_LONG)) f = CT_LONGLONG;
            flags |= f;
        }
        s64 kw;
        int char_unsigned = (flags & CT_CHAR) &&
            mapGetLen(macro_defs, "__CHAR_UNSIGNED__", 17) != NULL;
        char *name = ctTypeName(flags, &kw, char_unsigned);
        t->tk_type = TK_KEYWORD;
        t->i64 = kw;
        t->start = name;
        t->len = (int)strlen(name);
        return t;
    }
}

void lexemeFree(void *_le) {
    if (_le) {
        Lexeme *le = (Lexeme *)_le;
        (void)le;
    }
}

static void lexReleaseLexFile(LexFile *lex_file) {
    free(lex_file);
}

void lexReleaseAllFiles(Lexer *l) {
    listRelease(l->all_source,
            ((void (*)(void *))&lexReleaseLexFile));
}

char *lexerReportLine(Lexer *l, s64 lineno) {
    AoStr *buf = aoStrAlloc(256);

    char *ptr = l->cur_file->src->data;
    s64 size = l->cur_file->src->len;
    s64 line = 1;
    s64 i = 0;

    /* Walk forwards until `line == lineno`. For line 1 the loop exits
     * immediately at i == 0 (no preceding newline to skip); for higher lines,
     * we break at the `\n` that terminates the previous line and step over it */
    while (i < size && line < lineno) {
        if (ptr[i] == '\0') {
            return aoStrMove(buf);
        }
        if (ptr[i] == '\n') {
            line++;
        }
        i++;
    }

    if (line != lineno) {
        return aoStrMove(buf);
    }

    /* Preserve leading whitespace. The diagnostic renderer
     * positions the `^` underline from the token's source column,
     * which only lines up if the rendered line has the same
     * leading indent as the source. */
    while (i < size && ptr[i] && ptr[i] != '\n') {
        aoStrPutChar(buf, ptr[i++]);
    }
    aoStrPutChar(buf, '\0');
    return aoStrMove(buf);
}

int lexemeEq(Lexeme *l1, Lexeme *l2) {
    if (l1->tk_type  != l2->tk_type) {
        return 0;
    }

    switch (l1->tk_type) {
        case TK_STR:
        case TK_IDENT: return l1->len == l2->len && !memcmp(l1->start,l2->start,l1->len);

        case TK_KEYWORD:
        case TK_I64:
        case TK_PUNCT:
        case TK_EOF:
        case TK_CHAR_CONST: return l1->i64 == l2->i64;
        case TK_F64: return l1->f64 == l2->f64;
        default:
            loggerPanic("Cannot compare %s with %s\n",
                        lexemeToString(l1),
                        lexemeToString(l2));
    }
}
