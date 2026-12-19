/* Baptize: C made HolyC.
 *
 * `hcc -baptize file.c` parses a C file with hcc's C front end and prints
 * the same program as HolyC. It prints the parsed program, not the source
 * text, because HolyC's arithmetic is 64-bit: `u32 - 1 > 5` holds in C
 * and does not in HolyC. Every place where C would narrow a value or
 * convert it between signed and unsigned gets an explicit cast, so the
 * HolyC program computes what the C program computed.
 *
 * Only what the file itself defines is printed. Its #include lines are
 * copied as written: hcc reads C headers with C's rules, from HolyC too.
 * Macros, enum names and comments do not survive; they were gone once the
 * file was parsed. */
#include <ctype.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include "aostr.h"
#include "ast.h"
#include "baptize.h"
#include "cctrl.h"
#include "containers.h"
#include "lexer.h"
#include "list.h"
#include "util.h"

typedef struct Bap {
    Cctrl *cc;
    u32 file_id;
    AoStr *fwd;      /* class X; forward declarations */
    AoStr *defs;     /* class and union definitions, dependency order */
    Map *type_names; /* AstType * -> AoStr * name */
    Map *type_home;  /* bapKey -> 1 + the file id of its definition */
    Set *defined;    /* AstType * whose definition is in `defs` */
    Set *declared;   /* AstType * with a forward declaration */
    Set *emitted;    /* bapKey whose definition is written out in `defs` */
    Set *names_used; /* every name given to a type */
    int anon;
    int lvl;         /* how tightly the last expression printed binds */
    int line;        /* source line of the statement being printed */
    int indent;      /* indentation of the statement being printed */
    Map *late_init;  /* global name -> initialiser hcc runs at startup */
    Map *literals;   /* __literalN -> its declaration (file-scope (T){}) */
    const char *infile;
    int want;        /* context of the next bapExpr: BAP_CTX_* */
    int init_store;  /* printing a local's initialiser: a store */
} Bap;

/* Where an expression's value goes, which decides the casts it needs.
 * NONE: anything may use it, its HolyC type included. VALUE: only its
 * value counts (a condition, an argument, a return): a cast that keeps
 * the value can go. STMT: a whole statement. STORE + n: stored into an
 * n-byte integer, which keeps the low n bytes, so a cast at least that
 * wide does nothing */
enum { BAP_CTX_NONE = 0, BAP_CTX_VALUE = 1, BAP_CTX_STMT = 2,
       BAP_CTX_STORE = 10 };
#define BAP_STORE(n) (BAP_CTX_STORE + (n))
static int bapStoreSize(int ctx) {
    return ctx > BAP_CTX_STORE ? ctx - BAP_CTX_STORE : 0;
}

static AoStr *bapExpr(Bap *b, Ast *ast);

/* Can only stand as a statement, never as an expression */
static int bapIsStmtKind(int kind) {
    switch (kind) {
        case AST_DECL: case AST_IF: case AST_FOR: case AST_WHILE:
        case AST_DO_WHILE: case AST_SWITCH: case AST_RETURN:
        case AST_COMPOUND_STMT: case AST_JUMP: case AST_GOTO:
        case AST_LABEL: case AST_BREAK: case AST_CONTINUE:
        case AST_CASE: case AST_DEFAULT: case AST_ASM_STMT:
            return 1;
        default:
            return 0;
    }
}

/* A sequence holding a statement came from a GNU statement expression,
 * `({ int t = f(); t + 1; })`, which HolyC has too */
static int bapIsStmtExpr(Ast *ast) {
    if (ast->kind != AST_SEQ || ast->bf_update) return 0;
    listForEach(ast->stms) {
        Ast *st = it->value;
        if (st && bapIsStmtKind(st->kind)) return 1;
    }
    return 0;
}

/* Nothing is guessed: what cannot be converted stops the conversion */
__attribute__((noreturn, format(printf, 3, 4)))
static void bapFail(Bap *b, int line, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "hcc -baptize: %s:%d: ", b->infile, line);
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(1);
}
static void bapStmt(Bap *b, AoStr *out, Ast *ast, int indent);
static AoStr *bapDecl(Bap *b, AstType *type, const char *inner);

/* HolyC's own words, free in C: `int class;`, `struct U8`, `reg(x)` */
static int bapIsReserved(const char *name) {
    static const char *words[] = {
        "U0", "Bool", "I8", "U8", "I16", "U16", "I32", "U32", "I64", "U64",
        "F32", "F64", "class", "public", "private", "reg", "noreg", "try",
        "catch", "throw", "_extern", "atomic", "define", "ifdef", "ifndef",
        "elifdef", "endif", "elif", "defined", "undef",
    };
    for (u64 i = 0; i < sizeof(words) / sizeof(words[0]); ++i) {
        if (!strcmp(words[i], name)) return 1;
    }
    return 0;
}

/* A C name as HolyC can write it: a reserved word gets a trailing `_` */
static Set *bap_header_names;
static u32 bap_main_id;
/* The names of every class, union and typedef: C keeps a tag apart
 * from a variable, HolyC does not, so lua's local `tm` beside time.h's
 * `struct tm` reads as a type. A variable of such a name gets a `_` */
static Set *bap_type_words;
/* Headers converted as though written in the C file, see bapAbsorb */
static Set *bap_absorbed;

/* Whether what file `id` declares is printed by Baptize: the C file's
 * own, and the headers it absorbed */
static int bapOwnId(u32 id) {
    if (id == bap_main_id) return 1;
    return bap_absorbed && id && setHas(bap_absorbed, (void *)(u64)id);
}

/* A HolyC word used as a C name gets a `_`. So that no two names meet,
 * a name that is such a word plus underscores gets one more: `reg` is
 * `reg_`, `reg_` is `reg__` */
/* Globals and functions a header declares, and the C file's id: what
 * a header declares is printed as the header spells it, since the
 * header stays C */

static void bapHeaderNames(Cctrl *cc, u32 main_id) {
    bap_header_names = setNew(32, &set_cstring_type);
    bap_main_id = main_id;
    MapIter gi;
    mapIterInit(cc->global_env, &gi);
    while (mapIterNext(&gi)) {
        Ast *a = gi.node->value;
        if (a && a->file_id && !bapOwnId(a->file_id)) {
            setAdd(bap_header_names, strndup(gi.node->key, gi.node->key_len));
        }
    }
}

static const char *bapIdEx(const char *name, int types_too) {
    if (!name) return name;
    size_t len = strlen(name);
    while (len && name[len - 1] == '_') len--;
    if (!len || len > 16) return name;
    char base[17];
    memcpy(base, name, len);
    base[len] = '\0';
    if (!bapIsReserved(base) &&
        !(types_too && bap_type_words && setHas(bap_type_words, base)))
        return name;
    /* Shift past the header's own names of the family too: a header
     * global `class_` keeps its name, the C file's `class` is `class__` */
    int shift = 1;
    if (bap_header_names) {
        for (int m = 1; m < 16; ++m) {
            char *h = mprintf("%s%.*s", base, m, "________________");
            if (setHas(bap_header_names, h)) shift = m + 1;
        }
    }
    return mprintf("%s%.*s", name, shift, "________________");
}

static const char *bapId(const char *name) {
    return bapIdEx(name, 1);
}

/* A global keeps a type's name: it is its link name, which other units
 * (parson's tests.c calls json_string(), beside struct json_string)
 * know it by */
static const char *bapIdGlobal(const char *name) {
    if (name && bap_header_names && setHas(bap_header_names, (void *)name)) {
        return name;
    }
    return bapIdEx(name, 0);
}

static int bapOwnType(Bap *b, AstType *t);
/* A header's class keeps its fields' names. Asked of the definition: a
 * copy of the class carries the file it was copied in */
static const char *bapIdField(Bap *b, AstType *cls, const char *name) {
    if (cls && (cls->kind == AST_TYPE_CLASS || cls->kind == AST_TYPE_UNION) &&
        !bapOwnType(b, cls)) return name;
    if (cls && cls->file_id && !bapOwnId(cls->file_id)) return name;
    return bapId(name);
}
static AoStr *bapTypeName(Bap *b, AstType *t);

/* ---------------- types ---------------- */

static int bapIsInt(AstType *t) {
    return t && (t->kind == AST_TYPE_INT || t->kind == AST_TYPE_CHAR);
}

static int bapIsFloat(AstType *t) {
    return t && t->kind == AST_TYPE_FLOAT;
}

static int bapIsAggregate(AstType *t) {
    return t && (t->kind == AST_TYPE_CLASS || t->kind == AST_TYPE_UNION);
}

static const char *bapIntName(AstType *t) {
    if (t->is_bool) return "Bool";
    switch (t->size) {
        case 1: return t->issigned ? "I8" : "U8";
        case 2: return t->issigned ? "I16" : "U16";
        case 4: return t->issigned ? "I32" : "U32";
        default: return t->issigned ? "I64" : "U64";
    }
}

/* The name of a typedef of `t`, if any */
static AoStr *bapTypedefName(Bap *b, AstType *t) {
    if (!b->cc->typedefs) return NULL;
    MapIter it;
    mapIterInit(b->cc->typedefs, &it);
    while (mapIterNext(&it)) {
        AstType *d = it.node->value;
        /* a copy of the type is the type: they share the field map */
        if (d == t || (d && t->fields && d->kind == t->kind &&
                       d->fields == t->fields)) {
            return aoStrPrintf("%.*s", (int)it.node->key_len,
                               (char *)it.node->key);
        }
    }
    return NULL;
}

/* One C type can be several AstTypes - a copy is made to qualify it -
 * but every copy shares the field map. An incomplete copy (made before
 * the definition) is the tag's type */
static void *bapKey(Bap *b, AstType *t) {
    if (!bapIsAggregate(t)) return t;
    if (!t->fields && t->clsname) {
        Map *m = t->kind == AST_TYPE_UNION ? b->cc->uniondefs
                                           : b->cc->clsdefs;
        AstType *full = m ? mapGet(m, t->clsname->data) : NULL;
        if (full && full->fields) t = full;
    }
    return t->fields ? (void *)t->fields : (void *)t;
}

/* Is a class or union this file's own, to be defined in its HolyC? A
 * copy of the type - a member of it held by value is one - carries the
 * file it was copied in, so ask the definition: the tag's, else the
 * typedef's. A header's type is the header's, whoever holds it */
static int bapOwnType(Bap *b, AstType *t) {
    if (!bapIsAggregate(t)) return bapOwnId(t->file_id);
    void *key = bapKey(b, t);
    u64 home = (u64)mapGet(b->type_home, key);
    if (!home) {
        u32 id = t->file_id;
        int found = 0;
        Map *maps[3] = {b->cc->clsdefs, b->cc->uniondefs, b->cc->typedefs};
        for (int m = 0; m < 3 && !found; ++m) {
            if (!maps[m]) continue;
            MapIter it;
            mapIterInit(maps[m], &it);
            while (mapIterNext(&it)) {
                AstType *d = it.node->value;
                if (!d || !bapIsAggregate(d) || bapKey(b, d) != key) continue;
                if (!d->file_id) continue;
                id = d->file_id;
                found = 1;
                break;
            }
        }
        home = (u64)id + 1;
        mapAdd(b->type_home, key, (void *)home);
    }
    return bapOwnId((u32)(home - 1));
}

static int bapNameTaken(Bap *b, const char *name) {
    Cctrl *cc = b->cc;
    if (setHas(b->names_used, (void *)name)) return 1;
    if (cc->global_env && mapGet(cc->global_env, (void *)name)) return 1;
    return 0;
}

static void bapFields(Bap *b, AoStr *out, AstType *cls, Set *seen, int indent);
static AoStr *bapTypeStr(Bap *b, AstType *t);

/* Make sure a class or union from this file is defined in `defs` before
 * anything that needs its size */
static void bapDefine(Bap *b, AstType *t) {
    while (t && (t->kind == AST_TYPE_ARRAY)) t = t->ptr;
    if (!bapIsAggregate(t) || !t->fields) return;
    if (!bapOwnType(b, t)) return; /* from a header */
    if (setHas(b->defined, bapKey(b, t))) return;
    setAdd(b->defined, bapKey(b, t));
    AoStr *name = bapTypeName(b, t);

    /* `__attribute__((packed))`: HolyC has no way to say it, and the
     * class it would print is laid out with padding the C has not */
    if (t->alignment == 1) {
        MapIter pi;
        mapIterInit(t->fields, &pi);
        while (mapIterNext(&pi)) {
            AstType *f = pi.node->value;
            if (f && f->bit_width <= 0 && astTypeAlign(f) > 1) {
                bapFail(b, t->line, "cannot convert the packed %s `%s`: "
                        "HolyC has no packed layout",
                        t->kind == AST_TYPE_UNION ? "union" : "struct",
                        name->data);
            }
        }
    }

    /* Members held by value must be complete first */
    MapIter it;
    mapIterInit(t->fields, &it);
    while (mapIterNext(&it)) {
        AstType *f = it.node->value;
        if (f != t) bapDefine(b, f);
    }

    AoStr *def = aoStrNew();
    aoStrCatPrintf(def, "%s %s\n{\n",
                   t->kind == AST_TYPE_UNION ? "union" : "class", name->data);
    Set *seen = setNew(16, &set_cstring_type);
    bapFields(b, def, t, seen, 2);
    aoStrCatPrintf(def, "};\n\n");
    aoStrCatAoStr(b->defs, def);
    setAdd(b->emitted, bapKey(b, t));
}

/* The unnamed bitfields declared just before `name` (NULL: at the end) */
static void bapPads(Bap *b, AoStr *out, AstType *cls, const char *name,
                    int indent) {
    if (!cls->field_pads) return;
    for (u64 i = 0; i < cls->field_pads->size; ++i) {
        AstFieldPad *pad = cls->field_pads->entries[i];
        int match = name ? (pad->before && !strcmp(pad->before->data, name))
                         : pad->before == NULL;
        if (!match) continue;
        aoStrCatRepeat(out, " ", indent);
        aoStrCatPrintf(out, "%s : %d;\n", bapTypeStr(b, pad->type)->data,
                       pad->width);
    }
}

/* The anonymous member of `cls` that field `name` was flattened from */
static AstType *bapAnonOf(AstType *cls, const char *name) {
    if (!cls->anon_members) return NULL;
    for (u64 i = 0; i < cls->anon_members->size; ++i) {
        AstType *a = cls->anon_members->entries[i];
        if (a->fields && mapGet(a->fields, (void *)name)) return a;
    }
    return NULL;
}

static void bapFields(Bap *b, AoStr *out, AstType *cls, Set *seen, int indent) {
    MapIter it;
    mapIterInit(cls->fields, &it);
    while (mapIterNext(&it)) {
        char *key = it.node->key;
        s64 key_len = it.node->key_len;
        AstType *f = it.node->value;
        char *name = strndup(key, key_len);
        if (setHas(seen, name)) continue;
        bapPads(b, out, cls, name, indent);
        AstType *anon = bapAnonOf(cls, name);
        if (anon) {
            /* print the anonymous member whole, where its first field is */
            aoStrCatRepeat(out, " ", indent);
            aoStrCatPrintf(out, "%s\n",
                           anon->kind == AST_TYPE_UNION ? "union" : "class");
            aoStrCatRepeat(out, " ", indent);
            aoStrCatPrintf(out, "{\n");
            bapFields(b, out, anon, seen, indent + 2);
            aoStrCatRepeat(out, " ", indent);
            aoStrCatPrintf(out, "};\n");
            continue;
        }
        setAdd(seen, name);
        AoStr *decl = bapDecl(b, f, bapId(name));
        aoStrCatRepeat(out, " ", indent);
        if (f->bit_width > 0) {
            aoStrCatPrintf(out, "%s : %d;\n", decl->data, f->bit_width);
        } else {
            aoStrCatPrintf(out, "%s;\n", decl->data);
        }
    }
    bapPads(b, out, cls, NULL, indent);
}

static AoStr *bapTypeName(Bap *b, AstType *t) {
    AoStr *name = mapGet(b->type_names, bapKey(b, t));
    if (name) return name;
    if (t->clsname) {
        name = aoStrDup(t->clsname);
    } else if ((name = bapTypedefName(b, t)) == NULL) {
        name = aoStrPrintf("Anon%d", ++b->anon);
    }
    /* C keeps tags apart from ordinary names; HolyC does not */
    while (bapOwnType(b, t) &&
           (bapNameTaken(b, name->data) || bapIsReserved(name->data))) {
        name = aoStrPrintf("%s_t", name->data);
    }
    setAdd(b->names_used, strdup(name->data));
    mapAdd(b->type_names, bapKey(b, t), name);
    return name;
}

static AoStr *bapParams(Bap *b, Vec *params, int has_var_args) {
    AoStr *out = aoStrNew();
    int n = 0;
    if (params) {
        for (u64 i = 0; i < params->size; ++i) {
            Ast *p = params->entries[i];
            if (n++) aoStrCatPrintf(out, ", ");
            if (p->kind == AST_VAR_ARGS) {
                /* Every `...` here is C's: say so, or HolyC reads it
                 * as its own argc/argv one */
                aoStrCatPrintf(out, "extern \"c\" ...");
                has_var_args = 0;
                continue;
            }
            char *pname = NULL;
            AstType *pt = p->type;
            if (p->kind == AST_DEFAULT_PARAM) {
                pname = p->declvar->lname->data;
                pt = p->declvar->type;
            } else if (p->kind == AST_FUNPTR) {
                pname = p->fname ? p->fname->data : NULL;
            } else if (p->kind == AST_LVAR) {
                pname = p->lname ? p->lname->data : NULL;
            }
            /* An unnamed C parameter gets a placeholder name */
            if (pname && !strncmp(pname, "_unknow", 7)) pname = NULL;
            aoStrCatAoStr(out, bapDecl(b, pt, pname ? bapId(pname) : ""));
        }
    }
    if (has_var_args) {
        if (n++) aoStrCatPrintf(out, ", ");
        aoStrCatPrintf(out, "extern \"c\" ...");
    }
    return out;
}

/* A C declarator, inside out: `inner` is what is declared so far */
static AoStr *bapDecl(Bap *b, AstType *t, const char *inner) {
    if (!t) return aoStrPrintf("U0 %s", inner);
    switch (t->kind) {
        case AST_TYPE_VOID:
            return *inner ? aoStrPrintf("U0 %s", inner) : aoStrPrintf("U0");
        case AST_TYPE_INT:
        case AST_TYPE_CHAR:
            return *inner ? aoStrPrintf("%s %s", bapIntName(t), inner)
                          : aoStrPrintf("%s", bapIntName(t));
        case AST_TYPE_FLOAT: {
            const char *n = t->size == 4 ? "F32" : "F64";
            return *inner ? aoStrPrintf("%s %s", n, inner)
                          : aoStrPrintf("%s", n);
        }
        case AST_TYPE_CLASS:
        case AST_TYPE_UNION: {
            AoStr *name = bapTypeName(b, t);
            /* not yet written out: a member of a class being defined
             * may point back to it (`union V { O *o; }` in `class O`) */
            if (bapOwnType(b, t) &&
                !setHas(b->emitted, bapKey(b, t)) &&
                !setHas(b->declared, bapKey(b, t))) {
                setAdd(b->declared, bapKey(b, t));
                aoStrCatPrintf(b->fwd, "%s %s;\n",
                        t->kind == AST_TYPE_UNION ? "union" : "class",
                        name->data);
            }
            return *inner ? aoStrPrintf("%s %s", name->data, inner)
                          : aoStrPrintf("%s", name->data);
        }
        case AST_TYPE_POINTER: {
            AstType *to = t->ptr;
            int wrap = to && (to->kind == AST_TYPE_ARRAY ||
                              (to->kind == AST_TYPE_FUNC && to->c_fn_object));
            AoStr *in = wrap ? aoStrPrintf("(*%s)", inner)
                             : aoStrPrintf("*%s", inner);
            return bapDecl(b, to, in->data);
        }
        case AST_TYPE_ARRAY: {
            AoStr *in = t->len >= 0 ? aoStrPrintf("%s[%d]", inner, t->len)
                                    : aoStrPrintf("%s[]", inner);
            return bapDecl(b, t->ptr, in->data);
        }
        case AST_TYPE_FUNC: {
            AoStr *params = bapParams(b, t->params, t->has_var_args);
            AoStr *in = t->c_fn_object
                ? aoStrPrintf("%s(%s)", inner, params->data)
                : aoStrPrintf("(*%s)(%s)", inner, params->data);
            return bapDecl(b, t->rettype, in->data);
        }
        default:
            bapFail(b, b->line, "cannot convert a type of kind %d (%s)",
                    t->kind, inner);
    }
}

static AoStr *bapTypeStr(Bap *b, AstType *t) {
    return bapDecl(b, t, "");
}

/* ---------------- expressions ---------------- */

/* How tightly a printed expression binds, so parentheses go only where
 * C's grammar (which HolyC shares) needs them */
enum { LV_POSTFIX = 0, LV_UNARY = 1, LV_BINARY = 2, LV_COMMA = 3 };

static AstType bap_i32 = { .kind = AST_TYPE_INT, .size = 4, .issigned = 1 };
static AstType bap_u32 = { .kind = AST_TYPE_INT, .size = 4, .issigned = 0 };
static AstType bap_i64 = { .kind = AST_TYPE_INT, .size = 8, .issigned = 1 };
static AstType bap_u64 = { .kind = AST_TYPE_INT, .size = 8, .issigned = 0 };

/* C's integer promotion */
static AstType *bapPromote(AstType *t) {
    if (t->size < 4) return &bap_i32;
    return t;
}

/* C's usual arithmetic conversions for two integer operands */
static AstType *bapCommon(AstType *l, AstType *r) {
    l = bapPromote(l);
    r = bapPromote(r);
    int size = l->size > r->size ? l->size : r->size;
    int sg;
    if (l->size == r->size) sg = l->issigned && r->issigned;
    else if (l->size > r->size) sg = l->issigned;
    else sg = r->issigned;
    if (size == 4) return sg ? &bap_i32 : &bap_u32;
    return sg ? &bap_i64 : &bap_u64;
}

/* `s`, printed at level `lvl`, as an operand that may bind no looser
 * than `max` */
static AoStr *bapAt(AoStr *s, int lvl, int max) {
    if (lvl > max) return aoStrPrintf("(%s)", s->data);
    return s;
}

static AoStr *bapOperand(Bap *b, Ast *ast, int max) {
    AoStr *s = bapExpr(b, ast);
    return bapAt(s, b->lvl, max);
}

/* `(T)x`; sets the level */
static AoStr *bapCast(Bap *b, AstType *t, AoStr *s, int lvl) {
    AoStr *in = bapAt(s, lvl, LV_UNARY);
    b->lvl = LV_UNARY;
    return aoStrPrintf("(%s)%s", bapTypeStr(b, t)->data, in->data);
}

/* C's conversion to `_Bool`: HolyC's Bool keeps any value, so `!!` */
static AoStr *bapToBool(Bap *b, AoStr *s) {
    AoStr *in = bapAt(s, b->lvl, LV_UNARY);
    b->lvl = LV_UNARY;
    return aoStrPrintf("!!%s", in->data);
}

/* Does converting a `from` to a `to` change what HolyC's 64-bit
 * register holds? */
static int bapNeedsConvert(AstType *to, AstType *from) {
    if (!to || !from) return 0;
    if (bapIsInt(to) && bapIsInt(from)) {
        if (from->size == to->size && !!from->issigned == !!to->issigned) {
            return 0;
        }
        /* a wider type holds every value of a narrower one of its sign,
         * and a wider signed one every unsigned narrower value */
        if (to->size > from->size && (to->issigned || !from->issigned)) {
            return 0;
        }
        return 1;
    }
    if (bapIsFloat(to) && bapIsFloat(from)) return to->size != from->size;
    return (bapIsInt(to) || bapIsFloat(to)) &&
           (bapIsInt(from) || bapIsFloat(from));
}

/* `e` converted to `to` as C would convert it */
static AoStr *bapToBool(Bap *b, AoStr *s);
static AoStr *bapExprIn(Bap *b, Ast *ast, int ctx);

static AoStr *bapCastToIn(Bap *b, AstType *to, Ast *e, int ctx) {
    int n = bapStoreSize(ctx);
    if (n && to && bapIsInt(to) && !to->is_bool && e->type &&
        bapIsInt(e->type)) {
        /* the store keeps the bytes the conversion would */
        return bapExprIn(b, e, ctx);
    }
    if (n) ctx = BAP_CTX_VALUE;
    AoStr *s = bapExprIn(b, e, ctx);
    if (to && to->is_bool && e->type && !e->type->is_bool) {
        if (e->kind == AST_LITERAL && bapIsInt(e->type)) {
            b->lvl = LV_POSTFIX;
            return aoStrPrintf("%d", e->i64 != 0);
        }
        return bapToBool(b, s);
    }
    if (!bapNeedsConvert(to, e->type)) return s;
    if (e->kind == AST_LITERAL && bapIsInt(to) && bapIsInt(e->type)) {
        /* a constant that fits needs no cast */
        s64 v = e->i64;
        int fits = to->size == 8 ? (to->issigned || v >= 0)
                 : to->issigned ? (v >= -(1LL << (to->size * 8 - 1)) &&
                                   v < (1LL << (to->size * 8 - 1)))
                                : (v >= 0 && v < (1LL << (to->size * 8)));
        if (fits) return s;
    }
    return bapCast(b, to, s, b->lvl);
}

static AoStr *bapCastTo(Bap *b, AstType *to, Ast *e) {
    return bapCastToIn(b, to, e, BAP_CTX_NONE);
}

static int bapIsArith(AstBinOp op) {
    switch (op) {
        case AST_BIN_OP_MUL: case AST_BIN_OP_DIV: case AST_BIN_OP_MOD:
        case AST_BIN_OP_ADD: case AST_BIN_OP_SUB:
        case AST_BIN_OP_BIT_AND: case AST_BIN_OP_BIT_XOR:
        case AST_BIN_OP_BIT_OR:
            return 1;
        default: return 0;
    }
}

static int bapIsCmp(AstBinOp op) {
    return op >= AST_BIN_OP_LT && op <= AST_BIN_OP_NE;
}

static int bapIsAssign(AstBinOp op) {
    return op >= AST_BIN_OP_ASSIGN;
}

static AoStr *bapExprIn(Bap *b, Ast *ast, int ctx) {
    b->want = ctx;
    return bapExpr(b, ast);
}

static AoStr *bapOperandIn(Bap *b, Ast *ast, int max, int ctx) {
    AoStr *s = bapExprIn(b, ast, ctx);
    return bapAt(s, b->lvl, max);
}

/* ---- value ranges: which casts leave the value alone ---- */

typedef struct { s64 lo, hi; } BapRange;

static int bapTypeRange(AstType *t, BapRange *r) {
    if (!t) return 0;
    if (t->is_bool) { r->lo = 0; r->hi = 1; return 1; }
    if (!bapIsInt(t)) return 0;
    if (t->size >= 8) {
        if (!t->issigned) return 0;
        r->lo = INT64_MIN; r->hi = INT64_MAX;
        return 1;
    }
    int bits = t->size * 8;
    if (t->issigned) {
        r->lo = -(1LL << (bits - 1));
        r->hi = (1LL << (bits - 1)) - 1;
    } else {
        r->lo = 0;
        r->hi = (1LL << bits) - 1;
    }
    return 1;
}

/* Does every value of `r` fit `t`, so `(t)` changes none of them? */
static int bapRangeIn(BapRange r, AstType *t) {
    if (t && bapIsInt(t) && !t->is_bool && t->size >= 8 && !t->issigned) {
        return r.lo >= 0;
    }
    BapRange tr;
    if (!bapTypeRange(t, &tr) || (t && t->is_bool)) return 0;
    return r.lo >= tr.lo && r.hi <= tr.hi;
}

/* The range of `e` as printed with no context. Baptize keeps every
 * integer it prints to its C type's values, so that is the type's
 * range, except where HolyC's value is not ours to know (calls) or
 * the expression is a narrower one (constants, truth values) */
static int bapRangeOf(Ast *e, BapRange *r) {
    if (!e || !e->type || e->bf_update || e->bitfield) return 0;
    switch (e->kind) {
        case AST_LITERAL:
            if (!bapIsInt(e->type)) return 0;
            r->lo = r->hi = e->i64;
            return 1;
        case AST_FUNCALL: case AST_FUNPTR_CALL: case AST_ASM_FUNCALL:
        case AST_SEQ: case AST_TERNARY:
            return 0;
        case AST_BINOP:
            if (bapIsCmp(e->binop) || e->binop == AST_BIN_OP_LOG_AND ||
                e->binop == AST_BIN_OP_LOG_OR) {
                r->lo = 0; r->hi = 1;
                return 1;
            }
            if (bapIsAssign(e->binop)) return 0;
            break;
        case AST_UNOP:
            if (e->unop == AST_UN_OP_LOG_NOT) {
                r->lo = 0; r->hi = 1;
                return 1;
            }
            break;
        default:
            break;
    }
    return bapTypeRange(e->type, r);
}

/* Smallest k with r inside [-2^k, 2^k) */
static int bapSignedBits(BapRange r) {
    int k = 0;
    while (k < 63 && !(r.lo >= -(1LL << k) && r.hi < (1LL << k))) k++;
    return k;
}

/* An operand of a binary operator as printed: converted to `ct` */
static int bapOperandRange(Ast *x, AstType *ct, BapRange *r) {
    if (!bapRangeOf(x, r)) return 0;
    if (!bapNeedsConvert(ct, x->type) || bapRangeIn(*r, ct)) return 1;
    return bapTypeRange(ct, r);
}

/* The value HolyC computes for `l op r`, before any wrap, when it is
 * known: bitwise operators of known operands, and `/ % >>` of exact
 * operands, which are exact */
static int bapRawRange(Ast *ast, AstType *ct, BapRange *out) {
    Ast *l = ast->left, *r = ast->right;
    BapRange a, c;
    switch (ast->binop) {
        case AST_BIN_OP_BIT_AND:
        case AST_BIN_OP_BIT_OR:
        case AST_BIN_OP_BIT_XOR:
            if (!bapOperandRange(l, ct, &a) || !bapOperandRange(r, ct, &c)) {
                return 0;
            }
            if (ast->binop == AST_BIN_OP_BIT_AND && (a.lo >= 0 || c.lo >= 0)) {
                out->lo = 0;
                out->hi = a.lo >= 0 && c.lo >= 0 ? (a.hi < c.hi ? a.hi : c.hi)
                        : a.lo >= 0 ? a.hi : c.hi;
                return 1;
            }
            if (a.lo >= 0 && c.lo >= 0) {
                s64 m = a.hi > c.hi ? a.hi : c.hi;
                int k = 0;
                while (k < 63 && m >= (1LL << k)) k++;
                out->lo = 0;
                out->hi = k >= 63 ? INT64_MAX : (1LL << k) - 1;
                return 1;
            } else {
                int k = bapSignedBits(a);
                int k2 = bapSignedBits(c);
                if (k2 > k) k = k2;
                if (k >= 63) return 0;
                out->lo = -(1LL << k);
                out->hi = (1LL << k) - 1;
                return 1;
            }
        case AST_BIN_OP_DIV:
        case AST_BIN_OP_MOD:
        case AST_BIN_OP_SHR:
            if (!ast->type || ast->type->size >= 8) return 0;
            return bapTypeRange(ast->type, out);
        default:
            return 0;
    }
}

/* C's value of a constant operand converted to `t` */
static s64 bapWrap(s64 v, AstType *t) {
    switch (t->size) {
        case 1: return t->issigned ? (s64)(s8)v  : (s64)(u8)v;
        case 2: return t->issigned ? (s64)(s16)v : (s64)(u16)v;
        case 4: return t->issigned ? (s64)(s32)v : (s64)(u32)v;
        default: return v;
    }
}

static int bapConstVal(Ast *e, s64 *out);

static int bapFitsType(s64 v, AstType *t) {
    BapRange r = { v, v };
    return bapRangeIn(r, t);
}

/* `l op r` of constant operands, as HolyC computes it before any wrap,
 * when no step overflows 64 bits */
static int bapConstBinop(Ast *ast, AstType *ct, s64 *out) {
    Ast *l = ast->left, *r = ast->right;
    s64 x, y;
    if (!l || !r || !bapIsInt(l->type) || !bapIsInt(r->type) || !ct ||
        !bapConstVal(l, &x) || !bapConstVal(r, &y)) return 0;
    int shift = ast->binop == AST_BIN_OP_SHL || ast->binop == AST_BIN_OP_SHR;
    if (!shift) {
        if (bapNeedsConvert(ct, l->type)) x = bapWrap(x, ct);
        if (bapNeedsConvert(ct, r->type)) y = bapWrap(y, ct);
        if (ct->size >= 8 && !ct->issigned && (x < 0 || y < 0)) return 0;
    }
    switch (ast->binop) {
        case AST_BIN_OP_ADD: return !__builtin_add_overflow(x, y, out);
        case AST_BIN_OP_SUB: return !__builtin_sub_overflow(x, y, out);
        case AST_BIN_OP_MUL: return !__builtin_mul_overflow(x, y, out);
        case AST_BIN_OP_DIV:
            if (y == 0 || (x == INT64_MIN && y == -1)) return 0;
            *out = x / y; return 1;
        case AST_BIN_OP_MOD:
            if (y == 0 || (x == INT64_MIN && y == -1)) return 0;
            *out = x % y; return 1;
        case AST_BIN_OP_BIT_AND: *out = x & y; return 1;
        case AST_BIN_OP_BIT_OR:  *out = x | y; return 1;
        case AST_BIN_OP_BIT_XOR: *out = x ^ y; return 1;
        case AST_BIN_OP_SHL:
            if (x < 0 || y < 0 || y > 62 || x > (INT64_MAX >> y)) return 0;
            *out = x << y; return 1;
        case AST_BIN_OP_SHR:
            if (x < 0 || y < 0 || y > 63) return 0;
            *out = x >> y; return 1;
        default: return 0;
    }
}

/* The value HolyC holds for a constant expression as printed: what it
 * computes, wrapped wherever a wrap is printed */
static int bapConstVal(Ast *e, s64 *out) {
    if (!e || !e->type || !bapIsInt(e->type) || e->type->is_bool) return 0;
    AstType *t = e->type;
    s64 v;
    switch (e->kind) {
        case AST_LITERAL:
            *out = e->i64;
            return 1;
        case AST_BINOP: {
            AstType *ct = NULL;
            if (bapIsArith(e->binop) && bapIsInt(e->left->type) &&
                bapIsInt(e->right->type)) {
                ct = bapCommon(e->left->type, e->right->type);
            } else if (e->binop == AST_BIN_OP_SHL || e->binop == AST_BIN_OP_SHR) {
                ct = t;
            }
            if (!ct || !bapConstBinop(e, ct, &v)) return 0;
            break;
        }
        case AST_UNOP: {
            s64 x;
            if ((e->unop != AST_UN_OP_MINUS && e->unop != AST_UN_OP_BIT_NOT) ||
                !bapConstVal(e->operand, &x)) return 0;
            if (bapNeedsConvert(t, e->operand->type)) x = bapWrap(x, t);
            if (e->unop == AST_UN_OP_MINUS) {
                if (x == INT64_MIN) return 0;
                v = -x;
            } else {
                v = ~x;
            }
            break;
        }
        case AST_CAST:
            if (!e->operand || !bapIsInt(e->operand->type) ||
                !bapConstVal(e->operand, &v)) return 0;
            break;
        default:
            return 0;
    }
    if (t->size >= 8) {
        if (!t->issigned && v < 0) return 0;
        *out = v;
        return 1;
    }
    *out = bapFitsType(v, t) ? v : bapWrap(v, t);
    return 1;
}

/* Is a constant `v` printed bare as good as `(t)v` wherever it goes? */
static int bapConstFits(s64 v, AstType *t) {
    BapRange r = { v, v };
    if (!t || !bapIsInt(t) || t->is_bool) return 0;
    /* a U64 cast is what makes the next operation unsigned */
    if (t->size >= 8) return t->issigned;
    return bapRangeIn(r, t);
}

/* A result HolyC computed in 64 bits, wrapped back into its C type */
static AoStr *bapNarrow(Bap *b, AstType *t, AoStr *s) {
    if ((bapIsInt(t) && t->size < 8) || (bapIsFloat(t) && t->size == 4)) {
        return bapCast(b, t, s, b->lvl);
    }
    return s;
}

/* The wrap of `l op r`, left out where it cannot change anything: the
 * value is stored into no more bytes than it keeps, the operation is
 * on constants and fits, or only the value counts and it fits */
static AoStr *bapNarrowBinop(Bap *b, Ast *ast, AstType *ct, AoStr *s, int ctx) {
    AstType *t = ast->type;
    if (bapIsInt(t) && !t->is_bool && t->size < 8) {
        int n = bapStoreSize(ctx);
        if (n && t->size >= n) return s;
        s64 v;
        if (ct && bapConstBinop(ast, ct, &v) && bapConstFits(v, t)) return s;
        BapRange r;
        if (ctx == BAP_CTX_VALUE && ct && bapRawRange(ast, ct, &r) &&
            bapRangeIn(r, t)) {
            return s;
        }
    }
    return bapNarrow(b, t, s);
}

static AoStr *bapLiteral(Bap *b, Ast *ast, int ctx) {
    AstType *t = ast->type;
    b->lvl = LV_POSTFIX;
    if (bapIsFloat(t)) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.17g", ast->f64);
        if (!strpbrk(buf, ".eEn")) strcat(buf, ".0");
        if (buf[0] == '-') {
            AoStr *neg = aoStrPrintf("(%s)", buf);
            if (t->size == 4) return bapCast(b, t, neg, LV_POSTFIX);
            return neg;
        }
        if (t->size == 4) return bapCast(b, t, aoStrPrintf("%s", buf), LV_POSTFIX);
        return aoStrPrintf("%s", buf);
    }
    s64 v = ast->i64;
    if (t && t->kind == AST_TYPE_CHAR && v >= 32 && v < 127 &&
        v != '\'' && v != '\\') {
        return aoStrPrintf("'%c'", (char)v);
    }
    if (t && !t->issigned && t->size == 8) {
        /* HolyC reads any constant as I64: a U64 one needs its cast to
         * make the operation unsigned, unless only the value counts */
        AoStr *lit = v >= 0 && v < 65536
                   ? aoStrPrintf("%lld", (long long)v)
                   : aoStrPrintf("0x%llX", (unsigned long long)v);
        if (ctx == BAP_CTX_VALUE || bapStoreSize(ctx)) return lit;
        return bapCast(b, t, lit, LV_POSTFIX);
    }
    if (v == LLONG_MIN) return aoStrPrintf("0x8000000000000000");
    if (v < 0) return aoStrPrintf("(%lld)", (long long)v);
    if (t && bapIsInt(t) && t->size == 4 && !t->issigned &&
        ctx != BAP_CTX_VALUE && !bapStoreSize(ctx)) {
        /* `1u` is U32: it makes the other operand unsigned */
        return bapCast(b, t, aoStrPrintf("%lld", (long long)v), LV_POSTFIX);
    }
    return aoStrPrintf("%lld", (long long)v);
}

static int bapIsFunctionValue(Ast *ast) {
    return ast->kind == AST_FUNC || ast->kind == AST_FUN_PROTO ||
           ast->kind == AST_EXTERN_FUNC;
}

static AoStr *bapArgs(Bap *b, Vec *args, Vec *params) {
    AoStr *out = aoStrNew();
    if (!args) return out;
    for (u64 i = 0; i < args->size; ++i) {
        Ast *a = args->entries[i];
        if (i) aoStrCatPrintf(out, ", ");
        AstType *pt = NULL;
        if (params && i < params->size) {
            Ast *p = params->entries[i];
            if (p->kind == AST_DEFAULT_PARAM) pt = p->declvar->type;
            else if (p->kind != AST_VAR_ARGS) pt = p->type;
        }
        AoStr *s;
        if (pt) {
            s = bapCastToIn(b, pt, a, BAP_CTX_VALUE);
        } else if (bapIsFloat(a->type) && a->type->size == 4) {
            /* C passes a float through `...` as a double */
            s = bapCast(b, &(AstType){ .kind = AST_TYPE_FLOAT, .size = 8 },
                        bapExpr(b, a), b->lvl);
        } else {
            s = bapExprIn(b, a, BAP_CTX_VALUE);
        }
        aoStrCatAoStr(out, bapAt(s, b->lvl, LV_BINARY));
    }
    return out;
}

/* Can `ast` be printed twice without changing what the program does? */
static int bapPure(Ast *ast) {
    if (!ast) return 0;
    switch (ast->kind) {
        case AST_LVAR: case AST_GVAR: case AST_LITERAL:
            return 1;
        case AST_CLASS_REF:
            return bapPure(ast->cls);
        case AST_CAST:
            return bapPure(ast->operand);
        case AST_UNOP:
            return (ast->unop == AST_UN_OP_DEREF ||
                    ast->unop == AST_UN_OP_ADDR_OF ||
                    ast->unop == AST_UN_OP_MINUS) && bapPure(ast->operand);
        case AST_BINOP:
            return !bapIsAssign(ast->binop) && bapPure(ast->left) &&
                   bapPure(ast->right);
        default:
            return 0;
    }
}

/* A lowered bitfield write, printed as it was written */
static AoStr *bapBitfieldUpdate(Bap *b, AstBitfieldUpdate *u) {
    AoStr *lhs = bapOperand(b, u->unit, LV_UNARY);
    AoStr *out;
    int is_one = u->rhs && u->rhs->kind == AST_LITERAL && u->rhs->i64 == 1;
    if (!u->is_assign && is_one && (u->op == AST_BIN_OP_ADD ||
                                    u->op == AST_BIN_OP_SUB)) {
        const char *pp = u->op == AST_BIN_OP_ADD ? "++" : "--";
        out = u->yield_old ? aoStrPrintf("%s%s", lhs->data, pp)
                           : aoStrPrintf("%s%s", pp, lhs->data);
        b->lvl = u->yield_old ? LV_POSTFIX : LV_UNARY;
        return out;
    }
    AoStr *rhs = bapOperand(b, u->rhs, LV_BINARY);
    if (u->is_assign) {
        out = aoStrPrintf("%s = %s", lhs->data, rhs->data);
    } else {
        out = aoStrPrintf("%s %s= %s", lhs->data,
                          astBinOpKindToString(u->op), rhs->data);
    }
    b->lvl = LV_BINARY;
    return out;
}

static AoStr *bapBinop(Bap *b, Ast *ast, int ctx) {
    AstBinOp op = ast->binop;
    const char *ops = astBinOpKindToString(op);
    Ast *l = ast->left, *r = ast->right;
    AstType *lt = l->type, *rt = r->type;

    if (bapIsAssign(op) && op != AST_BIN_OP_ASSIGN && lt && lt->is_bool) {
        /* C: `b op= r` is `b = (_Bool)(b op r)` */
        if (!bapPure(l)) {
            bapFail(b, b->line, "compound assignment to a bool whose "
                    "place has side effects");
        }
        AoStr *ls = bapOperand(b, l, LV_UNARY);
        AoStr *rs = bapOperand(b, r, LV_UNARY);
        const char *full = ops;
        size_t n = strlen(full);
        AoStr *calc = aoStrPrintf("%s %.*s %s", ls->data, (int)(n - 1), full,
                                  rs->data);
        b->lvl = LV_BINARY;
        AoStr *v = bapToBool(b, aoStrPrintf("(%s)", calc->data));
        b->lvl = LV_BINARY;
        return aoStrPrintf("%s = %s", ls->data, v->data);
    }

    if (bapIsAssign(op)) {
        AoStr *ls = bapOperand(b, l, LV_UNARY);
        AoStr *rs;
        if (op == AST_BIN_OP_ASSIGN) {
            int rctx = ctx == BAP_CTX_STMT && bapIsInt(lt) && !lt->is_bool
                     ? BAP_STORE(lt->size) : BAP_CTX_VALUE;
            rs = bapCastToIn(b, lt, r, rctx);
        } else if (op == AST_BIN_OP_SHL_ASSIGN || op == AST_BIN_OP_SHR_ASSIGN) {
            rs = bapExpr(b, r);
        } else if (bapIsInt(lt) && bapIsInt(rt)) {
            rs = bapCastTo(b, bapCommon(lt, rt), r);
        } else {
            rs = bapExpr(b, r);
        }
        rs = bapAt(rs, b->lvl, LV_BINARY);
        b->lvl = LV_BINARY;
        return aoStrPrintf("%s %s %s", ls->data, ops, rs->data);
    }

    if (op == AST_BIN_OP_LOG_AND || op == AST_BIN_OP_LOG_OR) {
        AoStr *ls = bapOperandIn(b, l, LV_UNARY, BAP_CTX_VALUE);
        AoStr *rs = bapOperandIn(b, r, LV_UNARY, BAP_CTX_VALUE);
        b->lvl = LV_BINARY;
        return aoStrPrintf("%s %s %s", ls->data, ops, rs->data);
    }

    AoStr *ls, *rs;
    AstType *ct = NULL;
    /* The low n bytes of + - * & | ^ and of a left shift need only the
     * low n bytes of what they work on: a store passes through */
    int n = bapStoreSize(ctx);
    int through = n && bapIsInt(ast->type) && ast->type->size >= n &&
        (op == AST_BIN_OP_ADD || op == AST_BIN_OP_SUB || op == AST_BIN_OP_MUL ||
         op == AST_BIN_OP_BIT_AND || op == AST_BIN_OP_BIT_OR ||
         op == AST_BIN_OP_BIT_XOR || op == AST_BIN_OP_SHL);
    if ((bapIsArith(op) || bapIsCmp(op)) && bapIsInt(lt) && bapIsInt(rt)) {
        ct = bapCommon(lt, rt);
        int octx = through ? ctx
                 : (op == AST_BIN_OP_EQ || op == AST_BIN_OP_NE) ? BAP_CTX_VALUE
                 : BAP_CTX_NONE;
        ls = bapCastToIn(b, ct, l, octx); ls = bapAt(ls, b->lvl, LV_UNARY);
        rs = bapCastToIn(b, ct, r, octx); rs = bapAt(rs, b->lvl, LV_UNARY);
    } else if (through && op == AST_BIN_OP_SHL) {
        ls = bapOperandIn(b, l, LV_UNARY, ctx);
        rs = bapOperandIn(b, r, LV_UNARY, BAP_CTX_VALUE);
    } else {
        ls = bapOperand(b, l, LV_UNARY);
        rs = bapOperand(b, r, LV_UNARY);
    }
    AoStr *s = aoStrPrintf("%s %s %s", ls->data, ops, rs->data);
    b->lvl = LV_BINARY;
    if (bapIsCmp(op)) return s;
    if (ast->type && ast->type->kind == AST_TYPE_POINTER) return s;
    if (!ct && (op == AST_BIN_OP_SHL || op == AST_BIN_OP_SHR)) ct = ast->type;
    return bapNarrowBinop(b, ast, ct, s, ctx);
}

/* `op x`, kept from fusing with a sign or & that x starts with */
static AoStr *bapPrefix(Bap *b, const char *op, AoStr *x) {
    b->lvl = LV_UNARY;
    char c = x->data[0];
    if ((c == '-' || c == '+' || c == '&') && op[strlen(op) - 1] == c) {
        return aoStrPrintf("%s(%s)", op, x->data);
    }
    return aoStrPrintf("%s%s", op, x->data);
}

static AoStr *bapUnop(Bap *b, Ast *ast, int ctx) {
    Ast *o = ast->operand;
    int incdec = ast->unop == AST_UN_OP_PRE_INC || ast->unop == AST_UN_OP_PRE_DEC ||
                 ast->unop == AST_UN_OP_POST_INC || ast->unop == AST_UN_OP_POST_DEC;
    if (incdec && o->type && o->type->is_bool) {
        /* C `_Bool`: ++ makes it 1, -- flips it */
        if (!bapPure(o)) {
            bapFail(b, b->line, "++/-- on a bool whose place has side effects");
        }
        AoStr *x = bapOperand(b, o, LV_UNARY);
        int inc = ast->unop == AST_UN_OP_PRE_INC || ast->unop == AST_UN_OP_POST_INC;
        AoStr *set = inc ? aoStrPrintf("%s = 1", x->data)
                         : aoStrPrintf("%s = !%s", x->data, x->data);
        if (ast->unop == AST_UN_OP_PRE_INC || ast->unop == AST_UN_OP_PRE_DEC) {
            b->lvl = LV_POSTFIX;
            return aoStrPrintf("(%s)", set->data);
        }
        b->lvl = LV_POSTFIX;
        return aoStrPrintf("({Bool _bap_old = %s; %s; _bap_old;})",
                           x->data, set->data);
    }
    switch (ast->unop) {
        case AST_UN_OP_POST_INC:
        case AST_UN_OP_POST_DEC: {
            AoStr *x = bapOperand(b, o, LV_POSTFIX);
            b->lvl = LV_POSTFIX;
            return aoStrPrintf("%s%s", x->data,
                    ast->unop == AST_UN_OP_POST_INC ? "++" : "--");
        }
        case AST_UN_OP_PRE_INC:
        case AST_UN_OP_PRE_DEC: {
            AoStr *x = bapOperand(b, o, LV_UNARY);
            AoStr *s = bapPrefix(b, ast->unop == AST_UN_OP_PRE_INC ? "++" : "--", x);
            return bapNarrow(b, o->type, s);
        }
        case AST_UN_OP_PLUS:
            return bapExpr(b, o);
        case AST_UN_OP_MINUS:
        case AST_UN_OP_BIT_NOT: {
            AoStr *x = bapCastTo(b, ast->type, o);
            x = bapAt(x, b->lvl, LV_UNARY);
            AoStr *s = bapPrefix(b, ast->unop == AST_UN_OP_MINUS ? "-" : "~", x);
            int n = bapStoreSize(ctx);
            if (n && bapIsInt(ast->type) && ast->type->size >= n) return s;
            s64 cv, raw;
            if (bapConstVal(o, &cv)) {
                if (bapNeedsConvert(ast->type, o->type)) cv = bapWrap(cv, ast->type);
                raw = ast->unop == AST_UN_OP_MINUS ? -cv : ~cv;
                if (cv != INT64_MIN && bapConstFits(raw, ast->type)) return s;
            }
            return bapNarrow(b, ast->type, s);
        }
        case AST_UN_OP_LOG_NOT:
            return bapPrefix(b, "!", bapOperandIn(b, o, LV_UNARY, BAP_CTX_VALUE));
        case AST_UN_OP_ADDR_OF:
            if (bapIsFunctionValue(o)) return bapExpr(b, o);
            return bapPrefix(b, "&", bapOperand(b, o, LV_UNARY));
        case AST_UN_OP_DEREF:
            /* p[i] is *(p + i) */
            if (o->kind == AST_BINOP && o->binop == AST_BIN_OP_ADD &&
                o->left->type && (o->left->type->kind == AST_TYPE_POINTER ||
                                  o->left->type->kind == AST_TYPE_ARRAY) &&
                bapIsInt(o->right->type)) {
                AoStr *base = bapOperand(b, o->left, LV_POSTFIX);
                AoStr *idx = bapOperandIn(b, o->right, LV_BINARY, BAP_CTX_VALUE);
                b->lvl = LV_POSTFIX;
                return aoStrPrintf("%s[%s]", base->data, idx->data);
            }
            return bapPrefix(b, "*", bapOperand(b, o, LV_UNARY));
        default:
            return bapPrefix(b, astUnOpKindToString(ast->unop),
                             bapOperand(b, o, LV_UNARY));
    }
}

/* The name of the k-th field (flattened order) of a class */
static char *bapFieldNameAt(AstType *cls, int k) {
    MapIter it;
    mapIterInit(cls->fields, &it);
    int i = 0;
    while (mapIterNext(&it)) {
        if (i++ == k) return strndup(it.node->key, it.node->key_len);
    }
    return NULL;
}

static AoStr *bapInit(Bap *b, Ast *init, AstType *t) {
    if (init->kind == AST_ARRAY_INIT) {
        AstType *it_t = init->type ? init->type : t;
        int is_class = it_t && it_t->kind == AST_TYPE_CLASS && it_t->fields;
        AoStr *out = aoStrPrintf("{");
        int k = 0, n = 0;
        listForEach(init->arrayinit) {
            Ast *e = it->value;
            AstType *et = NULL;
            if (it_t && it_t->kind == AST_TYPE_ARRAY) et = it_t->ptr;
            else if (is_class) et = astClassFieldAt(it_t, k);
            AoStr *s = NULL;
            if (is_class) {
                /* By name: the C front end has already put each value in
                 * its field's slot, and a gap (a union sibling, a field
                 * no one named) must stay unwritten */
                Ast *v = e;
                if (et && et->bit_width > 0) {
                    /* hcc packed the bitfields into units; the values
                     * as written are kept */
                    v = init->bf_init && (u64)k < init->bf_init->size
                      ? init->bf_init->entries[k] : NULL;
                }
                if (v && !(v->flags & AST_FLAG_INIT_GAP)) {
                    AoStr *val = et ? bapInit(b, v, et) : bapExpr(b, v);
                    val = bapAt(val, b->lvl, LV_BINARY);
                    s = aoStrPrintf(".%s = %s", bapIdField(b, it_t, bapFieldNameAt(it_t, k)), val->data);
                }
            } else {
                s = et ? bapInit(b, e, et) : bapExpr(b, e);
                s = bapAt(s, b->lvl, LV_BINARY);
            }
            if (s) {
                if (n++) aoStrCatPrintf(out, ", ");
                aoStrCatAoStr(out, s);
            }
            k++;
        }
        if (n == 0) aoStrCatPrintf(out, "0");
        aoStrCatPrintf(out, "}");
        b->lvl = LV_POSTFIX;
        return out;
    }
    if (t && (bapIsInt(t) || bapIsFloat(t))) {
        int ctx = b->init_store && bapIsInt(t) && !t->is_bool
                ? BAP_STORE(t->size) : BAP_CTX_VALUE;
        return bapCastToIn(b, t, init, ctx);
    }
    return bapExpr(b, init);
}

static AoStr *bapExpr(Bap *b, Ast *ast) {
    int ctx = b->want;
    b->want = BAP_CTX_NONE;
    b->lvl = LV_POSTFIX;
    if (!ast) return aoStrNew();
    if (ast->bf_update) return bapBitfieldUpdate(b, ast->bf_update);
    if (ast->bitfield) {
        /* a lowered bitfield read: the field, by name */
        return bapExpr(b, ast->bitfield->unit);
    }
    switch (ast->kind) {
        case AST_LITERAL:
            return bapLiteral(b, ast, ctx);
        case AST_STRING:
            /* sval keeps the literal as written, escapes and all */
            return aoStrPrintf("\"%s\"", ast->sval->data);
        case AST_LVAR:
            return aoStrPrintf("%s", bapId(ast->lname->data));
        case AST_GVAR: {
            /* a compound literal at file scope, printed where it was */
            Ast *lit = b->literals ? mapGet(b->literals, ast->gname->data) : NULL;
            if (lit) {
                AstType *t = lit->declvar->type;
                bapDefine(b, t);
                AoStr *init = bapInit(b, lit->declinit, t);
                b->lvl = LV_POSTFIX;
                return aoStrPrintf("(%s)%s", bapTypeStr(b, t)->data, init->data);
            }
            return aoStrPrintf("%s", bapIdGlobal(ast->gname->data));
        }
        case AST_FUNC:
        case AST_FUN_PROTO:
        case AST_EXTERN_FUNC:
            /* In HolyC a bare function name calls it */
            b->lvl = LV_UNARY;
            return aoStrPrintf("&%s", bapIdGlobal(ast->fname->data));
        case AST_FUNPTR:
            return aoStrPrintf("%s", bapIdGlobal(ast->fname->data));
        case AST_FUNCALL:
        case AST_ASM_FUNCALL: {
            Vec *params = NULL;
            Ast *fn = mapGetLen(b->cc->global_env, ast->fname->data,
                                ast->fname->len);
            if (fn && fn->params) params = fn->params;
            else if (fn && fn->type && fn->type->kind == AST_TYPE_FUNC) {
                params = fn->type->params;
            }
            AoStr *args = bapArgs(b, ast->args, params);
            b->lvl = LV_POSTFIX;
            return aoStrPrintf("%s(%s)", bapIdGlobal(ast->fname->data), args->data);
        }
        case AST_FUNPTR_CALL: {
            AoStr *callee = ast->ref ? bapOperand(b, ast->ref, LV_POSTFIX)
                                     : aoStrPrintf("%s", bapIdGlobal(ast->fname->data));
            AstType *ft = ast->ref ? ast->ref->type : NULL;
            if (ft && ft->kind == AST_TYPE_POINTER) ft = ft->ptr;
            Vec *params = ft && ft->kind == AST_TYPE_FUNC ? ft->params : NULL;
            AoStr *args = bapArgs(b, ast->args, params);
            b->lvl = LV_POSTFIX;
            return aoStrPrintf("%s(%s)", callee->data, args->data);
        }
        case AST_CLASS_REF: {
            Ast *cls = ast->cls;
            AoStr *s;
            if (cls->kind == AST_UNOP && cls->unop == AST_UN_OP_DEREF &&
                cls->deref_symbol == TK_ARROW) {
                AoStr *p = bapOperand(b, cls->operand, LV_POSTFIX);
                s = aoStrPrintf("%s->%s", p->data, bapIdField(b, cls->type, ast->field));
            } else {
                AoStr *o = bapOperand(b, cls, LV_POSTFIX);
                s = aoStrPrintf("%s.%s", o->data, bapIdField(b, cls->type, ast->field));
            }
            b->lvl = LV_POSTFIX;
            return s;
        }
        case AST_BINOP:
            return bapBinop(b, ast, ctx);
        case AST_UNOP:
            return bapUnop(b, ast, ctx);
        case AST_CAST:
            if (ast->type && ast->type->kind == AST_TYPE_VOID) {
                return bapExpr(b, ast->operand);
            }
            if (ast->type && ast->type->is_bool && ast->operand->type &&
                !ast->operand->type->is_bool) {
                return bapToBool(b, bapExpr(b, ast->operand));
            }
            {
                Ast *op = ast->operand;
                AstType *t = ast->type;
                if (bapIsInt(t) && !t->is_bool && op->type && bapIsInt(op->type)) {
                    int n = bapStoreSize(ctx);
                    BapRange r;
                    if (n && t->size >= n) return bapExprIn(b, op, ctx);
                    s64 cv;
                    if (bapConstVal(op, &cv) && bapConstFits(cv, t)) {
                        return bapExpr(b, op);
                    }
                    if (ctx == BAP_CTX_VALUE && bapRangeOf(op, &r) &&
                        bapRangeIn(r, t)) {
                        return bapExprIn(b, op, BAP_CTX_VALUE);
                    }
                }
            }
            {
                AoStr *x = bapExpr(b, ast->operand);
                Ast *op = ast->operand;
                /* C typed the operator wide to wrap it, `(unsigned)-x`;
                 * HolyC types `-x` as x's U32, and a U32 to U32 cast
                 * does nothing. Going through the wide type narrows */
                if (bapIsInt(ast->type) && ast->type->size < 8 &&
                    op->type && bapIsInt(op->type) && op->type->size == 8 &&
                    (op->kind == AST_UNOP || op->kind == AST_BINOP)) {
                    x = bapCast(b, op->type, x, b->lvl);
                }
                return bapCast(b, ast->type, x, b->lvl);
            }
        case AST_TERNARY: {
            AstType *t = ast->type;
            int arith = bapIsInt(t) || bapIsFloat(t);
            AoStr *c = bapOperandIn(b, ast->cond, LV_UNARY, BAP_CTX_VALUE);
            AoStr *th = arith ? bapCastTo(b, t, ast->then) : bapExpr(b, ast->then);
            th = bapAt(th, b->lvl, LV_UNARY);
            AoStr *el = arith ? bapCastTo(b, t, ast->els) : bapExpr(b, ast->els);
            el = bapAt(el, b->lvl, LV_UNARY);
            b->lvl = LV_BINARY;
            return aoStrPrintf("%s ? %s : %s", c->data, th->data, el->data);
        }
        case AST_SEQ: {
            if (bapIsStmtExpr(ast)) {
                /* The last statement is the value: print it even when
                 * it does nothing else */
                int saved = b->indent;
                AoStr *out = aoStrPrintf("({\n");
                listForEach(ast->stms) {
                    Ast *st = it->value;
                    if (it->next == ast->stms && !bapIsStmtKind(st->kind) &&
                        ast->type && ast->type->kind != AST_TYPE_VOID) {
                        aoStrCatRepeat(out, " ", saved + 4);
                        aoStrCatPrintf(out, "%s;\n", bapExpr(b, st)->data);
                    } else {
                        bapStmt(b, out, st, saved + 4);
                    }
                }
                b->indent = saved;
                aoStrCatRepeat(out, " ", saved + 2);
                aoStrCatPrintf(out, "})");
                b->lvl = LV_POSTFIX;
                return out;
            }
            /* HolyC has the comma operator only inside parentheses */
            AoStr *out = aoStrPrintf("(");
            int i = 0;
            listForEach(ast->stms) {
                if (i++) aoStrCatPrintf(out, ", ");
                aoStrCatAoStr(out, bapOperand(b, it->value, LV_BINARY));
            }
            aoStrCatPrintf(out, ")");
            b->lvl = LV_POSTFIX;
            return out;
        }
        case AST_COMPOUND_LIT: {
            AstType *t = ast->declvar ? ast->declvar->type : ast->type;
            bapDefine(b, t);
            AoStr *init = bapInit(b, ast->declinit, t);
            b->lvl = LV_POSTFIX;
            return aoStrPrintf("(%s)%s", bapTypeStr(b, t)->data, init->data);
        }
        case AST_SIZEOF:
            return aoStrPrintf("sizeof(%s)", bapTypeStr(b, ast->type)->data);
        case AST_ARRAY_INIT:
            return bapInit(b, ast, ast->type);
        case AST_DEFAULT_PARAM:
            return aoStrDup(ast->declvar->lname);
        default:
            bapFail(b, ast->line, "cannot convert a %s expression",
                    astKindToString(ast->kind));
    }
}

/* ---------------- statements ---------------- */

static void bapIndent(AoStr *out, int indent) {
    if (indent > 0) aoStrCatRepeat(out, " ", indent);
}

static AoStr *bapDeclStmt(Bap *b, Ast *ast) {
    Ast *v = ast->declvar;
    const char *name = v->kind == AST_LVAR ? v->lname->data
                     : v->kind == AST_GVAR ? v->gname->data
                     : v->fname ? v->fname->data : "";
    name = v->kind == AST_LVAR ? bapId(name) : bapIdGlobal(name);
    bapDefine(b, v->type);
    AoStr *d = bapDecl(b, v->type, name);
    if (v->kind == AST_GVAR && v->is_static) {
        d = aoStrPrintf("static %s", d->data);
    }
    Ast *init = ast->declinit;
    if (!init && v->kind == AST_GVAR && b->late_init) {
        init = mapGet(b->late_init, v->gname->data);
    }
    if (init) {
        b->init_store = v->kind == AST_LVAR;
        AoStr *is = bapInit(b, init, v->type);
        b->init_store = 0;
        return aoStrPrintf("%s = %s", d->data, is->data);
    }
    return d;
}

/* A body is always a block: indent is that of its statements */
static void bapBody(Bap *b, AoStr *out, Ast *body, int indent) {
    if (body && body->kind == AST_COMPOUND_STMT) {
        bapStmt(b, out, body, indent);
        return;
    }
    bapIndent(out, indent - 2);
    aoStrCatPrintf(out, "{\n");
    if (body) bapStmt(b, out, body, indent);
    bapIndent(out, indent - 2);
    aoStrCatPrintf(out, "}\n");
}

/* A statement of a case. HolyC ends a case at a `{...}` block where C
 * runs on, so a block here is never printed bare: without declarations
 * its statements go inline, with them it goes under an `if (1)` */
static void bapCaseStmt(Bap *b, AoStr *out, Ast *ast, int indent) {
    if (!ast || ast->kind != AST_COMPOUND_STMT) {
        bapStmt(b, out, ast, indent);
        return;
    }
    int has_decl = 0;
    listForEach(ast->stms) {
        Ast *st = it->value;
        if (st && st->kind == AST_DECL) has_decl = 1;
    }
    if (has_decl) {
        bapIndent(out, indent);
        aoStrCatPrintf(out, "if (1)\n");
        bapStmt(b, out, ast, indent + 2);
        return;
    }
    listForEach(ast->stms) {
        bapCaseStmt(b, out, it->value, indent);
    }
}

static void bapStmt(Bap *b, AoStr *out, Ast *ast, int indent) {
    if (!ast) return;
    if (ast->line > 0) b->line = ast->line;
    b->indent = indent;
    switch (ast->kind) {
        case AST_COMPOUND_STMT:
            bapIndent(out, indent - 2);
            aoStrCatPrintf(out, "{\n");
            listForEach(ast->stms) {
                bapStmt(b, out, it->value, indent);
            }
            bapIndent(out, indent - 2);
            aoStrCatPrintf(out, "}\n");
            return;
        case AST_DECL:
            bapIndent(out, indent);
            aoStrCatPrintf(out, "%s;\n", bapDeclStmt(b, ast)->data);
            return;
        case AST_IF:
            bapIndent(out, indent);
            aoStrCatPrintf(out, "if (%s)\n", bapExprIn(b, ast->cond, BAP_CTX_VALUE)->data);
            bapBody(b, out, ast->then, indent + 2);
            if (ast->els) {
                bapIndent(out, indent);
                aoStrCatPrintf(out, "else\n");
                bapBody(b, out, ast->els, indent + 2);
            }
            return;
        case AST_WHILE:
            bapIndent(out, indent);
            aoStrCatPrintf(out, "while (%s)\n",
                           bapExprIn(b, ast->whilecond, BAP_CTX_VALUE)->data);
            bapBody(b, out, ast->whilebody, indent + 2);
            return;
        case AST_DO_WHILE:
            bapIndent(out, indent);
            aoStrCatPrintf(out, "do\n");
            bapBody(b, out, ast->whilebody, indent + 2);
            bapIndent(out, indent);
            aoStrCatPrintf(out, "while (%s);\n",
                           bapExprIn(b, ast->whilecond, BAP_CTX_VALUE)->data);
            return;
        case AST_FOR: {
            AoStr *init = aoStrNew();
            if (ast->forinit && ast->forinit->kind == AST_COMPOUND_STMT) {
                /* `for (int i = 0, j = 1; ...)`: declared in a block */
                bapIndent(out, indent);
                aoStrCatPrintf(out, "{\n");
                listForEach(ast->forinit->stms) {
                    bapStmt(b, out, it->value, indent + 2);
                }
                Ast copy = *ast;
                copy.forinit = NULL;
                bapStmt(b, out, &copy, indent + 2);
                bapIndent(out, indent);
                aoStrCatPrintf(out, "}\n");
                return;
            }
            if (ast->forinit) {
                init = ast->forinit->kind == AST_DECL
                     ? bapDeclStmt(b, ast->forinit)
                     : bapExprIn(b, ast->forinit, BAP_CTX_STMT);
            }
            bapIndent(out, indent);
            aoStrCatPrintf(out, "for (%s; %s; %s)\n", init->data,
                    ast->forcond ? bapExprIn(b, ast->forcond, BAP_CTX_VALUE)->data : "",
                    ast->forstep ? bapExprIn(b, ast->forstep, BAP_CTX_STMT)->data : "");
            bapBody(b, out, ast->forbody, indent + 2);
            return;
        }
        case AST_RETURN:
            bapIndent(out, indent);
            if (ast->retval) {
                aoStrCatPrintf(out, "return %s;\n",
                               bapCastToIn(b, ast->type, ast->retval, BAP_CTX_VALUE)->data);
            } else {
                aoStrCatPrintf(out, "return;\n");
            }
            return;
        case AST_BREAK:
            bapIndent(out, indent);
            aoStrCatPrintf(out, "break;\n");
            return;
        case AST_CONTINUE:
            bapIndent(out, indent);
            aoStrCatPrintf(out, "continue;\n");
            return;
        case AST_GOTO:
        case AST_JUMP: {
            AoStr *l = ast->kind == AST_GOTO ? ast->slabel : ast->jump_label;
            char *label = l->data;
            if (*label == '.') label++;
            bapIndent(out, indent);
            aoStrCatPrintf(out, "goto %s;\n", label);
            return;
        }
        case AST_LABEL: {
            char *label = ast->slabel->data;
            if (*label == '.') label++;
            aoStrCatPrintf(out, "%s:\n", label);
            return;
        }
        case AST_SWITCH: {
            bapIndent(out, indent);
            aoStrCatPrintf(out, "switch (%s)\n",
                           bapExprIn(b, ast->switch_cond, BAP_CTX_VALUE)->data);
            bapIndent(out, indent);
            aoStrCatPrintf(out, "{\n");
            /* default sits where the source put it */
            s64 ncases = (s64)ast->cases->size;
            s64 dpos = -1;
            if (ast->case_default) {
                dpos = ast->case_default->case_begin;
                if (dpos < 0 || dpos > ncases) dpos = ncases;
            }
            for (s64 i = 0; i <= ncases; ++i) {
                if (i == dpos) bapStmt(b, out, ast->case_default, indent + 2);
                if (i < ncases) {
                    bapStmt(b, out, ast->cases->entries[i], indent + 2);
                }
            }
            bapIndent(out, indent);
            aoStrCatPrintf(out, "}\n");
            return;
        }
        case AST_CASE:
        case AST_DEFAULT:
            bapIndent(out, indent - 2);
            if (ast->kind == AST_DEFAULT) {
                aoStrCatPrintf(out, "default:\n");
            } else if (ast->case_begin == ast->case_end) {
                aoStrCatPrintf(out, "case %lld:\n", (long long)ast->case_begin);
            } else {
                aoStrCatPrintf(out, "case %lld ... %lld:\n",
                               (long long)ast->case_begin,
                               (long long)ast->case_end);
            }
            u64 before = out->len;
            if (ast->case_asts) {
                listForEach(ast->case_asts) {
                    bapCaseStmt(b, out, it->value, indent);
                }
            }
            /* `default: ;` at the end of a switch: a label needs a
             * statement after it */
            if (out->len == before) {
                bapIndent(out, indent);
                aoStrCatPrintf(out, ";\n");
            }
            return;
        case AST_STRING:
        case AST_LITERAL:
        case AST_LVAR:
        case AST_GVAR:
            /* No effect in C; in HolyC a bare string prints and a bare
             * constant is an error */
            return;
        case AST_CAST:
            if (ast->operand && (ast->operand->kind == AST_LITERAL ||
                                 ast->operand->kind == AST_LVAR ||
                                 ast->operand->kind == AST_GVAR)) {
                return; /* `(void)x` */
            }
            /* FALLTHROUGH */
        default: {
            if (ast->kind == AST_SEQ && !ast->bf_update) {
                /* `a++, b++;` is two statements, and so is `again: n++;`.
                 * A statement expression declaring something keeps its
                 * own scope */
                int has_decl = 0;
                listForEach(ast->stms) {
                    Ast *st = it->value;
                    if (st && st->kind == AST_DECL) has_decl = 1;
                }
                if (!has_decl) {
                    listForEach(ast->stms) {
                        bapStmt(b, out, it->value, indent);
                    }
                    return;
                }
            }
            AoStr *e = bapExprIn(b, ast, BAP_CTX_STMT);
            if (e->len) {
                bapIndent(out, indent);
                /* HolyC prints a statement that starts with a string and
                 * rejects one that starts with a number */
                char c0 = e->data[0];
                if (isdigit((unsigned char)c0) || c0 == '"' || c0 == '\'' ||
                    c0 == '.') {
                    aoStrCatPrintf(out, "(%s);\n", e->data);
                } else {
                    aoStrCatPrintf(out, "%s;\n", e->data);
                }
            }
            return;
        }
    }
}

/* ---------------- the file ---------------- */

/* The directive word of a logged line: "include", "define", "undef" */
static char *bapDirective(AoStr *line, int *len) {
    char *p = line->data;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '#') p++;
    while (*p == ' ' || *p == '\t') p++;
    char *w = p;
    while (isalpha((unsigned char)*p)) p++;
    *len = (int)(p - w);
    return w;
}

static int bapIsInclude(AoStr *line) {
    int len;
    char *w = bapDirective(line, &len);
    return len == 7 && !strncmp(w, "include", 7);
}

/* The name a `#define` line defines, or NULL */
static char *bapDefinedName(AoStr *line) {
    int len;
    char *w = bapDirective(line, &len);
    if (len != 6 || strncmp(w, "define", 6)) return NULL;
    char *p = w + len;
    while (*p == ' ' || *p == '\t') p++;
    char *n = p;
    while (isalnum((unsigned char)*p) || *p == '_') p++;
    return p > n ? strndup(n, p - n) : NULL;
}

/* The name an `#undef` line undefines, or NULL */
static char *bapUndefinedName(AoStr *line) {
    int len;
    char *w = bapDirective(line, &len);
    if (len != 5 || strncmp(w, "undef", 5)) return NULL;
    char *p = w + len;
    while (*p == ' ' || *p == '\t') p++;
    char *n = p;
    while (isalnum((unsigned char)*p) || *p == '_') p++;
    return p > n ? strndup(n, p - n) : NULL;
}

/* A header's macro the C file #undefs after its last #include, as
 * zlib's gzread.c does `gzgetc` to define the function: the HolyC
 * names it too, so it is undefined there as well. (The C file's code
 * was expanded before; HolyC only sees the names.) */
static void bapLateUndefs(AoStr *out, Vec *log, s64 last) {
    Set *done = setNew(8, &set_cstring_type);
    for (u64 i = (u64)(last + 1); i < log->size; ++i) {
        char *name = bapUndefinedName(log->entries[i]);
        if (!name || bapIsReserved(name) || setHas(done, name)) continue;
        setAdd(done, name);
        aoStrCatPrintf(out, "#undef %s\n", name);
    }
}

static u32 bapFileId(Cctrl *cc, const char *infile);

/* The file id an #include in the log opened, 0 if none */
static u32 bapLogFileId(Cctrl *cc, u64 i) {
    Lexer *l = cc->lexer_;
    if (!l || !l->pp_log_paths || i >= l->pp_log_paths->size) return 0;
    AoStr *path = l->pp_log_paths->entries[i];
    return path->len ? bapFileId(cc, path->data) : 0;
}

static int bapLogAbsorbed(Cctrl *cc, u64 i) {
    if (!bap_absorbed) return 0;
    u32 id = bapLogFileId(cc, i);
    return id && setHas(bap_absorbed, (void *)(u64)id);
}

/* A "header" #included after the C file has defined something is part
 * of that file's code: zlib's crc32.c includes its tables after the
 * typedef they are written in, inflate.c its fixed tables inside a
 * function. Such a header cannot stay C at the top of the HolyC, where
 * that typedef does not exist (Baptize prints the types it stands for),
 * so what it defines is converted with the file's own code and its
 * #include goes. Only a header that #includes nothing itself: what that
 * would bring in is not in the log. */
static void bapAbsorb(Cctrl *cc, u32 main_id) {
    bap_absorbed = NULL;
    Lexer *l = cc->lexer_;
    if (!l || !l->pp_log || !l->pp_log_lines || !l->pp_log_paths) return;
    s64 first = -1; /* the line of the file's first definition */
    listForEach(cc->ast_list) {
        Ast *a = it->value;
        if (a->file_id != main_id) continue;
        if (a->kind != AST_FUNC && a->kind != AST_DECL) continue;
        if (first < 0 || a->line < first) first = a->line;
    }
    if (first < 0) return;
    for (u64 i = 0; i < l->pp_log->size && i < l->pp_log_lines->size; ++i) {
        AoStr *text = l->pp_log->entries[i];
        if (!bapIsInclude(text) || !strchr(text->data, '"')) continue;
        if ((s64)(long)l->pp_log_lines->entries[i] <= first) continue;
        u32 id = bapLogFileId(cc, i);
        if (!id || id == main_id) continue;
        AoStr *path = l->pp_log_paths->entries[i];
        s64 len = 0;
        char *src = lexReadfile(path->data, &len);
        if (!src) continue;
        /* a line `#include ...` (`# include` too) */
        int includes = 0;
        for (char *p = src; *p && !includes; ) {
            while (*p == ' ' || *p == '\t') p++;
            if (*p == '#') {
                p++;
                while (*p == ' ' || *p == '\t') p++;
                if (!strncmp(p, "include", 7)) includes = 1;
            }
            while (*p && *p != '\n') p++;
            if (*p) p++;
        }
        free(src);
        if (includes) continue;
        if (!bap_absorbed) bap_absorbed = setNew(8, &set_uint_type);
        setAdd(bap_absorbed, (void *)(u64)id);
    }
}

/* The #include, #define and #undef lines the C file executed, up to
 * its last #include: the defines can steer the headers
 * (`#define X_IMPLEMENTATION`), the code itself is already expanded.
 * A define is C, so when there is one the lines go, verbatim, to a C
 * header beside the output, `<out>.baptize.h`, which the HolyC
 * includes; the C file's own macros are then undefined again */
static AoStr *bapIncludes(Cctrl *cc, const char *outfile) {
    AoStr *out = aoStrNew();
    Vec *log = cc->lexer_ ? cc->lexer_->pp_log : NULL;
    if (!log) return out;
    s64 last = -1;
    int directives = 0;
    for (u64 i = 0; i < log->size; ++i) {
        if (bapIsInclude(log->entries[i]) && !bapLogAbsorbed(cc, i)) last = (s64)i;
    }
    for (s64 i = 0; i <= last; ++i) {
        if (!bapIsInclude(log->entries[i])) directives = 1;
    }
    if (directives && outfile && strcmp(outfile, "-")) {
        size_t n = strlen(outfile);
        if (n > 3 && !strcasecmp(outfile + n - 3, ".HC")) n -= 3;
        char *side = mprintf("%.*s.baptize.h", (int)n, outfile);
        FILE *fp = fopen(side, "w");
        if (fp) {
            fprintf(fp, "/* The C preprocessor lines %s ran, kept as C for "
                        "its HolyC */\n", cc->lexer_->pp_log_file);
            for (s64 i = 0; i <= last; ++i) {
                AoStr *line = log->entries[i];
                if (bapLogAbsorbed(cc, i)) continue;
                fprintf(fp, "%s\n", line->data);
            }
            fclose(fp);
            char *base = strrchr(side, '/');
            aoStrCatPrintf(out, "#include \"%s\"\n", base ? base + 1 : side);
            Set *undone = setNew(8, &set_cstring_type);
            for (s64 i = 0; i <= last; ++i) {
                char *name = bapDefinedName(log->entries[i]);
                if (!name || bapIsReserved(name) || setHas(undone, name)) {
                    continue;
                }
                setAdd(undone, name);
                aoStrCatPrintf(out, "#undef %s\n", name);
            }
            bapLateUndefs(out, log, last);
            return out;
        }
    }
    for (s64 i = 0; i <= last; ++i) {
        AoStr *line = log->entries[i];
        if (bapLogAbsorbed(cc, i)) continue;
        aoStrCatPrintf(out, "%s\n", line->data);
    }
    bapLateUndefs(out, log, last);
    return out;
}

static u32 bapFileId(Cctrl *cc, const char *infile) {
    char want[PATH_MAX];
    if (!realpath(infile, want)) return 0;
    MapIter it;
    mapIterInit(cc->file_map, &it);
    while (mapIterNext(&it)) {
        AoStr *name = it.node->value;
        char have[PATH_MAX];
        if (realpath(name->data, have) && !strcmp(have, want)) {
            return (u32)(u64)it.node->key;
        }
    }
    return 0;
}

static AoStr *bapFunction(Bap *b, Ast *fn, int proto_only, List *statics) {
    AstType *ft = fn->type;
    AoStr *params = bapParams(b, fn->params, fn->has_var_args);
    AoStr *head = aoStrPrintf("%s(%s)", bapIdGlobal(fn->fname->data), params->data);
    AstType *ret = ft ? ft->rettype : NULL;
    bapDefine(b, ret);
    AoStr *decl = bapDecl(b, ret, head->data);
    if (fn->flags & AST_FLAG_STATIC_FN) {
        /* internal linkage, as in the C: another file may reuse the name */
        decl = aoStrPrintf("static %s", decl->data);
    }
    if (fn->params) {
        for (u64 i = 0; i < fn->params->size; ++i) {
            Ast *p = fn->params->entries[i];
            bapDefine(b, p->type);
        }
    }
    if (proto_only) return aoStrPrintf("%s;\n", decl->data);
    AoStr *out = aoStrPrintf("%s\n", decl->data);
    if (statics && !listEmpty(statics)) {
        /* the function's static locals, which hcc hoisted out of it */
        aoStrCatPrintf(out, "{\n");
        listForEach(statics) {
            aoStrCatPrintf(out, "  %s;\n", bapDeclStmt(b, it->value)->data);
        }
        Ast *body = fn->body;
        if (body && body->kind == AST_COMPOUND_STMT) {
            listForEach(body->stms) bapStmt(b, out, it->value, 2);
        } else {
            bapStmt(b, out, body, 2);
        }
        aoStrCatPrintf(out, "}\n");
    } else {
        bapStmt(b, out, fn->body, 2);
    }
    aoStrPutChar(out, '\n');
    return out;
}

/* Whether the C file (or a header it absorbed) defines global `name`,
 * not only declares it `extern` */
static int bapDefinesLater(Cctrl *cc, const char *name) {
    listForEach(cc->ast_list) {
        Ast *a = it->value;
        if (a->kind != AST_DECL || !bapOwnId(a->file_id)) continue;
        if (a->flags & AST_FLAG_EXTERN) continue;
        Ast *v = a->declvar;
        if (v->kind == AST_GVAR && !strcmp(v->gname->data, name)) return 1;
    }
    return 0;
}

AoStr *baptize(Cctrl *cc, const char *infile, const char *outfile) {
    Bap b;
    memset(&b, 0, sizeof(b));
    b.cc = cc;
    b.infile = infile;
    b.file_id = bapFileId(cc, infile);
    bap_main_id = b.file_id;
    bap_type_words = setNew(64, &set_cstring_type);
    {
        Map *maps[3] = {cc->clsdefs, cc->uniondefs, cc->typedefs};
        for (int m = 0; m < 3; ++m) {
            if (!maps[m]) continue;
            MapIter it;
            mapIterInit(maps[m], &it);
            while (mapIterNext(&it)) {
                setAdd(bap_type_words, strndup((char *)it.node->key,
                                               it.node->key_len));
            }
        }
    }
    bapAbsorb(cc, b.file_id);
    bapHeaderNames(cc, b.file_id);
    b.fwd = aoStrNew();
    b.defs = aoStrNew();
    b.type_names = mapNew(32, &map_uint_to_uint_type);
    b.type_home = mapNew(32, &map_uint_to_uint_type);
    b.defined = setNew(32, &set_uint_type);
    b.declared = setNew(32, &set_uint_type);
    b.emitted = setNew(32, &set_uint_type);
    b.names_used = setNew(32, &set_cstring_type);

    AoStr *protos = aoStrNew();
    AoStr *body = aoStrNew();
    Set *seen = setNew(32, &set_cstring_type);
    /* A global whose initialiser is not a constant (`int *p = &x;`) is
     * declared bare; the store runs at startup from cc->initalisers.
     * It is printed back as the declaration's initialiser. */
    Map *late_init = mapNew(16, &map_cstring_opaque_type);
    listForEach(cc->initalisers) {
        Ast *a = it->value;
        if (!bapOwnId(a->file_id)) continue;
        if (a->kind == AST_BINOP && a->binop == AST_BIN_OP_ASSIGN &&
            a->left->kind == AST_GVAR) {
            mapAdd(late_init, a->left->gname->data, a->right);
        } else {
            bapFail(&b, a->line, "cannot convert a %s at file scope",
                    astKindToString(a->kind));
        }
    }
    b.late_init = late_init;
    b.literals = mapNew(16, &map_cstring_opaque_type);
    listForEach(cc->ast_list) {
        Ast *a = it->value;
        if (a->kind == AST_DECL && a->declvar->kind == AST_GVAR &&
            !strncmp(a->declvar->gname->data, "__literal", 9)) {
            mapAdd(b.literals, a->declvar->gname->data, a);
        }
    }

    /* static locals come just before their function */
    List *pending_statics = NULL;

    listForEach(cc->ast_list) {
        Ast *ast = it->value;
        if (!bapOwnId(ast->file_id)) continue;
        if (ast->kind == AST_FUNC) {
            if (setHas(seen, ast->fname->data)) continue;
            setAdd(seen, ast->fname->data);
            aoStrCatAoStr(protos, bapFunction(&b, ast, 1, NULL));
            aoStrCatAoStr(body, bapFunction(&b, ast, 0, pending_statics));
            pending_statics = NULL;
        } else if (ast->kind == AST_DECL) {
            if (ast->flags & AST_FLAG_STATIC_LOCAL) {
                if (!pending_statics) pending_statics = listNew();
                listAppend(pending_statics, ast);
                continue;
            }
            Ast *v = ast->declvar;
            char *name = v->kind == AST_GVAR ? v->gname->data
                       : v->kind == AST_LVAR ? v->lname->data : NULL;
            if (!name || setHas(seen, name)) continue;
            if (mapGet(b.literals, name)) continue;
            if (ast->flags & AST_FLAG_EXTERN) {
                /* Only a declaration: the definition is elsewhere, or
                 * later in this file, which then prints it */
                if (bapDefinesLater(cc, name)) continue;
                setAdd(seen, name);
                aoStrCatPrintf(body, "extern %s;\n\n", bapDeclStmt(&b, ast)->data);
                continue;
            }
            setAdd(seen, name);
            aoStrCatPrintf(body, "%s;\n\n", bapDeclStmt(&b, ast)->data);
        }
    }

    /* Every class and union the file defines, used or not, and those
     * met only through a pointer (`s->f2` needs `S2` whole). An
     * unnamed one is in the typedefs alone: lua's `RanState` */
    Map *tag_maps[3] = {cc->clsdefs, cc->uniondefs, cc->typedefs};
    for (int m = 0; m < 3; ++m) {
        if (!tag_maps[m]) continue;
        MapIter mi;
        mapIterInit(tag_maps[m], &mi);
        while (mapIterNext(&mi)) {
            AstType *t = mi.node->value;
            if (t && bapOwnType(&b, t)) bapDefine(&b, t);
        }
    }

    AoStr *out = aoStrNew();
    aoStrCatPrintf(out, "// Baptized from %s by `hcc -baptize`\n", infile);
    AoStr *inc = bapIncludes(cc, outfile);
    if (inc->len) aoStrCatPrintf(out, "%s\n", inc->data);
    if (b.fwd->len) aoStrCatPrintf(out, "%s\n", b.fwd->data);
    aoStrCatAoStr(out, b.defs);
    if (protos->len) aoStrCatPrintf(out, "%s\n", protos->data);
    aoStrCatAoStr(out, body);
    return out;
}
