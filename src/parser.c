#include <setjmp.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

#include "aostr.h"
#include "asm.h"

static void parseCVariadicCallsToHolyC(Cctrl *cc, Ast *proto, Vec *params);

/* An outer struct/union tag hidden by a block's own definition */
typedef struct TagShadow {
    Map *env;
    char *tag;
    AstType *outer;
    int depth;
} TagShadow;

#include "ast.h"
#include "cctrl.h"
#include "lexer.h"
#include "list.h"
#include "parser.h"
#include "prslib.h"
#include "prsasm.h"
#include "prsutil.h"
#include "util.h"

#define MAX_ALIGN         16

/* PARSER Prototypes */
Ast *parseStatement(Cctrl *cc);
Ast *parseIfStatement(Cctrl *cc);
Ast *parseForStatement(Cctrl *cc);
Ast *parseVariableInitialiser(Cctrl *cc, Ast *var, s64 terminator_flags);
Ast *parseDecl(Cctrl *cc);
Ast *parseDeclOrStatement(Cctrl *cc);
Ast *parseFunctionOrDefTail(Cctrl *cc, AstType *rettype, char *fname,
                            int len, int is_inline, Vec *params,
                            int has_var_args, int name_line, int name_col,
                            u32 name_file);
Ast *parseCompoundStatement(Cctrl *cc);
Ast *parseTryStatement(Cctrl *cc);
Ast *parseThrowStatement(Cctrl *cc);
AstType *parseClassDef(Cctrl *cc, int is_intrinsic);
AstType *parseUnionDef(Cctrl *cc);

/* TempleOS-style `reg <REG>` / `noreg` modifier after a decl type.
 * If the next token is `reg`, consume it plus the following register-
 * name identifier; if `noreg`, consume it. Otherwise leave the token
 * stream alone and report LVAR_AUTO. Shared with parseParams in
 * prslib.c for the parameter-list case. */
void parseRegModifier(Cctrl *cc, int *kind_out, AoStr **reg_out) {
    *kind_out = LVAR_AUTO;
    *reg_out = NULL;
    Lexeme *peek = cctrlTokenPeek(cc);
    if (!peek || peek->tk_type != TK_KEYWORD) return;
    if (peek->i64 == KW_REG) {
        /* `I64 reg i` lets the compiler pick the register, which it
         * does for any local it can: the name after `reg` is a register
         * only when a variable name follows it, `I64 reg R15 i` */
        Lexeme *after = cctrlTokenPeekAhead(cc, 2);
        if (!after || after->tk_type != TK_IDENT) {
            cctrlTokenGet(cc);  /* consume `reg` */
            return;
        }
        cctrlTokenGet(cc);  /* consume `reg` */
        Lexeme *reg_tok = cctrlTokenGet(cc);
        if (!reg_tok || reg_tok->tk_type != TK_IDENT) {
            cctrlRaiseException(cc,
                "`reg` must be followed by a register name, got `%.*s`",
                reg_tok ? reg_tok->len : 0,
                reg_tok ? reg_tok->start : "");
        }
        *kind_out = LVAR_REG;
        *reg_out = aoStrDupRaw(reg_tok->start, reg_tok->len);
    } else if (peek->i64 == KW_NOREG) {
        cctrlTokenGet(cc);  /* consume `noreg` */
        *kind_out = LVAR_NOREG;
    }
}

static AoStr *getRangeLoopIdx(void) {
    static int id = 0;
    return aoStrPrintf("___tmp%d___", ++id);
}

/* Kinda cheating converting it to a string and calling printf */
Ast *parseFloatingCharConst(Cctrl *cc, Lexeme *tok) {
    u64 ch = (unsigned long)tok->i64;
    char str[16];
    Vec *argv = astVecNew();
    int len = 0;
    int real_len = 0;

    while (ch) {
        switch (ch & 0xFF) {
            case '\'': str[len++] = '\\'; str[len++] = '\''; break;
            case '\\': str[len++] = '\\'; str[len++] = '\\'; break;
            case '\"': str[len++] = '\''; str[len++] = '\"'; break;
            case '\b': str[len++] = '\\';  str[len++] = 'b'; break;
            case '\n': str[len++] = '\\';  str[len++] = 'n'; break;
            case '\t': str[len++] = '\\';  str[len++] = 't'; break;
            case '\v': str[len++] = '\\';  str[len++] = 'v'; break;
            case '\f': str[len++] = '\\';  str[len++] = 'f'; break;
            case '\r': str[len++] = '\\';  str[len++] = 'r'; break;

            default: str[len++] = ch & 0xFF; break;
        }
        real_len++;
        ch = ch >> 8;
    }

    Ast *ast = cctrlGetOrSetString(cc,str,len,real_len);
    vecPush(argv, ast);
    cctrlTokenExpect(cc,';');
    return astFunctionCall(ast_void_type,"printf",6,argv);
}

void parseTypeCheckClassFieldInitaliser(Cctrl *cc, AstType *cls_field_type, Ast *init) {
    if (init->kind == AST_STRING && astTypeIsArray(cls_field_type) &&
        cls_field_type->ptr && cls_field_type->ptr->size == 1) {
        /* `char s[16]` from "hello": the bytes are copied in */
        return;
    }
    if (!astTypeCheck(cls_field_type, init, AST_BIN_OP_ASSIGN)) {
        char *cls_field_str = astTypeToColorString(cls_field_type);
        char *init_field = astTypeToColorString(init->type);
        char *var_string = astLValueToString(init,0);
        cctrlWarning(cc,"Incompatible value being assigned to class field expected '%s' got '%s %s'",
                cls_field_str,init_field,var_string);
    }
}

/* Fold a constant aggregate-initialiser element to a literal of the
 * destination element/field type. Global aggregate initialisers are written
 * out as static data, and the data emitters (aarch64DataInternal /
 * jitWriteInit) read each entry's literal value and size it by the entry's
 * own type. Two problems this fixes:
 *   - a bare `7` parses as the default 8-byte integer, so `I32 a[] = {7,8,9}`
 *     would emit `.quad` per element and be read back at the wrong stride;
 *   - an expression element like `-1` or `2+3` is not a literal at all, so
 *     the emitter would read garbage (writing 0 bytes / wrong value).
 * Evaluate the constant expression and rebuild a literal carrying the dest
 * type (masked to width for integers). Non-constant elements are left as-is
 * for their own branches to handle. */
static Ast *parseFoldInitElement(Ast *init, AstType *dst) {
    if (!init || !dst) {
        return init;
    }
    if (init->kind == AST_STRING || init->kind == AST_ARRAY_INIT) {
        return init;
    }
    if (dst->is_bool && init->type && !init->type->is_bool) {
        /* C `_Bool`: nonzero is 1 */
        int ok = 1;
        int nz;
        if (astIsFloatType(init->type)) nz = evalFloatExprOrErr(init, &ok) != 0;
        else nz = evalIntConstExprOrErr(init, &ok) != 0;
        if (!ok) return astCast(init, dst);
        Ast *lit = astI64Type(nz);
        lit->type = astTypeCopy(dst);
        return lit;
    }
    if (astIsIntType(dst)) {
        int ok = 1;
        s64 v = evalIntConstExprOrErr(init, &ok);
        if (!ok) {
            return init;
        }
        switch (dst->size) {
            case 1: v = dst->issigned ? (s64)(s8)v  : (s64)(u8)v;  break;
            case 2: v = dst->issigned ? (s64)(s16)v : (s64)(u16)v; break;
            case 4: v = dst->issigned ? (s64)(s32)v : (s64)(u32)v; break;
            default: break;
        }
        Ast *lit = astI64Type(v);
        lit->type = astTypeCopy(dst);
        return lit;
    }
    /* `(void *)(FE_TNIL << 2 | 1)` in a static aggregate (fe's nil): an
     * integer constant made a pointer is that integer. The data emitters
     * only write literals, symbols and strings; a cast of a number was
     * written as nothing, a zero. */
    if (dst->kind == AST_TYPE_POINTER && init->kind == AST_CAST) {
        Ast *bare = init;
        while (bare->kind == AST_CAST && bare->operand) bare = bare->operand;
        if (bare->type && astIsIntType(bare->type)) {
            int ok = 1;
            s64 v = evalIntConstExprOrErr(bare, &ok);
            if (ok) {
                Ast *lit = astI64Type(v);
                lit->type = astTypeCopy(dst);
                return lit;
            }
        }
    }
    if (dst->kind == AST_TYPE_FLOAT) {
        int ok = 1;
        double d = evalFloatExprOrErr(init, &ok);
        if (!ok) {
            return init;
        }
        Ast *lit = astF64Type(d);
        lit->type = astTypeCopy(dst);
        return lit;
    }
    return init;
}

/* Position of the field called `name` in declaration order, or -1 */
static int parseClassFieldIndex(AstType *cls, char *name, int len) {
    if (!cls || !cls->fields || !cls->fields->indexes) return -1;
    Map *fields = cls->fields;
    int seen = 0;
    for (u64 i = 0; i < fields->indexes->size; ++i) {
        u64 fi = (u64)(uintptr_t)fields->indexes->entries[i];
        MapNode *node = &fields->entries[fi];
        if (!node->value) continue;
        char *key = (char *)node->key;
        if (key && (int)strlen(key) == len && !memcmp(key, name, len)) {
            return seen;
        }
        seen++;
    }
    return -1;
}

static int parseIsAggregate(AstType *t) {
    return t && (t->kind == AST_TYPE_ARRAY ||
                 ((t->kind == AST_TYPE_CLASS || t->kind == AST_TYPE_UNION) &&
                  !t->is_intrinsic));
}

/* What an element nobody initialised holds: zero */
static Ast *parseZeroInit(AstType *t) {
    Ast *zero;
    if (parseIsAggregate(t)) zero = astArrayInit(listNew());
    else if (t && t->kind == AST_TYPE_FLOAT) zero = parseFoldInitElement(astF64Type(0), t);
    else if (t && astIsIntType(t)) zero = parseFoldInitElement(astI64Type(0), t);
    else zero = astI64Type(0);
    zero->flags |= AST_FLAG_INIT_GAP;
    return zero;
}

/* `{ a, b, ... }` for an array or class, including C99 designators:
 * `{ .y = 2, .x = 1 }`, `{ [4] = 1, [0] = 2 }`, and positional values
 * after a designator carrying on from it. Gaps are zero. */
/* Is `e` a whole value of aggregate type `slot`, rather than the first
 * scalar of its elided braces? `N n = { p, 77 }` copies p into the
 * first field; `Line l = { 0 }` starts filling l.a with 0. */
static int parseInitIsWhole(Ast *e, AstType *slot) {
    if (!e || !e->type || !slot) return 0;
    if (slot->kind == AST_TYPE_ARRAY) {
        /* `char s[][4] = { "abc" }` */
        return e->kind == AST_STRING && slot->ptr &&
               slot->ptr->kind == AST_TYPE_CHAR;
    }
    AstType *t = e->type;
    if (t->kind != slot->kind) return 0;
    if (t == slot || (t->fields && t->fields == slot->fields)) return 1;
    return t->clsname && slot->clsname && aoStrCmp(t->clsname, slot->clsname);
}

static Ast *parseInitBody(Cctrl *cc, AstType *type, int braced, Ast *pending);

/* `{ a, b, ... }` for an array or class, including C99 designators:
 * `{ .y = 2, .x = 1 }`, `{ [4] = 1, [0] = 2 }`, and positional values
 * after a designator carrying on from it. Gaps are zero. */
Ast *parseDeclArrayInitInt(Cctrl *cc, AstType *type) {
    Lexeme *tok = cctrlTokenGet(cc);

    if (type->ptr && type->ptr->kind == AST_TYPE_CHAR && tok->tk_type == TK_STR) {
        /* `char s[] = "a" B "c";` - adjacent literals are one */
        AoStr *str = aoStrNew();
        s64 real_len = 0;
        cctrlTokenRewind(cc);
        while ((tok = cctrlTokenGet(cc)) != NULL && tok->tk_type == TK_STR) {
            aoStrCatFmt(str, "%.*s", tok->len, tok->start);
            real_len += tok->i64 - 1;
        }
        cctrlTokenRewind(cc);
        return cctrlGetOrSetString(cc, str->data, str->len, real_len + 1);
    }

    if (!tokenPunctIs(tok, '{')) {
        cctrlRaiseException(cc,"Expected intializer list starting with '{' got: '%c'",
                (char)tok->i64);
    }
    /* `char s[8] = { "abc" }`, `char k[3][10] = { {"Key"}, ... }`: a
     * char array's braces may hold its string, which is then the whole
     * initialiser. Read as a list, the string became one element - a
     * pointer stored into chars (crypto-algorithms' ARCFOUR test keys) */
    if (type->kind == AST_TYPE_ARRAY && type->ptr &&
        type->ptr->kind == AST_TYPE_CHAR &&
        cctrlTokenPeek(cc) && cctrlTokenPeek(cc)->tk_type == TK_STR) {
        Ast *str = parseDeclArrayInitInt(cc, type);
        if (tokenPunctIs(cctrlTokenPeek(cc), ',')) cctrlTokenGet(cc);
        cctrlTokenExpect(cc, '}');
        return str;
    }
    return parseInitBody(cc, type, 1, NULL);
}

/* The items of one aggregate. `braced`: they sit in their own `{}`,
 * which this consumes up to and including the `}`. Otherwise this is
 * C's brace elision - `int m[2][2] = {1,2,3,4}`, `Line l = {0}` - and
 * it takes only as many items as `type` holds, starting with `pending`
 * (already parsed), and leaves the `,` or `}` after them alone. */
static Ast *parseInitBody(Cctrl *cc, AstType *type, int braced, Ast *pending) {
    Lexeme *tok;
    List *initlist;
    Ast *init;

    int is_class = (type->kind == AST_TYPE_CLASS || type->kind == AST_TYPE_UNION)
                   && !type->is_intrinsic;
    int nfields = is_class && type->fields && type->fields->indexes
                  ? (int)type->fields->indexes->size : 0;
    /* How many items fill it, for elision; -1 when unbounded */
    s64 capacity = is_class ? (type->kind == AST_TYPE_UNION ? 1 : nfields)
                            : (type->kind == AST_TYPE_ARRAY ? type->len : -1);
    Vec *slots = vecNew(&vec_long_type);
    s64 cur = 0;

    while (1) {
        if (!pending) {
            tok = cctrlTokenGet(cc);
            if (tokenPunctIs(tok, '}')) {
                if (!braced) cctrlTokenRewind(cc);
                break;
            }

            if (!braced && (tokenPunctIs(tok, '.') || tokenPunctIs(tok, '['))) {
                /* A designator names a member of the enclosing braces */
                cctrlTokenRewind(cc);
                break;
            }

            if (tokenPunctIs(tok, '.') && is_class) {
                Lexeme *fname = cctrlTokenGet(cc);
                if (!fname || !tokenIsFieldName(fname)) {
                    cctrlRaiseException(cc, "Expected a field name after `.`");
                }
                int idx = parseClassFieldIndex(type, fname->start, fname->len);
                if (idx < 0) {
                    cctrlRaiseException(cc, "`%s` has no field called `%.*s`",
                            astTypeToString(type), fname->len, fname->start);
                }
                if (!tokenPunctIs(cctrlTokenPeek(cc), '=')) {
                    cctrlRaiseException(cc,
                            "Nested designators (`.a.b = x`) are not supported; "
                            "write `.a = { .b = x }`");
                }
                cctrlTokenExpect(cc, '=');
                cur = idx;
            } else if (tokenPunctIs(tok, '[') && type->kind == AST_TYPE_ARRAY) {
                int ok = 1;
                Ast *index = parseExpr(cc, 16);
                s64 idx = index ? evalIntConstExprOrErr(index, &ok) : -1;
                if (!ok || idx < 0) {
                    cctrlRaiseException(cc, "Array designator must be a constant >= 0");
                }
                cctrlTokenExpect(cc, ']');
                cctrlTokenExpect(cc, '=');
                cur = idx;
            } else {
                cctrlTokenRewind(cc);
            }
        }

        AstType *slot_type;
        if (is_class) {
            if (cur >= nfields) {
                cctrlRaiseException(cc,
                        "More initialisers than class fields for class: %s",
                        astTypeToString(type));
            }
            slot_type = astClassFieldAt(type, (int)cur);
        } else {
            slot_type = type->ptr;
        }

        if (!pending && tokenPunctIs(cctrlTokenPeek(cc), '{')) {
            init = parseDeclArrayInitInt(cc, slot_type ? slot_type : type->ptr);
        } else {
            init = pending ? pending : parseExpr(cc,16);
            pending = NULL;
            if (init == NULL) {
                cctrlRaiseExceptionFromTo(cc,NULL,'{','}',"Array initaliser encountered an unexpected token");
            } else if (parseIsAggregate(slot_type) &&
                       !parseInitIsWhole(init, slot_type))
            {
                /* A scalar where an aggregate goes: it and the items
                 * after it fill that aggregate, braces elided */
                init = parseInitBody(cc, slot_type, 0, init);
            } else if (!is_class && type->ptr) {
                /* `char buf[8] = { "hi" }` */
                if (init->kind != AST_STRING &&
                    (astGetResultType(AST_BIN_OP_ASSIGN, init->type, type->ptr)) == NULL) {
                    cctrlRaiseException(cc,"Incompatiable types: %s %s",
                            astTypeToString(init->type),
                            astTypeToString(type->ptr));
                }
                init = parseFoldInitElement(init, type->ptr);
            } else if (is_class && slot_type) {
                parseTypeCheckClassFieldInitaliser(cc,slot_type,init);
                init = parseFoldInitElement(init, slot_type);
            }
        }

        while ((s64)slots->size <= cur) vecPush(slots, NULL);
        if (type->kind == AST_TYPE_UNION) {
            /* A union holds one member: the last one named wins */
            for (u64 k = 0; k < slots->size; ++k) slots->entries[k] = NULL;
        }
        slots->entries[cur] = init;
        cur++;
        if (type->kind == AST_TYPE_CLASS && is_class && slot_type &&
            slot_type->bit_width <= 0 && slot_type->size > 0)
        {
            /* The members of an anonymous union are flattened into the
             * class, but positionally they are ONE member: the next item
             * goes after the union, not into its second member. */
            while (cur < nfields) {
                AstType *nx = astClassFieldAt(type, (int)cur);
                if (!nx || nx->bit_width > 0 ||
                    nx->offset < slot_type->offset ||
                    nx->offset >= slot_type->offset + slot_type->size)
                {
                    break;
                }
                cur++;
            }
        }

        if (!braced) {
            /* Full, or the next item is not ours: leave the separator */
            if (capacity >= 0 && cur >= capacity) break;
            tok = cctrlTokenPeek(cc);
            if (!tokenPunctIs(tok, ',')) break;
            Lexeme *after = cctrlTokenPeekBy(cc, 1);
            if (tokenPunctIs(after, '}') || tokenPunctIs(after, '.') ||
                tokenPunctIs(after, '['))
            {
                break;
            }
            cctrlTokenGet(cc);
            continue;
        }

        tok = cctrlTokenGet(cc);
        if (tokenPunctIs(tok, '}')) break;
        if (!tokenPunctIs(tok, ',')) {
            cctrlRaiseException(cc, "Expected `,` or `}` in initialiser got `%.*s`",
                    tok ? tok->len : 0, tok ? tok->start : "");
        }
    }

    Vec *as_written = NULL;
    if (is_class && type->kind == AST_TYPE_CLASS) {
        as_written = astVecNew();
        for (u64 k = 0; k < slots->size; ++k) vecPush(as_written, slots->entries[k]);
    }
    if (is_class && type->kind == AST_TYPE_CLASS) {
        /* Bitfields whose storage overlaps become ONE item, built from
         * all their values and stored through the widest of them that
         * starts where the group starts; the rest are gaps. Storing
         * each through its own unit would overwrite its neighbours'
         * bits. (`unsigned char f:1; unsigned big:31;` share a word.) */
        u64 nf = (u64)nfields;
        u64 i = 0;
        while (i < nf && i < slots->size) {
            AstType *fi = astClassFieldAt(type, (int)i);
            if (!fi || fi->bit_width <= 0) { i++; continue; }
            int lo = fi->offset, hi = fi->offset + fi->size;
            u64 end = i + 1;
            while (end < nf) {
                AstType *fe = astClassFieldAt(type, (int)end);
                if (!fe || fe->bit_width <= 0 || fe->offset >= hi) break;
                if (fe->offset < lo) lo = fe->offset;
                if (fe->offset + fe->size > hi) hi = fe->offset + fe->size;
                end++;
            }
            u64 lead = i;
            for (u64 k = i; k < end; ++k) {
                AstType *fk = astClassFieldAt(type, (int)k);
                AstType *fl = astClassFieldAt(type, (int)lead);
                if (fk->offset == lo &&
                    (fl->offset != lo || fk->size > fl->size)) lead = k;
            }
            AstType *fl = astClassFieldAt(type, (int)lead);
            if (fl->offset != lo || fl->offset + fl->size < hi) {
                cctrlRaiseException(cc,
                        "Cannot initialise bitfields that straddle units of "
                        "different sizes; assign them instead");
            }

            Ast *acc = NULL;
            u64 folded = 0;
            for (u64 k = i; k < end && k < slots->size; ++k) {
                AstType *fk = astClassFieldAt(type, (int)k);
                Ast *v = slots->entries[k];
                slots->entries[k] = NULL;
                if (!v || (v->flags & AST_FLAG_INIT_GAP)) continue;
                u64 mask = fk->bit_width >= 64 ? ~0ULL
                                               : ((1ULL << fk->bit_width) - 1);
                int shift = fk->bit_offset + 8 * (fk->offset - lo);
                int ok = 1;
                s64 cv = evalIntConstExprOrErr(v, &ok);
                if (ok) {
                    folded |= ((u64)cv & mask) << shift;
                } else {
                    Ast *bits = parseCreateBinaryOp(cc, AST_BIN_OP_BIT_AND,
                            astCast(v, ast_uint_type), astI64Type((s64)mask));
                    if (shift) {
                        bits = parseCreateBinaryOp(cc, AST_BIN_OP_SHL, bits,
                                astI64Type(shift));
                    }
                    acc = acc ? parseCreateBinaryOp(cc, AST_BIN_OP_BIT_OR, acc, bits)
                              : bits;
                }
            }
            AstType *unit = astTypeCopy(fl);
            unit->bit_width = 0;
            unit->bit_offset = 0;
            Ast *merged = parseFoldInitElement(astI64Type((s64)folded), unit);
            if (acc) {
                acc = parseCreateBinaryOp(cc, AST_BIN_OP_BIT_OR, acc,
                                          astI64Type((s64)folded));
                merged = astCast(acc, unit);
            }
            while (slots->size <= lead) vecPush(slots, NULL);
            slots->entries[lead] = merged;
            i = end;
        }
    }

    initlist = listNew();
    for (u64 i = 0; i < slots->size; ++i) {
        Ast *item = slots->entries[i];
        if (!item) {
            AstType *t = is_class ? astClassFieldAt(type, (int)i) : type->ptr;
            item = parseZeroInit(t);
        }
        listAppend(initlist, item);
    }
    vecRelease(slots);
    Ast *result = astArrayInit(initlist);
    /* Emitters place each item at its field's offset from this */
    result->type = type;
    result->bf_init = as_written;
    return result;
}

/* The anonymous members parse*Offsets just flattened, for the type
 * being defined (read and cleared by parseClassOrUnion) */
static Vec *parse_anon_members = NULL;

static void parseNoteAnonymous(AstType *anon) {
    if (!parse_anon_members) parse_anon_members = astVecNew();
    vecPush(parse_anon_members, anon);
}

void parseFlattenAnnonymous(AstType *anon,
                            Map *fields_dict,
                            int offset,
                            int make_copy)
{
    MapIter it;
    mapIterInit(anon->fields, &it);
    while (mapIterNext(&it)) {
        MapNode *n = it.node;
        AstType *base = (AstType *)n->value;
        AstType *type = NULL;
        if (make_copy) {
            type = astTypeCopy(base);
        } else {
            type = base;
        }
        type->offset += offset;

        mapAdd(fields_dict,n->key,type);
    }
}

typedef struct ClsField {
    AstType *type;
    AoStr *field_name;
    /* `T name : n` - n bits; -1 for an ordinary field. `T : 0` is a
     * 0 here: no field, but the next bitfield starts a new unit. */
    int bit_width;
} ClsField;

ClsField *clsFieldNew(AstType *type, AoStr *field_name) {
    ClsField *f = (ClsField *)malloc(sizeof(ClsField));
    f->type = type;
    f->field_name = field_name;
    f->bit_width = -1;
    return f;
}

/* After a field's name: `: width` makes it a bitfield */
static int parseBitfieldWidth(Cctrl *cc, AstType *type) {
    if (!tokenPunctIs(cctrlTokenPeek(cc), ':')) return -1;
    cctrlTokenGet(cc);
    int ok = 1;
    Ast *expr = parseExpr(cc, 16);
    s64 width = expr ? evalIntConstExprOrErr(expr, &ok) : -1;
    if (!ok || width < 0) {
        cctrlRaiseException(cc, "A bitfield width must be a constant >= 0");
    }
    if (!astIsIntType(type)) {
        cctrlRaiseException(cc, "A bitfield must have an integer type, not %s",
                astTypeToString(type));
    }
    if (width > type->size * 8) {
        cctrlRaiseException(cc, "Bitfield of %ld bits is wider than its %s",
                (long)width, astTypeToString(type));
    }
    return (int)width;
}

List *parseClassOrUnionFields(Cctrl *cc, AoStr *name,
        u32 (*computeSize)(List *), u32 *_size)
{
    u32 size;
    char *fnptr_name;
    int fnptr_name_len;
    Lexeme *tok, *tok_name;
    AstType *next_type = NULL, *base_type = NULL, *field_type = NULL;
    AoStr  *field_name = NULL;
    List *fields_list;

    tok = cctrlTokenGet(cc);

    if (!tokenPunctIs(tok,'{')) {
        cctrlTokenRewind(cc);
        return NULL;
    }

    fields_list = listNew();

    while (1) {
        /* Peek not a consume */
        tok_name = cctrlTokenPeek(cc);
        if (tok_name == NULL) {
            cctrlRaiseException(cc,
                    "Unexpected end of input in class/union body");
        }
        if (tokenPunctIs(tok_name,'}')) {
            break;
        } else if ((cctrlGetTypeOfToken(cc,tok_name) != NULL)) {
            base_type = parseBaseDeclSpec(cc);
        } else if (name && !memcmp(name->data,tok_name->start,tok_name->len)) {
            base_type = parseBaseDeclSpec(cc);
            if (base_type == NULL) {
                base_type = astClassType(NULL, aoStrDup(name),8,0);
            }
        } else if (tok_name->tk_type == TK_KEYWORD) { 
            Lexeme *after = cctrlTokenPeekBy(cc, 1);
            switch (tok_name->i64) {
                case KW_UNION:
                case KW_CLASS: {
                    if (!tokenPunctIs(after, '{')) {
                        /* `struct Tag *field;` or `struct Tag {...} field;` */
                        base_type = parseBaseDeclSpec(cc);
                        break;
                    }
                    /* Anonymous: its fields are the enclosing class's,
                     * unless a declarator names it: `struct {...} pos;` */
                    AstType *agg = tok_name->i64 == KW_UNION
                                   ? parseUnionDef(cc) : parseClassDef(cc,0);
                    if (tok_name->i64 == KW_UNION) agg->kind = AST_TYPE_UNION;
                    if (!tokenPunctIs(cctrlTokenPeek(cc), ';')) {
                        base_type = agg;
                        break;
                    }
                    listAppend(fields_list, clsFieldNew(agg,agg->clsname));
                    cctrlTokenExpect(cc,';');
                    continue;
                }
                case KW_ENUM:
                case KW_VOLATILE:
                    base_type = parseBaseDeclSpec(cc);
                    break;
                default:
                    cctrlRaiseException(cc,"Unexpected keyword: `%.*s` while parsing class %s",
                            tok_name->len,
                            tok_name->start,
                            name->data);
            }
        } else {
            if (name) {
                cctrlRaiseException(cc,"Unexpected type `%.*s` while parsing class %s",
                        tok_name->len, tok_name->start, name->data);
            } else {
                cctrlRewindUntilStrMatch(cc,tok_name->start,tok_name->len,NULL);
                cctrlRaiseException(cc,"Unexpected type `%.*s` while parsing annoymous class",
                        tok_name->len, tok_name->start);
            }
        }

        while (1) {
            next_type = parsePointerType(cc,base_type);
            if (tokenPunctIs(cctrlTokenPeek(cc), ':')) {
                /* `int : 3;` - padding bits with no name */
                field_type = astMakeClassField(next_type, 0);
                ClsField *pad = clsFieldNew(field_type, NULL);
                pad->bit_width = parseBitfieldWidth(cc, next_type);
                listAppend(fields_list, pad);
                tok = cctrlTokenGet(cc);
                if (tokenPunctIs(tok, ',')) continue;
                if (tokenPunctIs(tok, ';')) break;
                cctrlRaiseException(cc, "Expected `;` after a bitfield");
            }
            if (parseWantsCDeclarator(cc)) {
                /* `int (*rows)[3];`, `int (*tbl[2])(int);` */
                next_type = parseCDeclarator(cc, next_type, &tok_name, NULL);
                if (!tok_name) {
                    cctrlRaiseException(cc, "A field needs a name in %s",
                            name ? name->data : "an anonymous class");
                }
                if (next_type->kind == AST_TYPE_FUNC && next_type->c_fn_object) {
                    next_type = parseMakePointerType(next_type);
                }
                field_name = aoStrDupRaw(tok_name->start, tok_name->len);
                goto have_field;
            }
            tok_name = cctrlTokenGet(cc);
            if (!tok_name) {
                cctrlRaiseException(cc, "<type> <variable_name | (> expected got NULL while parsing class %s",
                        name->data);
            }
            if (tok_name->tk_type != TK_IDENT && !tokenPunctIs(tok_name, '(')) {
                cctrlRewindUntilPunctMatch(cc,tok_name->i64,NULL);
                cctrlRaiseException(cc, "Unexpected character `%.*s` while parsing class %s",
                        tok_name->len,tok_name->start,name->data);
            } else if (tokenPunctIs(tok_name, '(')) {
                next_type = parseFunctionPointerType(cc,&fnptr_name,&fnptr_name_len,next_type);
                field_name = aoStrDupRaw(fnptr_name,fnptr_name_len);
            } else  {
                /* XXX: this does not work properly for classes which are not 
                 * pointers as we miss one of the strings */
                next_type = parseArrayDimensions(cc,next_type);
                field_name = aoStrDupRaw(tok_name->start,tok_name->len);
            }

have_field:
            field_type = astMakeClassField(next_type, 0);
            /* Field provenance for jump-to-definition: the name token
             * is in hand ('(' for fn-pointer fields - same line). */
            field_type->line = tok_name->line;
            field_type->col = tok_name->col;
            field_type->file_id = ast_file_hint;
            if (next_type && next_type->clsname) {
                field_type->clsname = next_type->clsname;
            }
            /* The list is here to ease calculating the offset of the class 
             * fields as they have been defined by the programmer... Hashing 
             * loses the ordering.*/
            ClsField *cls_field = clsFieldNew(field_type,field_name);
            cls_field->bit_width = parseBitfieldWidth(cc, next_type);
            if (cls_field->bit_width == 0) {
                cctrlRaiseException(cc, "A named bitfield cannot have width 0");
            }
            if (cls_field->bit_width > 0) {
                field_type->bit_width = cls_field->bit_width;
            }
            listAppend(fields_list,cls_field);

            /* TempleOS member meta data: `I64 x format "%d" dft_val 3;`,
             * any number of `<name> <constant>` pairs after the field.
             * There is no class reflection at run time here, so they
             * are parsed and checked, then dropped */
            while (cctrlTokenPeek(cc) &&
                   cctrlTokenPeek(cc)->tk_type == TK_IDENT) {
                cctrlTokenGet(cc);
                Ast *meta = parseExpr(cc, 16);
                if (!meta) {
                    cctrlRaiseException(cc,
                            "Member meta data needs a value in class %s",
                            name ? name->data : "(anonymous)");
                }
            }

            tok = cctrlTokenGet(cc);
            if (tokenPunctIs(tok, ',')) {
                continue;
            } else if (tokenPunctIs(tok,';')) {
                break;
            } else {
                cctrlRewindUntilPunctMatch(cc,tok->i64,NULL);
                cctrlRaiseException(cc, "Unexpected token '%.*s' while parsing class %s",
                        tok->len, tok->start, name->data);
           }
        }
    }
    cctrlTokenExpect(cc,'}');
    size = 0;
    size = computeSize(fields_list);

    if (_size) {
        *_size = size;
    }
    return fields_list;
}

u32 CalcUnionSize(List *fields) {
    int max = 0;
    AstType *type;
    listForEach(fields) {
        ClsField *cls_field = (ClsField *)it->value;
        type = cls_field->type;
        if (max < type->size) {
            max = type->size;
        }
    }
    return max;
}

u32 CalcClassSize(List *fields) {
    u32 offset = 0;
    u32 size = 0;
    listForEach(fields) {
        ClsField *cls_field = (ClsField *)it->value;
        AstType *type = cls_field->type;
        if (type->size < MAX_ALIGN) size = type->size;
        else                        size = MAX_ALIGN;

        if (size == 0) continue;
        if (offset % size != 0) {
            offset += size - offset % size;
        }

        type->offset = offset;
        offset += type->size;
    }
    return offset;
}

int CalcPadding(int offset, int size) {
    /* Zero-size fields (e.g. trailing `U0 body;` placeholders used as
     * "rest of bytes" markers) need no padding. Guard before `% size`
     * so we don't depend on platform UB for `% 0` (x86 traps, ARM
     * returns the dividend - which here would roll `offset` back to 0
     * and zero out the whole class size). */
    if (size == 0) return 0;
    return offset % size == 0 ? 0 : size - offset % size;
}

/* The class being laid out is C's __attribute__((packed)): no padding */
static int parse_packed = 0;

/* A flexible array member (`char buf[];`) takes no room */
static int parseFieldSize(AstType *field) {
    return field->size < 0 ? 0 : field->size;
}

Map *parseClassOffsets(Cctrl *cc,
                       int *aligned_size,
                       int *out_align,
                       List *fields,
                       AstType *base_class,
                       AoStr *clsname,
                       int is_intrinsic)
{
    int offset;
    AstType *field;
    Map *fields_dict = astTypeMapNew();
    int max_align = 1;

    if (base_class) {
        offset = base_class->size;
        int ba = astTypeAlign(base_class);
        if (ba > max_align) max_align = ba;
        if (cc->flags & CCTRL_SAVE_ANONYMOUS) {
            mapAdd(fields_dict,astAnnonymousLabel(),base_class);
        }
        parseFlattenAnnonymous(base_class,fields_dict,0,1);
    } else {
        offset = 0;
    }

    /* A derived class with no fields of its own is just the base class,
     * flattened above. Without a base this assumes the class definition
     * will be made later. */
    if (listEmpty(fields)) {
        *out_align = max_align;
        *aligned_size = offset + CalcPadding(offset, max_align);
        return fields_dict;
    }

    if (is_intrinsic) {
        *aligned_size = 16;
        *out_align = 8;
        listForEach(fields) {
            ClsField *cls_field = (ClsField *)it->value;
            field = cls_field->type;
            field->offset = offset;
            offset+=field->size;
            if (cls_field->field_name) {
                mapAdd(fields_dict,cls_field->field_name->data,field);
            }
        }

        return fields_dict;
    }

    /* Bitfields are placed by bit: each goes in the current unit of its
     * own type if it fits there, otherwise at the start of the next one
     * (the SysV and AAPCS64 rule, so the layout matches C's). */
    int bitpos = offset * 8;
    listForEach(fields) {
        ClsField *cls_field = (ClsField *)it->value;
        field = cls_field->type;
        AoStr *field_name = cls_field->field_name;
        int fa = parse_packed ? 1 : astTypeAlign(field);

        if (cls_field->bit_width >= 0) {
            int unit_bits = field->size * 8;
            int width = cls_field->bit_width;
            if (unit_bits <= 0) unit_bits = 8;
            if (width == 0 ||
                (bitpos % unit_bits) + width > unit_bits)
            {
                bitpos += (unit_bits - bitpos % unit_bits) % unit_bits;
            }
            field->offset = (bitpos / unit_bits) * field->size;
            field->bit_offset = bitpos % unit_bits;
            bitpos += width;
            offset = (bitpos + 7) / 8;
            /* Named ones align the class like their type; unnamed
             * padding does not */
            if (field_name && fa > max_align) max_align = fa;
            if (field_name) {
                mapAdd(fields_dict,field_name->data,field);
            }
            free(cls_field);
            continue;
        }

        if (field_name == NULL && parseIsClassOrUnion(field->kind)) {
            if (cc->flags & CCTRL_SAVE_ANONYMOUS) {
                mapAdd(fields_dict,astAnnonymousLabel(),field);
            }
            offset += CalcPadding(offset, fa);
            parseNoteAnonymous(field);
            parseFlattenAnnonymous(field,fields_dict,offset,0);
            offset += field->size;
        } else {
            if (field->kind == AST_TYPE_POINTER &&
                    (field->ptr->kind == AST_TYPE_CLASS || field->ptr->kind == AST_TYPE_UNION)) {
                if (clsname && field->ptr->clsname) {
                    if (aoStrCmp(field->ptr->clsname, clsname)) {
                        field->fields = fields_dict;
                    }
                }
            }

            offset += CalcPadding(offset, fa);
            field->offset = offset;
            offset += parseFieldSize(field);
        }
        bitpos = offset * 8;

        if (fa > max_align) max_align = fa;
        if (field_name) {
            mapAdd(fields_dict,field_name->data,field);
        }
        free(cls_field);
    }

    *out_align = max_align;
    *aligned_size = offset + CalcPadding(offset, max_align);
    return fields_dict;
}

Map *parseUnionOffsets(Cctrl *cc, int *real_size, int *out_align, List *fields) {
    int max_size = 0, max_align = 1;
    AstType *field;
    Map *fields_dict = astTypeMapNew();

    listForEach(fields) {
        ClsField *cls_field = (ClsField *)it->value;
        field = cls_field->type;
        AoStr *field_name = cls_field->field_name;
        int fa = parse_packed ? 1 : astTypeAlign(field);
        if (fa > max_align) max_align = fa;
        if (max_size < field->size) {
            max_size = field->size;
        }
        /* An anonymous MEMBER - no name - is flattened into the union,
         * as a class does. A named member of an untagged struct type is
         * an ordinary member: lua's `union { struct {...} l; struct
         * {...} c; } u`, lz4's `Inner in` with `typedef struct {...}
         * Inner`. Flattening those lost `u.c` and `in`. */
        if (field_name == NULL && parseIsClassOrUnion(field->kind)) {
            if (cc->flags & CCTRL_SAVE_ANONYMOUS) {
                mapAdd(fields_dict,astAnnonymousLabel(),field);
            }
            parseNoteAnonymous(field);
            parseFlattenAnnonymous(field,fields_dict,0,0);
            continue;
        }

        field->offset = 0;
        field->bit_offset = 0;
        if (field_name) {
            mapAdd(fields_dict,field_name->data,field);
        }
    }
    *out_align = max_align;
    *real_size = max_size + CalcPadding(max_size, max_align);
    return fields_dict;
}

AstType *parseClassOrUnion(Cctrl *cc, Map *env,
        int is_class,
        u32 (*computeSize)(List *),
        int is_intrinsic)
{
    AoStr *tag = NULL;
    int aligned_size = 0;
    int aligned = 1;
    u32 class_size;
    Lexeme *tok = cctrlTokenGet(cc);
    AstType *prev = NULL, *ref = NULL, *base_class = NULL;
    List *fields = NULL;
    Map *fields_dict;
    cc->localenv = cctrlCreateAstMap(cc);
    /* __attribute__((packed)) before the tag or `{`, or right after `}` */
    int packed = tok && (tok->pp_flags & LEXEME_C_PACKED) != 0;

    if (tok == NULL) {
        cctrlRaiseException(cc,
                "Unexpected end of input in class/union definition");
    }

    /* Provenance of the tag token, for jump-to-definition. */
    int tag_line = 0, tag_col = 0;
    u32 tag_file = 0;
    if (tok->tk_type == TK_IDENT) {
        tag = aoStrDupRaw(tok->start,tok->len);
        tag_line = tok->line;
        tag_col = tok->col;
        tag_file = ast_file_hint;

        tok = cctrlTokenGet(cc);
        if (tokenPunctIs(tok, ':')) { // Class inheritance
            if (!is_class) {
                cctrlRaiseException(cc,"Cannot use inheritance with a union");
            }
            tok = cctrlTokenGet(cc);
            if (tok->tk_type != TK_IDENT) {
                cctrlRaiseException(cc, "Expected Identifier for class inheritance");
            }
            base_class = mapGetLen(cc->clsdefs,tok->start,tok->len);
            if (base_class == NULL) {
                cctrlRaiseException(cc,"class %.*s has not been defined\n",
                        tok->len,tok->start);
            }

            if (tokenPunctIs(cctrlTokenPeek(cc),',')) {
                cctrlRaiseException(cc,"Only one base class allowed at this time");
            }
        } else {
            cctrlTokenRewind(cc);
        }
    }

    if (tag) {
        prev = mapGetLen(env, tag->data, tag->len);
    } else {
        /* An anonymous definition is still from somewhere: the C to
         * HolyC converter defines only the types of the file it reads */
        tag_line = tok->line;
        tag_col = tok->col;
        tag_file = ast_file_hint;
    }

    if (prev && prev->fields && cc->tag_depth > 0 &&
        tokenPunctIs(cctrlTokenPeek(cc), '{'))
    {
        /* `{ struct T {...}; }` inside a block declares a new T that
         * hides the outer one until the block closes */
        TagShadow *ts = malloc(sizeof(TagShadow));
        ts->env = env;
        ts->tag = strdup(tag->data);
        ts->outer = prev;
        ts->depth = cc->tag_depth;
        listAppend(cc->tag_shadows, ts);
        prev = NULL;
    }

    /* Pre-register the tag with an incomplete placeholder so a self-reference
     * like `class T { T *next; };` resolves to this declaration during body
     * parsing, instead of raising "Type T has not been declared". The
     * fields_dict and size are filled in later via the `prev && fields_dict`. */
    if (tag && !prev) {
        prev = astClassType(NULL, tag, 0, is_intrinsic);
        if (!is_class) prev->kind = AST_TYPE_UNION;
        prev->line = tag_line;
        prev->col = tag_col;
        prev->file_id = tag_file;
        mapAdd(env, tag->data, prev);
    }

    if (tokenPunctIs(cctrlTokenPeek(cc), '{') &&
        (cctrlTokenPeek(cc)->pp_flags & LEXEME_C_PACKED)) packed = 1;
    fields = parseClassOrUnionFields(cc,tag,computeSize,&class_size);
    if (fields) {
        Lexeme *after = cctrlTokenPeek(cc);
        if (after && (after->pp_flags & LEXEME_C_PACKED)) packed = 1;
    }
    if (!fields && !prev) {
        cctrlRaiseException(cc, "Expected `{` to begin the %s definition",
                is_class ? "class" : "union");
    }

    if (prev && !fields) {
        return prev;
    }

    Vec *pads = NULL;
    {
        /* Unnamed bitfields leave no trace in fields_dict; read
         * them before the offset passes free the list's entries */
        Vec *pending = NULL;
        listForEach(fields) {
            ClsField *f = it->value;
            if (f->field_name == NULL && f->bit_width >= 0) {
                AstFieldPad *pad = (AstFieldPad *)malloc(sizeof(AstFieldPad));
                pad->before = NULL;
                pad->type = f->type;
                pad->width = f->bit_width;
                if (!pending) pending = astVecNew();
                vecPush(pending, pad);
                if (!pads) pads = astVecNew();
                vecPush(pads, pad);
            } else if (pending && f->field_name) {
                for (u64 i = 0; i < pending->size; ++i) {
                    ((AstFieldPad *)pending->entries[i])->before = f->field_name;
                }
                pending = NULL;
            }
        }
    }
    parse_anon_members = NULL;
    parse_packed = packed;
    if (is_class) {
        fields_dict = parseClassOffsets(cc,&aligned_size,&aligned,fields,base_class,tag,is_intrinsic);
    } else {
        fields_dict = parseUnionOffsets(cc,&aligned_size,&aligned,fields);
    }
    parse_packed = 0;
    Vec *anon_members = parse_anon_members;
    parse_anon_members = NULL;
    listRelease(fields,NULL);

    if (prev && fields_dict) {
        prev->field_pads = pads;
        prev->anon_members = anon_members;
        prev->fields = fields_dict;
        prev->size = aligned_size;
        prev->alignment = (u32)aligned;
        /* A forward-declared tag now has its full definition HERE -
         * repoint the provenance at it. */
        if (tag_line > 0) {
            prev->line = tag_line;
            prev->col = tag_col;
            prev->file_id = tag_file;
        }
        return prev;
    }

    if (fields_dict) {
        ref = astClassType(fields_dict,tag,aligned_size,is_intrinsic);
        if (base_class) {
            ref->size += base_class->size;
        }
    } else {
        ref = astClassType(NULL,tag,aligned_size,is_intrinsic);
    }
    ref->alignment = (u32)aligned;
    ref->field_pads = pads;
    ref->anon_members = anon_members;
    if (!is_class) ref->kind = AST_TYPE_UNION;
    ref->line = tag_line;
    ref->col = tag_col;
    ref->file_id = tag_file;
    if (tag) {
        mapAdd(env,tag->data,ref);
    }
    return ref;
}

AstType *parseClassDef(Cctrl *cc, int is_intrinsic) {
    return parseClassOrUnion(cc,cc->clsdefs,1,CalcClassSize,is_intrinsic);
}

AstType *parseUnionDef(Cctrl *cc) {
    AstType *_union = parseClassOrUnion(cc,cc->uniondefs,0,CalcUnionSize,0);
    _union->kind = AST_TYPE_UNION;
    return _union;
}

Ast *parseVariableAssignment(Cctrl *cc, Ast *var, s64 terminator_flags) {
    Ast *init;
    int len;
    Lexeme *peek = cctrlTokenPeek(cc);
    assert(var);

    if (var->type->kind == AST_TYPE_ARRAY) {
        init = parseDeclArrayInitInt(cc,var->type);
        if (init->kind == AST_STRING) {
            len = (int)init->real_len;
        } else {
            len = listCount(init->arrayinit);
        }
        if (var->type->len == -1) {
            var->type->len = len;
            var->type->size = len * var->type->ptr->size;
        } else if (len > var->type->len) {
            /* Fewer is fine - C zero-fills the rest - more is not */
            cctrlRaiseExceptionFromTo(cc, NULL, '{', '}',
                                     "Invalid array initializer: expected at most %d items but got %d",
                                      var->type->len, len);
        }
        Lexeme *tok = cctrlTokenGet(cc);
        assertTokenIsTerminator(cc,tok,terminator_flags);
        return astDecl(var,init);
    } else if ((var->type->kind == AST_TYPE_CLASS ||
                var->type->kind == AST_TYPE_UNION) &&
               !var->type->is_intrinsic && tokenPunctIs(peek,'{')) {
        init = parseDeclArrayInitInt(cc,var->type);
        Lexeme *tok = cctrlTokenGet(cc);
        assertTokenIsTerminator(cc,tok,terminator_flags);
        return astDecl(var,init);
    }

    init = parseExpr(cc,16);
    Lexeme *tok = cctrlTokenGet(cc);
    assertTokenIsTerminator(cc,tok,terminator_flags);
    if (var->kind == AST_GVAR && var->type->kind == AST_TYPE_INT) {
        init = astI64Type(evalIntConstExpr(init));
    }

    if (var->type->kind == AST_TYPE_AUTO) {
        var->type = init->type;
    }

    /* Check what we are trying to assign is valid */
    AstType *ok = astTypeCheck(var->type,init,AST_BIN_OP_ASSIGN);
    if (!ok) {
        typeCheckWarn(cc,'=',var,init);
    }

    /* This is for when we have parsed a call to an inline function that is 
     * being assigned to a variable */
    if (init->kind == AST_COMPOUND_STMT) {
        /* Attach the Ast to the current function that is being called */
        if (cc->tmp_func) {
            listAppend(cc->tmp_func->body->stms,init);
        }
        return astDecl(var,NULL);
    }

    return astDecl(var,init);
}

Ast *parseVariableInitialiser(Cctrl *cc, Ast *var, s64 terminator_flags) {
    Lexeme *tok = cctrlTokenGet(cc);
    if (tokenPunctIs(tok,'=')) {
        return parseVariableAssignment(cc,var,terminator_flags);
    }
    if (var->type->len == -1) {
        cctrlRaiseException(cc, "Missing array initializer: %s",astToString(var));
    }
    cctrlTokenRewind(cc);
    tok = cctrlTokenGet(cc);

    assertTokenIsTerminator(cc,tok,terminator_flags);
    return astDecl(var,NULL);
}

/* `typedef <type> <declarator> [, <declarator>] ;` (`typedef` consumed).
 * Declarators: `Name`, `*Name`, `Name[4]`, `(*Name)(args)`, `Name(args)` */
void parseTypedef(Cctrl *cc) {
    Map *saved_env = cc->localenv;
    List *saved_locals = cc->tmp_locals;
    cc->tmp_locals = NULL;

    AstType *base = parseBaseDeclSpec(cc);
    if (!base) {
        cctrlRaiseException(cc, "Expected a type after `typedef`");
    }

    while (1) {
        AstType *type;
        Lexeme *tok;
        char *name = NULL;
        int name_len = 0;

        if ((cc->flags & CCTRL_C_SOURCE) &&
            cctrlTokenPeek(cc)->tk_type != TK_KEYWORD)
        {
            Lexeme *dname;
            type = parseCDeclarator(cc, base, &dname, NULL);
            if (!dname) {
                cctrlRaiseException(cc, "Expected a name in typedef");
            }
            name = dname->start;
            name_len = dname->len;
            goto add_typedef;
        }

        type = parsePointerType(cc, base);
        tok = cctrlTokenGet(cc);
        if (tokenPunctIs(tok, '(')) {
            /* Function pointer: (*Name)(args) */
            cc->localenv = cctrlCreateAstMap(cc);
            type = parseFunctionPointerType(cc, &name, &name_len, type);
            cc->localenv = saved_env;
        } else if (tok && tok->tk_type == TK_IDENT) {
            name = tok->start;
            name_len = tok->len;
            if (tokenPunctIs(cctrlTokenPeek(cc), '(')) {
                /* Function type: Name(args) */
                int has_var_args = 0;
                cctrlTokenGet(cc);
                cc->localenv = cctrlCreateAstMap(cc);
                Vec *params = parseParams(cc, ')', &has_var_args, 0);
                cc->localenv = saved_env;
                type = astMakeFunctionType(type, params);
                type->has_var_args = has_var_args;
            } else {
                type = parseArrayDimensions(cc, type);
            }
        } else if (tok && tok->tk_type == TK_KEYWORD) {
            /* `typedef struct Foo Foo;` once Foo is known as a type, or
             * a typedef re-declaring a builtin name: nothing to do. */
            name = tok->start;
            name_len = tok->len;
        } else {
            cctrlRaiseException(cc, "Expected a name in typedef got `%.*s`",
                    tok ? tok->len : 0, tok ? tok->start : "");
        }

add_typedef:;
        char *key = strndup(name, name_len);
        /* A class and a typedef of the same name are the same thing */
        if (!(mapGetLen(cc->clsdefs, name, name_len) == type ||
              mapGetLen(cc->uniondefs, name, name_len) == type)) {
            mapRemove(cc->typedefs, key);
            mapAdd(cc->typedefs, key, type);
        }

        tok = cctrlTokenGet(cc);
        if (tokenPunctIs(tok, ',')) continue;
        if (tokenPunctIs(tok, ';')) break;
        cctrlRaiseException(cc, "Expected `,` or `;` after typedef got `%.*s`",
                tok ? tok->len : 0, tok ? tok->start : "");
    }
    cc->localenv = saved_env;
    cc->tmp_locals = saved_locals;
}

/* `_Static_assert(expr, "message");` (keyword consumed) */
void parseStaticAssert(Cctrl *cc) {
    int ok = 1;
    cctrlTokenExpect(cc, '(');
    Ast *cond = parseExpr(cc, 16);
    if (!cond) cctrlRaiseException(cc, "Expected an expression in _Static_assert");
    s64 value = evalIntConstExprOrErr(cond, &ok);
    Lexeme *tok = cctrlTokenGet(cc);
    Lexeme *msg = NULL;
    if (tokenPunctIs(tok, ',')) {
        msg = cctrlTokenGet(cc);
        tok = cctrlTokenGet(cc);
    }
    if (!tokenPunctIs(tok, ')')) {
        cctrlRaiseException(cc, "Expected `)` to close _Static_assert");
    }
    cctrlTokenExpect(cc, ';');
    if (!ok) {
        cctrlRaiseException(cc, "_Static_assert needs a constant expression");
    }
    if (!value) {
        if (msg && msg->tk_type == TK_STR) {
            cctrlRaiseException(cc, "Static assertion failed: %.*s",
                    msg->len, msg->start);
        }
        cctrlRaiseException(cc, "Static assertion failed");
    }
}

Ast *parseDecl(Cctrl *cc) {
    AstType *type;
    Lexeme *varname;
    Ast *var, *ast;

    parseDeclInternal(cc,&varname,&type);
    if (varname == NULL) {
        cctrlTokenExpect(cc,';');
        return NULL;
    }
    var = astLVar(type,varname->start,varname->len);
    /* astNew stamped the CURRENT token (post-name); anchor the decl
     * to the name itself for jump-to-definition. */
    var->line = varname->line;
    var->col = varname->col;
    if (!mapAddOrErr(cc->localenv,var->lname->data,var)) {
        cctrlRaiseException(cc,"variable %s already declared",astLValueToString(var,0));
    }
    if (cc->tmp_locals) {
        listAppend(cc->tmp_locals, var);
    }
    ast = parseVariableInitialiser(cc,var,PUNCT_TERM_SEMI|PUNCT_TERM_COMMA);
    if (type->kind == AST_TYPE_AUTO) {
        parseAssignAuto(cc,ast);
    }
    return ast;
}

int parseValidPostControlFlowToken(Lexeme *tok) {
    if (tok == NULL) return 0; /* EOF - caller raises */
    if (tok->tk_type == TK_IDENT) return 1;
    if (tok->tk_type == TK_STR) return 1;
    /* Any expression statement: `if (p) (*free_fn)(p);`, `if (x) 0;` */
    if (tok->tk_type == TK_I64 || tok->tk_type == TK_F64 ||
        tok->tk_type == TK_CHAR_CONST) return 1;
    if (tok->tk_type == TK_PUNCT) {
        switch (tok->i64) {
            case TK_MINUS_MINUS:
            case TK_PLUS_PLUS:
            case '{':
            case ';':
            case '*':
            case '(':
            case '!':
            case '~':
            case '-':
            case '+':
            case '&':
                return 1;
        }
    }
    if (tok->tk_type == TK_KEYWORD) {
        switch (tok->i64) {
            case KW_SIZEOF:
            case KW_ALIGNOF:
            case KW_DO:
            case KW_FOR:
            case KW_GOTO:
            case KW_IF:
            case KW_RETURN:
            case KW_SWITCH:
            case KW_WHILE:
            case KW_BREAK:
            case KW_CONTINUE:
            case KW_TRY:
            case KW_THROW:
            case KW_ASM:
                return 1;
        }
    }
    return 0;
}

/* Parse one clause inside an `if (...)` header - either a declaration
 * (`Type name [= expr]`, including pointers) or a plain expression - and
 * report which terminator (';' or ')') closed it. Used to support C++17
 * style `if (init-statement; condition)` and a declaration used directly
 * as the condition. The declared variable is registered in the current
 * (if-scoped) localenv. */
static Ast *parseIfClause(Cctrl *cc, char *term_out) {
    Ast *clause;
    Lexeme *tok = cctrlTokenPeek(cc);
    if (tok && parseIsTypeStart(cc, tok)) {
        AstType *type = parseDeclSpec(cc);
        Lexeme *name = cctrlTokenGet(cc);
        if (!name || name->tk_type != TK_IDENT) {
            cctrlRaiseException(cc,
                "Expected identifier in `if` declaration, got `%.*s`",
                name ? name->len : 0, name ? name->start : "");
        }
        Ast *var = astLVar(type, name->start, name->len);
        var->line = name->line;
        var->col = name->col;
        if (!mapAddOrErr(cc->localenv, var->lname->data, var)) {
            cctrlRaiseException(cc, "variable %s already declared",
                                astLValueToString(var, 0));
        }
        if (cc->tmp_locals) {
            listAppend(cc->tmp_locals, var);
        }
        Lexeme *eq = cctrlTokenGet(cc);
        if (tokenPunctIs(eq, '=')) {
            Ast *init = parseExpr(cc, 16);
            clause = astDecl(var, init);
            if (type->kind == AST_TYPE_AUTO) {
                parseAssignAuto(cc, clause);
            }
        } else {
            cctrlTokenRewind(cc);
            clause = astDecl(var, NULL);
        }
    } else {
        clause = parseCommaExpr(cc);
    }

    Lexeme *t = cctrlTokenGet(cc);
    if (tokenPunctIs(t, ';'))      *term_out = ';';
    else if (tokenPunctIs(t, ')')) *term_out = ')';
    else {
        cctrlRaiseException(cc,
            "Expected ';' or ')' in `if (...)`, got `%.*s`",
            t ? t->len : 0, t ? t->start : "");
    }
    return clause;
}

/* The body of an `if`, `else` or loop. `while (i--) again: n++;`: a
 * label is not a statement on its own, the one after it belongs to the
 * body too. Kept as a sequence, label first */
static Ast *parseBodyStatement(Cctrl *cc) {
    Ast *body = parseStatement(cc);
    if (!body || body->kind != AST_LABEL) return body;
    Lexeme *peek = cctrlTokenPeek(cc);
    if (!peek || tokenPunctIs(peek, '}') || tokenKwIs(peek, KW_CASE) ||
        tokenKwIs(peek, KW_DEFAULT)) {
        return body;
    }
    Ast *next = parseBodyStatement(cc);
    if (!next) return body;
    List *both = astListNew();
    listAppend(both, body);
    listAppend(both, next);
    return astSeq(both, ast_void_type);
}

Ast *parseIfStatement(Cctrl *cc) {
    cctrlTokenExpect(cc,'(');

    /* C++17 `if (init; cond)`: zero or more `;`-separated init statements
     * followed by the condition. The init declarations and a
     * declaration-condition are scoped to the if (and its bodies), so we
     * open a child environment and, when present, desugar to a block. */
    cc->localenv = cctrlCreateAstMap(cc);
    List *pre = astListNew();
    Ast *cond_clause = NULL;
    while (1) {
        char term = 0;
        Ast *clause = parseIfClause(cc, &term);
        if (term == ')') { cond_clause = clause; break; }
        listAppend(pre, clause);   /* an init statement */
    }

    /* A declaration used as the condition evaluates to the declared
     * variable; emit the declaration first, then test the variable. */
    Ast *cond;
    if (cond_clause->kind == AST_DECL) {
        listAppend(pre, cond_clause);
        cond = cond_clause->declvar;
    } else {
        cond = cond_clause;
    }

    Lexeme *peek = cctrlTokenPeek(cc);
    if (peek == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input");
    }
    if (!parseValidPostControlFlowToken(peek)) {
        cctrlRaiseException(cc,"Unexpected %s `%.*s` while parsing if body",
                lexemeTypeToString(peek->tk_type), peek->len, peek->start);
    }

    Ast *then = parseBodyStatement(cc);
    Lexeme *tok = cctrlTokenGet(cc);
    Ast *els = NULL;

    if (tok && tok->tk_type == TK_KEYWORD && tok->i64 == KW_ELSE) {
        Lexeme *epeek = cctrlTokenPeek(cc);
        if (!parseValidPostControlFlowToken(epeek)) {
            cctrlTokenRewind(cc);
            cctrlTokenRewind(cc);
            cctrlRaiseException(cc,"Unexpected %s `%.*s` while parsing else body",
                    lexemeTypeToString(epeek->tk_type), epeek->len, epeek->start);
        }
        els = parseBodyStatement(cc);
    } else {
        cctrlTokenRewind(cc);
    }

    cc->localenv = cc->localenv->parent;

    Ast *if_ast = astIf(cond, then, els);
    if (listEmpty(pre)) {
        return if_ast;
    }
    listAppend(pre, if_ast);
    return astCompountStatement(pre);
}

Ast *parseOptDeclOrStmt(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    if (tokenPunctIs(tok,';')) {
        return NULL;
    }
    cctrlTokenRewind(cc);
    return parseDeclOrStatement(cc);
}

Ast *parseOptExpr(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    if (tokenPunctIs(tok,';')) {
        return NULL;
    }
    cctrlTokenRewind(cc);
    Ast *ast = parseCommaExpr(cc);
    tok = cctrlTokenGet(cc);
    assertTokenIsTerminatorWithMsg(cc,tok,PUNCT_TERM_SEMI|PUNCT_TERM_COMMA, "for loop requires either a conditional statement or a semi colon to terminate the initalisation");
    return ast;
}

Ast *parseDesugarArrayLoop(Cctrl *cc, Ast *iteratee, Ast *static_array) {
    /* Create a temporay variable as the counter */
    AoStr *range_tmp_var = getRangeLoopIdx();
    Ast *counter_var = astLVar(astTypeCopy(ast_int_type),range_tmp_var->data,
                               range_tmp_var->len);

    Ast *counter = astDecl(counter_var,astI64Type(0));

    /* How much memory it takes up / size of one element */
    Ast *array_len = astI64Type(static_array->type->size/static_array->type->ptr->size);

    if (iteratee->type->kind == AST_TYPE_AUTO) {
        AstType *deref_type = static_array->type->ptr;
        iteratee->type = deref_type;
    }

    mapAddLen(cc->localenv,range_tmp_var->data,
                 range_tmp_var->len,counter_var);
    mapAdd(cc->localenv,iteratee->lname->data,iteratee);

    if (cc->tmp_locals) {
        listAppend(cc->tmp_locals,counter_var);
        listAppend(cc->tmp_locals,iteratee);
    }

    Ast *cond = parseCreateBinaryOp(cc,AST_BIN_OP_LT, counter_var, array_len);


    Ast *iterator = astDecl(iteratee,
            astUnaryOperator(static_array->type->ptr,
                AST_UN_OP_DEREF,
                parseCreateBinaryOp(cc,AST_BIN_OP_ADD, static_array, counter_var))
            );
    Ast *step = astUnaryOperator(astTypeCopy(ast_int_type),AST_UN_OP_PRE_INC,counter_var);

    cctrlTokenExpect(cc,')');
    Ast *forbody = parseBodyStatement(cc);
    listPrepend(forbody->stms,iterator);
    return astFor(counter,cond,step,forbody,NULL,NULL,NULL);
}

void parseAssertContainerHasFields(Cctrl *cc, AstType *size_field, 
                                   AstType *entries_field)
{
    if (!size_field) {
        cctrlRaiseException(cc,"Range for loop must be on a struct with both a 'size' and 'entries' property");
    }

    if (!astIsIntType(size_field)) {
        cctrlRaiseException(cc,"Range for loop struct's size field must be an int got: %s",
                astTypeToColorString(size_field));
    }

    if (!entries_field) {
        cctrlRaiseException(cc,"Range for loop must be on a struct with both a 'size' and 'entries' property");
    }

    if (entries_field->kind != AST_TYPE_POINTER && entries_field->kind != AST_TYPE_ARRAY) {
        cctrlRaiseException(cc,"'entries' field must be a pointer or array got '%s'",
                astTypeKindToString(entries_field->kind));
    }

    if (entries_field->ptr->kind == AST_TYPE_VOID) {
        cctrlRaiseException(cc,"cannot dereference void pointer");
    }
}

Ast *parseCreateForRange(Cctrl *cc, Ast *iteratee,
                         Ast *size_ref, Ast *entries_ref)
{
    AoStr *range_tmp_var = getRangeLoopIdx();
    Ast *counter_var = astLVar(astTypeCopy(ast_int_type),range_tmp_var->data,
                               range_tmp_var->len);
    Ast *counter = astDecl(counter_var,astI64Type(0));

    mapAddLen(cc->localenv,range_tmp_var->data,
                 range_tmp_var->len,counter_var);
    mapAdd(cc->localenv,iteratee->lname->data,iteratee);
    if (cc->tmp_locals) {
        listAppend(cc->tmp_locals,counter_var);
        listAppend(cc->tmp_locals,iteratee);
    }

    Ast *cond = parseCreateBinaryOp(cc,AST_BIN_OP_LT, counter_var, size_ref);
    Ast *iterator = astDecl(iteratee,
            astUnaryOperator(entries_ref->type->ptr,
                AST_UN_OP_DEREF,
                parseCreateBinaryOp(cc,AST_BIN_OP_ADD, entries_ref, counter_var))
            );
    Ast *step = astUnaryOperator(astTypeCopy(ast_int_type),AST_UN_OP_PRE_INC,counter_var);
    cctrlTokenExpect(cc,')');
    Ast *forbody = parseBodyStatement(cc);
    listPrepend(forbody->stms,iterator);
    return astFor(counter,cond,step,forbody,NULL,NULL,NULL);
}

Ast *parseRangeLoop(Cctrl *cc, Ast *iteratee) {
    cctrlTokenGet(cc);
    Ast *container = parseExpr(cc,16);

    if (container->kind == AST_LVAR) {
        if (container->type->kind == AST_TYPE_POINTER) {
            if (container->type->ptr->kind != AST_TYPE_CLASS) {
                cctrlRaiseException(cc,"pointer '%s' has no fields; range requires 'I64 size' and '<type> *entries'",
                        astLValueToString(container, 0));
            }

            AstType *size_field = mapGetLen(container->type->ptr->fields, str_lit("size"));
            AstType *entries_field = mapGetLen(container->type->ptr->fields, str_lit("entries"));

            parseAssertContainerHasFields(cc,size_field,entries_field);

            Ast *deref = astUnaryOperator(container->type->ptr,
                                          AST_UN_OP_DEREF,
                                          container);
            Ast *size_ref = astClassRef(size_field,deref,"size");
            Ast *entries_ref = astClassRef(entries_field,deref,"entries");

            if (iteratee->type->kind == AST_TYPE_AUTO) {
                AstType *deref_type = entries_field->ptr;
                iteratee->type = deref_type;
            }

            return parseCreateForRange(cc, iteratee, size_ref, entries_ref);
        } else if (container->type->kind == AST_TYPE_ARRAY) {
            return parseDesugarArrayLoop(cc,iteratee,container);
        } else {
            cctrlRaiseException(cc,"can only range over arrays and pointers");
        }
    } else if (container->kind == AST_CLASS_REF) {
        Map *fields = NULL;
        if (container->type->kind == AST_TYPE_POINTER) {
            fields = container->type->ptr->fields;
        } else if (container->type->kind == AST_TYPE_ARRAY) {
            return parseDesugarArrayLoop(cc,iteratee,container);
        } else {
            fields = container->type->fields;
        }

        AstType *size_field = mapGetLen(fields, str_lit("size"));
        AstType *entries_field = mapGetLen(fields, str_lit("entries"));

        parseAssertContainerHasFields(cc,size_field,entries_field);

        Ast *deref = astUnaryOperator(container->type->ptr,AST_UN_OP_DEREF,container);
        Ast *size_ref = astClassRef(size_field,deref,"size");
        Ast *entries_ref = astClassRef(entries_field,deref,"entries");

        if (iteratee->type->kind == AST_TYPE_AUTO) {
            AstType *deref_type = entries_ref->type;
            iteratee->type = deref_type;
        }

        return parseCreateForRange(cc, iteratee, size_ref, entries_ref);
    }
    cctrlRaiseException(cc,"Can only handle lvars, arrays and class references at this time got: %s %s",
                astKindToString(container->kind), astToString(container));
}

/* Either parse the initialiser or a range loop. Range loop is experimental */
Ast *parseForLoopInitialiser(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    if (tokenPunctIs(tok,';')) {
        return NULL;
    }
    cctrlTokenRewind(cc);
    
    tok = cctrlTokenPeek(cc);
    if (!tok) {
        return NULL;
    }

    if (parseIsTypeStart(cc,tok)) {
        AstType *type = parseDeclSpec(cc);
        if (parseWantsCDeclarator(cc)) {
            /* `for (int (*r)[3] = grid; ...)` */
            Lexeme *dname;
            type = parseCDeclarator(cc, type, &dname, NULL);
            tok = dname;
            if (!tok) {
                cctrlRaiseException(cc,"expected a name in the for initialiser");
            }
        } else {
            tok = cctrlTokenGet(cc);
        }
        if (tok->tk_type != TK_IDENT) {
            cctrlRaiseException(cc,"expected Identifier got: %s",
                    lexemeToString(tok)); 
        }

        /* We have a for loop variable */
        Ast *init_var = astLVar(type,tok->start,tok->len);

        /* can be : for an auto loop or ';' for a normal loop */
        tok = cctrlTokenPeek(cc); 
        if (!mapAddOrErr(cc->localenv,init_var->lname->data,init_var)) {
            cctrlRaiseException(cc,"variable `%s` already declared!",
                    astLValueToString(init_var,0));
        }
        
        /* For this to work the type must have:
         * 1) a pointer called entries 
         * 2) a size value that must be an integer */
        if (tokenPunctIs(tok,':')) {
            return parseRangeLoop(cc,init_var);
        } else if (tokenPunctIs(tok, '=')) {
            if (cc->tmp_locals) {
                listAppend(cc->tmp_locals, init_var);
            }
            Ast *ast = parseVariableInitialiser(cc,init_var,PUNCT_TERM_SEMI|PUNCT_TERM_COMMA);
            if (type->kind == AST_TYPE_AUTO) {
                parseAssignAuto(cc,ast);
            }
            return ast;
        }
    }
    return parseStatement(cc);
}

Ast *parseForStatement(Cctrl *cc) {
    Ast *forinit, *forcond, *forstep, *forbody;
    AoStr *for_begin, *for_end, *for_middle,
          *prev_begin, *prev_end;
    cctrlTokenExpect(cc,'(');

    prev_begin = cc->tmp_loop_begin;
    prev_end = cc->tmp_loop_end;

    for_begin = astMakeLabel();
    for_middle = astMakeLabel();
    for_end = astMakeLabel();

    cc->tmp_loop_begin = for_middle;
    cc->tmp_loop_end = for_end;

    cc->localenv = cctrlCreateAstMap(cc);
    forinit = parseForLoopInitialiser(cc);
    //parseOptDeclOrStmt(cc);

    if (forinit && forinit->kind == AST_FOR) {
        forinit->for_begin = for_begin;
        forinit->for_middle = for_middle;
        forinit->for_end = for_end;
        cc->localenv = cc->localenv->parent;
        cc->tmp_loop_begin = prev_begin;
        cc->tmp_loop_end = prev_end;
        return forinit;
    }

    forcond = parseOptExpr(cc);
    if (tokenPunctIs(cctrlTokenPeek(cc), ')')) {
        forstep = NULL;
    } else {
        forstep = parseCommaExpr(cc);
    }
    cctrlTokenExpect(cc,')');

    Lexeme *peek = cctrlTokenPeek(cc);
    if (peek == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input");
    }
    if (!parseValidPostControlFlowToken(peek)) {
        cctrlRaiseException(cc,"Unexpected %s `%.*s` while parsing for loop body", 
                lexemeTypeToString(peek->tk_type), peek->len, peek->start);
    }
    forbody = parseBodyStatement(cc);
    /* Go back up */
    cc->localenv = cc->localenv->parent;
    cc->tmp_loop_begin = prev_begin;
    cc->tmp_loop_end = prev_end;
    return astFor(forinit,forcond,forstep,forbody,for_begin,for_middle,for_end);
}

Ast *parseWhileStatement(Cctrl *cc) {
    Ast *whilecond, *whilebody;
    AoStr *while_begin, *while_end,
          *prev_begin, *prev_end;
    cctrlTokenExpect(cc,'(');

    prev_begin = cc->tmp_loop_begin;
    prev_end = cc->tmp_loop_end;

    while_begin = astMakeLabel();
    while_end = astMakeLabel();
    cc->tmp_loop_begin = while_begin;
    cc->tmp_loop_end = while_end;

    cc->localenv = cctrlCreateAstMap(cc);
    whilecond = parseCommaExpr(cc);
    cctrlTokenExpect(cc,')');

    Lexeme *peek = cctrlTokenPeek(cc);
    if (peek == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input");
    }
    if (!parseValidPostControlFlowToken(peek)) {
        cctrlRaiseException(cc,"Unexpected %s `%.*s` while parsing while loop body", 
                lexemeTypeToString(peek->tk_type), peek->len, peek->start);
    }

    whilebody = parseBodyStatement(cc);
    cc->localenv = cc->localenv->parent;
    cc->tmp_loop_begin = prev_begin;
    cc->tmp_loop_end = prev_end;
    return astWhile(whilecond,whilebody,while_begin, while_end);
}

Ast *parseDoWhileStatement(Cctrl *cc) {
    Ast *whilecond, *whilebody;
    Lexeme *tok;
    AoStr *while_begin, *while_end,
          *prev_begin, *prev_end;
    

    prev_begin = cc->tmp_loop_begin;
    prev_end = cc->tmp_loop_end;

    while_begin = astMakeLabel();
    while_end = astMakeLabel();
    cc->tmp_loop_begin = while_begin;
    cc->tmp_loop_end = while_end;

    cc->localenv = cctrlCreateAstMap(cc);

    Lexeme *peek = cctrlTokenPeek(cc);
    if (peek == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input");
    }
    if (!parseValidPostControlFlowToken(peek)) {
        cctrlRewindUntilStrMatch(cc,peek->start,peek->len,NULL);
        cctrlRaiseException(cc,"Unexpected %s `%.*s` while parsing do while loop body", 
                lexemeTypeToString(peek->tk_type), peek->len, peek->start);
    }


    whilebody = parseBodyStatement(cc);
    
    tok = cctrlTokenGet(cc);

    if (tok->tk_type != TK_KEYWORD && tok->i64 != KW_WHILE) {
        cctrlRaiseException(cc,"Expected keyword 'while'");
    }

    cctrlTokenExpect(cc, '(');
    whilecond = parseCommaExpr(cc);
    cctrlTokenExpect(cc,')');
    cctrlTokenExpect(cc,';');
    cc->localenv = cc->localenv->parent;
    cc->tmp_loop_begin = prev_begin;
    cc->tmp_loop_end = prev_end;
    return astDoWhile(whilecond,whilebody,while_begin, while_end);
}

Ast *parseBreakStatement(Cctrl *cc) {
    if (cc->tmp_loop_end == NULL) {
        cctrlRaiseException(cc,"Floating break, not inside a breakable statement");
    }
    Ast *ast;
    if (cc->sub_end_label && cc->tmp_loop_end == cc->sub_end_label) {
        /* In a sub-switch `break` runs the code after `end:` */
        ast = astBreak(cc->sub_end_label);
        ast->flags |= AST_FLAG_BREAK_TO_LABEL;
    } else {
        ast = astBreak(cc->tmp_loop_end);
    }
    cctrlTokenExpect(cc,';');
    return ast;
}

Ast *parseContinueStatement(Cctrl *cc) {
    if (cc->tmp_loop_begin == NULL) {
        cctrlRaiseException(cc,"Floating continue, not inside a loop");
    }
    Ast *ast = astContinue(cc->tmp_loop_begin);
    cctrlTokenExpect(cc,';');
    return ast;
}

Ast *parseReturnStatement(Cctrl *cc) {
    Ast *retval = parseCommaExpr(cc);
    AstType *check;
    cctrlTokenExpect(cc,';');
    /* A best attempt at trying to get the return type of a function */
    if (cc->tmp_rettype->kind == AST_TYPE_AUTO) {
        cc->tmp_rettype = parseReturnAuto(cc,retval);
    }

    Ast *maybe_fn = findFunctionDecl(cc,cc->tmp_fname->data,cc->tmp_fname->len);

    if (retval) check = retval->type;
    else        check = ast_void_type;

    if (check->kind == AST_TYPE_VOID && maybe_fn->type->rettype->kind == AST_TYPE_VOID) {
        return astReturn(retval,cc->tmp_rettype);
    }

    AstType *ok = astTypeCheck(cc->tmp_rettype,retval,'\0');
    if (!ok) {
        Ast *func = mapGet(cc->global_env, cc->tmp_fname->data);
        typeCheckReturnTypeWarn(cc,func,check,retval);
    }
    /* An int and a float come back in different registers. */
    if (retval && retval->type &&
        ((astIsFloatType(retval->type) && astIsIntType(cc->tmp_rettype)) ||
         (astIsIntType(retval->type) && astIsFloatType(cc->tmp_rettype)) ||
         (cc->tmp_rettype->is_bool && !retval->type->is_bool)))
    {
        retval = astCast(retval,cc->tmp_rettype);
    }
    return astReturn(retval,cc->tmp_rettype);
}

/* TempleOS-strict `try { ... } catch <stmt>`. The catch handler is a
 * single statement (often `{...}` so braces still work via the
 * normal block-statement path) and does NOT bind the thrown value -
 * read it via the global `Fs->except_ch`. */
Ast *parseTryStatement(Cctrl *cc) {
    cctrlTokenExpect(cc,'{');
    Ast *try_body = parseCompoundStatement(cc);
    Lexeme *tok = cctrlTokenPeek(cc);
    if (!tok) {
        cctrlRaiseException(cc,
            "Expected `catch` after `try { ... }`, got end of input");
    }
    if (tok->tk_type != TK_KEYWORD || tok->i64 != KW_CATCH) {
        cctrlRaiseException(cc,
            "Expected `catch` after `try { ... }`, got `%.*s`",
            tok->len, tok->start);
    }
    cctrlTokenGet(cc);  /* consume `catch` */
    Ast *catch_body = parseStatement(cc);
    return astTry(try_body, catch_body);
}

/* `throw(expr);` - the expression yields a u64 (commonly a multi-
 * char constant like `'BlkDev'` which the lexer packs into 8 bytes
 * via TK_CHAR_CONST). The runtime stashes it into `Fs->except_ch`
 * and longjmps to the nearest enclosing catch. */
Ast *parseThrowStatement(Cctrl *cc) {
    cctrlTokenExpect(cc,'(');
    Ast *value = parseExpr(cc,16);
    cctrlTokenExpect(cc,')');
    cctrlTokenExpect(cc,';');
    return astThrow(value);
}

void parseRaiseCaseException(Cctrl *cc, Ast *case_expr) {
    cctrlRewindUntilStrMatch(cc,str_lit("case"),NULL);
    char *exp = astLValueToString(case_expr,0);
    char *type = astTypeToString(case_expr->type);
    char *suggestion = mprintf("Invalid use of type %s", type);
    cctrlRaiseExceptionFromTo(cc, suggestion, 'c', ':', "`case` must be followed by an integer constant got - %s", exp);
}

Ast *parseCaseLabel(Cctrl *cc, Lexeme *tok) {
    if (cc->tmp_case_list == NULL) {
        cctrlRaiseException(cc,"unexpected 'case' found");
    }
    Ast *case_, *prev, *case_expr = NULL;
    Lexeme *peek;
    AoStr *label;
    /* s64: a case value may need all 64 bits */
    s64 begining,end;
    int ok = 1;

    peek = cctrlTokenPeek(cc);
    if (tokenPunctIs(peek,':')) {
        if (vecEmpty(cc->tmp_case_list)) {
            begining = 0;
        } else {
            prev = cc->tmp_case_list->entries[cc->tmp_case_list->size - 1];
            begining = prev->case_end+1;
        }
        label = astMakeLabel();
    } else {
        case_expr = parseExpr(cc,16);
        begining = evalIntConstExprOrErr(case_expr, &ok);
        if (!ok) {
            if (cc->flags & CCTRL_PASTE_DEFINES && case_expr->kind == AST_LVAR) {
                label = case_expr->lname;
            } else {
                parseRaiseCaseException(cc,case_expr);
            }
        } else {
            label = astMakeLabel();
        }
    }

    tok = cctrlTokenPeek(cc);

    /* We're not doing label to label for transpilation */
    if (tokenPunctIs(tok,TK_ELLIPSIS)) {
        cctrlTokenGet(cc);
        case_expr = parseExpr(cc,16);
        ok = 1;
        end = evalIntConstExprOrErr(case_expr, &ok);
        cctrlTokenExpect(cc,':');
        if (begining > end) {
            cctrlRewindUntilStrMatch(cc,str_lit("case"),NULL);
            char *suggestion = mprintf("Swap the conditions around `case %lld ... %lld: `",(long long)end,(long long)begining);
            cctrlRaiseExceptionFromTo(cc, suggestion, 'c', ':', " Condition is in the wrong order '%lld' must be lower than '%lld'",
                    (long long)begining, (long long)end);
        }
    } else {
        cctrlTokenExpect(cc,':');
        end = begining;
    }

    List *stmts = astListNew();
    peek = cctrlTokenPeek(cc);

    if (!ok && cc->flags & CCTRL_PASTE_DEFINES) {
        case_ = astCase(label,begining,end,stmts);
        case_->type = ast_void_type;
    } else {
        case_ = astCase(label,begining,end,stmts);
        assertUniqueSwitchCaseLabels(cc,cc->tmp_case_list,case_);
    }

    vecPush(cc->tmp_case_list,case_);

    do {
        Ast *stmt = parseStatement(cc);
        if (stmt && stmt->kind != AST_CASE && stmt->kind != AST_DEFAULT) {
            listAppend(stmts,stmt);
        }
        /* HolyC ends a case at a `{...}` block; in C the case runs on
         * to the next label */
        if ((stmt->kind == AST_COMPOUND_STMT &&
             !(cc->flags & CCTRL_C_SOURCE)) || stmt->kind == AST_CASE ||
                stmt->kind == AST_DEFAULT || stmt->kind == AST_BREAK || stmt->kind == AST_RETURN
                || stmt->kind == AST_GOTO) break;
        peek = cctrlTokenPeek(cc);
   
        /* @Bug - Something is afoot, this ensures we don't go on forever
         * parsing if there isn't a break and the case is a fall through...
         * feels as though we could go on and just ommit the case. Which would
         * avoid the call to `astCasesCompress()`? */
        if (tokenPunctIs(peek,'}')) break;
    } while (1);

    return case_;
}

Ast *parseDefaultStatement(Cctrl *cc) {
    cctrlTokenExpect(cc,':');
    if (cc->sub_end_label) {
        cctrlRaiseException(cc, "`default:` between `start:` and `end:` is "
                                "not supported; put it outside the sub-switch");
    }
    if (cc->tmp_default_case) {
        cctrlRaiseException(cc,"Duplicate default case");
    }
    Lexeme *peek;
    List *stmts = astListNew();
    AoStr *default_label = astMakeLabel();
    /* set here so this is non-null for the next call to parseStatement */
    cc->tmp_default_case = astDefault(default_label,stmts);
    /* Where it sits among the cases: control falls into it from the
     * case before and out of it into the case after */
    cc->tmp_default_case->case_begin =
        cc->tmp_case_list ? (s64)cc->tmp_case_list->size : 0;

    do {
        Ast *stmt = parseStatement(cc);
        if (stmt && stmt->kind != AST_CASE) {
            listAppend(stmts,stmt);
        }
        if ((stmt->kind == AST_COMPOUND_STMT &&
             !(cc->flags & CCTRL_C_SOURCE)) || stmt->kind == AST_CASE || stmt->kind == AST_BREAK || stmt->kind == AST_RETURN
                || stmt->kind == AST_GOTO) break;
        peek = cctrlTokenPeek(cc);
        if (tokenPunctIs(peek,'}')) break;
    } while (1);

    return cc->tmp_default_case;
}

static int parseNextIsCaseOrEnd(Cctrl *cc) {
    Lexeme *p = cctrlTokenPeek(cc);
    if (!p || tokenPunctIs(p, '}')) return 1;
    if (p->tk_type == TK_KEYWORD &&
        (p->i64 == KW_CASE || p->i64 == KW_DEFAULT)) return 1;
    return 0;
}

/* TempleOS sub-switch. In
 *
 *   start: "[";  case 4: "Four"; break;  case 5: "Five"; break;
 *   end:   "]";  break;
 *
 * reaching case 4 or 5 runs the code after `start:` first, and their
 * `break` runs the code after `end:`. Each of those cases is entered by
 * a jump to the start code, which then tests the value again and jumps
 * to the case's own code; the end code follows the last of them. */
static Ast *parseSubSwitch(Cctrl *cc, int is_start) {
    cctrlTokenExpect(cc, ':');
    if (is_start) {
        if (cc->sub_end_label) {
            cctrlRaiseException(cc, "A sub-switch `start:` inside another "
                                    "is not supported");
        }
        cc->sub_start_label = astMakeLabel();
        cc->sub_end_label = astMakeLabel();
        cc->sub_start_stmts = astListNew();
        cc->sub_first_case = (int)cc->tmp_case_list->size;
        while (!parseNextIsCaseOrEnd(cc)) {
            Ast *s = parseStatement(cc);
            if (s) listAppend(cc->sub_start_stmts, s);
        }
        cc->sub_saved_break = cc->tmp_loop_end;
        cc->tmp_loop_end = cc->sub_end_label;
        cc->sw_tmp_used = 1;
        return astLabel(astMakeLabel());
    }

    if (!cc->sub_end_label) {
        cctrlRaiseException(cc, "`end:` without a `start:` in this switch");
    }
    AoStr *start_label = cc->sub_start_label, *end_label = cc->sub_end_label;
    cc->tmp_loop_end = cc->sub_saved_break;
    cc->sub_start_label = cc->sub_end_label = NULL;

    int first = cc->sub_first_case, last = (int)cc->tmp_case_list->size - 1;
    if (last < first) {
        cctrlRaiseException(cc, "A sub-switch needs a `case` between "
                                "`start:` and `end:`");
    }

    /* The end code: up to the `break` (or `return`, `goto`) that ends it */
    List *end_stmts = astListNew();
    while (!parseNextIsCaseOrEnd(cc)) {
        Ast *s = parseStatement(cc);
        if (!s) continue;
        listAppend(end_stmts, s);
        if (s->kind == AST_BREAK || s->kind == AST_RETURN ||
            s->kind == AST_GOTO) break;
    }

    int n = last - first + 1;
    AoStr **body = (AoStr **)malloc(sizeof(AoStr *) * n);
    for (int i = 0; i < n; i++) body[i] = astMakeLabel();

    for (int i = first; i <= last; i++) {
        Ast *c = (Ast *)cc->tmp_case_list->entries[i];
        List *stmts = astListNew();
        listAppend(stmts, astGoto(aoStrDup(start_label)));
        if (i == first) {
            listAppend(stmts, astLabel(aoStrDup(start_label)));
            listForEach(cc->sub_start_stmts) listAppend(stmts, it->value);
            for (int j = first; j <= last; j++) {
                Ast *cj = (Ast *)cc->tmp_case_list->entries[j];
                int err = 0;
                Ast *test;
                if (cj->case_begin == cj->case_end) {
                    test = astBinaryOp(AST_BIN_OP_EQ, cc->sw_tmp,
                                       astI64Type(cj->case_begin), &err);
                } else {
                    test = astBinaryOp(AST_BIN_OP_LOG_AND,
                        astBinaryOp(AST_BIN_OP_GE, cc->sw_tmp,
                                    astI64Type(cj->case_begin), &err),
                        astBinaryOp(AST_BIN_OP_LE, cc->sw_tmp,
                                    astI64Type(cj->case_end), &err), &err);
                }
                listAppend(stmts, astIf(test,
                            astGoto(aoStrDup(body[j - first])), NULL));
            }
        }
        listAppend(stmts, astLabel(aoStrDup(body[i - first])));
        listForEach(c->case_asts) listAppend(stmts, it->value);
        if (i < last) {
            /* falling off the end runs on into the next case's code */
            listAppend(stmts, astGoto(aoStrDup(body[i - first + 1])));
        } else {
            listAppend(stmts, astLabel(aoStrDup(end_label)));
            listForEach(end_stmts) listAppend(stmts, it->value);
        }
        c->case_asts = stmts;
    }
    free(body);
    cc->sub_start_stmts = NULL;
    return astLabel(astMakeLabel());
}

Ast *parseSwitchStatement(Cctrl *cc) {
    Ast *cond, *tmp, *original_default_label;
    Lexeme *peek;
    Vec *original_cases;
    AoStr *end_label,*tmp_name,*original_break;
    int switch_bounds_checked = 1;
    char terminating_char = ')';

    peek = cctrlTokenPeek(cc);

    if (!tokenPunctIs(peek,'[') && !tokenPunctIs(peek, '(')) {
        cctrlRaiseException(cc,"Switch '(' or '[' expected got: %s",
                lexemeToString(peek));
    }

    /* Walk past and set the expected terminting character */
    if (peek->i64 == '[') {
        switch_bounds_checked = 0;
        terminating_char = ']';
    }

    cctrlTokenGet(cc);
    cond = parseExpr(cc,16);
    if (!astIsIntType(cond->type)) {
        cctrlRaiseException(cc,"Switch can only have int's at this time");
    }
    cctrlTokenExpect(cc,terminating_char);

    original_break = cc->tmp_loop_end;
    original_default_label = cc->tmp_default_case;
    original_cases = cc->tmp_case_list;

    cc->tmp_case_list = astVecNew();
    cc->tmp_default_case = NULL;

    end_label = astMakeLabel();

    /* this is the current label */
    cc->tmp_loop_end = end_label;

    tmp_name = astMakeTmpName();

    tmp = astLVar(cond->type, tmp_name->data, tmp_name->len);
    listAppend(cc->tmp_locals,tmp);

    /* A switch inside has its own sub-switch, if any */
    Ast *saved_sw_tmp = cc->sw_tmp;
    int saved_sw_tmp_used = cc->sw_tmp_used;
    AoStr *saved_start = cc->sub_start_label, *saved_end = cc->sub_end_label;
    List *saved_start_stmts = cc->sub_start_stmts;
    int saved_first = cc->sub_first_case;
    AoStr *saved_sub_break = cc->sub_saved_break;
    cc->sw_tmp = tmp;
    cc->sw_tmp_used = 0;
    cc->sub_start_label = cc->sub_end_label = NULL;
    cc->sub_start_stmts = NULL;

    parseStatement(cc);
    aoStrRelease(tmp_name);

    if (cc->sub_end_label) {
        cctrlRaiseException(cc, "`start:` without its `end:` in a switch");
    }
    if (cc->sw_tmp_used) {
        /* The sub-switch tests the value again: keep it */
        cond = astDecl(tmp, cond);
        cond->type = tmp->type;
    }
    cc->sw_tmp = saved_sw_tmp;
    cc->sw_tmp_used = saved_sw_tmp_used;
    cc->sub_start_label = saved_start;
    cc->sub_end_label = saved_end;
    cc->sub_start_stmts = saved_start_stmts;
    cc->sub_first_case = saved_first;
    cc->sub_saved_break = saved_sub_break;

    Ast *switch_ast = astSwitch(
        cond,
        cc->tmp_case_list,
        cc->tmp_default_case,
        end_label,
        switch_bounds_checked
    );

    cc->tmp_loop_end = original_break;
    cc->tmp_case_list = original_cases;
    cc->tmp_default_case = original_default_label;
    return switch_ast;
}

/* Concatinate the label of the goto with the name of the function 
 * currently being parsed to be able to have uniqe goto labels  */
AoStr *createFunctionLevelGotoLabel(Cctrl *cc, Lexeme *tok) {
    AoStr *label = aoStrNew();
    aoStrCatFmt(label,".%S_%.*s",cc->tmp_fname,tok->len,tok->start);
    return label;
}

Ast *parseStatement(Cctrl *cc) {
    Lexeme *tok, *peek;
    AoStr *label;
    Ast *ret, *ast;
    Map *env;
    tok = cctrlTokenGet(cc);

    if (tok == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input, expected a "
                "statement");
    }
    if (tokenPunctIs(tok, ';')) {
        /* The empty statement: `while (*p++);`, or a macro that
         * expanded to nothing */
        return astCompountStatement(listNew());
    }
    if (tok->tk_type == TK_KEYWORD) {
        switch (tok->i64) {
            case KW_IF:       return parseIfStatement(cc);
            case KW_FOR:      return parseForStatement(cc);
            case KW_WHILE:    return parseWhileStatement(cc);
            case KW_DO:       return parseDoWhileStatement(cc);
            case KW_RETURN:   return parseReturnStatement(cc);
            case KW_TRY:      return parseTryStatement(cc);
            case KW_THROW:    return parseThrowStatement(cc);
            case KW_SWITCH:   return parseSwitchStatement(cc);
            case KW_CASE:     return parseCaseLabel(cc,tok);
            case KW_DEFAULT:  return parseDefaultStatement(cc);
            case KW_BREAK:    return parseBreakStatement(cc);
            case KW_CONTINUE: return parseContinueStatement(cc);
            case KW_ASM: {
                /* Inline `asm { ... }` block as a statement. TempleOS
                 * lets functions splice raw asm directly into the body
                 * (no `Name::` wrapper inside). prsAsm's `parse_one`
                 * mode is the one-block-no-label path we need. */
                Lexeme *p = cctrlTokenPeek(cc);
                if (!tokenPunctIs(p,'{')) {
                    cctrlRaiseException(cc,
                        "Expected `{` after `asm`, got `%.*s`",
                        p ? p->len : 0, p ? p->start : "");
                }
                Ast *asm_block = prsAsm(cc, 1);
                listAppend(cc->asm_blocks, asm_block);
                return asm_block;
            }
            case KW_STATIC: {
                env = cc->localenv;
                /* The initialiser runs before the function does, so it
                 * sees no automatic variable; it does see the statics
                 * declared before it in the function: md4c's
                 * `static const struct {...} FOLD_MAP_LIST[] =
                 * { { FOLD_MAP_1, ... } }` */
                cc->localenv = NULL;
                {
                    Map *statics = mapNew(32, &map_ast_type);
                    if (cc->scope_maps) vecPush(cc->scope_maps, statics);
                    for (Map *m = env; m; m = m->parent) {
                        MapIter it;
                        mapIterInit(m, &it);
                        while (mapIterNext(&it)) {
                            Ast *v = it.node->value;
                            if (v && v->kind == AST_GVAR &&
                                !mapGetLen(statics, it.node->key,
                                           it.node->key_len)) {
                                mapAddLen(statics, it.node->key,
                                          it.node->key_len, v);
                            }
                        }
                    }
                    cc->localenv = statics;
                }

                AstType *type;
                static Lexeme static_fnptr_name;
                if (cc->flags & CCTRL_C_SOURCE) {
                    Lexeme *dname;
                    type = parseCDeclarator(cc, parseBaseDeclSpec(cc), &dname,
                                            NULL);
                    if (!dname) {
                        cctrlRaiseException(cc,"Expected a name after `static`");
                    }
                    static_fnptr_name = *dname;
                    tok = &static_fnptr_name;
                    goto static_named;
                }
                type = parseFullType(cc);
                if (parseWantsCDeclarator(cc)) {
                    /* `static I32 (*sp)[3];`: no HolyC spelling */
                    Lexeme *dname;
                    type = parseCDeclarator(cc, type, &dname, NULL);
                    if (!dname) {
                        cctrlRaiseException(cc,"Expected a name after `static`");
                    }
                    static_fnptr_name = *dname;
                    tok = &static_fnptr_name;
                    goto static_named;
                }
                tok = cctrlTokenGet(cc);

                if (tokenPunctIs(tok,'(') &&
                    tokenPunctIs(cctrlTokenPeek(cc),'*') &&
                    cctrlTokenPeekBy(cc,1) &&
                    cctrlTokenPeekBy(cc,1)->tk_type == TK_IDENT)
                {
                    /* `static int (*fp)(int) = f;`, or an array of them */
                    char *fp_name;
                    int fp_len;
                    static_fnptr_name = *cctrlTokenPeekBy(cc,1);
                    type = parseFunctionPointerType(cc,&fp_name,&fp_len,type);
                    tok = &static_fnptr_name;
                }

                if (tok->tk_type != TK_IDENT) {
                    cctrlTokenRewind(cc);
                    cctrlRaiseException(cc,"Expected variable name following type declaration '%s' - '%s' <var_name>",
                            astTypeToString(type), astTypeToString(type));
                }
                type = parseArrayDimensions(cc,type);
static_named:;
                Ast *gvar_ast = astGVar(type,tok->start,tok->len,1);


                if (type->kind == AST_TYPE_ARRAY) {
                    ast = parseVariableInitialiser(cc,gvar_ast,
                            PUNCT_TERM_SEMI|PUNCT_TERM_COMMA);

                    cc->localenv = env;
                    mapAdd(env,gvar_ast->gname->data,gvar_ast);
                    ast->flags |= AST_FLAG_STATIC_LOCAL;
                    listAppend(cc->ast_list,ast);
                    return ast;
                }

                peek = cctrlTokenPeek(cc);
                if (tokenPunctIs(peek,'=')) {
                    ast = parseVariableInitialiser(cc,gvar_ast,
                            PUNCT_TERM_SEMI|PUNCT_TERM_COMMA);

                    if (type->kind == AST_TYPE_AUTO) {
                        gvar_ast->type = ast->declinit->type;
                        if (ast->declinit->kind == AST_STRING) {
                            /* @Leak: we've just lost the original string array
                             * that was parsed... or have we? Possibly not as it
                             * would exist on the declinit->type and we do not 
                             * change it */
                            gvar_ast->type = astMakePointerType(ast_u8_type);
                            gvar_ast->type->len = ast->declinit->type->len;
                        }
                    }

                    if (ast->declinit->kind == AST_ASM_FUNCALL ||
                        parseIsFunctionCall(ast->declinit))
                    {
                        cctrlRaiseException(cc,"'%s %s' must be a compile time "
                                "constant",
                                astTypeToColorString(gvar_ast->type),
                                astLValueToString(ast,0));
                    }
                } else {
                    cctrlTokenExpect(cc,';');
                    ast = astDecl(gvar_ast,NULL);
                }
                cc->localenv = env;
                mapAdd(env,gvar_ast->gname->data,gvar_ast);
                ast->flags |= AST_FLAG_STATIC_LOCAL;
                listAppend(cc->ast_list,ast);
                return ast;
            }

            case KW_GOTO: {
                if (cc->lock_depth) {
                    cctrlRaiseException(cc, "`goto` inside `lock { }` is "
                            "not allowed: the lock would not be given back");
                }
                tok = cctrlTokenGet(cc);
                if (tok == NULL) {
                    cctrlRaiseException(cc,
                            "Unexpected end of input after `goto`");
                }
                label = createFunctionLevelGotoLabel(cc,tok);
                ret = astGoto(label);
                cctrlTokenExpect(cc,';');
                return ret;
            }

            default: {
                cctrlTokenRewind(cc);
                cctrlRaiseException(cc,"Keyword '%.*s' cannot be used in this context",
                        tok->len,tok->start);
            }
        }
    }

    if (tok->tk_type == TK_CHAR_CONST) {
        return parseFloatingCharConst(cc,tok);
    }

    if (tok->tk_type == TK_STR) {
        cctrlTokenRewind(cc);
        /* HACK in holyc printf */
        return parseFunctionArguments(cc,"printf",6,';');
    }

    /* Hacked in goto label ;) */
    peek = cctrlTokenPeek(cc);
    if (tok->tk_type == TK_IDENT && tokenPunctIs(peek,'{') &&
        tok->len == 4 && !memcmp(tok->start, "lock", 4) &&
        !(cc->flags & CCTRL_C_SOURCE)) {
        /* TempleOS `lock { ... }`: the block runs holding the one lock
         * all lock blocks share. `goto` and labels are refused inside:
         * a jump could leave without giving the lock back */
        cctrlTokenGet(cc);
        cc->lock_depth++;
        Ast *body = parseCompoundStatement(cc);
        cc->lock_depth--;
        return astLock(body);
    }
    if (tok->tk_type == TK_IDENT && tokenPunctIs(peek,':') &&
        cc->tmp_case_list && !(cc->flags & CCTRL_C_SOURCE) &&
        ((tok->len == 5 && !memcmp(tok->start, "start", 5)) ||
         (tok->len == 3 && !memcmp(tok->start, "end", 3)))) {
        return parseSubSwitch(cc, tok->len == 5);
    }
    if (tok->tk_type == TK_IDENT && tokenPunctIs(peek,':')) {
        if (cc->lock_depth) {
            cctrlRaiseException(cc, "A label inside `lock { }` is not "
                                    "allowed");
        }
        label = createFunctionLevelGotoLabel(cc,tok);
        ret = astLabel(label);
        /* consume ':' */
        cctrlTokenExpect(cc,':');
        return ret;
    }

    if (tokenPunctIs(tok,'{')) {
        return parseCompoundStatement(cc);
    }

    if (tok->tk_type == TK_I64) {
        cctrlRaiseException(cc,"Floating integer constant '%ld' cannot be used in this context", tok->i64);
    } else if (tok->tk_type == TK_F64) {
        cctrlRaiseException(cc,"Floating integer constant '%f' cannot be used in this context", tok->f64);
    } else if (tok->tk_type == TK_PUNCT && (tok->i64 == ',')) {
        lexemePrint(tok);
        cctrlTokenRewind(cc);
        cctrlRaiseException(cc, "Floating '%c' cannot be used in this context", tok->i64);
    }

    cctrlTokenRewind(cc);
    ast = parseCommaExpr(cc);
    tok = cctrlTokenGet(cc);
    assertTokenIsTerminator(cc,tok,PUNCT_TERM_SEMI|PUNCT_TERM_COMMA);
    return ast;
}

Ast *parseDeclOrStatement(Cctrl *cc) {
    Lexeme *tok = cctrlTokenPeek(cc);
    if (!tok) {
        return NULL;
    }
    if (parseIsTypeStart(cc,tok)) {
        return parseDecl(cc);
    }
    return parseStatement(cc);
}

/* Put back the struct/union tags that blocks deeper than `depth` hid */
static void parseRestoreTags(Cctrl *cc, int depth) {
    while (!listEmpty(cc->tag_shadows)) {
        TagShadow *ts = (TagShadow *)cc->tag_shadows->prev->value;
        if (ts->depth <= depth) break;
        mapAdd(ts->env, ts->tag, ts->outer);
        listPop(cc->tag_shadows);
        free(ts);
    }
}

void parseCompoundStatementInternal(Cctrl *cc, Ast *body) {
    Ast *stmt = NULL;
    Ast *var = NULL;
    AstType *base_type, *type, *next_type;
    Lexeme *tok, *varname, *peek;
    Map *block_scope = cctrlCreateAstMap(cc);
    cc->localenv = block_scope;
    tok = NULL;
    int tag_depth = cc->tag_depth++;
    u64 enum_mark = cc->enum_shadow ? cc->enum_shadow->size : 0;

    /* Per-statement recovery point hoisted to the function frame
     * so the jmp_buf has a stable address across iterations. A
     * longjmp here lands at the top of the iteration's body via
     * the setjmp check below; we restore the block's scope (in
     * case a half-parsed nested block left us in a child) and
     * resync the token stream to the next `;` or `}`. The outer
     * recovery (toplevel decl) is reinstated when this function
     * returns so the caller's failure mode is unchanged. */
    jmp_buf stmt_recovery;
    jmp_buf *outer_recovery = cc->current_recovery;
    cc->current_recovery = &stmt_recovery;

    tok = cctrlTokenPeek(cc);

    while (tok && !tokenPunctIs(tok, '}')) {
        /* Snapshot the tail of body->stms and cc->tmp_locals
         * *before* attempting the next statement. If the parse
         * longjmps mid-way, half-built nodes may already have
         * been appended; truncate back to these saved tails so
         * the recovered block has only the statements that
         * actually parsed cleanly. Allocations themselves leak
         * into the arena (freed at end of compilation), but the
         * AST no longer points at them. */
        List *volatile body_tail = (body && body->stms) ? body->stms->prev
                                                        : NULL;
        List *volatile locals_tail = cc->tmp_locals ? cc->tmp_locals->prev
                                                    : NULL;

        if (setjmp(stmt_recovery) != 0) {
            cc->localenv = block_scope;
            if (body && body->stms && body_tail) {
                body_tail->next = body->stms;
                body->stms->prev = body_tail;
            }
            if (cc->tmp_locals && locals_tail) {
                locals_tail->next = cc->tmp_locals;
                cc->tmp_locals->prev = locals_tail;
            }
            cctrlSyncStatement(cc);
            tok = cctrlTokenPeek(cc);
            continue;
        }

        if (tokenKwIs(tok, KW_TYPEDEF)) {
            cctrlTokenGet(cc);
            parseTypedef(cc);
            tok = cctrlTokenPeek(cc);
            continue;
        }

        if (tokenKwIs(tok, KW_STATIC_ASSERT)) {
            cctrlTokenGet(cc);
            parseStaticAssert(cc);
            tok = cctrlTokenPeek(cc);
            continue;
        }

        if (parseIsTypeStart(cc,tok)) {
            base_type = parseBaseDeclSpec(cc);
            /* `struct T { ... };` / `enum { A, B };` declare no variable */
            if (tokenPunctIs(cctrlTokenPeek(cc), ';')) {
                cctrlTokenGet(cc);
                tok = cctrlTokenPeek(cc);
                continue;
            }
            while (1) {
                next_type = parsePointerType(cc,base_type);
                int pinned_kind;
                AoStr *pinned_reg;
                parseRegModifier(cc, &pinned_kind, &pinned_reg);
                peek = cctrlTokenPeek(cc);

                if (parseWantsCDeclarator(cc)) {
                    Lexeme *dname;
                    type = parseCDeclarator(cc, next_type, &dname, NULL);
                    if (!dname) {
                        cctrlRaiseException(cc,"Expected type declaration with identifer got '%.*s' - should be"ESC_BLUE" '%s "ESC_RESET ESC_BOLD"<var_name>'",
                                peek->len, peek->start, astTypeToString(next_type));
                    }
                    if (type->kind == AST_TYPE_FUNC && type->c_fn_object) {
                        /* `int f(char *);` in a block: a prototype */
                        if (!mapGetLen(cc->global_env, dname->start, dname->len)) {
                            AstType *fty = parseMakePointerType(type);
                            Ast *proto = astFunction(fty, dname->start,
                                    dname->len, fty->params, NULL, NULL,
                                    fty->has_var_args);
                            proto->kind = AST_FUN_PROTO;
                            mapAdd(cc->global_env, proto->fname->data, proto);
                        }
                        tok = cctrlTokenGet(cc);
                        if (tokenPunctIs(tok, ',')) continue;
                        if (tokenPunctIs(tok, ';')) break;
                        cctrlRaiseException(cc,"Expected `,` or `;` after the prototype of `%.*s`",
                                dname->len, dname->start);
                    }
                    if (type->kind == AST_TYPE_FUNC) {
                        var = astFunctionPtr(type, dname->start, dname->len,
                                             type->params);
                        mapAdd(cc->localenv, var->fname->data, var);
                    } else {
                        var = astLVar(type, dname->start, dname->len);
                        var->line = dname->line;
                        var->col = dname->col;
                        var->pinned_kind = pinned_kind;
                        var->pinned_reg = pinned_reg;
                        if (!mapAddOrErr(cc->localenv,var->lname->data,var)) {
                            cctrlRaiseException(cc,"variable `%s` already declared",
                                    astLValueToString(var,0));
                        }
                    }
                } else if (!tokenPunctIs(peek,'(')) {
                    /* A normal variable */
                    varname = cctrlTokenGet(cc);
                    if (varname->tk_type != TK_IDENT) {
                        cctrlTokenRewind(cc);
                        cctrlRaiseException(cc,"Expected type declaration with identifer got '%.*s' - should be"ESC_BLUE" '%s "ESC_RESET ESC_BOLD"<var_name>'",
                                peek->len, peek->start, astTypeToString(next_type));
                        break;
                    }
                    type = parseArrayDimensions(cc,next_type);
                    var = astLVar(type,varname->start,varname->len);
                    var->line = varname->line;
                    var->col = varname->col;
                    var->pinned_kind = pinned_kind;
                    var->pinned_reg = pinned_reg;
                    if (!mapAddOrErr(cc->localenv,var->lname->data,var)) {
                        cctrlRewindUntilStrMatch(cc,var->lname->data,var->lname->len,NULL);
                        cctrlRaiseException(cc,"variable `%s` already declared",
                                astLValueToString(var,0));
                    }
                } else {
                    cctrlTokenGet(cc);
                    var = parseFunctionPointer(cc,next_type);
                    mapAdd(cc->localenv,var->kind == AST_LVAR
                           ? var->lname->data : var->fname->data,var);
                }

                if (cc->tmp_locals) {
                    listAppend(cc->tmp_locals, var);
                }

                stmt = parseVariableInitialiser(cc,var,PUNCT_TERM_COMMA|PUNCT_TERM_SEMI);
                if (next_type->kind == AST_TYPE_AUTO) {
                    parseAssignAuto(cc,stmt);
                }

                if (stmt) {
                    listAppend(body->stms,stmt);
                }
                cctrlTokenRewind(cc);
                tok = cctrlTokenGet(cc);

                if (tokenPunctIs(tok, ',')) {
                    continue;
                } else if (tokenPunctIs(tok,';')) {
                    break;
                } else {
                    cctrlRaiseException(cc,"Unexpected %s `%.*s` while parsing statement, perhaps you meant to terminate the declaration with `;`?",
                            lexemeTypeToString(tok->tk_type), tok->len,tok->start);
                }
            }
        } else { 
            if ((stmt = parseStatement(cc)) != NULL) {
                if (stmt->kind == AST_DECL && stmt->declvar->kind == AST_GVAR) {
                    tok = cctrlTokenPeek(cc);
                    continue;
                }
                listAppend(body->stms,stmt);
            } else {
                break;
            }
        }
        tok = cctrlTokenPeek(cc);
    }
    cc->current_recovery = outer_recovery;
    cc->localenv = cc->localenv->parent;
    parseRestoreTags(cc, tag_depth);
    cc->tag_depth = tag_depth;
    parseEnumScopeRestore(cc, enum_mark);
    cctrlTokenExpect(cc,'}');
    cctrlTokenPeek(cc);
}

Ast *parseCompoundStatement(Cctrl *cc) {
    List *stmts = astListNew();
    Ast *ast_compound = astCompountStatement(stmts);
    parseCompoundStatementInternal(cc, ast_compound);
    return ast_compound;
}

/* ---- "non-void function falls off the end" analysis ----
 *
 * `astStmtFallsThrough` answers: can control flow run off the end of
 * `s` (i.e. reach the next statement) rather than diverting via
 * return/throw/goto/infinite-loop? A non-void function whose body falls
 * through can return an undefined value, which is almost always a
 * missing `return`. The analysis is deliberately conservative -
 * anything it can't model returns "falls through" only when that's the
 * safe assumption, so we under-warn rather than cry wolf. */

static int astIsConstTrueCond(Ast *c) {
    /* `while(1)` / `for(;1;)` / `for(;;)` style infinite loops. */
    return c && c->kind == AST_LITERAL && c->type &&
           c->type->kind == AST_TYPE_INT && c->i64 != 0;
}

/* Does `s` contain a `break` that targets the *enclosing* loop/switch
 * (i.e. not one captured by a nested loop/switch of its own)? */
static int astStmtHasBreak(Ast *s) {
    if (!s) return 0;
    switch (s->kind) {
        case AST_BREAK:
            return 1;
        /* Nested loops / switch capture their own breaks. */
        case AST_FOR:
        case AST_WHILE:
        case AST_DO_WHILE:
        case AST_SWITCH:
            return 0;
        case AST_COMPOUND_STMT:
            if (s->stms) {
                listForEach(s->stms) {
                    if (astStmtHasBreak((Ast *)it->value)) return 1;
                }
            }
            return 0;
        case AST_IF:
            return astStmtHasBreak(s->then) || astStmtHasBreak(s->els);
        default:
            return 0;
    }
}

static int astStmtFallsThrough(Ast *s) {
    if (!s) return 1;
    switch (s->kind) {
        case AST_RETURN:
        case AST_THROW:
        case AST_JUMP:    /* goto - control leaves, doesn't reach the end */
            return 0;
        case AST_COMPOUND_STMT:
            if (s->stms) {
                listForEach(s->stms) {
                    if (!astStmtFallsThrough((Ast *)it->value)) return 0;
                }
            }
            return 1;
        case AST_IF:
            /* No else: the condition-false path reaches the end. */
            if (!s->els) return 1;
            return astStmtFallsThrough(s->then) ||
                   astStmtFallsThrough(s->els);
        case AST_FOR:
            if ((s->forcond == NULL || astIsConstTrueCond(s->forcond)) &&
                !astStmtHasBreak(s->forbody))
                return 0;
            return 1;
        case AST_WHILE:
        case AST_DO_WHILE:
            if (astIsConstTrueCond(s->whilecond) &&
                !astStmtHasBreak(s->whilebody))
                return 0;
            return 1;
        case AST_SWITCH:
            /* A switch with no default leaves the unmatched value to
             * reach the end. With a default we assume the author
             * handled every arm (the common exhaustive-switch-with-
             * returns pattern) rather than risk a false positive. */
            return s->case_default ? 0 : 1;
        default:
            /* Plain statements (calls, decls, assignments, ...). */
            return 1;
    }
}

/* Naked `asm { }` functions get no compiler-generated epilogue - the
 * body is pasted verbatim, so a missing `RET` lets the CPU fall off the
 * end into whatever follows (typically a SIGILL). Heuristic: scan for a
 * whole-word control transfer that ends the function - RET/ERET/IRET or
 * a tail branch (JMP/B/BR) - case-insensitive. A tail branch counts so
 * legitimate tail-call exits don't trip the warning. */
static int asmTextHasReturn(AoStr *text) {
    static const char *exits[] = { "ret", "eret", "iret", "jmp", "br", "b" };
    if (!text || !text->data) return 0;
    const char *s = text->data;
    int n = (int)text->len;
    for (int i = 0; i < n; i++) {
        if (i > 0) {
            char p = s[i - 1];   /* only test at a word start */
            if ((p >= 'A' && p <= 'Z') || (p >= 'a' && p <= 'z') ||
                (p >= '0' && p <= '9') || p == '_')
                continue;
        }
        for (size_t k = 0; k < sizeof(exits) / sizeof(exits[0]); k++) {
            const char *w = exits[k];
            int wl = (int)strlen(w);
            if (i + wl > n) continue;
            int match = 1;
            for (int j = 0; j < wl; j++) {
                char a = s[i + j];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (a != w[j]) { match = 0; break; }
            }
            if (!match) continue;
            char after = (i + wl < n) ? s[i + wl] : '\0';   /* whole word */
            if ((after >= 'A' && after <= 'Z') || (after >= 'a' && after <= 'z') ||
                (after >= '0' && after <= '9') || after == '_')
                continue;
            return 1;
        }
    }
    return 0;
}

Ast *parseFunctionDef(Cctrl *cc, AstType *rettype,
        char *fname, int len, Vec *params, int has_var_args, int is_inline)
{
    Lexeme *next = cctrlTokenPeek(cc);
    /* Anchor for the end-of-function missing-return warning: by the time
     * we know whether the body falls through, the cursor has moved past
     * the whole function to the next declaration. Snapshot the body's
     * opening token now so the warning points at this function. */
    s64 fn_line = next ? next->line : cc->lineno;
    s64 fn_col  = next ? next->col  : 0;
    s64 fn_len  = next ? next->len  : 1;
    if (next == NULL) {
        cctrlRaiseException(cc,
                "Unexpected end of input in function definition");
    }
    if (next->tk_type == TK_KEYWORD && next->i64 == KW_ASM) {
        cctrlTokenGet(cc);
        Lexeme *peek = cctrlTokenPeek(cc);
        if (tokenPunctIs(peek,'{')) {
            AoStr *fname_duped = aoStrDupRaw(fname,len);
            /* Target-aware: adds the leading `_` on Mach-O so it
             * matches what `bl _Add` callers expect. The compile-time
             * `astNormaliseFunctionName` only handles IS_BSD and would
             * leave the symbol as `Add` (no underscore) on this build. */
            AoStr *asm_fname = aoStrPrintf("%s",
                asmNormaliseFunctionName(cc, fname_duped));
            AoStr *prev_asm_name = cc->tmp_asm_fname;
            cc->tmp_asm_fname = asm_fname;
            Ast *asm_block = prsAsm(cc,1);

            /* If any param is `reg <REG>` pinned, emit shuffle moves
             * up-front so the user's asm can refer to the pinned
             * register names. The asm-only-function path bypasses
             * the normal ParamSpills path that runs for IR-codegen'd
             * functions; we splice the shuffle directly into the asm
             * text. Note: this path doesn't save/restore callee-
             * saved regs - the user's `RET` exits before any epilogue
             * can run, so if the body clobbers callee-saved registers
             * the caller is on the hook for that ABI rule.
             * TempleOS-flavoured asm functions are explicit by design.
             *
             * Target-aware: AArch64 uses x0..x7 (8 int arg regs, mov
             * "dst, src" order); x86_64 SysV uses rdi/rsi/rdx/rcx/r8/r9
             * (6 int arg regs, AT&T "movq %src, %dst" order). */
            const char **kIntArgRegs;
            int max_int_args;
            int is_x86; /* kept for symmetry with the switch below */
            switch (cc->target) {
                case TARGET_AARCH64_APPLE_DARWIN:
                case TARGET_AARCH64_UNKNOWN_LINUX_GNU: {
                    static const char *aarch64_regs[] = {
                        "x0", "x1", "x2", "x3",
                        "x4", "x5", "x6", "x7"
                    };
                    kIntArgRegs = aarch64_regs;
                    max_int_args = 8;
                    is_x86 = 0;
                    break;
                }
                case TARGET_X86_64_APPLE_DARWIN:
                case TARGET_X86_64_UNKNOWN_LINUX_GNU: {
                    static const char *x86_regs[] = {
                        "rdi", "rsi", "rdx", "rcx", "r8", "r9"
                    };
                    kIntArgRegs = x86_regs;
                    max_int_args = 6;
                    is_x86 = 1;
                    break;
                }
                default:
                    kIntArgRegs = NULL;
                    max_int_args = 0;
                    is_x86 = 0;
            }
            (void)is_x86;

            if (params && kIntArgRegs) {
                AoStr *shuffle = aoStrNew();
                int int_idx = 0;
                for (u64 pi = 0; pi < params->size; ++pi) {
                    Ast *p = vecGet(Ast *, params, pi);
                    if (!p || p->kind != AST_LVAR) continue;
                    if (p->pinned_kind != LVAR_REG || !p->pinned_reg) {
                        if (p->type && p->type->kind != AST_TYPE_FLOAT) {
                            int_idx++;
                        }
                        continue;
                    }
                    if (int_idx < max_int_args) {
                        /* libtasm dialect, both arches: "mov dst, src"
                         * => pinned = arg. */
                        aoStrCatFmt(shuffle,
                                "\tMOV %S, %s\n",
                                p->pinned_reg, kIntArgRegs[int_idx]);
                    }
                    int_idx++;
                }
                if (shuffle->len > 0) {
                    aoStrCatAoStr(shuffle, asm_block->asm_stmt);
                    aoStrRelease(asm_block->asm_stmt);
                    asm_block->asm_stmt = shuffle;
                } else {
                    aoStrRelease(shuffle);
                }
            }

            Ast *asm_function = astAsmFunctionDef(asm_fname, asm_block->asm_stmt);

            listAppend(asm_block->funcs, asm_function);
            listAppend(cc->asm_blocks, asm_block);

            Ast *asm_func = astAsmFunctionBind(
                    astMakeFunctionType(rettype, params),
                    asm_fname,asm_fname,params);

            /* REPL/LSP: a reparse redefines; shadow rather than abort. */
            if (!mapAddOrErr(cc->asm_functions, asm_fname->data, asm_func)) {
                if (cc->flags & CCTRL_REPL) {
                    mapRemove(cc->asm_functions, asm_fname->data);
                    mapAdd(cc->asm_functions, asm_fname->data, asm_func);
                } else {
                    cctrlIce(cc, "Already defined assembly function: %s", asm_fname->data);
                }
            }

            if (!mapAddOrErr(cc->global_env, fname_duped->data, asm_func)) {
                if (cc->flags & CCTRL_REPL) {
                    mapRemove(cc->global_env, fname_duped->data);
                    mapAdd(cc->global_env, fname_duped->data, asm_func);
                } else {
                    cctrlIce(cc, "Already defined assembly function: %s as a non Assembly function", asm_fname->data);
                }
            }

            if (!asmTextHasReturn(asm_block->asm_stmt)) {
                cctrlWarningAt(cc, fn_line, fn_col, fn_len,
                    "asm function '%.*s' has no RET; execution runs off the "
                    "end of the function - naked asm functions get no "
                    "epilogue, so add a `RET` yourself",
                    len, fname);
            }

            cctrlTokenExpect(cc,'}');
            cc->tmp_asm_fname = prev_asm_name;
            return asm_func;
        } else {
            cctrlRaiseException(cc,"Floating \"asm\" keyword, expected \"asm {\" got - %.*s", 
                    peek->len, peek->start);
        }
    }

    List *locals = astListNew();
    Ast *func = NULL;
    List *body = astListNew();
    Ast *func_body = astCompountStatement(body);
    AstType *fn_type = NULL;

    cc->localenv = cctrlCreateAstMap(cc);
    cc->tmp_locals = locals;

    /* Upgrade a prototype to an actual function */
    func = mapGetLen(cc->global_env, fname, len);
    if (!func) {
        cc->tmp_params = params;
        cc->tmp_rettype = rettype;
        fn_type = astMakeFunctionType(cc->tmp_rettype, params);
        func = astFunction(fn_type,fname,len,params,NULL,locals,
                has_var_args);
        mapAdd(cc->global_env, func->fname->data, func);
    } else {
        switch (func->kind) {
            case AST_EXTERN_FUNC:
                if (!(cc->flags & CCTRL_C_SOURCE)) {
                    cctrlRaiseException(cc,"Cannot redefine extern function: %.*s",len,fname);
                }
                if (has_var_args) {
                    if (!(func->flags & AST_FLAG_C_VARIADIC_PROTO)) {
                        cctrlRaiseException(cc,
                                "Cannot redefine extern function: %.*s",
                                len,fname);
                    }
                    /* Calls parsed so far used the C variadic ABI; the
                     * body uses HolyC's argc/argv one */
                    parseCVariadicCallsToHolyC(cc, func, params);
                }
                /* C: `extern int f(void);` then `int f(void) {...}`.
                 * The extern node already sits in the top-level list,
                 * so the definition is a fresh node that replaces it
                 * by name; calls bind by name and need no update */
                cc->tmp_params = params;
                cc->tmp_rettype = rettype;
                fn_type = astMakeFunctionType(cc->tmp_rettype, params);
                func = astFunction(fn_type,fname,len,params,NULL,locals,
                        has_var_args);
                mapAdd(cc->global_env, func->fname->data, func);
                break;

            case AST_FUNC:
                if (cc->flags & CCTRL_REPL) {
                    /* REPL: shadow the old definition with a fresh
                     * function AST. Code already compiled against the
                     * old body keeps its old address; anything parsed
                     * from here on binds to this one. */
                    cc->tmp_params = params;
                    cc->tmp_rettype = rettype;
                    fn_type = astMakeFunctionType(cc->tmp_rettype, params);
                    func = astFunction(fn_type,fname,len,params,NULL,locals,
                            has_var_args);
                    mapAdd(cc->global_env, func->fname->data, func);
                    break;
                }
                cctrlRaiseException(cc,"Cannot redefine function: %.*s",len,fname);

            case AST_ASM_FUNC_BIND:
                cctrlRaiseException(cc,"Cannot redefine asm function: %.*s",
                        len,fname);

            case AST_FUN_PROTO:
                /* upgrade prototype to a function */
                func->locals = cc->tmp_locals;
                func->params = params;
                cc->tmp_params = func->params;
                cc->tmp_rettype = func->type->rettype;
                fn_type = func->type;
                func->kind = AST_FUNC;
                break;

            default:
                cctrlRaiseException(cc,"Unexpected function: %.*s -> %s",
                        cc->lineno,
                        len,fname, astToString(func));
                break;
        }
    }

    /* XXX: This allows us to do recursion by parsing the body after */
    cc->tmp_fname = func->fname;
    Ast *prev_func = cc->tmp_func;
    cc->tmp_func = func;
    func->body = func_body;

    if (is_inline) {
        func->flags |= AST_FLAG_INLINE_HINT;
    }

    parseCompoundStatementInternal(cc, func_body);
    fn_type->rettype = cc->tmp_rettype;
    /* `astFunction` shallow-copies the type into the AST node, so
     * `func->type` is a different AstType than the local `fn_type`.
     * Updating only `fn_type->rettype` would leave the version stored
     * in `cc->global_env` (and hence visible to every later caller)
     * still pointing at the original `auto` type. Mirror the
     * resolution onto `func->type` too. */
    if (func->type) {
        func->type->rettype = cc->tmp_rettype;
    }

    /* TempleOS rule: a function containing an `asm { }` block may
     * declare register-pinned locals via `<Type> reg <REG> name`;
     * the asm block can then reference the register directly. Plain
     * locals (default stack) still work as ordinary stack slots that
     * the asm can reach through `&var[RBP]`. We reject `noreg` here
     * because the explicit-stack form duplicates the default and just
     * adds complexity. */
    int has_asm = 0;
    if (func_body->stms) {
        listForEach(func_body->stms) {
            Ast *stmt = (Ast *)it->value;
            if (stmt && stmt->kind == AST_ASM_STMT) {
                has_asm = 1;
                break;
            }
        }
    }
    if (has_asm && func->locals) {
        listForEach(func->locals) {
            Ast *l = (Ast *)it->value;
            if (!l || l->kind != AST_LVAR) continue;
            if (l->pinned_kind == LVAR_NOREG) {
                cctrlRaiseException(cc,
                    "`noreg` is not supported in `asm { }` functions; "
                    "drop the modifier (locals default to a stack slot) "
                    "or use `reg <REG>` to pin to a register",
                    l->lname ? l->lname->data : "?",
                    len, fname);
            }
        }
    }

    /* Warn when a value-returning function can run off its end without
     * a `return` - control would then return whatever happens to be in
     * the return register. `inline` functions return through `retval`
     * and `asm { }` bodies are opaque, so neither is checked. */
    AstType *rt = func->type ? func->type->rettype : NULL;
    if (rt && (rt->kind != AST_TYPE_VOID) && !has_asm && astStmtFallsThrough(func_body))
    {
        cctrlWarningAt(cc, fn_line, fn_col, fn_len,
            "control may reach the end of non-void function '%.*s' "
            "without returning a value",
            len, fname);
    }

    cc->localenv = NULL;
    cc->tmp_locals = NULL;
    cc->tmp_rettype = NULL;
    cc->tmp_params = NULL;
    cc->tmp_fname = NULL;
    cc->tmp_func = prev_func;
    return func;
}

Ast *parseExternFunctionProto(Cctrl *cc, AstType *rettype, char *fname, int len) {
    Ast *func;
    int has_var_args = 0;
    Lexeme *tok;
    cc->localenv = cctrlCreateAstMap(cc);
    cc->tmp_locals = NULL;

    Vec *params = parseParams(cc,')', &has_var_args,1);
    tok = cctrlTokenGet(cc);
    if (!tokenPunctIs(tok, ';')) {
        cctrlRaiseException(cc,"extern %.*s() cannot have a function body "
                "this will be defined elsewhere",
                len,fname);
    }
    AstType *type = astMakeFunctionType(rettype, params);
    func = astFunction(type,fname,len,params,NULL,NULL,0);
    func->kind = AST_EXTERN_FUNC;
    mapAdd(cc->global_env,func->fname->data,func);
    return func;
}

/* `int f(int n, ...);` was taken for a libc function, so the calls made
 * through it pass their arguments the C way: [fixed..., extra...]. Its
 * body is here after all and reads HolyC's [fixed..., count, extra...],
 * which is what parseArgv builds for a HolyC variadic function. */
static void parseCVariadicCallsToHolyC(Cctrl *cc, Ast *proto, Vec *params) {
    List *calls = mapGet(cc->c_vararg_calls, proto->fname->data);
    if (!calls) return;
    u64 fixed = 0;
    while (fixed < params->size &&
           ((Ast *)params->entries[fixed])->kind != AST_VAR_ARGS) {
        fixed++;
    }
    listForEach(calls) {
        Ast *call = (Ast *)it->value;
        Vec *argv = call->args;
        if (argv && argv->size > fixed) {
            vecInsertAt(argv, astI64Type((s64)(argv->size - fixed)), fixed);
        }
    }
    mapRemove(cc->c_vararg_calls, proto->fname->data);
}

Ast *parseFunctionOrDef(Cctrl *cc, AstType *rettype, char *fname, int len, int is_inline) {
    /* Anchor: the name token was just consumed, so the cursor still
     * sits on its line - stamp the function Ast with the NAME's
     * position, not the body's `{` (which is where the node is
     * actually astNew'd). Jump-to-definition wants the name. */
    int name_line = cc->lineno;
    int name_col  = ast_col_hint; /* last consumed token = the name */
    u32 name_file = ast_file_hint;
    int has_var_args = 0;
    cctrlTokenExpect(cc,'(');
    cc->localenv = cctrlCreateAstMap(cc);
    cc->tmp_locals = astListNew();

    /* Reset the unique id counter otherwise we get ridiculous numbers */
    astResetLVarId();

    Vec *params = parseParams(cc,')',&has_var_args,1);
    return parseFunctionOrDefTail(cc, rettype, fname, len, is_inline,
                                  params, has_var_args,
                                  name_line, name_col, name_file);
}

/* A function's declarator has been read (its parameters in scope in
 * cc->localenv): a body, or `;` for a prototype */
Ast *parseFunctionOrDefTail(Cctrl *cc, AstType *rettype, char *fname,
                            int len, int is_inline, Vec *params,
                            int has_var_args, int name_line, int name_col,
                            u32 name_file)
{
    Lexeme *tok = cctrlTokenGet(cc);
    if (tokenPunctIs(tok, '{')) {
        Ast *fn = parseFunctionDef(cc,rettype,fname,len,params,
                                   has_var_args,is_inline);
        if (fn) {
            fn->line = name_line;
            fn->col = name_col;
            fn->file_id = name_file;
        }
        return fn;
    } else if (tokenPunctIs(tok, ';') ||
               ((cc->flags & CCTRL_C_SOURCE) && tokenPunctIs(tok, ','))) {
        /* C: `int f(int), g(int), a;` - the caller reads on past `,` */
        if (tokenPunctIs(tok, ',')) cctrlTokenRewind(cc);
        if (rettype->kind == AST_TYPE_AUTO) {
            cctrlRaiseException(cc,"auto cannot be used with a function prototype %.*s() at this time",
                    len,fname);
        }
        AstType *type = astMakeFunctionType(rettype, params);
        Ast *known = (cc->flags & CCTRL_C_SOURCE)
                   ? mapGetLen(cc->global_env, fname, len) : NULL;
        if (known && known->kind == AST_EXTERN_FUNC) {
            /* Already bound to libc, e.g. by tos.HH: keep that binding */
            return known;
        }
        if ((cc->flags & CCTRL_C_SOURCE) && has_var_args && !known &&
            !cctrlCVariadicABI(cc)) {
            /* C: `int printf(const char *, ...);` names a libc function
             * and its calls need the C variadic ABI, not HolyC's */
            Ast *fn = astFunction(type,fname,len,params,NULL,NULL,0);
            fn->kind = AST_EXTERN_FUNC;
            fn->flags |= AST_FLAG_C_VARIADIC_PROTO;
            mapAdd(cc->global_env,fn->fname->data,fn);
            return fn;
        }
        Ast *fn = astFunction(type,fname,len,params,NULL,NULL,has_var_args);
        fn->kind = AST_FUN_PROTO;
        mapAdd(cc->global_env,fn->fname->data,fn);
        return fn;
    } else {
        /* Neither `{ ... }` (definition) nor `;` (prototype). Almost
         * always a missing brace - call it out specifically so the
         * user doesn't get a downstream "TK_KEYWORD X can only prefix
         * a class" from the rest of the function body being parsed as
         * top-level declarations. */
        if (!tok) {
            cctrlRaiseException(cc,
                "Expected `{` to open the body of `%.*s()` or `;` for a "
                "prototype, got end of input",
                len, fname);
        }
        cctrlRaiseException(cc,
            "Expected `{` to open the body of `%.*s()` or `;` for a "
            "prototype, got `%.*s`",
            len, fname, tok->len, tok->start);
    }
}

Ast *parseAsmFunctionBinding(Cctrl *cc) {
    Lexeme *tok;
    AoStr *asm_fname, *c_fname;
    AstType *rettype;
    Ast *asm_func;
    int has_var_args = 0;

    tok = cctrlTokenGet(cc);
    if (tok->tk_type != TK_IDENT && tok->start[0] != '_') {
        cctrlRaiseException(cc,"ASM function binds must begin with '_' got: %.*s",
                tok->len,tok->start);
    }

    asm_fname = aoStrDupRaw(tok->start, tok->len);

    /* Don't let the name get mangled */
    setAdd(cc->raw_asm_labels, asm_fname->data);

    /* No existence check here, deliberately: a binding's label is
     * usually EXTERNAL - stdlib headers bind `_extern _MALLOC`-style
     * labels whose bodies live in libtos, and the lib itself binds
     * straight to C symbols (`_extern _opendir`). Only the linker can
     * tell a dangling label from an external one; a parse-time raise
     * broke every AOT compile. A typo'd in-file label still surfaces:
     * the asm block's own errors are reported on their lines. */
    Ast *asm_blk = mapGetLen(cc->asm_functions, asm_fname->data, asm_fname->len);

    rettype = parseDeclSpec(cc);

    if (rettype->kind == AST_TYPE_AUTO) {
        cctrlRaiseException(cc,"auto cannot be used with an assembly binding for function %s(), type cannot be automatically deduced",
                asm_fname->data);
    }

    tok = cctrlTokenGet(cc);
    if (tok->tk_type != TK_IDENT) {
        cctrlRaiseException(cc,"line %d: ASM function requires c function name");
    }
    c_fname = aoStrDupRaw(tok->start,tok->len);
    int name_line = tok->line, name_col = tok->col;
    cc->localenv = cctrlCreateAstMap(cc);
    cctrlTokenExpect(cc,'(');

    Vec *params = parseParams(cc,')',&has_var_args,0);

    asm_func = astAsmFunctionBind(
            astMakeFunctionType(rettype, params),
            asm_fname,c_fname,params);
    /* Anchor to the C-name token so jump-to-def on e.g. MAlloc lands
     * on the name inside the prototype. */
    asm_func->line = name_line;
    asm_func->col = name_col;

    /* update the assembly block so it knows the HC function name */
    if (asm_blk && asm_blk->fname == NULL) {
        asm_blk->fname = c_fname;
    }

    cc->localenv = NULL;
    /* Map a c function to an ASM function */
    mapAdd(cc->asm_funcs,c_fname->data,asm_func);
    cctrlTokenExpect(cc,';');
    return asm_func;
}

/* parseDeclSpec, keeping the type a `,` goes back to: in `I64 *a, b;` the
 * pointer belongs to `a` alone. */
static AstType *parseToplevelType(Cctrl *cc, AstType **_base) {
    AstType *base = parseBaseDeclSpec(cc);
    if (base == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input, expected a type");
    }
    *_base = base;
    return parsePointerType(cc,base);
}

/* End of a declarator whose terminator is still to come. */
static void parseToplevelDeclEnd(Cctrl *cc, AstType *base) {
    if (tokenPunctIs(cctrlTokenPeek(cc),',')) {
        cctrlTokenGet(cc);
        cc->tmp_decl_base = base;
    } else {
        cctrlTokenExpect(cc,';');
    }
}

/* parseVariableInitialiser has already consumed the terminator. */
static void parseToplevelInitEnd(Cctrl *cc, AstType *base) {
    cctrlTokenRewind(cc);
    if (tokenPunctIs(cctrlTokenGet(cc),',')) {
        cc->tmp_decl_base = base;
    }
}

/* evalIntConstExprOrErr works in signed 64-bit and the host's own
 * arithmetic, so only let it see what it gets right. An unsigned divide,
 * shift or compare, a division by zero or an oversized shift has to stay
 * a runtime expression. */
static int parseIntInitIsConst(Ast *ast) {
    int ok = 1;
    s64 rhs;

    switch (ast->kind) {
        case AST_LITERAL:
            return astIsIntType(ast->type);
        /* `(size_t)-1`: an integer cast of a constant is one */
        case AST_CAST:
            return astIsIntType(ast->type) && ast->operand &&
                   ast->operand->type && astIsIntType(ast->operand->type) &&
                   parseIntInitIsConst(ast->operand);
        case AST_UNOP:
            switch (ast->unop) {
                case AST_UN_OP_PLUS:
                case AST_UN_OP_MINUS:
                case AST_UN_OP_LOG_NOT:
                case AST_UN_OP_BIT_NOT:
                    return parseIntInitIsConst(ast->operand);
                default:
                    return 0;
            }
        case AST_BINOP:
            if (!parseIntInitIsConst(ast->left) ||
                !parseIntInitIsConst(ast->right)) {
                return 0;
            }
            rhs = evalIntConstExprOrErr(ast->right, &ok);
            if (!ok) return 0;
            int is_u64 = astIsU64(ast->left->type) ||
                         astIsU64(ast->right->type);
            switch (ast->binop) {
                case AST_BIN_OP_DIV:
                case AST_BIN_OP_MOD:
                    return !is_u64 && rhs != 0 && rhs != -1;
                case AST_BIN_OP_SHR:
                    return !is_u64 && rhs >= 0 && rhs < 64;
                case AST_BIN_OP_SHL:
                    return rhs >= 0 && rhs < 64;
                case AST_BIN_OP_LT:
                case AST_BIN_OP_LE:
                case AST_BIN_OP_GT:
                case AST_BIN_OP_GE:
                    return !is_u64;
                case AST_BIN_OP_MUL:
                case AST_BIN_OP_ADD:
                case AST_BIN_OP_SUB:
                case AST_BIN_OP_EQ:
                case AST_BIN_OP_NE:
                case AST_BIN_OP_BIT_AND:
                case AST_BIN_OP_BIT_XOR:
                case AST_BIN_OP_BIT_OR:
                    return 1;
                default:
                    return 0;
            }
        default:
            return 0;
    }
}

/* The literal to put in the data section for `dst name = init;`, or NULL
 * if the assignment has to run from the entry point. Mixed int/float
 * expressions are left alone: evalFloatExprOrErr would turn `3 / 2` into
 * 1.5, and a float does not convert to every integer type by a plain
 * truncation. */
Ast *parseGlobalConstInit(Ast *init, AstType *dst) {
    /* `void *(*f)(size_t) = malloc;`: a function's address is a constant
     * the linker fills in, written as data like one in an aggregate.
     * As code run from the entry point, it gave a C object (`-c`) a
     * main of its own (parson). */
    if (dst->kind == AST_TYPE_POINTER ||
        (dst->kind == AST_TYPE_FUNC && !dst->c_fn_object)) {
        Ast *target = astInitAddressTarget(init);
        if (target && (target->kind == AST_FUNC ||
                       target->kind == AST_FUN_PROTO ||
                       target->kind == AST_EXTERN_FUNC)) {
            return target;
        }
        /* So is a global's: `&g`, `&(struct P){...}`, or an array's
         * name, which decays to its address (`int (*row)[3] = grid;`,
         * `int *gi = (int []){...};`). The data emitters take the
         * expression as written, casts and `&` included. */
        Ast *bare = init;
        while (bare->kind == AST_CAST && bare->operand) bare = bare->operand;
        if ((target && target->kind == AST_GVAR) ||
            (bare->kind == AST_GVAR && bare->type &&
             bare->type->kind == AST_TYPE_ARRAY)) {
            return init;
        }
        /* `(const u8 *)"expand 32-byte k"` (Monocypher): the string's
         * address, a cast changing only how it is read */
        if (bare != init && bare->kind == AST_STRING) {
            return bare;
        }
        /* `(I8 *)0`, `(void *)0x10`: an integer constant made a pointer */
        if (bare != init && bare->type && astIsIntType(bare->type) &&
            parseIntInitIsConst(bare)) {
            int ok = 1;
            Ast *lit = astI64Type(evalIntConstExprOrErr(bare, &ok));
            if (ok) {
                lit->type = astTypeCopy(dst);
                return lit;
            }
        }
    }
    if (astIsIntType(init->type)) {
        if (!parseIntInitIsConst(init)) return NULL;
        if (astIsFloatType(dst) && astIsU64(init->type)) return NULL;

        int ok = 1;
        Ast *lit = astI64Type(evalIntConstExprOrErr(init, &ok));
        if (!ok) return NULL;
        if (dst->kind == AST_TYPE_POINTER) {
            lit->type = astTypeCopy(dst);
            return lit;
        }
        init = lit;
    } else if (astIsFloatType(init->type) && astIsFloatType(dst)) {
        Ast *lit = init;
        if (lit->kind == AST_UNOP && (lit->unop == AST_UN_OP_MINUS ||
                                      lit->unop == AST_UN_OP_PLUS)) {
            lit = lit->operand;
        }
        if (lit->kind != AST_LITERAL) return NULL;
    } else {
        return NULL;
    }

    Ast *folded = parseFoldInitElement(init, dst);
    return folded->kind == AST_LITERAL ? folded : NULL;
}

/* A file-scope C declarator that declared a function (`type` is its
 * function type, `params` the parameters written after the name, if
 * any): its parameters go in scope, then a body or `;` follows */
static Ast *parseCFunctionDeclarator(Cctrl *cc, AstType *type,
                                     Lexeme *dname, Vec *fn_params,
                                     AstType *base)
{
    if (!fn_params) {
        /* `fn_t z;` - the parameters came with the typedef */
        Lexeme *peek = cctrlTokenPeek(cc);
        if (!tokenPunctIs(peek, ';') && !tokenPunctIs(peek, ',')) {
            cctrlRaiseException(cc,"A function declared through a typedef "
                    "cannot have a body here");
        }
        AstType *fty = parseMakePointerType(type);
        Ast *known = mapGetLen(cc->global_env, dname->start, dname->len);
        Ast *proto = astFunction(fty, dname->start, dname->len,
                fty->params ? fty->params : astVecNew(), NULL, NULL,
                fty->has_var_args);
        proto->kind = AST_FUN_PROTO;
        if (!known) mapAdd(cc->global_env, proto->fname->data, proto);
        parseToplevelDeclEnd(cc, base);
        return proto;
    }
    cc->localenv = cctrlCreateAstMap(cc);
    cc->tmp_locals = astListNew();
    for (u64 i = 0; i < fn_params->size; ++i) {
        Ast *param = vecGet(Ast *, fn_params, i);
        if (param->kind == AST_DEFAULT_PARAM) param = param->declvar;
        if (param->kind == AST_LVAR) {
            mapAdd(cc->localenv, param->lname->data, param);
            listAppend(cc->tmp_locals, param);
        } else if (param->kind == AST_FUNPTR) {
            mapAdd(cc->localenv, param->fname->data, param);
            listAppend(cc->tmp_locals, param);
        } else if (param->kind == AST_VAR_ARGS && param->argc) {
            mapAdd(cc->localenv, param->argc->lname->data, param->argc);
            mapAdd(cc->localenv, param->argv->lname->data, param->argv);
            listAppend(cc->tmp_locals, param->argc);
            listAppend(cc->tmp_locals, param->argv);
        }
    }
    Ast *fn = parseFunctionOrDefTail(cc, type->rettype, dname->start,
            dname->len, 0, fn_params, type->has_var_args, dname->line,
            dname->col, ast_file_hint);
    if (fn && tokenPunctIs(cctrlTokenPeek(cc), ',')) {
        parseToplevelDeclEnd(cc, base);
    }
    return fn;
}

/* `static` gives a function internal linkage: no symbol another
 * translation unit could clash with. In C it holds from the first
 * declaration on, `static int f(void); int f(void) { ... }` included. */
static Ast *parseLinkage(Cctrl *cc, Ast *fn, int is_static) {
    if (!fn || (fn->kind != AST_FUNC && fn->kind != AST_FUN_PROTO) ||
        !fn->fname) {
        return fn;
    }
    if (is_static) {
        if (!cc->static_fns) cc->static_fns = setNew(16, &set_cstring_type);
        if (!setHas(cc->static_fns, fn->fname->data)) {
            setAdd(cc->static_fns, strdup(fn->fname->data));
        }
    }
    if (cc->static_fns && setHas(cc->static_fns, fn->fname->data)) {
        fn->flags |= AST_FLAG_STATIC_FN;
    }
    return fn;
}

Ast *parseToplevelDef(Cctrl *cc, int *is_global) {
    Ast *variable, *asm_block, *asm_func, *extern_func, *ast;
    AstType *type = NULL;
    AstType *base = cc->tmp_decl_base;
    Lexeme *tok, *name, *peek;
    int is_next_declarator = base != NULL;
    int is_static = 0;

    if (base) {
        cc->tmp_decl_base = NULL;
        is_static = cc->tmp_decl_static;
        type = parsePointerType(cc,base);
        goto declarator;
    }

    while (1) {
        if ((tok = cctrlTokenGet(cc)) == NULL) {
            return NULL;
        }

        if (tok->tk_type == TK_KEYWORD) {
            switch (tok->i64) {
                case KW_ASM_EXTERN: {
                    if ((asm_func = parseAsmFunctionBinding(cc)) != NULL) {
                        return asm_func;
                    }
                    cctrlRaiseException(cc,"Floating \"_extern\" keyword, expected \"_extern '_ASM_FUNC'\""); 
                }

                case KW_ASM: {
                    peek = cctrlTokenPeek(cc);
                    if (tokenPunctIs(peek,'{')) {
                        asm_block = prsAsm(cc, 0);
                        listAppend(cc->asm_blocks,asm_block);
                        return asm_block;
                    }
                    cctrlRaiseException(cc,"Floating \"asm\" keyword, expected \"asm {\" got - %.*s",
                            peek->len, peek->start);
                }

                case KW_EXTERN: {
                    if (is_static) {
                        cctrlRaiseException(cc,
                            "Only valid definition is `extern <Type>` "
                            "you can't have a `static extern` or `extern static`");
                    }
                    tok = cctrlTokenGet(cc);
                    if (tok->tk_type == TK_STR && !strncmp(tok->start,"c",1)) {
                        /* extern "c" func(...) - C-ABI function decl. */
                        type = parseDeclSpec(cc);
                        name = cctrlTokenGet(cc);
                        cctrlTokenExpect(cc,'(');
                        extern_func = parseExternFunctionProto(cc,type,
                                name->start,name->len);
                        return extern_func;
                    }
                    /* TempleOS-style `extern Type name;` data forward
                     * declaration. The next token was the start of the
                     * type; put it back so parseFullType sees it. */
                    cctrlTokenRewind(cc);
                    if (cc->flags & CCTRL_C_SOURCE) {
                        /* `extern int (*hook)(int);`,
                         * `extern void (*sig(int, void (*)(int)))(int);` */
                        static Lexeme extern_name;
                        Lexeme *dname;
                        Vec *fn_params;
                        AstType *ebase = parseBaseDeclSpec(cc);
                        astResetLVarId();
                        type = parseCDeclarator(cc, ebase, &dname, &fn_params);
                        if (!dname) {
                            cctrlRaiseException(cc,"`extern` needs a name");
                        }
                        if (type->kind == AST_TYPE_FUNC && type->c_fn_object) {
                            if (fn_params) {
                                return parseCFunctionDeclarator(cc, type,
                                        dname, fn_params, ebase);
                            }
                            return parseCFunctionDeclarator(cc, type, dname,
                                    NULL, ebase);
                        }
                        extern_name = *dname;
                        name = &extern_name;
                        goto extern_data;
                    }
                    type = parseFullType(cc);
                    name = cctrlTokenGet(cc);
                    /* C: `extern int puts(char *);` - a function
                     * defined elsewhere, unless this file defines it */
                    if (name->tk_type == TK_IDENT &&
                        tokenPunctIs(cctrlTokenPeek(cc), '(') &&
                        (cc->flags & CCTRL_C_SOURCE))
                    {
                        /* C: `extern` on a function changes nothing - it
                         * may even carry the body */
                        return parseFunctionOrDef(cc,type,name->start,
                                                  name->len,0);
                    }
                    if (name->tk_type == TK_IDENT &&
                        tokenPunctIs(cctrlTokenPeek(cc), '('))
                    {
                        Ast *defined = mapGetLen(cc->global_env,
                                                 name->start, name->len);
                        cctrlTokenGet(cc);
                        if (defined) {
                            /* Already known: just skip the prototype */
                            int depth = 1;
                            Lexeme *t;
                            while (depth && (t = cctrlTokenGet(cc))) {
                                if (tokenPunctIs(t,'(')) depth++;
                                else if (tokenPunctIs(t,')')) depth--;
                            }
                            cctrlTokenExpect(cc,';');
                            continue;
                        }
                        return parseExternFunctionProto(cc,type,
                                name->start,name->len);
                    }
                    if (name->tk_type != TK_IDENT) {
                        cctrlRaiseException(cc,
                            "`extern <Type>` must be followed by an "
                            "identifier, got `%.*s`",
                            name->len, name->start);
                    }
                    type = parseArrayDimensions(cc, type);
extern_data: ;
                    /* Made before the `;` is read: a node belongs to the
                     * file of the last token read, and after a header's
                     * final `;` that is the includer's next one */
                    Ast *gvar = astGVar(type, name->start, name->len, 0);
                    Ast *decl = astDecl(gvar, NULL);
                    cctrlTokenExpect(cc,';');
                    decl->flags |= AST_FLAG_EXTERN;
                    gvar->flags |= AST_FLAG_EXTERN;
                    if (cc->extern_globals) {
                        /* Defined in another image (`stderr` in libc):
                         * reach it through the GOT, as a C compiler does */
                        AoStr *label = asmNormaliseGlobalLabel(cc, gvar->gname);
                        setAdd(cc->extern_globals, strdup(label->data));
                    }
                    mapAdd(cc->global_env, gvar->gname->data, gvar);
                    return decl;
                }
                case KW_INLINE: {
                    peek = cctrlTokenPeek(cc);

                    if (tokenKwIs(peek, KW_STATIC)) {
                        // kinda not a peek but tee-s up the next call to ensure
                        // we get a type.
                        is_static = 1;
                        peek = cctrlTokenGet(cc);
                    }
                    if (!cctrlGetTypeOfToken(cc, peek)) {
                        cctrlRaiseException(cc,"Expected return type declaration got: '%.*s'",
                                peek->len,peek->start);
                    }
                    type = parseFullType(cc);
                    name = cctrlTokenGet(cc);
                    
                    ast = parseFunctionOrDef(cc,type,name->start,name->len,1);
                    ast->flags |= AST_FLAG_INLINE_HINT;
                    if (is_static) {
                        ast->flags |= AST_FLAG_STATIC_FN;
                    }
                    ast->line = name->line;
                    ast->col = name->col;
                    return ast;
                }
                case KW_PUBLIC:
                case KW_PRIVATE:
                case KW_ATOMIC:
                    continue;

                case KW_STATIC:
                    is_static = 1;
                    continue;
                
                case KW_TYPEDEF:
                    parseTypedef(cc);
                    continue;

                case KW_STATIC_ASSERT:
                    parseStaticAssert(cc);
                    continue;

                case KW_VOLATILE:
                    continue;

                /* `class T {...};`, `struct T *p;`, `struct T {...} v;`,
                 * `enum {...};`, `enum E e;` */
                case KW_CLASS:
                case KW_UNION:
                case KW_ENUM:
                    cctrlTokenRewind(cc);
                    type = parseToplevelType(cc,&base);
                    if (tokenPunctIs(cctrlTokenPeek(cc), ';') && type == base) {
                        cctrlTokenGet(cc);
                        continue;
                    }
                    break;

                /* C's `typeof(x) y;` */
                case KW_C_TYPEOF:
                    cctrlTokenRewind(cc);
                    type = parseToplevelType(cc,&base);
                    break;

                case KW_U0: 
                case KW_BOOL:
                case KW_I8:
                case KW_U8:
                case KW_I16:
                case KW_U16:
                case KW_I32:
                case KW_U32:
                case KW_I64:
                case KW_U64:
                case KW_F32:
                case KW_F64:
                case KW_AUTO:
                    cctrlTokenRewind(cc);
                    type = parseToplevelType(cc,&base);
                    break;

                case KW_IF:
                    cc->tmp_locals = astListNew();
                    *is_global = 1;
                    return parseIfStatement(cc);

                case KW_WHILE:
                    cc->tmp_locals = astListNew();
                    *is_global = 1;
                    return parseWhileStatement(cc);

                case KW_DO:
                    cc->tmp_locals = astListNew();
                    *is_global = 1;
                    return parseDoWhileStatement(cc);

                case KW_FOR:
                    cc->tmp_locals = astListNew();
                    *is_global = 1;
                    return parseForStatement(cc);

                case KW_SIZEOF:
                case KW_ALIGNOF:
                case KW_TYPEOF:
                    /* Floating `sizeof(x);` / `typeof(x);` - in the
                     * REPL these are expressions to evaluate + echo,
                     * same as `2+2;`. */
                    if (cc->flags & CCTRL_REPL) {
                        cctrlTokenRewind(cc);
                        ast = parseExpr(cc,16);
                        cctrlTokenExpect(cc,';');
                        *is_global = 1;
                        return ast;
                    }
                    cctrlRaiseException(cc,"Unexpected floating keyword: %.*s",
                            tok->len,tok->start);

                default:
                    cctrlRaiseException(cc,"Unexpected floating keyword: %.*s",
                            tok->len,tok->start);
            }
        } else if (tok->tk_type == TK_IDENT) {
            /* top level function call. In C, a type's name before `(`
             * starts a declarator instead: `size_t (*len)(const char *);` */
            peek = cctrlTokenPeek(cc);
            /* Top-level `lock { ... }`, same as inside a function */
            if (tokenPunctIs(peek,'{') && tok->len == 4 &&
                !memcmp(tok->start, "lock", 4) &&
                !(cc->flags & CCTRL_C_SOURCE) &&
                !cctrlGetTypeOfToken(cc,tok)) {
                cc->tmp_locals = astListNew();
                *is_global = 1;
                cctrlTokenRewind(cc);
                return parseStatement(cc);
            }
            /* So does a class's name before `(*` in HolyC: no type can
             * be called, `T (*Pick(I64 w))(I64 x)` returns a pointer */
            if (tokenPunctIs(peek,'(') &&
                !(((tok->pp_flags & LEXEME_FROM_C) ||
                   tokenPunctIs(cctrlTokenPeekBy(cc,1),'*')) &&
                  cctrlGetTypeOfToken(cc,tok))) {
                cctrlTokenGet(cc);
                ast = parseFunctionArguments(cc,tok->start,tok->len,')');
                cctrlTokenExpect(cc,';');
                *is_global = 1;
                return ast;
            } else if ((variable = mapGetLen(cc->global_env,tok->start, tok->len))) {
                cctrlTokenRewind(cc);
                ast = parseExpr(cc,16);
                cctrlTokenExpect(cc,';');
                *is_global = 1;
                return ast;
            } else {
                cctrlTokenRewind(cc);
                type = parseToplevelType(cc,&base);
            }
        } else if (tok->tk_type == TK_CHAR_CONST) {
            ast = parseFloatingCharConst(cc,tok);
            *is_global = 1;
            return ast;
        } else if (tok->tk_type == TK_STR) {
            cctrlTokenRewind(cc);
            ast = parseFunctionArguments(cc,"printf",6,';');
            *is_global = 1;
            return ast;
        } else if (tok->tk_type == TK_I64) {
            if (cc->flags & CCTRL_REPL) {
                /* REPL: `2+2;` is an expression to evaluate + echo. */
                cctrlTokenRewind(cc);
                ast = parseExpr(cc,16);
                cctrlTokenExpect(cc,';');
                *is_global = 1;
                return ast;
            }
            cctrlRaiseException(cc,"Floating integer constant '%ld' cannot be used in this context", tok->i64);
        } else if (tok->tk_type == TK_F64) {
            if (cc->flags & CCTRL_REPL) {
                cctrlTokenRewind(cc);
                ast = parseExpr(cc,16);
                cctrlTokenExpect(cc,';');
                *is_global = 1;
                return ast;
            }
            cctrlRaiseException(cc,"Floating float constant '%f' cannot be used in this context", tok->f64);
        } else if (tokenPunctIs(tok,TK_PLUS_PLUS) ||
                   tokenPunctIs(tok,TK_MINUS_MINUS))
        {
            /* `++x;` / `--x;` - a side-effecting statement, legal at
             * the top level in scripting mode. */
            cctrlTokenRewind(cc);
            ast = parseExpr(cc,16);
            cctrlTokenExpect(cc,';');
            *is_global = 1;
            return ast;
        } else if ((cc->flags & CCTRL_REPL) &&
                   (tokenPunctIs(tok,'(') || tokenPunctIs(tok,'-') ||
                    tokenPunctIs(tok,'+') || tokenPunctIs(tok,'~') ||
                    tokenPunctIs(tok,'!') || tokenPunctIs(tok,'*') ||
                    tokenPunctIs(tok,'&')))
        {
            /* REPL: unary/parenthesised expression at the top level. */
            cctrlTokenRewind(cc);
            ast = parseExpr(cc,16);
            cctrlTokenExpect(cc,';');
            *is_global = 1;
            return ast;
        }

declarator:
        cc->tmp_decl_static = is_static;
        name = cctrlTokenGet(cc);
        /* End of input mid-definition: stop parsing so any accumulated
         * diagnostics surface, rather than dereferencing a NULL token. */
        if (name == NULL) {
            return NULL;
        }

        if (name->tk_type == TK_KEYWORD) {
            switch (name->i64) {
                case KW_CLASS:
                    if (type == NULL) {
                        cctrlRaiseException(cc,"Unexpected %s",
                                lexemeToString(name));
                    }
                    if (!astIsIntType(type)) {
                        cctrlRaiseException(cc,"Can only make intrinsic types from integer types, got %s",
                                astTypeToString(type));
                    }
                    parseClassDef(cc,1);
                    cctrlTokenExpect(cc,';');
                    continue;
                default: {
                    cctrlRaiseException(cc,"%s can only prefix a class",lexemeToString(name));
                }
            }
        }

        static Lexeme fnptr_name;
        int c_declarator = 0;
        if (tokenPunctIs(name,'(') && type != NULL) {
            cctrlTokenRewind(cc);
            c_declarator = parseWantsCDeclarator(cc);
            cctrlTokenGet(cc);
        }
        if (c_declarator) {
            /* `int (*g)(int)`, `int (*p)[3]`, `int (*f(int))(char) {` */
            Lexeme *dname;
            Vec *fn_params;
            cctrlTokenRewind(cc);
            astResetLVarId();
            type = parseCDeclarator(cc, type, &dname, &fn_params);
            if (!dname) {
                cctrlRaiseException(cc,"Identifier expected in declarator");
            }
            if (type->kind == AST_TYPE_FUNC && type->c_fn_object) {
                return parseLinkage(cc, parseCFunctionDeclarator(cc, type,
                            dname, fn_params, base), is_static);
            }
            fnptr_name = *dname;
            name = &fnptr_name;
        } else if (tokenPunctIs(name,'(') && type != NULL &&
            tokenPunctIs(cctrlTokenPeek(cc),'*') &&
            cctrlTokenPeekBy(cc,1) &&
            cctrlTokenPeekBy(cc,1)->tk_type == TK_IDENT)
        {
            /* `int (*g)(int) = f;` - a global function pointer */
            char *fp_name;
            int fp_len;
            fnptr_name = *cctrlTokenPeekBy(cc,1);
            type = parseFunctionPointerType(cc,&fp_name,&fp_len,type);
            name = &fnptr_name;
        }

        if (name->tk_type != TK_IDENT) {
            cctrlRaiseException(cc,"Identifier expected: got %s",lexemeToString(name));
        }

        /* Every legitimate route to the declaration code below parsed a
         * type first. Reaching here without one means the input opened
         * with a punct we don't treat as a statement (`*p = ...;` at
         * the top level, say) - raise instead of dereferencing NULL. */
        if (type == NULL) {
            cctrlRaiseException(cc,
                    "Expected a type declaration before `%.*s`",
                    name->len, name->start);
        }

        type = parseArrayDimensions(cc,type);
        tok = cctrlTokenPeek(cc);

        if ((cc->flags & CCTRL_C_SOURCE) && type->kind == AST_TYPE_FUNC &&
            type->c_fn_object && !tokenPunctIs(tok, '('))
        {
            /* `typedef int fn_t(int); fn_t z;` declares a function */
            return parseCFunctionDeclarator(cc, type, name, NULL, base);
        }

        /* Global class/struct/union with an aggregate initialiser:
         *   Color Black = {0,0,0};
         * Route through parseVariableInitialiser like arrays do — its
         * parseVariableAssignment already lowers `{...}` into an ARRAY_INIT
         * declinit that the data emitters write out. The scalar `=` branch
         * below parses the RHS with parseExpr, which can't handle `{`.
         * (peek(1) is the token after `=`, i.e. the `{`.) */
        if (tokenPunctIs(tok,'=') &&
            (type->kind == AST_TYPE_CLASS || type->kind == AST_TYPE_UNION) &&
            !type->is_intrinsic &&
            tokenPunctIs(cctrlTokenPeekBy(cc,1),'{'))
        {
            variable = astGVar(type,name->start,name->len,is_static);
            mapAdd(cc->global_env,variable->gname->data,variable);
            cc->tmp_gvar_decl = variable;
            ast = parseVariableInitialiser(cc,variable,
                                           PUNCT_TERM_COMMA|PUNCT_TERM_SEMI);
            parseToplevelInitEnd(cc,base);
            return ast;
        }

        if (tokenPunctIs(tok,'=') && type->kind != AST_TYPE_ARRAY) {
            /* A redeclaration shares the first one's storage and the
             * emitters keep only the first, so its value must stay an
             * assignment. An `extern` one has no storage to keep:
             * `extern int (*hook)(int);` then `int (*hook)(int) = inc;`
             * is the definition, and its value can be data. */
            Ast *prev_decl = mapGetLen(cc->global_env,name->start,name->len);
            int is_redecl = prev_decl != NULL &&
                            !(prev_decl->flags & AST_FLAG_EXTERN);
            variable = astGVar(type,name->start,name->len,is_static);
            Ast *ast_decl = astDecl(variable,NULL);

            listAppend(cc->ast_list,ast_decl);
            mapAdd(cc->global_env,variable->gname->data,variable);
            cc->tmp_gvar_decl = variable;

            /* `auto foo = <expr>;` at file scope: the variable's type
             * isn't known until the initialiser is parsed, and building
             * the assignment with an unresolved `auto` LHS makes the
             * type-checker reject it. Consume the `=`, parse just the
             * RHS, infer the type, then build the (now well-typed)
             * assignment by hand. */
            /* A function pointer `int (*g)(int) = f;` takes the same
             * path: the token before `=` is `)`, not the name, so the
             * declaration cannot be re-read as an assignment */
            if (type->kind == AST_TYPE_AUTO || name == &fnptr_name) {
                cctrlTokenGet(cc);                  /* consume '=' */
                Ast *rhs = parseExpr(cc,16);
                if (!rhs || !rhs->type) {
                    cctrlRaiseException(cc,
                            "auto cannot be used without an initialiser");
                }
                if (type->kind == AST_TYPE_AUTO) variable->type = rhs->type;
                if (rhs->kind == AST_STRING) {
                    ast_decl->declinit = rhs;
                    parseToplevelDeclEnd(cc,base);
                    return ast_decl;
                }
                Ast *auto_init = is_redecl ? NULL :
                                 parseGlobalConstInit(rhs,variable->type);
                if (auto_init) {
                    ast_decl->declinit = auto_init;
                    parseToplevelDeclEnd(cc,base);
                    return ast_decl;
                }
                int is_err = 0;
                Ast *assign = astBinaryOp(AST_BIN_OP_ASSIGN, variable,
                                          rhs, &is_err);
                *is_global = 1;
                parseToplevelDeclEnd(cc,base);
                return assign;
            }

            cctrlTokenRewind(cc);

            Ast *ast_expr = parseExpr(cc,16); // parseVariableInitialiser(cc,variable,PUNCT_TERM_COMMA|PUNCT_TERM_SEMI);

            Ast *const_init = NULL;
            if (!is_redecl && astIsBinOpKind(ast_expr, AST_BIN_OP_ASSIGN)) {
                const_init = parseGlobalConstInit(ast_expr->right,type);
            }

            if (const_init) {
                ast_decl->declinit = const_init;
                parseToplevelDeclEnd(cc,base);
                return ast_decl;
            }

            if (ast_expr->right->kind != AST_STRING) {
                *is_global = 1;
            } else {
                ast_decl->declinit = ast_expr->right;
                parseToplevelDeclEnd(cc,base);
                return ast_decl;
            }
            parseToplevelDeclEnd(cc,base);
            return ast_expr;
        } else if (type->kind == AST_TYPE_ARRAY) {
            variable = astGVar(type,name->start,name->len,is_static);
            mapAdd(cc->global_env,variable->gname->data,variable);
            cc->tmp_gvar_decl = variable;
            ast = parseVariableInitialiser(cc,variable,PUNCT_TERM_COMMA|PUNCT_TERM_SEMI);
            if (type->kind == AST_TYPE_AUTO) {
                parseAssignAuto(cc,ast);
            }
            parseToplevelInitEnd(cc,base);
            return ast;
        }

        if (tokenPunctIs(tok, '(')) {
            if (is_next_declarator && !(cc->flags & CCTRL_C_SOURCE)) {
                cctrlRaiseException(cc,
                        "Function `%.*s` cannot follow a `,` in a variable declaration",
                        name->len, name->start);
            }
            Ast *fn = parseLinkage(cc,
                    parseFunctionOrDef(cc,type,name->start,name->len,0),
                    is_static);
            /* Anchor to the name token - covers prototypes too, and
             * corrects the in-function anchor (a token get+rewind
             * between name and call left the hint on the `(`). */
            if (fn) {
                fn->line = name->line;
                fn->col = name->col;
            }
            if (fn && (cc->flags & CCTRL_C_SOURCE) &&
                tokenPunctIs(cctrlTokenPeek(cc), ',')) {
                parseToplevelDeclEnd(cc, base);
            }
            return fn;
        }

        if (tokenPunctIs(tok,';') || tokenPunctIs(tok, ',')) {
            parseToplevelDeclEnd(cc,base);
            variable = astGVar(type,name->start,name->len,is_static);
            mapAdd(cc->global_env,variable->gname->data,variable);
            return astDecl(variable,NULL);
        }
        cctrlRaiseException(cc,"Cannot handle '%s'",lexemeToString(tok));
    }
}

void parseToAst(Cctrl *cc) {
    Ast *ast;
    Lexeme *tok;
    int is_global = 0;

    /* The previous parse can leave these dangling: the loop below
     * only resets them when it keeps iterating, not when it breaks at
     * EOF. A stale tmp_locals is fatal for the next parse (the REPL) -
     * the first global statement would listMergeAppend (and free!) a
     * list that may already have been merged and recycled. */
    cc->tmp_locals = NULL;
    cc->localenv = NULL;
    cc->tmp_gvar_decl = NULL;
    cc->tmp_decl_base = NULL;

    /* Top-level recovery point. cctrlRaiseException longjmps here
     * once a CctrlDiagnostic is queued; we wipe function-scoped state
     * and skip tokens until the next plausible decl boundary, then
     * loop. parseCompoundStatementInternal installs its own
     * (finer-grained) recovery point for statements inside a
     * function body and restores ours on return. */
    jmp_buf recovery;
    jmp_buf *prev_recovery = cc->current_recovery;
    cc->current_recovery = &recovery;

    while (1) {
        /* Snapshot the tails of the lists a top-level decl can
         * append to. Mirrors the per-statement snapshot in
         * parseCompoundStatementInternal: if the decl longjmps
         * partway, we truncate any half-built additions so the
         * accumulated program list stays consistent. */
        List *volatile ast_tail = cc->ast_list ? cc->ast_list->prev : NULL;
        List *volatile init_tail = cc->initalisers ? cc->initalisers->prev
                                                   : NULL;
        List *volatile init_locals_tail = cc->initaliser_locals
                                          ? cc->initaliser_locals->prev : NULL;

        if (setjmp(recovery) != 0) {
            cc->tmp_locals = NULL;
            cc->localenv = NULL;
            cc->tmp_func = NULL;
            cc->tmp_rettype = NULL;
            cc->tmp_loop_begin = NULL;
            cc->tmp_loop_end = NULL;
            cc->tmp_decl_base = NULL;
            /* The lists below roll back the half-built AST_DECL; the
             * variable's global_env entry must go with it, or later
             * statements can reference storage that no longer exists. */
            if (cc->tmp_gvar_decl) {
                mapRemove(cc->global_env, cc->tmp_gvar_decl->gname->data);
                cc->tmp_gvar_decl = NULL;
            }
            if (cc->ast_list && ast_tail) {
                ast_tail->next = cc->ast_list;
                cc->ast_list->prev = ast_tail;
            }
            if (cc->initalisers && init_tail) {
                init_tail->next = cc->initalisers;
                cc->initalisers->prev = init_tail;
            }
            if (cc->initaliser_locals && init_locals_tail) {
                init_locals_tail->next = cc->initaliser_locals;
                cc->initaliser_locals->prev = init_locals_tail;
            }
            cctrlSyncToplevel(cc);
            tok = cctrlTokenPeek(cc);
            if (!tok) break;
            continue;
        }

        ast = parseToplevelDef(cc, &is_global);
        cc->tmp_gvar_decl = NULL; /* decl completed - nothing to roll back */
        if (ast == NULL) break;
        if (is_global) {
            listAppend(cc->initalisers,ast);
            if (!listEmpty(cc->tmp_locals)) {
                /* Move the nodes, keep the head: `tmp_locals` comes
                 * from astListNew, so the AST owns it now and freeing
                 * it here would be a double free later. It also
                 * retires the stale-tmp_locals hazard noted at the top
                 * of this function - the head stays valid and empty
                 * rather than being handed back to malloc. */
                listMergeAppendKeep(cc->initaliser_locals,cc->tmp_locals);
            }
        } else if (ast->kind != AST_FUN_PROTO) {
            listAppend(cc->ast_list,ast);
        }
        is_global = 0;
        tok = cctrlTokenPeek(cc);
        if (!tok) break;
        cc->tmp_locals = NULL;
        cc->localenv = NULL;
    }

    cc->current_recovery = prev_recovery;
    /* Scopes are a parse-time structure - nothing downstream reads
     * them - so hand them back now rather than making the next parse
     * carry them. cctrlInitParse repeats this for the paths that leave
     * through a longjmp instead of arriving here. */
    cctrlReleaseScopeMaps(cc);
}
