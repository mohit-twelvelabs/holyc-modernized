#include <ctype.h>
#include <assert.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aostr.h"
#include "ast.h"
#include "cctrl.h"
#include "lexer.h"
#include "parser.h"
#include "list.h"
#include "prsutil.h"
#include "prslib.h"
#include "util.h"

static AstType *parseArrayDimensionsInternal(Cctrl *cc, AstType *base_type);
Ast *parseSubscriptExpr(Cctrl *cc, Ast *ast);

void parseAssignAuto(Cctrl *cc, Ast *ast) {
    if (ast->declinit == NULL) {
        cctrlRaiseException(cc,"auto must have an initaliser");
    }

    if (ast->declinit->kind == AST_FUNC) {
        ast->declvar->type = astMakeFunctionType(
                ast->declinit->type->rettype,
                ast->declinit->params);
        ast->declvar->type->has_var_args = ast->declinit->type->has_var_args;
        ast->declvar->type->rettype->has_var_args = ast->declinit->type->has_var_args;
    //return astMakeFunctionType(rettype,params);
        return;
        cctrlRaiseException(cc,"auto with functions is not yet supported");
    }
    ast->declvar->type = ast->declinit->type;
}

AstType *parseReturnAuto(Cctrl *cc, Ast *retval) {
    switch (retval->kind) {
        case AST_LVAR:
        case AST_STRING:
        case AST_ASM_FUNCALL:
        case AST_FUNPTR_CALL:
        case AST_FUNCALL:
        case AST_FUNPTR:
        case AST_LITERAL:
        case AST_BINOP: {
            return astTypeCopy(retval->type);
        }
        default:
            cctrlRaiseException(cc,"Could not determine return type for %s()",
                    cc->tmp_fname->data);

    }
}

/* A pointer to `type`. hcc spells a function pointer as the function
 * type itself, so a pointer to a C function type is that type */
AstType *parseMakePointerType(AstType *type) {
    if (type->kind == AST_TYPE_FUNC && type->c_fn_object) {
        AstType *fn = astTypeCopy(type);
        fn->c_fn_object = 0;
        return fn;
    }
    return astMakePointerType(type);
}

AstType *parsePointerType(Cctrl *cc, AstType *type) {
    Lexeme *tok;
    while (1) {
        tok = cctrlTokenGet(cc);
        if (!tokenPunctIs(tok, '*')) {
            cctrlTokenRewind(cc);
            return type;
        }
        type = parseMakePointerType(type);
    }
    return type;
}

/* The `(params)` of a function pointer type. Its parameter names
 * (and a `...`'s argc/argv) belong to no scope the caller can see, and
 * at file scope there is no scope at all, so they get one of their own */
static AstType *parseFunctionPointerParams(Cctrl *cc, AstType *rettype) {
    int has_var_args = 0;
    Map *saved_env = cc->localenv;
    List *saved_locals = cc->tmp_locals;
    cc->localenv = cctrlCreateAstMap(cc);
    cc->tmp_locals = NULL;
    Vec *params = parseParams(cc,')',&has_var_args,0);
    cc->localenv = saved_env;
    cc->tmp_locals = saved_locals;
    AstType *type = astMakeFunctionType(rettype, params);
    type->has_var_args = has_var_args;
    return type;
}

AstType *parseFunctionPointerType(Cctrl *cc,
                                  char **fnptr_name,
                                  int *fnptr_name_len,
                                  AstType *rettype)
{
    Lexeme *fname;
    cctrlTokenExpect(cc,'*');
    fname = cctrlTokenGet(cc);
    if (tokenPunctIs(fname, ')')) {
        /* Unnamed, as in a prototype: `int f(int (*)(int));` */
        static int anon_fnptr = 0;
        char *anon = mprintf("__fnptr_anon%d", anon_fnptr++);
        cctrlTokenRewind(cc);
        *fnptr_name = anon;
        *fnptr_name_len = (int)strlen(anon);
        cctrlTokenExpect(cc,')');
        cctrlTokenExpect(cc,'(');
        return parseFunctionPointerParams(cc, rettype);
    }
    if (fname->tk_type != TK_IDENT) {
        cctrlRaiseException(cc,"Expected function pointer name got: %s",
                lexemeToString(fname));
    }
    *fnptr_name = fname->start;
    *fnptr_name_len = fname->len;
    /* `T (*name[2][3])(args)`: an array of function pointers. The
     * dimensions come first in the source but wrap the function type,
     * so read them against a placeholder and rebuild afterwards */
    AstType *placeholder = astTypeCopy(ast_int_type);
    AstType *dims = parseArrayDimensions(cc, placeholder);
    cctrlTokenExpect(cc,')');
    cctrlTokenExpect(cc,'(');
    AstType *fn = parseFunctionPointerParams(cc, rettype);
    if (dims == placeholder) return fn;
    int lens[16], n = 0;
    for (AstType *t = dims; t != placeholder && n < 16; t = t->ptr) {
        lens[n++] = t->len;
    }
    while (n--) fn = astMakeArrayType(fn, lens[n]);
    return fn;
}

Ast *parseFunctionPointer(Cctrl *cc, AstType *rettype) {
    Ast *ast;
    char *fnptr_name;
    int fnptr_name_len;
    AstType *fnptr_type;

    fnptr_type = parseFunctionPointerType(cc,
            &fnptr_name,
            &fnptr_name_len,
            rettype);

    if (fnptr_type->kind == AST_TYPE_ARRAY) {
        /* An array of function pointers is an ordinary array variable */
        return astLVar(fnptr_type, fnptr_name, fnptr_name_len);
    }

    Vec *params = fnptr_type->params;
    //fnptr_type = astMakeFunctionType(fnptr_type, params);

    ast = astFunctionPtr(
            fnptr_type,
            fnptr_name,
            fnptr_name_len,
            params);
    return ast;
}

/* ---- C declarators ----
 *
 * declarator  := '*'* direct
 * direct      := name? suffix* | '(' declarator ')' suffix*
 * suffix      := '[' n? ']' | '(' params ')'
 *
 * A parenthesised declarator binds tighter than the suffixes after it:
 * `int (*p)[3]` is a pointer to int[3], `int (*f(int))(char)` a function
 * of int returning a pointer to a function of char. The inner part is
 * read against a placeholder and the placeholder swapped, afterwards,
 * for the type the outer suffixes make. */

/* Rebuild `t` with `hole` replaced by `with` */
static AstType *parseDeclRebuild(AstType *t, AstType *hole, AstType *with) {
    if (t == hole) return with;
    switch (t->kind) {
        case AST_TYPE_POINTER:
            return parseMakePointerType(parseDeclRebuild(t->ptr, hole, with));
        case AST_TYPE_ARRAY:
            return astMakeArrayType(parseDeclRebuild(t->ptr, hole, with),
                                    t->len);
        case AST_TYPE_FUNC: {
            if (!t->rettype) return t;
            AstType *fn = astMakeFunctionType(
                    parseDeclRebuild(t->rettype, hole, with), t->params);
            fn->has_var_args = t->has_var_args;
            fn->c_fn_object = t->c_fn_object;
            return fn;
        }
        default:
            return t;
    }
}

/* After a `(`: does a nested declarator follow, rather than the
 * parameters of an abstract function type (`int (int)`, `int ()`)? */
static int parseIsNestedDeclarator(Cctrl *cc) {
    Lexeme *next = cctrlTokenPeekBy(cc, 1);
    if (!next) return 0;
    if (tokenPunctIs(next, '*') || tokenPunctIs(next, '(') ||
        tokenPunctIs(next, '[') || tokenPunctIs(next, '^')) {
        return 1;
    }
    return next->tk_type == TK_IDENT && !parseIsTypeStart(cc, next);
}

/* `[n]...` or `(params)` after a declarator's name */
static AstType *parseDeclSuffixes(Cctrl *cc, AstType *base, Vec **fn_params) {
    Lexeme *tok = cctrlTokenPeek(cc);
    if (tokenPunctIs(tok, '[')) {
        return parseArrayDimensions(cc, base);
    }
    if (tokenPunctIs(tok, '(')) {
        cctrlTokenGet(cc);
        AstType *fn = parseFunctionPointerParams(cc, base);
        fn->c_fn_object = 1;
        if (fn_params) *fn_params = fn->params;
        return fn;
    }
    return base;
}

static AstType *parseCDeclaratorInternal(Cctrl *cc, AstType *type,
                                         Lexeme **name, Vec **fn_params)
{
    while (1) {
        Lexeme *t = cctrlTokenPeek(cc);
        if (tokenKwIs(t, KW_VOLATILE)) {
            cctrlTokenGet(cc);         /* `int * volatile p` */
        } else if (tokenPunctIs(t, '*')) {
            cctrlTokenGet(cc);
            type = parseMakePointerType(type);
        } else {
            break;
        }
    }
    Lexeme *tok = cctrlTokenPeek(cc);
    if (tokenPunctIs(tok, '(') && parseIsNestedDeclarator(cc)) {
        cctrlTokenGet(cc);
        AstType *hole = astTypeCopy(ast_int_type);
        AstType *inner = parseCDeclaratorInternal(cc, hole, name, fn_params);
        cctrlTokenExpect(cc, ')');
        AstType *outer = parseDeclSuffixes(cc, type, NULL);
        return parseDeclRebuild(inner, hole, outer);
    }
    if (tok && tok->tk_type == TK_IDENT) {
        *name = cctrlTokenGet(cc);
        return parseDeclSuffixes(cc, type, fn_params);
    }
    /* Abstract: no name */
    return parseDeclSuffixes(cc, type, NULL);
}

/* Should the declarator ahead be read as C reads it? Always in C. In
 * HolyC only where HolyC's own syntax has nothing to offer: it reads
 * `(*name)(params)`, `(*name[2])(params)` and `(*)(params)` itself,
 * and any other declarator in parentheses - `(*rows)[3]`,
 * `(**fp)(I32)`, `(*Pick(I32 i))(I32)` - would be a syntax error. */
int parseWantsCDeclarator(Cctrl *cc) {
    if (cc->flags & CCTRL_C_SOURCE) return 1;
    int i = 0;
    Lexeme *t = cctrlTokenPeekAhead(cc, 0);
    while (tokenPunctIs(t, '*')) t = cctrlTokenPeekAhead(cc, ++i);
    if (!tokenPunctIs(t, '(')) return 0;
    Lexeme *star = cctrlTokenPeekAhead(cc, i + 1);
    if (!tokenPunctIs(star, '*')) return 1;
    Lexeme *name = cctrlTokenPeekAhead(cc, i + 2);
    Lexeme *after = cctrlTokenPeekAhead(cc, i + 3);
    if (tokenPunctIs(name, ')')) return !tokenPunctIs(after, '(');
    if (!name || name->tk_type != TK_IDENT) return 1;
    if (tokenPunctIs(after, '[')) return 0;
    if (!tokenPunctIs(after, ')')) return 1;
    return !tokenPunctIs(cctrlTokenPeekAhead(cc, i + 4), '(');
}

/* A C declarator over `base` (pointers not yet read). `*name` gets the
 * declared name, or NULL for an abstract declarator; `*fn_params`, if
 * asked for, the parameters when the name is declared a function. */
AstType *parseCDeclarator(Cctrl *cc, AstType *base, Lexeme **name,
                          Vec **fn_params)
{
    *name = NULL;
    if (fn_params) *fn_params = NULL;
    return parseCDeclaratorInternal(cc, base, name, fn_params);
}

/* What a C parameter of `type` really is: arrays and functions are
 * passed as pointers */
AstType *parseCAdjustParamType(AstType *type) {
    if (type->kind == AST_TYPE_ARRAY) return astMakePointerType(type->ptr);
    if (type->kind == AST_TYPE_FUNC && type->c_fn_object) {
        return parseMakePointerType(type);
    }
    return type;
}

/* `lastclass` as a default value: at each call it becomes the name of the
 * previous argument's type, pointers taken off - `ClassRep(Fs)` passes
 * "CTask". This one node marks it until the call fills it in. */
static Ast parse_lastclass_node;
static Ast *parse_lastclass_marker = &parse_lastclass_node;

static Ast *parseLastClassName(Cctrl *cc, Ast *prev) {
    char *name = "U0";
    if (prev && prev->type) {
        AstType *t = prev->type;
        while ((t->kind == AST_TYPE_POINTER || t->kind == AST_TYPE_ARRAY) &&
               t->ptr) {
            t = t->ptr;
        }
        name = t->clsname ? t->clsname->data : astTypeToString(t);
    }
    int len = (int)strlen(name);
    return cctrlGetOrSetString(cc, name, len, len + 1);
}

static void parseFillLastClass(Cctrl *cc, Vec *argv) {
    for (u64 i = 0; argv && i < argv->size; ++i) {
        if (argv->entries[i] == parse_lastclass_marker) {
            argv->entries[i] = parseLastClassName(cc,
                    i > 0 ? (Ast *)argv->entries[i - 1] : NULL);
        }
    }
}

Ast *parseDefaultFunctionParam(Cctrl *cc, Ast *var) {
    if (var->type->kind == AST_TYPE_ARRAY) {
        cctrlRaiseException(cc,"Cannot have a default value of type array");
    }
    Lexeme *peek = cctrlTokenPeek(cc);
    if (peek && peek->tk_type == TK_IDENT && peek->len == 9 &&
        !memcmp(peek->start, "lastclass", 9)) {
        cctrlTokenGet(cc);
        parse_lastclass_node.kind = AST_STRING;
        parse_lastclass_node.type = astMakePointerType(ast_u8_type);
        return astFunctionDefaultParam(var, parse_lastclass_marker);
    }
    Ast *init = parseExpr(cc,16);
    return astFunctionDefaultParam(var,init);
}

Vec *parseParams(Cctrl *cc, s64 terminator, int *has_var_args, int store) {
    Vec *params = astVecNew();

    Lexeme *tok, *pname;
    AstType *type;
    Ast *var;
    int arg_count = 0;

    tok = cctrlTokenGet(cc);
    if (tokenPunctIs(tok,terminator)) {
        return params;
    }
    cctrlTokenRewind(cc);
    
    while (1) {
        Lexeme *dname = NULL;
        pname = cctrlTokenPeek(cc);

        /* `extern "c" ...` spells C's `...` in HolyC: a definition,
         * prototype or function pointer type that takes its extra
         * arguments the platform C way (what `...` means in a C file) */
        int c_ellipsis = cctrlCVariadicABI(cc);
        if (pname && pname->tk_type == TK_KEYWORD && pname->i64 == KW_EXTERN) {
            Lexeme *abi = cctrlTokenPeekBy(cc, 1);
            Lexeme *dots = cctrlTokenPeekBy(cc, 2);
            if (abi && abi->tk_type == TK_STR && abi->len == 1 &&
                abi->start[0] == 'c' && tokenPunctIs(dots, TK_ELLIPSIS)) {
                cctrlTokenGet(cc);
                cctrlTokenGet(cc);
                pname = cctrlTokenPeek(cc);
                c_ellipsis = 1;   /* on every target */
            }
        }

        /* VarArgs */
        if (tokenPunctIs(pname, TK_ELLIPSIS) && c_ellipsis) {
            /* C's `...`: the callee gets no argc/argv - <stdarg.h>
             * walks the arguments from __builtin_va_region() - and
             * callers pass them the platform C way */
            cctrlTokenGet(cc);
            var = astVarArgs();
            var->argc = NULL;
            var->argv = NULL;
            vecPush(params, var);
            *has_var_args = 1;
            cctrlTokenExpect(cc,terminator);
            return params;
        }
        if (tokenPunctIs(pname, TK_ELLIPSIS)) {
            cctrlTokenGet(cc);
            var = astVarArgs();
            mapAdd(cc->localenv,var->argc->lname->data,var->argc);
            mapAdd(cc->localenv,var->argv->lname->data,var->argv);
            
            vecPush(params, var);

            if (cc->tmp_locals) {
                listAppend(cc->tmp_locals, var->argc);
                listAppend(cc->tmp_locals, var->argv);
            }
            *has_var_args = 1;
            /* Var args _has_ to be last */
            cctrlTokenExpect(cc,terminator);
            return params;
        }

        if (cc->flags & CCTRL_C_SOURCE) {
            /* Every C parameter shape through the one declarator:
             * `int x[static 5]`, `int (*)[3]`, `int (int)`, `char **` */
            type = parseCDeclarator(cc, parseDeclSpec(cc), &dname, NULL);
c_param:
            if (!dname && arg_count == 0 && type->kind == AST_TYPE_VOID &&
                tokenPunctIs(cctrlTokenPeek(cc), terminator)) {
                cctrlTokenGet(cc);
                return params;
            }
            arg_count++;
            type = parseCAdjustParamType(type);
            if (type->kind == AST_TYPE_FUNC) {
                static int anon_fnptr_param = 0;
                char *fpname = dname ? dname->start
                             : mprintf("__fnptr_anonp%d", anon_fnptr_param++);
                int fplen = dname ? dname->len : (int)strlen(fpname);
                var = astFunctionPtr(type, fpname, fplen, type->params);
                if (!mapAddOrErr(cc->localenv,var->fname->data,var)) {
                    cctrlRaiseException(cc,"variable %s already declared",
                            astLValueToString(var,0));
                }
            } else {
                var = dname ? astLVar(type, dname->start, dname->len)
                            : astLVar(type, "_unknown", 7);
                if (dname) {
                    var->line = dname->line;
                    var->col = dname->col;
                    if (store &&
                        !mapAddOrErr(cc->localenv,var->lname->data,var)) {
                        cctrlRaiseException(cc,"variable %s already declared",
                                astLValueToString(var,0));
                    }
                }
            }
            if (cc->tmp_locals) {
                listAppend(cc->tmp_locals, var);
            }
            tok = cctrlTokenGet(cc);
            if (tokenPunctIs(tok, '=')) {
                /* HolyC default argument, as in tos.HH */
                Ast *def = parseDefaultFunctionParam(cc, var);
                if (type->kind == AST_TYPE_FUNC) var->default_fn = def;
                var = def;
                tok = cctrlTokenGet(cc);
            }
            vecPush(params, var);
            if (tokenPunctIs(tok, terminator)) {
                return params;
            }
            if (!tokenPunctIs(tok, ',')) {
                cctrlRaiseException(cc,"Comma expected, got %s",
                        lexemeToString(tok));
            }
            continue;
        }

        type = parseDeclSpec(cc);
        int pinned_kind;
        AoStr *pinned_reg;
        parseRegModifier(cc, &pinned_kind, &pinned_reg);
        if (pinned_kind == LVAR_AUTO && parseWantsCDeclarator(cc)) {
            /* `I32 (**fp)(I32)`: no HolyC spelling, read it as C does */
            type = parseCDeclarator(cc, type, &dname, NULL);
            goto c_param;
        }
        pname = cctrlTokenGet(cc);
        if (pname == NULL) {
            cctrlRaiseException(cc,
                    "Unexpected end of input in parameter list");
        }

        if (tokenPunctIs(pname, ')') && arg_count == 0) {
            if (type->kind == AST_TYPE_VOID) {
                return params;
            }
        }

        arg_count++;
        if (pname->tk_type != TK_IDENT) {
            /* Function pointer */
            if (tokenPunctIs(pname, '(')) {
                type = parseArrayDimensions(cc,type);
                if (type->kind == AST_TYPE_ARRAY) {
                    type = astMakePointerType(type->ptr);
                }
                var = parseFunctionPointer(cc, type);
                if (!mapAddOrErr(cc->localenv,var->fname->data,var)) {
                    cctrlRaiseException(cc,"variable %s already declared",
                            astLValueToString(var,0));
                }
                if (cc->tmp_locals) {
                    listAppend(cc->tmp_locals, var);
                }

                tok = cctrlTokenGet(cc);
                if (tokenPunctIs(tok, '=')) {
                    Ast *default_fnptr = parseDefaultFunctionParam(cc,var);
                    var->default_fn = default_fnptr;
                    vecPush(params, default_fnptr);
                    tok = cctrlTokenGet(cc);
                } else {
                    vecPush(params, var);
                }

                if (tokenPunctIs(tok, terminator)) {
                    return params;
                }
                continue;
            } else if (tokenPunctIs(pname,',') || tokenPunctIs(pname,')')) {
                type = parseArrayDimensions(cc,type);
                if (type->kind == AST_TYPE_ARRAY) {
                    type = astMakePointerType(type->ptr);
                }
                var = astLVar(type,"_unknown",7);
                /* Anonymous param can still carry a `reg <REG>` modifier
                 * (TempleOS-style `Foo(I64 reg X19, I64 reg X20)` -
                 * names omitted, register IS the identity). */
                var->pinned_kind = pinned_kind;
                var->pinned_reg = pinned_reg;
                if (cc->tmp_locals) {
                    listAppend(cc->tmp_locals, var);
                }
                vecPush(params, var);

                if (tokenPunctIs(pname, terminator)) {
                    return params;
                }
                continue;
            } else {
                cctrlRaiseException(cc,"Identifier expected, got: %s",
                        lexemeToString(pname));
            }
        }

        type = parseArrayDimensions(cc,type);
        if (type->kind == AST_TYPE_ARRAY) {
            type = astMakePointerType(type->ptr);
        }
        var = astLVar(type,pname->start,pname->len);
        /* Anchor the param to its name token (astNew stamped whatever
         * token the parser had just consumed). */
        var->line = pname->line;
        var->col = pname->col;
        var->pinned_kind = pinned_kind;
        var->pinned_reg = pinned_reg;

        tok = cctrlTokenGet(cc);
        if (tokenPunctIs(tok, '=')) {
            var = parseDefaultFunctionParam(cc,var);
            if (store) {
                if (!mapAddOrErr(cc->localenv,var->declvar->lname->data,var)) {
                    cctrlRaiseException(cc,"variable %s already declared",
                            astLValueToString(var,0));
                }
            }
            tok = cctrlTokenGet(cc);
        } else {
            if (store) {
                if (!mapAddOrErr(cc->localenv,var->lname->data,var)) {
                        cctrlRaiseException(cc,"variable %s already declared",
                            astLValueToString(var,0));
                }
            }
       }

        if (cc->tmp_locals) {
            listAppend(cc->tmp_locals, var);
        }

        vecPush(params, var);

        if (tokenPunctIs(tok,terminator)) {
            return params;
        }

        if (!tokenPunctIs(tok,',')) {
            cctrlRaiseException(cc,"Comma expected, got %s",
                    lexemeToString(tok));
        }
    }
}

/* Can `tok` start a type: a type name or a C tag keyword */
int parseIsTypeStart(Cctrl *cc, Lexeme *tok) {
    if (!tok) return 0;
    if (tok->tk_type == TK_KEYWORD) {
        switch (tok->i64) {
            case KW_CLASS: case KW_UNION: case KW_ENUM: case KW_VOLATILE:
                return 1;
        }
    }
    if (tok->tk_type != TK_IDENT && tok->tk_type != TK_KEYWORD) return 0;
    return cctrlGetTypeOfToken(cc, tok) != NULL;
}

/* `struct Tag`, `struct Tag {...}` or `struct {...}` (and `union`) in a
 * type. `kw` has been consumed. A tag that is used before it is defined
 * becomes an incomplete class, completed when its definition arrives. */
static AstType *parseTagType(Cctrl *cc, Lexeme *kw) {
    int is_union = kw->i64 == KW_UNION;
    Map *env = is_union ? cc->uniondefs : cc->clsdefs;
    Lexeme *peek = cctrlTokenPeek(cc);
    /* PeekBy(1) is the token after the peeked one */
    Lexeme *after = cctrlTokenPeekBy(cc, 1);

    if (peek && peek->tk_type == TK_IDENT &&
        !tokenPunctIs(after, '{') && !tokenPunctIs(after, ':'))
    {
        cctrlTokenGet(cc);
        AstType *t = mapGetLen(env, peek->start, peek->len);
        if (!t) {
            AoStr *tag = aoStrDupRaw(peek->start, peek->len);
            t = astClassType(NULL, tag, 0, 0);
            if (is_union) t->kind = AST_TYPE_UNION;
            /* `struct S *p;` before (or without) a definition: the tag
             * is declared here */
            t->line = peek->line;
            t->col = peek->col;
            t->file_id = ast_file_hint;
            mapAdd(env, tag->data, t);
        }
        return t;
    }

    /* parseClassOrUnion reads the token before the body as the tag;
     * an anonymous definition hands it the keyword back */
    if (tokenPunctIs(peek, '{')) {
        cctrlTokenRewind(cc);
    }
    Map *saved_env = cc->localenv;
    AstType *t = is_union ? parseUnionDef(cc) : parseClassDef(cc, 0);
    cc->localenv = saved_env;
    return t;
}

/* `enum [Tag] [{ A, B = 5, C }]`. The enumerators become integer
 * constants, the type is a 32 bit int as in C. */
/* C: an enum none of whose values is negative is an `unsigned int`, as
 * clang and gcc make it (a bit-field of it zero-extends). Tags kept
 * here so a later `enum Tag` gets the same type. */
static Set *parse_unsigned_enums = NULL;

/* An enumerator is a macro, and the parser reads ahead: tokens already
 * in the lookahead buffer were expanded with the name's old value. Give
 * them the value just defined, as if they were read after it. */
static void parseEnumRefreshLookahead(Cctrl *cc, char *name, int len,
                                      Lexeme *def) {
    TokenRingBuffer *rb = cc->token_buffer;
    for (s64 i = 0; rb && i < rb->size; ++i) {
        s64 idx = tokenRingBufferGetIdx(rb->tail + i, rb->capacity);
        Lexeme *t = rb->entries[idx];
        if (!t || t == def || t->tk_type != TK_I64 || t->len != len ||
            memcmp(t->start, name, len)) continue;
        if (def && t->i64 == def->i64) continue;
        Lexeme *fresh = lexemeCopy(t);
        if (def) {
            fresh->i64 = def->i64;
        } else {
            /* the name means nothing any more: an identifier again */
            fresh->tk_type = TK_IDENT;
            fresh->i64 = 0;
        }
        rb->entries[idx] = fresh;
    }
}

typedef struct ParseEnumShadow {
    char *name;
    Lexeme *old; /* NULL: the name was not a macro */
} ParseEnumShadow;

void parseEnumScopeRestore(Cctrl *cc, u64 mark) {
    while (cc->enum_shadow && cc->enum_shadow->size > mark) {
        ParseEnumShadow *sh = (ParseEnumShadow *)
            cc->enum_shadow->entries[--cc->enum_shadow->size];
        int len = (int)strlen(sh->name);
        mapRemove(cc->macro_defs, sh->name);
        if (sh->old) mapAdd(cc->macro_defs, sh->name, sh->old);
        parseEnumRefreshLookahead(cc, sh->name, len, sh->old);
        free(sh);
    }
}

static AstType *parseEnum(Cctrl *cc) {
    Lexeme *peek = cctrlTokenPeek(cc);
    char *tag = NULL;
    int any_negative = 0;
    if (peek && peek->tk_type == TK_IDENT) {
        tag = strndup(peek->start, peek->len);
        cctrlTokenGet(cc);
        peek = cctrlTokenPeek(cc);
    }
    if (!(peek && tokenPunctIs(peek, '{'))) {
        /* `enum Tag` used, not defined */
        if ((cc->flags & CCTRL_C_SOURCE) && tag && parse_unsigned_enums &&
            setHas(parse_unsigned_enums, tag)) {
            free(tag);
            return cctrlGetKeyWord(cc, "U32", 3);
        }
        free(tag);
        return cctrlGetKeyWord(cc, "I32", 3);
    }
    if (peek && tokenPunctIs(peek, '{')) {
        s64 value = 0;
        cctrlTokenGet(cc);
        while (1) {
            Lexeme *name = cctrlTokenGet(cc);
            if (!name) {
                cctrlRaiseException(cc, "Unexpected end of input in enum");
            }
            if (tokenPunctIs(name, '}')) break;
            /* An enumerator is a constant from where it is defined on,
             * so defining the name again - lz4's LZ4_STATIC_ASSERT,
             * `{ enum { LZ4_static_assert = ... }; }`, used twice - reads
             * the old value in its place. Its spelling is still the
             * name; a numeral's never starts with a letter. */
            int redefined = name->tk_type == TK_I64 && name->len > 0 &&
                            (isalpha((unsigned char)name->start[0]) ||
                             name->start[0] == '_');
            if (name->tk_type != TK_IDENT && !redefined) {
                cctrlRaiseException(cc, "Expected an enumerator name got `%.*s`",
                        name->len, name->start);
            }
            /* copy: the name token may be a recycled ring buffer slot */
            char *ident = strndup(name->start, name->len);
            int ident_len = name->len;
            int line = name->line;
            Lexeme *next = cctrlTokenGet(cc);
            if (tokenPunctIs(next, '=')) {
                Ast *init = parseExpr(cc, 16);
                int ok = 1;
                if (!init) {
                    cctrlRaiseException(cc, "Expected a value for enumerator `%s`",
                            ident);
                }
                value = evalIntConstExprOrErr(init, &ok);
                if (!ok) {
                    cctrlRaiseException(cc,
                            "Enumerator `%s` must be a constant integer", ident);
                }
                next = cctrlTokenGet(cc);
            }
            if (value < 0) any_negative = 1;
            Lexeme *le = lexemeNew(ident, ident_len);
            le->tk_type = TK_I64;
            le->i64 = value;
            le->line = line;
            le->pp_flags = 0;
            if (cc->localenv) {
                /* in a block: the name's outer meaning comes back at `}` */
                if (!cc->enum_shadow) cc->enum_shadow = vecNew(&vec_ast_type);
                ParseEnumShadow *sh = (ParseEnumShadow *)malloc(sizeof(*sh));
                sh->name = strdup(ident);
                sh->old = (Lexeme *)mapGet(cc->macro_defs, ident);
                vecPush(cc->enum_shadow, sh);
            }
            mapRemove(cc->macro_defs, ident);
            mapAdd(cc->macro_defs, ident, le);
            parseEnumRefreshLookahead(cc, ident, ident_len, le);
            value++;
            if (tokenPunctIs(next, '}')) break;
            if (!tokenPunctIs(next, ',')) {
                cctrlRaiseException(cc, "Expected `,` or `}` in enum got `%.*s`",
                        next->len, next->start);
            }
        }
    }
    if ((cc->flags & CCTRL_C_SOURCE) && !any_negative) {
        if (tag) {
            if (!parse_unsigned_enums) {
                parse_unsigned_enums = setNew(32, &set_cstring_type);
            }
            setAdd(parse_unsigned_enums, tag);
        }
        return cctrlGetKeyWord(cc, "U32", 3);
    }
    free(tag);
    return cctrlGetKeyWord(cc, "I32", 3);
}

/* `(T){ ... }`: an unnamed local initialised in place */
Ast *parseCompoundLiteral(Cctrl *cc, AstType *type) {
    static int literal_id = 0;
    char name[32];
    Ast *init;

    int at_file_scope = !cc->tmp_locals || !cc->tmp_func;
    int len = snprintf(name, sizeof(name), "__literal%d", literal_id++);

    int is_aggregate = type->kind == AST_TYPE_ARRAY ||
        ((type->kind == AST_TYPE_CLASS || type->kind == AST_TYPE_UNION) &&
         !type->is_intrinsic);
    if (is_aggregate) {
        init = parseDeclArrayInitInt(cc, type);
        if (type->kind == AST_TYPE_ARRAY && type->len == -1) {
            int n = init->kind == AST_STRING ? (int)init->real_len
                                             : (int)listCount(init->arrayinit);
            type->len = n;
            type->size = n * type->ptr->size;
        }
    } else {
        cctrlTokenExpect(cc, '{');
        init = parseExpr(cc, 16);
        if (tokenPunctIs(cctrlTokenPeek(cc), ',')) cctrlTokenGet(cc);
        cctrlTokenExpect(cc, '}');
    }

    if (at_file_scope) {
        /* `T *p = &(T){...};` at file scope: the literal is an unnamed
         * static object, emitted as data like any initialised global */
        Ast *gvar = astGVar(type, name, len, 1);
        if (!is_aggregate) {
            Ast *folded = parseGlobalConstInit(init, type);
            if (!folded) {
                cctrlRaiseException(cc,
                        "A compound literal at file scope needs a "
                        "constant initialiser");
            }
            init = folded;
        }
        Ast *decl = astDecl(gvar, init);
        mapAdd(cc->global_env, gvar->gname->data, gvar);
        listAppend(cc->ast_list, decl);
        return gvar;
    }

    Ast *var = astLVar(type, name, len);
    listAppend(cc->tmp_locals, var);

    Ast *ast = astNew();
    ast->kind = AST_COMPOUND_LIT;
    ast->type = type;
    ast->declvar = var;
    ast->declinit = init;
    return ast;
}

/* A type name as written in a cast or sizeof: `T`, `T *`, `T [4]`,
 * `T (*)(args)`. */
AstType *parseTypeName(Cctrl *cc) {
    AstType *type = parseDeclSpec(cc);
    Lexeme *peek = cctrlTokenPeek(cc);
    if (((cc->flags & CCTRL_C_SOURCE) &&
         (tokenPunctIs(peek, '(') || tokenPunctIs(peek, '['))) ||
        (tokenPunctIs(peek, '(') && parseWantsCDeclarator(cc)))
    {
        /* Any abstract declarator: `int (*)[3]`, `int (*(*)(void))(int)` */
        Lexeme *name;
        type = parseCDeclarator(cc, type, &name, NULL);
        if (name) {
            cctrlRaiseException(cc, "Unexpected name `%.*s` in a type name",
                    name->len, name->start);
        }
        if (type->kind == AST_TYPE_FUNC && type->c_fn_object) {
            return parseMakePointerType(type);
        }
        return type;
    }
    if (tokenPunctIs(peek, '(') && tokenPunctIs(cctrlTokenPeekBy(cc, 1), '*')) {
        int has_var_args = 0;
        Map *saved_env = cc->localenv;
        List *saved_locals = cc->tmp_locals;
        cctrlTokenGet(cc);
        cctrlTokenGet(cc);
        while (tokenPunctIs(cctrlTokenPeek(cc), '*')) cctrlTokenGet(cc);
        cctrlTokenExpect(cc, ')');
        cctrlTokenExpect(cc, '(');
        cc->localenv = cctrlCreateAstMap(cc);
        cc->tmp_locals = NULL;
        Vec *params = parseParams(cc, ')', &has_var_args, 0);
        cc->localenv = saved_env;
        cc->tmp_locals = saved_locals;
        type = astMakeFunctionType(type, params);
        type->has_var_args = has_var_args;
        return type;
    }
    return parseArrayDimensions(cc, type);
}

/* C's `typeof(type)` or `typeof(expr)`, after the keyword: the type,
 * as written or of the expression, which is not evaluated */
static AstType *parseCTypeof(Cctrl *cc) {
    cctrlTokenExpect(cc, '(');
    AstType *type;
    if (parseIsTypeStart(cc, cctrlTokenPeek(cc))) {
        type = parseFullType(cc);
    } else {
        Ast *e = parseExpr(cc, 16);
        if (!e || !e->type) {
            cctrlRaiseException(cc, "typeof: cannot tell the type of the operand");
        }
        type = e->type;
    }
    cctrlTokenExpect(cc, ')');
    return type;
}

/* Does not parse pointer types, only the base type */
AstType *parseBaseDeclSpec(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    AstType *type;

    if (!tok) {
        return NULL;
    }

    if (tok->tk_type == TK_KEYWORD) {
        switch (tok->i64) {
            case KW_CLASS:
            case KW_UNION:
                return parseTagType(cc, tok);
            case KW_ENUM:
                return parseEnum(cc);
            case KW_VOLATILE:
                return parseBaseDeclSpec(cc);
            case KW_C_TYPEOF:
                return parseCTypeof(cc);
        }
    }

    if (tok->tk_type == TK_KEYWORD || tok->tk_type == TK_IDENT) {
        if ((type = parseGetType(cc, tok)) == NULL) {
            cctrlRewindUntilStrMatch(cc,tok->start,tok->len,NULL);
            cctrlRaiseException(cc,"Type `%.*s` has not been declared, expected type declaration",tok->len,tok->start);
        }
        return type;
    }
    cctrlRewindUntilStrMatch(cc,tok->start,tok->len,NULL);
    cctrlRaiseException(cc,"Declaration or specfier must be an identifier got %s `%.*s`",
            lexemeTypeToString(tok->tk_type),
            tok->len, tok->start);
}

AstType *parseDeclSpec(Cctrl *cc) {
    AstType *type = parseBaseDeclSpec(cc);
    /* NULL means end-of-input (parseBaseDeclSpec's guard) - no caller
     * can make progress with a missing type, and several deref it. */
    if (type == NULL) {
        cctrlRaiseException(cc,
                "Unexpected end of input, expected a type");
    }
    type = parsePointerType(cc,type);
    return type;
}

static AstType *parseArrayDimensionsInternal(Cctrl *cc, AstType *base_type) {
    Ast *size;
    AstType *type = base_type;
    Lexeme *tok, *next_tok;
    int dimension;

    tok = cctrlTokenGet(cc);
    dimension = -1;

    if (!tokenPunctIs(tok, '[')) {
        cctrlTokenRewind(cc);
        return NULL;
    }

    /* C99 `[static 5]`, `[volatile 5]` (const and restrict never get here) */
    while (tokenKwIs(cctrlTokenPeek(cc), KW_STATIC) ||
           tokenKwIs(cctrlTokenPeek(cc), KW_VOLATILE)) {
        cctrlTokenGet(cc);
    }
    /* C99 `[*]`: a VLA parameter of unspecified size */
    if (tokenPunctIs(cctrlTokenPeek(cc), '*') &&
        tokenPunctIs(cctrlTokenPeekBy(cc, 1), ']')) {
        cctrlTokenGet(cc);
    }
    next_tok = cctrlTokenPeek(cc);

    if (!tokenPunctIs(next_tok, ']')) {
        size = parseExpr(cc,16);
        int ok = 1;
        dimension = evalIntConstExprOrErr(size, &ok);

        if (!ok && (cc->flags & CCTRL_PASTE_DEFINES)) {
            if (size->kind == AST_LVAR) {
                dimension = -3;
                type->clsname = size->lname;
            } else if (astIsArithmetic(size,0)) {
                /* Relent... otherwise this will get far too complicated for a
                 * feature that likely will never be used */
                Ast *left = size->left;
                Ast *right = size->right;
                AoStr *lname = NULL;
                int literal;

                if (left->kind == AST_LVAR && right->kind == AST_LITERAL) {
                    literal = right->i64;
                    lname = left->lname;
                } else if (right->kind == AST_LVAR && left->kind == AST_LITERAL) {
                    literal = left->i64;
                    lname = right->lname;
                } else {
                    goto invalid_subscript;
                }
                
                Lexeme *le = mapGet(cc->macro_defs,lname->data);
                if (le->tk_type != TK_I64) {
                    goto invalid_subscript;
                }

                dimension = literal + le->i64;
            } else {
                goto invalid_subscript;
            }
        } else if (!ok) {
            goto invalid_subscript;
        }
    }

    cctrlTokenExpect(cc,']');
    AstType *sub_type = parseArrayDimensionsInternal(cc,type);
    if (sub_type) {
        if (sub_type->len == -1 && dimension == -1) {
            cctrlRaiseException(cc,"Array size not specified");
        }
        type = sub_type;
    }

    return astMakeArrayType(type,dimension);

invalid_subscript:
    cctrlRewindUntilPunctMatch(cc, '[',NULL);
    cctrlRaiseExceptionFromTo(cc,"Expected constant integer expression",
            '[',']',"Invalid array subscript");
    return NULL;
}

AstType *parseArrayDimensions(Cctrl *cc, AstType *base_type) {
    AstType *type = parseArrayDimensionsInternal(cc,base_type);
    if (type) {
        return type;
    }
    return base_type;
} 

/* Calls TokenGet internally so ensure you are 1 token behind the type */
AstType *parseFullType(Cctrl *cc) {
    AstType *type = parseDeclSpec(cc);
    return parseArrayDimensions(cc,type);
}

void parseDeclInternal(Cctrl *cc, Lexeme **tok, AstType **type) {
    AstType *_type = parseDeclSpec(cc);
    Lexeme *_tok = cctrlTokenGet(cc);
    if (tokenPunctIs(_tok,';')) {
        cctrlTokenRewind(cc);
        *tok = NULL;
        return;
    }

    if (_tok->tk_type != TK_IDENT) {
        cctrlTokenRewind(cc);
        *tok = NULL;
    } else {
        *tok = _tok;
    }
    *type = parseArrayDimensions(cc,_type);
}


Ast *findFunctionDecl(Cctrl *cc, char *fname, int len) {
    Ast *decl;
    /* A local function pointer shadows a global of the same name */
    if (cc->localenv && (decl = mapGetLen(cc->localenv,fname,len)) != NULL &&
        (decl->kind == AST_FUNPTR || decl->kind == AST_LVAR ||
         (decl->kind == AST_GVAR && decl->type &&
          decl->type->kind == AST_TYPE_FUNC))) {
        /* the last: a `static` local function pointer */
        return decl;
    }
    if ((decl = mapGetLen(cc->global_env,fname,len)) != NULL) {
        if (decl->kind == AST_GVAR && decl->type &&
            decl->type->kind == AST_TYPE_FUNC) {
            /* `int (*g)(int);` at file scope */
            return decl;
        }
        if (decl->kind == AST_FUNC ||
            decl->kind == AST_EXTERN_FUNC ||
            decl->kind == AST_FUN_PROTO || decl->kind == AST_ASM_FUNC_BIND) {
            return decl;
        }
    } else if (cc->localenv && (decl = mapGetLen(cc->localenv,fname,len)) != NULL) {
        if (decl->kind == AST_FUNPTR || decl->kind == AST_LVAR) {
            return decl;
        }
    } else if ((decl = mapGetLen(cc->asm_funcs,fname,len)) != NULL) {
        /* Assembly function */
        return decl;
    }
    return NULL;
}

static Vec *parseGetFunctionParams(Ast *def) {
    if (!def) return NULL;

    /* Function-typed references store params on their type; declarations and
     * function pointers store them directly on the AST. */
    if (def->kind == AST_CLASS_REF || def->kind == AST_LVAR || def->kind == AST_GVAR)
        return def->type && def->type->kind == AST_TYPE_FUNC ? def->type->params : NULL;
    return def->params;
}

/* We use this to check function calls against their definitions reusably */
static void parseFunctionArgumentCheck(Cctrl *cc, Ast *def, Vec *argv, char *fname, int len)
{
    Vec *params = parseGetFunctionParams(def);
    int param_count = params ? (int)params->size : 0;
    int arg_count = argv ? (int)argv->size : 0;
    int default_count = 0, required_count = 0, fixed_param_count = param_count;

    /* C: `int f();` says nothing of the parameters - any call goes */
    if ((cc->flags & CCTRL_C_SOURCE) && param_count == 0) return;

    /* count fixed/default/required params and find the varargs point if it exists */
    for (int i = 0; i < param_count; ++i) {
        Ast *param = params->entries[i];
        if (param->kind == AST_VAR_ARGS) {
            fixed_param_count = i;
            break;
        }

        if (param->kind == AST_DEFAULT_PARAM) default_count++;
        else required_count++;
    }

    /* validate each fixed parameter against its call argument */
    for (int i = 0; i < fixed_param_count; ++i) {
        Ast *param = params->entries[i];
        Ast *arg = i < arg_count ? argv->entries[i] : NULL;

        if (!arg || arg->kind == AST_PLACEHOLDER) {
            if (param->kind == AST_DEFAULT_PARAM) continue;

            if (default_count) {
                cctrlRaiseExceptionFromTo(cc, NULL, '(', ')',
                        "Unexpected number of arguments %d in call to %.*s(), argument %d is required",
                        arg_count, len, fname, i + 1);
            }

            cctrlRaiseExceptionFromTo(cc, NULL, '(', ')',
                    "Unexpected number of arguments %d in call to %.*s(), expected %d args",
                    arg_count, len, fname, fixed_param_count);
        }

        AstType *type = param->kind == AST_DEFAULT_PARAM ? param->declvar->type : param->type;
        if (type && astTypeCheck(type,arg,AST_BIN_OP_ASSIGN) == NULL) {
            char *expected = astTypeToColorString(type);
            char *got = astTypeToColorString(arg->type);
            cctrlWarning(cc,"Incompatible function argument, expected '%s' got '%s' in function '%.*s'",
                    expected,got,len,fname);
        }
    }

    /* vararg calls allow extras, but still require fixed args */
    if (fixed_param_count != param_count) {
        if (arg_count < required_count) {
            cctrlRaiseExceptionFromTo(cc, NULL, '(', ')',
                    "Unexpected number of arguments %d in call to %.*s(), expected at least %d args",
                    arg_count, len, fname, required_count);
        }
        return;
    }

    /* non-vararg calls cannot use more than the fixed parameter count */
    if (arg_count > fixed_param_count) {
        if (default_count) {
            cctrlRaiseExceptionFromTo(cc, NULL, '(', ')',
                    "Unexpected number of arguments %d in call to %.*s(), expected args in range %d to %d",
                    arg_count, len, fname, required_count, fixed_param_count);
        }

        cctrlRaiseExceptionFromTo(cc, NULL, '(', ')',
                "Unexpected number of arguments %d in call to %.*s(), expected %d args",
                arg_count, len, fname, fixed_param_count);
    }
}

/* Materialize default values into `argv` so every fixed-parameter position
 * holds a real expression. Mutates in place. Run after
 * parseFunctionArgumentCheck has validated counts/types, so any still-missing
 * position past this point is one the check let through (e.g. inline-only
 * mismatches) and we silently leave alone rather than splice in NULL. */
static void parseFlattenDefaultArgs(Cctrl *cc, Ast *def, Vec *argv) {
    if (!def || !argv) {
        return;
    }
    Vec *params = parseGetFunctionParams(def);
    if (!params)
        return;

    u64 param_count = params->size;
    for (u64 i = 0; i < param_count; ++i) {
        Ast *param = (Ast *)params->entries[i];
        if (!param)
            continue;
        if (param->kind == AST_VAR_ARGS)
            break;

        Ast *def_ast = NULL;
        if (param->kind == AST_DEFAULT_PARAM) {
            def_ast = param->declinit;
        } else if (param->kind == AST_FUNPTR && param->default_fn) {
            def_ast = param->default_fn->declinit;
        }

        int in_bounds = i < argv->size;
        Ast *cur = in_bounds ? (Ast *)argv->entries[i] : NULL;
        if (in_bounds && cur && cur->kind != AST_PLACEHOLDER)
            continue;
        if (!def_ast)
            continue;

        if (in_bounds) argv->entries[i] = def_ast;
        else           vecPush(argv, def_ast);
    }
    parseFillLastClass(cc, argv);
}

/* Wrap any fixed-parameter argument that crosses the int/float boundary
 * in a cast, so codegen converts the value (sitofp/fptosi) instead of
 * reinterpreting the raw bits. C does this implicitly for prototyped
 * params - e.g. `Twice(3)` where `Twice` takes an F64 must pass 3.0.
 * Runs after parseFlattenDefaultArgs so filled-in default values get
 * coerced too. Variadic extras are left alone (no declared type). */
/* Promote F32 arguments in variadic positions (index >= from_idx) to
 * F64. C's default argument promotions widen a float to a double when
 * passed through `...`, and both the C-extern and HolyC printf read the
 * slot as 8 bytes - without this an F32 arg prints as garbage. */
static void parsePromoteVarargFloats(Vec *argv, u64 from_idx) {
    if (!argv)
        return;
    for (u64 i = from_idx; i < argv->size; ++i) {
        Ast *arg = (Ast *)argv->entries[i];
        if (!arg || arg->kind == AST_PLACEHOLDER || !arg->type)
            continue;
        if (astIsFloatType(arg->type) && arg->type->size < 8) {
            argv->entries[i] = astCast(arg, ast_float_type);
        }
    }
}

static void parseCoerceArgs(Ast *def, Vec *argv) {
    Vec *params = parseGetFunctionParams(def);
    if (!params || !argv)
        return;

    u64 param_count = params->size;
    for (u64 i = 0; i < param_count && i < argv->size; ++i) {
        Ast *param = (Ast *)params->entries[i];
        if (!param)
            continue;
        if (param->kind == AST_VAR_ARGS) {
            /* Everything from here on is variadic: widen F32 -> F64. */
            parsePromoteVarargFloats(argv, i);
            break;
        }

        Ast *arg = (Ast *)argv->entries[i];
        if (!arg || arg->kind == AST_PLACEHOLDER || !arg->type)
            continue;

        AstType *type = param->kind == AST_DEFAULT_PARAM
                      ? param->declvar->type : param->type;
        if (!type)
            continue;

        int want_float = astIsFloatType(type);
        int want_int   = astIsIntType(type);
        int got_float  = astIsFloatType(arg->type);
        int got_int    = astIsIntType(arg->type);
        if ((want_float && got_int) || (want_int && got_float) ||
            (type->is_bool && !arg->type->is_bool)) {
            argv->entries[i] = astCast(arg, type);
        } else if (want_float && got_float &&
                   type->size != arg->type->size) {
            /* float <-> float of a different width (e.g. passing an
             * F32 where an F64 param is declared): convert, don't
             * reinterpret the bits. */
            argv->entries[i] = astCast(arg, type);
        }
    }
}

Vec *parseArgv(Cctrl *cc, Ast *decl, s64 terminator, char *fname, int len) {
    List *var_args = NULL;
    Ast *ast, *param = NULL;
    Lexeme *tok;
    Vec *params = NULL;
    int param_idx = 0;

    if (decl) params = parseGetFunctionParams(decl);

    Vec *argv_vec = astVecNew();

    tok = cctrlTokenPeek(cc);

    while (tok && !tokenPunctIs(tok, terminator)) {
        /* For a function with varadic arguments this will never be in bounds */
        int is_in_bounds = params && vecInBounds(params, (unsigned long)param_idx);
        if (is_in_bounds) {
            param = params->entries[param_idx++];
        }

        if (tokenPunctIs(tok, ',')) {
            ast = NULL;
            if (param && param->kind == AST_DEFAULT_PARAM) {
                ast = param->declinit;
            } else if (param && param->kind == AST_FUNPTR) {
                if (param->default_fn != NULL) {
                    ast = param->default_fn->declinit;
                }
            }
            if (ast == NULL) {
                ast = astMakePlaceHolder();
            }

            vecPush(argv_vec, ast);
            cctrlTokenGet(cc);
            tok = cctrlTokenPeek(cc);
            continue;
        }

        ast = parseExpr(cc,16);
        if (ast == NULL) {
            if (param && param->kind == AST_DEFAULT_PARAM) {
                ast = param->declinit;
            }
        }

        if (param != NULL && param->kind == AST_VAR_ARGS) {
            if ((decl && decl->kind == AST_EXTERN_FUNC) || !param->argc) {
                vecPush(argv_vec,ast);
            } else {
                /* Will merge this to the end of the arguments list */
                if (var_args == NULL) {
                    var_args = listNew();
                }
                listAppend(var_args,ast);
            }
        } else {
            vecPush(argv_vec,ast);
        }

        tok = cctrlTokenGet(cc);

        if (tokenPunctIs(tok, terminator)) {
            break;
        }

        if (tok == NULL) {
            cctrlRaiseException(cc,
                    "Unexpected end of input in call to `%.*s` "
                    "(unterminated `( ... )`?)", len, fname);
        }
        if (!tokenPunctIs(tok,',')) {
            cctrlRewindUntilPunctMatch(cc, tok->i64, NULL);
            /* We could have a malformed string as a function argument */
            int is_string = tok->tk_type == TK_STR;
            char terminator = is_string ? '"' : ')';
            char *suggestion = is_string ?
                                "terminate with `\"`" :
                                "terminate with `)`";
            cctrlInfo(cc, "Function call `%.*s` not terminated correctly", len,fname);
            cctrlRaiseSuggestion(cc,suggestion,
                    "Invalid %s `%.*s` while parsing function call, perhaps you meant to terminate the arguments with `%c` or keep going with `,`?",
                    lexemeTypeToString(tok->tk_type),
                   tok->len, tok->start, terminator);
        }

        tok = cctrlTokenPeek(cc);
    }

    if (var_args) {
        /* set the argument count and merge lists */
        vecPush(argv_vec,astI64Type(listCount(var_args)));
        listForEach(var_args) {
            vecPush(argv_vec,(Ast*)it->value);
        }
    }

    if (vecEmpty(argv_vec)) {
        cctrlTokenGet(cc);
    }

    return argv_vec;
}

/* Count printf-style conversion specifiers in a format-string literal. Skips
 * `%%`; each `%...c` (where c is a conversion char) counts as one expected
 * argument, plus one extra for each `*` used as a width or precision. Returns
 * -1 if a trailing/malformed spec is encountered so the caller can skip the
 *  warning rather than report a confusing count. */
static int parseCountPrintfFormatSpecs(const char *fmt, int len) {
    int n = 0;
    int i = 0;
    while (i < len) {
        if (fmt[i] != '%') {
            i++;
            continue;
        }
        if (i + 1 < len && fmt[i+1] == '%') {
            i += 2;
            continue;
        }
        i++; /* past `%` */
        while (i < len) {
            char ch = fmt[i];
            if (ch == '*') n++;
            if (ch == 'd' || ch == 'i' || ch == 'u' || ch == 'o' ||
                ch == 'x' || ch == 'X' || ch == 'e' || ch == 'E' ||
                ch == 'f' || ch == 'F' || ch == 'g' || ch == 'G' ||
                ch == 'c' || ch == 's' || ch == 'p' || ch == 'n' ||
                ch == 'a' || ch == 'A')
            {
                n++;
                i++;
                goto next_spec;
            }
            i++;
        }
        return -1; /* `%` with no terminating conversion */
next_spec: ;
    }
    return n;
}

/* Position of the format string within a known printf-style call's argument
 * list. -1 means this isn't one of the format-checked functions. Single
 * source of truth shared by the pre-parse position snapshot and the
 * post-parse arg-count check. */
static int parseFormatArgIdx(char *fname, int len) {
    /* Feels like we may want to occasionally add to this list? */
    if      (len == 6 && !strncmp(fname, str_lit("printf"))) return 0;
    else if (len == 7 && !strncmp(fname, str_lit("sprintf"))) return 0;
    else if (len == 8 && !strncmp(fname, str_lit("snprintf"))) return 0;
    /* May as well type-check holyc's library too which is even more
     * prone to erroring. */
    else if (len == 9 && !strncmp(fname, str_lit("MStrPrint"))) return 0;
    else if (len == 8 && !strncmp(fname, str_lit("StrPrint"))) return 1;
    else if (len == 8 && !strncmp(fname, str_lit("CatPrint"))) return 1;
    else if (len == 11 && !strncmp(fname, str_lit("CatLenPrint"))) return 2;
    return -1;
}

/* Walk the lookahead buffer past the leading args up to position
 * `fmt_arg_idx`, returning that arg's first token. Used pre-parse to
 * snapshot the format-literal's source position so the format-check
 * diagnostic can underline it - by the time the check runs, parseArgv
 * has long since moved the buffer head. Balances `( [ {` so calls
 * like `StrPrint(getBuf(), "fmt")` don't trip on inner commas. */
static Lexeme *parsePeekArgAt(Cctrl *cc, int fmt_arg_idx) {
    int depth = 0;
    int args_seen = 0;
    for (int off = 0; off <= 64; off++) {
        /* off=0 is the current peek (first not-yet-consumed token);
         * cctrlTokenPeekBy(cc, n) returns the n-th token AFTER that,
         * so we have to dispatch on the two helpers explicitly. */
        Lexeme *tok = off == 0 ? cctrlTokenPeek(cc)
                               : cctrlTokenPeekBy(cc, off);
        if (!tok) return NULL;
        if (tok->tk_type == TK_PUNCT) {
            if (tok->i64 == '(' || tok->i64 == '[' || tok->i64 == '{') {
                depth++;
                continue;
            }
            if (tok->i64 == ')' || tok->i64 == ']' || tok->i64 == '}') {
                if (depth == 0) return NULL;
                depth--;
                continue;
            }
            if (tok->i64 == ',' && depth == 0) {
                args_seen++;
                continue;
            }
        }
        if (args_seen == fmt_arg_idx) return tok;
    }
    return NULL;
}

/* Raise an error when a printf-style call's format-string literal disagrees
 * with the supplied argument count. Very easy footgun. `"%d\n";`
 * Only fires when argv[0] is a real string literal so we stay silent on
 * `printf(fmt, ...)` where the `fmt` is dynamic. */
static void parsePrintfFormatCheck(Cctrl *cc,
                                   Ast *maybe_fn,
                                   Vec *argv,
                                   char *fname,
                                   int len,
                                   int fmt_line,
                                   int fmt_col,
                                   int fmt_len)
{
    if (!argv || argv->size == 0)
        return;

    int fmt_arg_idx = parseFormatArgIdx(fname, len);
    if (fmt_arg_idx == -1) return;

    Ast *fmt_ast = argv->entries[fmt_arg_idx];
    if (!fmt_ast || fmt_ast->kind != AST_STRING || !fmt_ast->sval)
        return;

    int expected = parseCountPrintfFormatSpecs(fmt_ast->sval->data,
            fmt_ast->sval->len);
    if (expected < 0)
        return;

    /* Number of arguments the user actually wrote after the format
     * string. parseArgv stashes everything from the fixed-param slot
     * onwards behind a synthetic count prefix for HolyC-native
     * varargs (printf-the-extern is C-style and has no prefix), so
     * we subtract one extra slot in that case to land on the
     * caller-visible count. */
    int supplied = (int)argv->size - fmt_arg_idx - 1;
    int holyc_vararg = astUsesHolyCVarargs(maybe_fn);
    if (holyc_vararg && supplied > 0) supplied -= 1;
    if (supplied == expected)
        return;

    char *raw = mprintf(
        "printf format expects %d argument%s but %d %s supplied",
        expected, expected == 1 ? "" : "s",
        supplied, supplied == 1 ? "was" : "were");
    AoStr *bold = aoStrNew();
    aoStrCatColoured(bold, ESC_BOLD, raw);
    AoStr *buf = cctrlCreateErrorLineAt(cc, fmt_line, fmt_col, fmt_len,
                                        bold->data, CCTRL_ERROR, NULL);
    aoStrRelease(bold);
    CctrlDiagnostic *d = cctrlMakeDiag(cc, CCTRL_ERROR, buf, NULL);
    cctrlDiagPush(cc, d);
    cctrlTerminate(cc);
}

/* Read function arguments for a function being called */
Ast *parseFunctionArguments(Cctrl *cc, char *fname, int len, s64 terminator) {
    AstType *rettype = NULL;
    Ast *maybe_fn = findFunctionDecl(cc,fname,len);

    /* Snapshot the format-string token's position before parseArgv
     * consumes it, so the format-check below can underline the
     * literal rather than wherever the buffer head landed after
     * parsing all the args. Handles format-arg-at-idx>0 callees
     * (StrPrint, CatPrint, CatLenPrint) by walking past the leading
     * positional args via parsePeekArgAt. */
    int fmt_line = 0, fmt_col = 0, fmt_len = 0;
    int fmt_arg_idx = parseFormatArgIdx(fname, len);
    if (fmt_arg_idx != -1) {
        Lexeme *peek = parsePeekArgAt(cc, fmt_arg_idx);
        if (peek && peek->tk_type == TK_STR) {
            fmt_line = peek->line;
            fmt_col = peek->col;
            /* peek->len is the inner content (escapes kept as 2-char
             * pairs); +2 to cover the surrounding quotes. */
            fmt_len = peek->len + 2;
        }
    }

    Vec *argv = parseArgv(cc,maybe_fn,terminator,fname,len);

    if (maybe_fn) {
        parseFunctionArgumentCheck(cc,maybe_fn,argv,fname,len);
        parseFlattenDefaultArgs(cc, maybe_fn, argv);
        parseCoerceArgs(maybe_fn, argv);
        parsePrintfFormatCheck(cc, maybe_fn, argv, fname, len,
                               fmt_line, fmt_col, fmt_len);


        rettype = maybe_fn->type->rettype;
    }

    if (!maybe_fn) {
        if ((len == 6 && !strncmp(fname,"printf",6))) {
            rettype = ast_int_type;
            /* Implicit C printf(fmt, ...): widen F32 varargs to F64. */
            parsePromoteVarargFloats(argv, 1);
            return astFunctionCall(rettype,fname,len,argv);
        }
        /* Walk back untill we fin the missing function */
        Lexeme *peek = cctrlTokenPeek(cc);
        while (peek->len != len && memcmp(fname,peek->start,len) != 0) {
            cctrlTokenRewind(cc);
            peek = cctrlTokenPeek(cc);
        }
        cctrlRaiseException(cc,"Function: %.*s() not defined",len,fname);
    }

    switch (maybe_fn->kind) {
        case AST_LVAR:
        case AST_GVAR:
        case AST_FUNPTR:
            return astFunctionPtrCall(rettype,fname,len,argv,maybe_fn);

        case AST_ASM_FUNCDEF:
        case AST_ASM_FUNC_BIND:
            return astAsmFunctionCall(rettype,
                    aoStrDup(maybe_fn->asmfname),argv);

        case AST_EXTERN_FUNC:
        case AST_FUNC:
        case AST_FUN_PROTO: {
            Ast *call = astFunctionCall(rettype,fname,len,argv);
            if (maybe_fn->flags & AST_FLAG_C_VARIADIC_PROTO) {
                List *calls = mapGet(cc->c_vararg_calls,
                                     maybe_fn->fname->data);
                if (!calls) {
                    calls = listNew();
                    mapAdd(cc->c_vararg_calls,
                           strdup(maybe_fn->fname->data), calls);
                }
                listAppend(calls, call);
            }
            return call;
        }
        default: {
            cctrlRaiseException(cc,"Unknown function: %.*s", len, fname);
        }
    }
}

/* parse either a function call or a variable being used */
static Ast *parseIdentifierOrFunction(Cctrl *cc, 
                                      char *name, 
                                      int len,
                                      int can_call_function)
{
    Ast *ast = NULL;

    Lexeme *tok = cctrlTokenGet(cc);
    Lexeme *peek = cctrlTokenPeek(cc);
    int is_lparen = tokenPunctIs(tok,'(');

    if (is_lparen && len == 16 && !memcmp(name, "__builtin_expect", 16)) {
        /* GCC's branch hint: the value is the first argument */
        Ast *value = parseExpr(cc, 16);
        cctrlTokenExpect(cc, ',');
        parseExpr(cc, 16);
        cctrlTokenExpect(cc, ')');
        return value;
    }

    if (is_lparen && len == 25 &&
        !memcmp(name, "__builtin_hcc_va_indirect", 25)) {
        /* <stdarg.h>: 1 when a variadic `type` travels as a pointer to a
         * copy - AAPCS64, an aggregate over 16 bytes that is not an HFA */
        AstType *type = parseTypeName(cc);
        cctrlTokenExpect(cc, ')');
        int el = 0, count = 0;
        int indirect = (type->kind == AST_TYPE_CLASS ||
                        type->kind == AST_TYPE_UNION) &&
                       !type->is_intrinsic &&
                       astAapcsClassify(type, &el, &count) == AAPCS_INDIRECT;
        return astI64Type(indirect);
    }

    if (is_lparen && len == 20 &&
        !memcmp(name, "__builtin_hcc_va_hfa", 20)) {
        /* <stdarg.h>, AAPCS64: how a variadic `type` uses the vector
         * registers. (count << 8) | member size for a float or double
         * (count 1) or a Homogeneous Floating-point Aggregate, whose
         * members take one register each; 0 for anything else. */
        AstType *type = parseTypeName(cc);
        cctrlTokenExpect(cc, ')');
        int el = 0, count = 0, hfa = 0;
        if (type->kind == AST_TYPE_FLOAT) {
            hfa = (1 << 8) | type->size;
        } else if ((type->kind == AST_TYPE_CLASS ||
                    type->kind == AST_TYPE_UNION) && !type->is_intrinsic &&
                   astAapcsClassify(type, &el, &count) == AAPCS_HFA) {
            hfa = (count << 8) | el;
        }
        return astI64Type(hfa);
    }

    if (is_lparen && len == 20 &&
        !memcmp(name, "__builtin_hcc_va_sse", 20)) {
        /* <stdarg.h>, x86_64 System V: bit i set when eightbyte i of a
         * variadic `type` travels in an SSE register; 4 when the type is
         * class MEMORY (over 16 bytes) and comes from the stack. */
        AstType *type = parseTypeName(cc);
        cctrlTokenExpect(cc, ')');
        int sse = 0;
        if (type->kind == AST_TYPE_FLOAT) {
            sse = 1;
        } else if ((type->kind == AST_TYPE_CLASS ||
                    type->kind == AST_TYPE_UNION) && !type->is_intrinsic) {
            SysvClass cl[2];
            int n = 0;
            if (astSysvClassify(type, cl, &n)) {
                sse = 4;
            } else {
                for (int i = 0; i < n; ++i)
                    if (cl[i] == SYSV_SSE) sse |= 1 << i;
            }
        }
        return astI64Type(sse);
    }

    if ((ast = cctrlGetVar(cc, name, len)) == NULL) {
        cctrlRewindUntilStrMatch(cc, name, len, NULL);
        peek = cctrlTokenPeek(cc);
        if (tok == NULL) {
            /* Identifier at end of input - nothing to suggest from. */
            cctrlRaiseException(cc,
                    "Variable or function `%.*s` has not been defined",
                    len, name);
        }
        if (tok->tk_type == TK_PUNCT) {
            switch (tok->i64) {
                case '(': {
                    char *msg = mprintf("Try defining function `%.*s()`?",len,name);
                    cctrlRaiseSuggestion(cc,msg,"Variable or function `%.*s` has not been defined", len, name);
                    break;
                }
                case '[': {
                    char *msg = mprintf("Try defining array `I64 %.*s[] = {1, 2, 3}`?",len,name);
                    cctrlRaiseSuggestion(cc,msg,"Variable or function `%.*s` has not been defined", len, name);
                    break;
                }
                default:
                    cctrlRaiseException(cc,"Variable or function `%.*s` has not been defined", len, name);
                    break;
            }
        }
    }

    if (!is_lparen) {
        cctrlTokenRewind(cc);
        if (can_call_function && !(cc->flags & CCTRL_C_SOURCE)) {
            /* Function calls with no arguments are 'Function;'. C has no
             * such call: there a bare function name is its address */
            if ((tokenPunctIs(tok,';') || tokenPunctIs(tok,',') ||
                tokenPunctIs(tok,')'))
                    && parseIsFunction(ast)) {
                Vec *argv = astVecNew();
                parseFunctionArgumentCheck(cc,ast,argv,ast->fname->data,ast->fname->len);
                parseFlattenDefaultArgs(cc, ast, argv);
                if (ast->kind == AST_ASM_FUNC_BIND || ast->kind == AST_ASM_FUNCDEF) {
                    return astAsmFunctionCall(ast->type->rettype,
                            aoStrDup(ast->asmfname),argv);
                } else {
                    return astFunctionCall(ast->type->rettype,
                            ast->fname->data,ast->fname->len,argv);
                }
            }
        }
        if ((cc->flags & CCTRL_C_SOURCE) && parseIsFunction(ast)) {
            /* C: a function designator decays to its address, as `&fn` */
            return astUnaryOperator(ast->type, AST_UN_OP_ADDR_OF, ast);
        }
        return ast;
    }

    /* Is a function call if the next char is '(' and the peek is not a
     * type. peek == NULL (end of input) counts as a call attempt - the
     * argument parser raises the unterminated-`(` diagnostic. */
    if (peek == NULL || !(cctrlGetTypeOfToken(cc,peek) != NULL)) {
        return parseFunctionArguments(cc,name,len,')');
    }

    /* Is a postfix typecast, need to grap the variable and 'ParsePostFixExpr' will do the cast */
    cctrlTokenRewind(cc);
    return ast;
}

static Ast *parsePrimary(Cctrl *cc) {
    Ast *ast;
    Lexeme *prev,*tok;
    int can_call_function = 1;
    cctrlTokenRewind(cc);

    prev = cctrlTokenGet(cc);
    tok = cctrlTokenGet(cc);

    if (!tok) {
        return NULL;
    }

    if (tokenPunctIs(prev,'&')) {
        can_call_function = 0;
    }

    switch (tok->tk_type) {
    case TK_IDENT: {
        ast = parseIdentifierOrFunction(cc, tok->start, tok->len,
                can_call_function);
        return ast;
    }
    case TK_I64: {
        ast = astI64Type(tok->i64);
        u64 v = (u64)tok->i64;
        int is_u = tok->num_suffix & LEX_NUM_UNSIGNED;
        int is_l = tok->num_suffix & LEX_NUM_LONG;
        if (cc->flags & CCTRL_C_SOURCE) {
            /* C's type for the literal: the first of int, unsigned int
             * (not for decimal without `u`), long, unsigned long that
             * holds it, starting from what the suffix allows */
            int dec = !tok->ishex && !(tok->start && tok->start[0] == '0');
            if (!is_l && !is_u && v <= 0x7FFFFFFFULL) {
                ast->type = astTypeCopy(ast_i32_type);
            } else if (!is_l && (is_u || !dec) && v <= 0xFFFFFFFFULL) {
                ast->type = astTypeCopy(ast_u32_type);
            } else if (!is_u && v <= 0x7FFFFFFFFFFFFFFFULL) {
                ast->type = astTypeCopy(ast_int_type);
            } else {
                ast->type = astTypeCopy(ast_uint_type);
            }
        } else if (is_u) {
            ast->type = astTypeCopy(ast_uint_type);
        }
        return ast;
    }
    case TK_F64:
        return astF64Type(tok->f64);
    case TK_CHAR_CONST:
        ast = astCharType(tok->i64);
        if ((cc->flags & CCTRL_C_SOURCE) && tok->i64 <= UCHAR_MAX) {
            /* A C character constant is an int: 'a' is 97, sizeof 4,
             * and '\xFF' is -1 where char is signed, 255 where not */
            ast->i64 = cctrlPlainCharUnsigned(cc)
                ? (s64)(unsigned char)tok->i64
                : (s64)(signed char)tok->i64;
            ast->type = astTypeCopy(ast_i32_type);
            return ast;
        }
        if (tok->i64 > UCHAR_MAX) {
            ast->type = ast_uint_type;
        }
        return ast;
    case TK_STR: {
        s64 real_len = 0;
        AoStr *str = aoStrNew();
        cctrlTokenRewind(cc);
        /* Concatinate adjacent strings together */
        while ((tok = cctrlTokenGet(cc)) != NULL && tok->tk_type == TK_STR) {
            aoStrCatFmt(str,"%.*s",tok->len,tok->start);
            real_len += tok->i64-1;
        }
        real_len++;
        cctrlTokenRewind(cc);
        ast = cctrlGetOrSetString(cc, str->data, str->len, real_len);
        return ast;
    }
    case TK_PUNCT:
        cctrlTokenRewind(cc);
        return NULL;
    case TK_EOF:
        cctrlRaiseException(cc,"Unexpected EOF");
        break;
    default:
        cctrlRaiseException(cc,"Unexpected input %s",astKindToString(tok->tk_type));
    }
}

static int parseGetPriority(Cctrl *cc, Lexeme *tok) {
    if (cc->flags & CCTRL_C_SOURCE) {
        /* C: & ^ | in that order. HolyC binds ^ before & */
        if (tok->i64 == '&') return 9;
        if (tok->i64 == '^') return 10;
    }
    switch (tok->i64) {
    case TK_ARROW: 
    case '.':
    case '(':
        return 1;

    case '[':
        return 2;

    case '!':
    case '~':
    case TK_PLUS_PLUS: 
    case TK_MINUS_MINUS: 
    case TK_PRE_PLUS_PLUS:
    case TK_PRE_MINUS_MINUS:
        return 3;

    case '`':
        /* TempleOS's power operator binds tighter than `*` */
        return (cc->flags & CCTRL_C_SOURCE) ? -1 : 3;

    case '*': case '/': case '%':
        return 4;

    case '-':
    case '+':
        return 5;

    case TK_SHL:
    case TK_SHR:
        return 6;

    case TK_LESS_EQU: 
    case TK_GREATER_EQU:
    case '<':
    case '>':
        return 7;

    case TK_EQU_EQU:
    case TK_NOT_EQU:
        return 8;

    case '^': 
        return 9;
    case '&':
        return 10;
    case '|':
        return 11;

    case TK_AND_AND:
        return 12;

    case TK_OR_OR:
        return 13;

    case '?':
        return 14;

    case '=':
    case TK_ADD_EQU: 
    case TK_SUB_EQU: 
    case TK_MUL_EQU: 
    case TK_DIV_EQU: 
    case TK_MOD_EQU: 
    case TK_AND_EQU: 
    case TK_OR_EQU:  
    case TK_XOR_EQU: 
    case TK_SHL_EQU: 
    case TK_SHR_EQU:
        return 14;

    default:
        return -1;
    }
}

Ast *parseSubscriptExpr(Cctrl *cc, Ast *ast) {
    Ast *subscript = parseExpr(cc,16);
    if (subscript == NULL) {
        cctrlRewindUntilPunctMatch(cc,'[',NULL);
        Lexeme *tok = cctrlTokenPeek(cc);
        cctrlRaiseException(cc,"Failed to parse subscript value last valid %s was `%.*s`",
                lexemeTypeToString(tok->tk_type),tok->len,tok->start);
    }
    cctrlTokenExpect(cc, ']');
    Ast *binop = parseCreateBinaryOp(cc, AST_BIN_OP_ADD, ast, subscript);

    if (!astIsIntType(subscript->type)) {
        cctrlRaiseExceptionFromTo(cc, "Subscript expressions must evaluate to an integer type",
            '[', ']',
            "Cannot subscript `%s` with a %s of type `%s`",
            astTypeToString(ast->type),
            astKindToHumanReadable(subscript),
            astTypeToString(subscript->type));
    }

    if (astTypeIsArray(ast->type) && ast->type->len > 0) {
        int ok = 1;
        const s64 idx = evalIntConstExprOrErr(subscript, &ok);

        if (ok && (idx < 0 || idx >= ast->type->len)) {
            cctrlWarningFromTo(cc, "Valid indexes are 0 to the array length minus one",
                '[', ']',
                "Array index %ld is out of bounds for an array of length %d",
                idx, ast->type->len);
        }
    }

    return astUnaryOperator(binop->type->ptr, AST_UN_OP_DEREF, binop);
}

/* ---- Bitfields ----
 * `s.f` for a field declared `T f : w` reads the T-sized unit holding it
 * and extracts the bits; writing one is a read-modify-write of the unit.
 * Both are plain shifts and masks built here, so nothing after the
 * parser knows bitfields exist. */
static Ast *parseBitLit(u64 v) {
    Ast *lit = astI64Type((s64)v);
    if (v > (u64)INT64_MAX) lit->type = ast_uint_type;
    return lit;
}

static u64 parseBitMask(int width) {
    return width >= 64 ? ~0ULL : ((1ULL << width) - 1);
}

static Ast *parseBitfieldRead(Cctrl *cc, AstBitfield *bf) {
    Ast *v;
    if (bf->issigned) {
        /* Shift the field to the top, then arithmetic-shift it back
         * down so its sign bit spreads */
        v = astCast(bf->unit, ast_int_type);
        int up = 64 - bf->offset - bf->width;
        if (up) v = parseCreateBinaryOp(cc, AST_BIN_OP_SHL, v, parseBitLit(up));
        if (bf->width < 64) {
            v = parseCreateBinaryOp(cc, AST_BIN_OP_SHR, v,
                                    parseBitLit(64 - bf->width));
        }
    } else {
        v = astCast(bf->unit, ast_uint_type);
        if (bf->offset) {
            v = parseCreateBinaryOp(cc, AST_BIN_OP_SHR, v, parseBitLit(bf->offset));
        }
        v = parseCreateBinaryOp(cc, AST_BIN_OP_BIT_AND, v,
                                parseBitLit(parseBitMask(bf->width)));
        v = astCast(v, ast_int_type);
    }
    v->bitfield = bf;
    return v;
}

/* `unit = (unit & ~(mask << off)) | ((value & mask) << off)` */
static Ast *parseBitfieldStore(Cctrl *cc, AstBitfield *bf, Ast *value) {
    u64 mask = parseBitMask(bf->width);
    u64 keep = ~(mask << bf->offset);
    if (bf->width >= 64) keep = 0;
    Ast *old = parseCreateBinaryOp(cc, AST_BIN_OP_BIT_AND,
                                   astCast(bf->unit, ast_uint_type),
                                   parseBitLit(keep));
    Ast *bits = parseCreateBinaryOp(cc, AST_BIN_OP_BIT_AND,
                                    astCast(value, ast_uint_type),
                                    parseBitLit(mask));
    if (bf->offset) {
        bits = parseCreateBinaryOp(cc, AST_BIN_OP_SHL, bits,
                                   parseBitLit(bf->offset));
    }
    Ast *merged = parseCreateBinaryOp(cc, AST_BIN_OP_BIT_OR, old, bits);
    return parseCreateBinaryOp(cc, AST_BIN_OP_ASSIGN, bf->unit,
                               astCast(merged, bf->unit->type));
}

/* What a field holds once `v` is stored in it: v cut to the field's
 * width, sign-extended if the field is signed */
static Ast *parseBitfieldTruncate(Cctrl *cc, AstBitfield *bf, Ast *v) {
    if (bf->width >= 64) return v;
    if (bf->issigned) {
        int sh = 64 - bf->width;
        v = parseCreateBinaryOp(cc, AST_BIN_OP_SHL, v, parseBitLit(sh));
        return parseCreateBinaryOp(cc, AST_BIN_OP_SHR, v, parseBitLit(sh));
    }
    return parseCreateBinaryOp(cc, AST_BIN_OP_BIT_AND, v,
                               parseBitLit(parseBitMask(bf->width)));
}

static Ast *parseHiddenLocal(Cctrl *cc, AstType *type, const char *what) {
    static int hidden_id = 0;
    char name[48];
    int len = snprintf(name, sizeof(name), "__%s%d", what, hidden_id++);
    Ast *var = astLVar(type, name, len);
    listAppend(cc->tmp_locals, var);
    return var;
}

/* A write to a bitfield, as an expression with C's value:
 *   `s.f = v`, `s.f op= v`  -> the field's new value
 *   `++s.f`, `--s.f`        -> the new value      (is_assign 0, rhs 1)
 *   `s.f++`, `s.f--`        -> the old value      (yield_old)
 * The unit's address is taken ONCE into a hidden local, so
 * `a[i++].f = 1` steps i once and `get()->f |= 1` calls get once. */
Ast *parseBitfieldUpdate(Cctrl *cc, Ast *lhs, int is_assign, AstBinOp op,
                         Ast *rhs, int yield_old)
{
    AstBitfield *bf = lhs->bitfield;
    AstType *unit_type = bf->unit->type;

    if (!cc->tmp_locals) {
        /* File scope has no locals to hoist into; the lvalue there is a
         * plain global, so evaluating it twice is harmless */
        Ast *value = is_assign ? rhs : parseCreateBinaryOp(cc, op, lhs, rhs);
        Ast *store = parseBitfieldStore(cc, bf, value);
        AstBitfieldUpdate *upd = (AstBitfieldUpdate *)malloc(sizeof(AstBitfieldUpdate));
        upd->unit = bf->unit;
        upd->op = op;
        upd->rhs = rhs;
        upd->is_assign = is_assign;
        upd->yield_old = yield_old;
        store->bf_update = upd;
        return store;
    }

    List *seq = listNew();
    Ast *ptr = parseHiddenLocal(cc, astMakePointerType(unit_type), "bitfield_unit");
    listAppend(seq, astDecl(ptr,
            astUnaryOperator(astMakePointerType(unit_type),
                             AST_UN_OP_ADDR_OF, bf->unit)));

    AstBitfield *via = (AstBitfield *)malloc(sizeof(AstBitfield));
    *via = *bf;
    via->unit = astUnaryOperator(unit_type, AST_UN_OP_DEREF, ptr);

    Ast *cur = parseBitfieldRead(cc, via);
    cur->bitfield = NULL;
    Ast *old = NULL;
    if (yield_old) {
        old = parseHiddenLocal(cc, astTypeCopy(ast_int_type), "bitfield_old");
        listAppend(seq, astDecl(old, cur));
        cur = old;
    }
    Ast *next = is_assign ? rhs : parseCreateBinaryOp(cc, op, cur, rhs);

    Ast *val = parseHiddenLocal(cc, astTypeCopy(ast_int_type), "bitfield_value");
    listAppend(seq, astDecl(val, astCast(next, ast_int_type)));
    listAppend(seq, parseBitfieldStore(cc, via, val));
    listAppend(seq, yield_old ? old : parseBitfieldTruncate(cc, via, val));
    Ast *res = astSeq(seq, astTypeCopy(ast_int_type));
    AstBitfieldUpdate *upd = (AstBitfieldUpdate *)malloc(sizeof(AstBitfieldUpdate));
    upd->unit = bf->unit;
    upd->op = op;
    upd->rhs = rhs;
    upd->is_assign = is_assign;
    upd->yield_old = yield_old;
    res->bf_update = upd;
    return res;
}

/* TempleOS reads an integer's parts as members: `x.u8[1]` is its second
 * byte, `x.i16[0]` its low half, `x.u64` all of it unsigned. A part as
 * wide as the integer is a value; a narrower one is an array of them.
 * Returns NULL when `tok` names no part. */
static Ast *parseIntSubField(Cctrl *cc, Ast *var, Lexeme *tok) {
    if (tok->tk_type != TK_IDENT || tok->len < 2 || tok->len > 3) return NULL;
    char sign = tok->start[0];
    if (sign != 'u' && sign != 'i') return NULL;
    int bits = atoi(tok->start + 1);
    char digits[4] = {0};
    memcpy(digits, tok->start + 1, tok->len - 1);
    if (strcmp(digits, "8") && strcmp(digits, "16") &&
        strcmp(digits, "32") && strcmp(digits, "64")) return NULL;

    int size = bits / 8;
    if (size > var->type->size) {
        cctrlRaiseException(cc, "`%.*s` is wider than the %d byte integer it "
                "is part of", tok->len, tok->start, var->type->size);
    }
    if (var->kind != AST_LVAR && var->kind != AST_GVAR &&
        var->kind != AST_CLASS_REF &&
        !(var->kind == AST_UNOP && var->unop == AST_UN_OP_DEREF)) {
        cctrlRaiseException(cc, "`.%.*s` needs a variable, not a value",
                tok->len, tok->start);
    }
    AstType *part;
    switch (size) {
        case 1: part = sign == 'u' ? ast_u8_type : ast_i8_type; break;
        case 2: part = sign == 'u' ? ast_u16_type : ast_i16_type; break;
        case 4: part = sign == 'u' ? ast_u32_type : ast_i32_type; break;
        default:
            part = astTypeCopy(ast_int_type);
            part->issigned = sign == 'i';
            break;
    }
    part = astTypeCopy(part);
    AstType *ptr_type = astMakePointerType(part);
    Ast *addr = astUnaryOperator(astMakePointerType(var->type),
                                 AST_UN_OP_ADDR_OF, var);
    Ast *ptr = astCast(addr, ptr_type);
    if (size == var->type->size) {
        return astUnaryOperator(part, AST_UN_OP_DEREF, ptr);
    }
    return ptr;
}

Ast *parseGetClassField(Cctrl *cc, Ast *cls) {
    AstType *type;
    if (astIsIntType(cls->type) && !(cc->flags & CCTRL_C_SOURCE)) {
        Lexeme *part_tok = cctrlTokenPeek(cc);
        Ast *part = part_tok ? parseIntSubField(cc, cls, part_tok) : NULL;
        if (part) {
            cctrlTokenGet(cc);
            return part;
        }
    }
    if (!parseIsClassOrUnion(cls->type->kind)) {
        char *type_str = astTypeToString(cls->type);
        char *var_str = astLValueToString(cls,0);
        cctrlTokenRewind(cc);
        Lexeme *peek = cctrlTokenPeek(cc);
        char *msg = mprintf("Using `%c` is an invalid operand for `%s %s`",peek->i64,
                type_str,var_str);
        cctrlRaiseSuggestion(cc, msg,
                                "Expected as class however got %s `%s %s`",
                                astTypeKindToHumanReadable(cls->type),
                                type_str,
                                var_str);
    }

    type = cls->type;

    Lexeme *tok = cctrlTokenGet(cc);
    if (tok == NULL) {
        cctrlRaiseException(cc,
                "Unexpected end of input after '->' or '.'");
    }
    if (!tokenIsFieldName(tok)) {
        cctrlRaiseExceptionFromTo(cc,NULL,'-',*tok->start,"Expected class member got %s `%.*s`",
                            lexemeTypeToString(tok->tk_type),
                            tok->len,
                            tok->start);
    }

    // XXX: This is hacky and only for recusive data types 
    if (type->fields == NULL && astIsDeref(cls)) {
        type = cls->operand->type;
    }
    if (type->fields == NULL) {
        cctrlRewindUntilStrMatch(cc, tok->start, tok->len, NULL);
        cctrlRaiseException(cc,"`%.*s` is a member of an incomplete type `%s`",
                tok->len, tok->start, astTypeToString(cls->type));
    }
    AstType *field = mapGetLen(type->fields, tok->start, tok->len);
    if (!field) {
        cctrlRewindUntilStrMatch(cc, tok->start, tok->len, NULL);
        cctrlRaiseException(cc,"Property: %.*s does not exist on class", 
                tok->len, tok->start);
    }

    AoStr *field_name = aoStrDupRaw(tok->start, tok->len);
    if (field->bit_width > 0) {
        /* Refer to the whole storage unit, then pick the bits out */
        AstType *unit_type = astTypeCopy(field);
        unit_type->bit_width = 0;
        unit_type->bit_offset = 0;
        AstBitfield *bf = (AstBitfield *)malloc(sizeof(AstBitfield));
        bf->unit = astClassRef(unit_type, cls, aoStrMove(field_name));
        bf->offset = field->bit_offset;
        bf->width = field->bit_width;
        bf->issigned = field->issigned;
        return parseBitfieldRead(cc, bf);
    }
    Ast *class_ref = astClassRef(field, cls, aoStrMove(field_name));
    return class_ref;
}

static int parseCompoundAssign(Lexeme *tok, AstBinOp *_op) {
    if (tok->tk_type != TK_PUNCT) {
        return 0;
    }

    switch (tok->i64) {
        case TK_ADD_EQU: *_op = AST_BIN_OP_ADD; return 1;
        case TK_SUB_EQU: *_op = AST_BIN_OP_SUB; return 1;
        case TK_MUL_EQU: *_op = AST_BIN_OP_MUL; return 1;
        case TK_DIV_EQU: *_op = AST_BIN_OP_DIV; return 1;
        case TK_MOD_EQU: *_op = AST_BIN_OP_MOD; return 1;
        case TK_AND_EQU: *_op = AST_BIN_OP_BIT_AND; return 1;
        case TK_OR_EQU:  *_op = AST_BIN_OP_BIT_OR; return 1;
        case TK_XOR_EQU: *_op = AST_BIN_OP_BIT_XOR; return 1;
        case TK_SHL_EQU: *_op = AST_BIN_OP_SHL; return 1;
        case TK_SHR_EQU: *_op = AST_BIN_OP_SHR; return 1;
        default: return 0;
    }

    return 0;
}

/* Inverse of astBinOpFromToken. Returns the source token punct value
 * (e.g. '<', TK_SHL) for an AstBinOp. */
static s64 astBinOpToTokenPunct(AstBinOp op) {
    switch (op) {
        case AST_BIN_OP_ADD:     return '+';
        case AST_BIN_OP_SUB:     return '-';
        case AST_BIN_OP_MUL:     return '*';
        case AST_BIN_OP_DIV:     return '/';
        case AST_BIN_OP_MOD:     return '%';
        case AST_BIN_OP_ASSIGN:  return '=';
        case AST_BIN_OP_LT:      return '<';
        case AST_BIN_OP_GT:      return '>';
        case AST_BIN_OP_LE:      return TK_LESS_EQU;
        case AST_BIN_OP_GE:      return TK_GREATER_EQU;
        case AST_BIN_OP_EQ:      return TK_EQU_EQU;
        case AST_BIN_OP_NE:      return TK_NOT_EQU;
        case AST_BIN_OP_LOG_AND: return TK_AND_AND;
        case AST_BIN_OP_LOG_OR:  return TK_OR_OR;
        case AST_BIN_OP_BIT_XOR: return '^';
        case AST_BIN_OP_BIT_AND: return '&';
        case AST_BIN_OP_BIT_OR:  return '|';
        case AST_BIN_OP_SHL:     return TK_SHL;
        case AST_BIN_OP_SHR:     return TK_SHR;
        default:                 return 0;
    }
}

static int parseIsU32(AstType *t) {
    return t && astIsIntType(t) && t->size == 4 && !t->issigned;
}

/* C's usual arithmetic conversions where HolyC's 64-bit arithmetic would
 * differ: when the operands' common type is `unsigned int`, both are
 * converted to it and an arithmetic result wraps at 32 bits.
 * Returns 1 when the result must be wrapped, 2 when it is already
 * within 32 bits but is still an `unsigned int`, 0 otherwise. */
static int parseCUnsigned32(AstBinOp op, Ast **left, Ast **right) {
    AstType *l = (*left)->type, *r = (*right)->type;
    if (!l || !r || !astIsIntType(l) || !astIsIntType(r)) return 0;
    switch (op) {
        case AST_BIN_OP_SHL:
        case AST_BIN_OP_SHR:
            /* The left operand alone decides a shift's type */
            if (!parseIsU32(l)) return 0;
            return op == AST_BIN_OP_SHL ? 1 : 2;
        case AST_BIN_OP_ADD: case AST_BIN_OP_SUB: case AST_BIN_OP_MUL:
        case AST_BIN_OP_DIV: case AST_BIN_OP_MOD:
        case AST_BIN_OP_BIT_AND: case AST_BIN_OP_BIT_OR: case AST_BIN_OP_BIT_XOR:
        case AST_BIN_OP_LT: case AST_BIN_OP_GT: case AST_BIN_OP_LE:
        case AST_BIN_OP_GE: case AST_BIN_OP_EQ: case AST_BIN_OP_NE:
            break;
        default:
            return 0;
    }
    if (!(parseIsU32(l) || parseIsU32(r)) || l->size > 4 || r->size > 4) return 0;
    if (!parseIsU32(l)) *left = astCast(*left, ast_u32_type);
    if (!parseIsU32(r)) *right = astCast(*right, ast_u32_type);
    switch (op) {
        case AST_BIN_OP_ADD: case AST_BIN_OP_SUB: case AST_BIN_OP_MUL:
            return 1;
        case AST_BIN_OP_DIV: case AST_BIN_OP_MOD:
        case AST_BIN_OP_BIT_AND: case AST_BIN_OP_BIT_OR: case AST_BIN_OP_BIT_XOR:
            return 2;
        default:
            return 0; /* a comparison: an int */
    }
}

/* Cut a 64-bit result to `unsigned int`: typed wide so the cast
 * really narrows */
Ast *parseWrapU32(Ast *ast) {
    ast->type = astTypeCopy(ast_uint_type);
    return astCast(ast, ast_u32_type);
}

static int parseIsRelational(AstBinOp op) {
    return op == AST_BIN_OP_LT || op == AST_BIN_OP_GT ||
           op == AST_BIN_OP_LE || op == AST_BIN_OP_GE;
}

Ast *parseCreateBinaryOp(Cctrl *cc, AstBinOp operation, Ast *left, Ast *right) {
    int is_err = 0;
    int c_source = cc->flags & CCTRL_C_SOURCE;
    if (c_source && parseIsRelational(operation) && left->kind == AST_BINOP &&
        parseIsRelational(left->binop))
    {
        /* C: `a < b < c` is `(a < b) < c`. HolyC reads it as a range,
         * `a < b && b < c`; making the inner comparison an int value
         * keeps it from being taken for one. */
        left = astCast(left, ast_i32_type);
    }
    int wrap = c_source ? parseCUnsigned32(operation, &left, &right) : 0;
    Ast *binop = astBinaryOp(operation,left,right,&is_err);
    if (wrap == 1 && !is_err) {
        return parseWrapU32(binop);
    }
    if (wrap == 2 && !is_err) {
        binop->type = astTypeCopy(ast_u32_type);
        return binop;
    }
    if (c_source && !is_err && binop->type && astIsIntType(binop->type) &&
        operation != AST_BIN_OP_ASSIGN &&
        left->type && right->type &&
        astIsIntType(left->type) && astIsIntType(right->type) &&
        left->type->size <= 4 && right->type->size <= 4 &&
        !parseIsU32(left->type) && !parseIsU32(right->type))
    {
        /* Integer promotion: narrower operands make an int */
        binop->type = astTypeCopy(ast_i32_type);
    }
    if (c_source && !is_err &&
        (parseIsRelational(operation) || operation == AST_BIN_OP_EQ ||
         operation == AST_BIN_OP_NE || operation == AST_BIN_OP_LOG_AND ||
         operation == AST_BIN_OP_LOG_OR))
    {
        /* C: a comparison or && / || is an int, 0 or 1 */
        binop->type = astTypeCopy(ast_i32_type);
    }
    if (!is_err) {
        return binop;
    } else if (is_err && !(cc->flags & CCTRL_TRANSPILING)) {
        const char *opstr = astBinOpKindToString(operation);
        const char *left_kind = astTypeKindToHumanReadable(left->type);
        const char *right_kind = astKindToHumanReadable(right);
        const char *right_type_kind = astTypeKindToHumanReadable(right->type);
        s64 op_tok = astBinOpToTokenPunct(operation);
        if (op_tok) {
            cctrlRewindUntilPunctMatch(cc, op_tok, NULL);
        }
        char *msg = mprintf("`%s %s %s` is invalid",
                            astTypeToString(left->type),
                            opstr,
                            astTypeToString(right->type));
        cctrlRaiseSuggestion(cc,msg,"The `%s` operator cannot be applied to a %s with a %s of %s", opstr, left_kind, right_kind, right_type_kind);
    } else if (cc->flags & CCTRL_TRANSPILING) {
        binop->type = ast_int_type;
    }
    return binop;
}

/* The type of `c ? a : b`, converting an operand when one is an
 * integer and the other a float, as C's usual arithmetic conversions do. */
static AstType *parseTernaryType(Cctrl *cc, Ast **then, Ast **els) {
    AstType *t = (*then)->type;
    AstType *e = (*els)->type;
    /* Arrays (string literals included) decay to pointers */
    if (t && t->kind == AST_TYPE_ARRAY) t = astMakePointerType(t->ptr);
    if (e && e->kind == AST_TYPE_ARRAY) e = astMakePointerType(e->ptr);
    if (!t) return e;
    if (!e) return t;
    int t_float = astIsFloatType(t);
    int e_float = astIsFloatType(e);
    if (t_float || e_float) {
        if (t_float && e_float) return t->size >= e->size ? t : e;
        if (t_float) { *els = astCast(*els, t); return t; }
        *then = astCast(*then, e);
        return e;
    }
    if (astIsIntType(t) && astIsIntType(e)) {
        if (cc->flags & CCTRL_C_SOURCE) {
            /* C: both branches promoted, then brought to their common
             * type - `c ? -1 : 4000000000U` is 4294967295U */
            AstType *pt = t->size < 4 ? ast_int_type : t;
            AstType *pe = e->size < 4 ? ast_int_type : e;
            AstType *r;
            if (pt->size == pe->size) r = pt->issigned ? pe : pt;
            else r = pt->size > pe->size ? pt : pe;
            if (r != t && (t->size != r->size || t->issigned != r->issigned)) {
                *then = astCast(*then, r);
            }
            if (r != e && (e->size != r->size || e->issigned != r->issigned)) {
                *els = astCast(*els, r);
            }
            return r;
        }
        if (t->size == e->size) return t->issigned ? e : t;
        return t->size > e->size ? t : e;
    }
    /* `p ? ptr : 0` */
    if (astTypeIsPtr(t) && astIsIntType(e)) return t;
    if (astTypeIsPtr(e) && astIsIntType(t)) return e;
    if (t->kind == AST_TYPE_CLASS || t->kind == AST_TYPE_UNION) {
        cctrlRaiseException(cc, "A conditional expression cannot yet produce "
                "a class by value; use pointers");
    }
    return t;
}

Ast *parseTernary(Cctrl *cc, Ast *cond) {
    /* Between `?` and `:` C takes a whole expression, commas included:
     * stb_ds's `hmfree(p)` is `((p) ? (free(...), 0) : 0)` without the
     * inner parentheses */
    Ast *then = parseCommaExpr(cc);
    if (!then) {
        cctrlRaiseException(cc, "Expected an expression after `?`");
    }
    cctrlTokenExpect(cc, ':');
    Ast *els = parseExpr(cc, 15);
    if (!els) {
        cctrlRaiseException(cc, "Expected an expression after `:`");
    }
    AstType *type = parseTernaryType(cc, &then, &els);
    return astTernary(cond, then, els, type);
}

/* A full expression. In C that includes the comma operator, `a, b`:
 * evaluate a, then b, and the value is b's. HolyC has no comma
 * operator - a `,` there ends the expression for the caller to handle */
Ast *parseCommaExpr(Cctrl *cc) {
    return parseCommaExprIf(cc, cc->flags & CCTRL_C_SOURCE);
}

/* `allow`: take a `,` as the comma operator. HolyC does inside
 * parentheses, `(a++, b++)`, where a `,` means nothing else */
Ast *parseCommaExprIf(Cctrl *cc, int allow) {
    Ast *e = parseExpr(cc, 16);
    if (!e || !allow || !tokenPunctIs(cctrlTokenPeek(cc), ',')) {
        return e;
    }
    List *parts = listNew();
    listAppend(parts, e);
    while (tokenPunctIs(cctrlTokenPeek(cc), ',')) {
        cctrlTokenGet(cc);
        e = parseExpr(cc, 16);
        if (!e) cctrlRaiseException(cc, "Expected an expression after `,`");
        listAppend(parts, e);
    }
    return astSeq(parts, e->type);
}

/* C: call any expression of function or pointer-to-function type -
 * `(f)(x)`, `get()(x)`, `t[i](x)`. The `(` is consumed; returns NULL,
 * consuming nothing more, when `fn` is not callable */
static Ast *parseCallValue(Cctrl *cc, Ast *fn) {
    if (!fn || !fn->type) return NULL;
    AstType *ft = fn->type;
    if (ft->kind == AST_TYPE_POINTER && ft->ptr &&
        ft->ptr->kind == AST_TYPE_FUNC) {
        ft = ft->ptr;
    }
    if (ft->kind != AST_TYPE_FUNC) return NULL;
    static const char expr_call[] = "__fnptr_expr";
    int len = (int)sizeof(expr_call) - 1;
    Ast *callee = fn;
    if (fn->type != ft) {
        callee = astUnaryOperator(ft, AST_UN_OP_DEREF, fn);
    }
    Ast *sig = astFunctionPtr(ft, (char *)expr_call, len, ft->params);
    Vec *argv = parseArgv(cc,sig,')',(char *)expr_call,len);
    parseFillLastClass(cc, argv);
    parseFunctionArgumentCheck(cc,sig,argv,(char *)expr_call,len);
    parseCoerceArgs(sig, argv);
    return astFunctionPtrCall(ft->rettype,(char *)expr_call,len,argv,callee);
}

Ast *parseExpr(Cctrl *cc, int prec) {
    Ast *LHS, *RHS;
    Lexeme *tok;
    int prec2, next_prec, compound_assign;

    if ((LHS = parseUnaryExpr(cc)) == NULL) {
        return NULL;
    }

    while (1) {
        /* Can be TK_IDENT, or TK_F64 or TK_I64 or when type casting exists '(' TK_PUNCT */
        if ((tok = cctrlTokenGet(cc)) == NULL) {
            return LHS;
        }

        if (tok->tk_type != TK_PUNCT) {
            cctrlTokenRewind(cc);
            return LHS;
        }

        prec2 = parseGetPriority(cc, tok);
        if (prec2 < 0 || prec <= prec2) {
            cctrlTokenRewind(cc);
            return LHS;
        }

        if (tokenPunctIs(tok,'.')) {
            LHS = parseGetClassField(cc,LHS);
            continue;
        }

        if (tokenPunctIs(tok,'(') && (cc->flags & CCTRL_C_SOURCE)) {
            /* C has no postfix cast: `(f)(x)` calls */
            Ast *call = parseCallValue(cc, LHS);
            if (!call) {
                cctrlRaiseException(cc,
                        "Called object is not a function or function pointer");
            }
            LHS = call;
            continue;
        }

        if (tokenPunctIs(tok,'(')) {
            /* HolyC's postfix cast `x(I64)` always names a type. Anything
             * else in the parentheses calls: `(*fp)(v)`, `tab[1](3)` */
            Lexeme *next = cctrlTokenPeek(cc);
            if (next && !parseIsTypeStart(cc, next)) {
                Ast *call = parseCallValue(cc, LHS);
                if (call) {
                    LHS = call;
                    continue;
                }
            }
        }

        if (tokenPunctIs(tok,'(')) {
            /* XXX: Should this check still be here ? Not sure as 
             * casting _anything_ makes sense */
            // assertLValue(LHS,cc->lineno);
            AstType *type = parseDeclSpec(cc);
            LHS = astCast(LHS,type);
            cctrlTokenExpect(cc,')');
            continue;
        }

        if (tokenPunctIs(tok, TK_PLUS_PLUS) || tokenPunctIs(tok, TK_MINUS_MINUS)) {
            if (!assertLValue(LHS)) {
                char *ast_str = astLValueToString(LHS,0);
                cctrlRaiseException(cc,"Expected an L-Value however got a %s - `%s`",
                        astKindToHumanReadable(LHS), ast_str);
            }
            AstUnOp op;
            if (!astUnaryOpFromToken(tok->i64, &op)) {
                /* This should be impossible to hit as we've already pre-validated */
                loggerPanic("Invalid token for unary operator; %c\n", (char)tok->i64);
            }
            if (LHS->bitfield) {
                int post = op == AST_UN_OP_POST_INC || op == AST_UN_OP_POST_DEC;
                int inc = op == AST_UN_OP_POST_INC || op == AST_UN_OP_PRE_INC;
                LHS = parseBitfieldUpdate(cc, LHS, 0,
                        inc ? AST_BIN_OP_ADD : AST_BIN_OP_SUB, astI64Type(1), post);
                continue;
            }
            LHS = astUnaryOperator(LHS->type, op, LHS);
            continue;
        }

        if (tokenPunctIs(tok,'[')) {
            if (LHS->type->kind != AST_TYPE_POINTER && LHS->type->kind != AST_TYPE_ARRAY) {
                cctrlRewindUntilPunctMatch(cc,'[',NULL);
                cctrlRaiseException(cc,"Cannot subscript a %s, only pointers or arrays can be subscripted with '['",
                                   astTypeKindToHumanReadable(LHS->type));
            }
            LHS = parseSubscriptExpr(cc,LHS);
            continue;
        }

        if (tokenPunctIs(tok, TK_ARROW)) {
            if (LHS->type->kind != AST_TYPE_POINTER) {
                cctrlRaiseException(cc,"Pointer type expected got `%s` `%s`",
                        astTypeToString(LHS->type), astLValueToString(LHS,0));
            }
            LHS = astUnaryOperator(LHS->type->ptr, AST_UN_OP_DEREF, LHS);
            LHS->deref_symbol = TK_ARROW;
            LHS = parseGetClassField(cc, LHS);
            continue;
        }

        if (tokenPunctIs(tok, '?')) {
            LHS = parseTernary(cc, LHS);
            continue;
        }

        if (tokenPunctIs(tok, '`')) {
            /* `a ` b`, left to right: a call to the run time */
            RHS = parseExpr(cc, prec2);
            if (!RHS) {
                cctrlRaiseException(cc, "Expected an exponent after '`'");
            }
            Vec *argv = astVecNew();
            if (astIsIntType(LHS->type) && astIsIntType(RHS->type)) {
                vecPush(argv, astCast(LHS, ast_int_type));
                vecPush(argv, astCast(RHS, ast_int_type));
                LHS = astFunctionCall(astTypeCopy(ast_int_type),
                                      "HCC_PowI64", 10, argv);
            } else if ((astIsIntType(LHS->type) || astIsFloatType(LHS->type)) &&
                       (astIsIntType(RHS->type) || astIsFloatType(RHS->type))) {
                vecPush(argv, astCast(LHS, ast_float_type));
                vecPush(argv, astCast(RHS, ast_float_type));
                LHS = astFunctionCall(astTypeCopy(ast_float_type),
                                      "HCC_PowF64", 10, argv);
            } else {
                cctrlRaiseException(cc, "'`' needs numbers on both sides");
            }
            continue;
        }

        AstBinOp deconstructed_compound_op;
        compound_assign = parseCompoundAssign(tok, &deconstructed_compound_op);
        if (tokenPunctIs(tok, '=') || compound_assign) {
            if (!assertLValue(LHS)) {
                char *ast_str = astLValueToString(LHS,0);
                cctrlRaiseException(cc,"Expected an L-Value however got a %s - `%s`",
                        astKindToHumanReadable(LHS), ast_str);
            }
        }
        
        next_prec = prec2;
        /* Assignments are right associative, and their right hand side
         * may be a conditional: `x += c ? a : b` */
        if (tok->i64 == '=' || compound_assign) {
            next_prec++;
        }

        RHS = parseExpr(cc,next_prec);
        if (!RHS) {
            Lexeme *peek = cctrlTokenPeek(cc);
            cctrlTokenRewind(cc);
            char *err_lvar = astLValueToString(LHS,0);
            char *punct_str = lexemePunctToStringWithFlags(tok->i64,0);
            char *msg = mprintf("`%s %s var2` is the expected usage however got `%.*s`",
                    err_lvar,
                    punct_str,peek->len,peek->start);
            cctrlRaiseSuggestion(cc,msg,"Second operand missing to `%s %s` got invalid %s `%.*s`",
                                 err_lvar,
                                 punct_str,
                                 lexemeTypeToString(peek->tk_type),
                                 peek->len, 
                                 peek->start);
        }

        if (LHS->bitfield && (tok->i64 == '=' || compound_assign)) {
            LHS = parseBitfieldUpdate(cc, LHS, !compound_assign,
                                      deconstructed_compound_op, RHS, 0);
            continue;
        }

        /* This de-sugars the compound assign which I think is okay */
        if (compound_assign) {
            AstType *ok = astTypeCheck(LHS->type,RHS,compound_assign);
            if (!ok) {
                typeCheckWarn(cc,'=',LHS,RHS);
            }
            LHS = parseCreateBinaryOp(cc,AST_BIN_OP_ASSIGN, LHS,
                    parseCreateBinaryOp(cc, deconstructed_compound_op, LHS, RHS));
        } else {
            if (tok->i64 == '=') {
                AstType *ok = astTypeCheck(LHS->type,RHS,AST_BIN_OP_ASSIGN);
                if (!ok) {
                    typeCheckWarn(cc,'=',LHS,RHS);
                }
            }
            AstBinOp binop;
            if (!astBinOpFromToken(tok->i64,&binop)) {
                cctrlRaiseException(cc,"Invalid binary operator %c => %d", (char)tok->i64, tok->i64);
            }
            if (!LHS) {
                lexemePrint(tok);
            }

            LHS = parseCreateBinaryOp(cc,binop,LHS,RHS);
        }
    }
}

Ast *parseSizeof(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    Lexeme *peek = cctrlTokenPeek(cc);
    AstType *type = NULL;
    Ast *ast = NULL;

    /* EOF right after `sizeof`: rewinding and re-parsing would re-read
     * the `sizeof` keyword and recurse here forever (stack overflow). */
    if (tok == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input after `sizeof`");
    }
    if (tokenPunctIs(tok,'(') && peek && parseIsTypeStart(cc,peek)) {
        type = parseTypeName(cc);
        cctrlTokenExpect(cc,')');
    } else {
        /* The operand is a unary expression, postfix operators and all:
         * `sizeof a[0]` is the size of a[0], as -a[0] negates a[0] */
        cctrlTokenRewind(cc);
        ast = parseExpr(cc, 4);
        type = ast->type;
    }

    if (cc->flags & CCTRL_PRESERVE_SIZEOF) {
        return astSizeOf(type);
    }

    /* If we have a string we want the _true_ length of it which as the string
     * is escaped needs to be calculated manually. */
    s64 size = 0; 
    if (ast && ast->kind == AST_STRING) {
        size = ast->real_len;
    } else {
        /* Otherwise the size is sufficient */
        size = type->size;
    }

    assert(size >= 0);
    return astI64Type(size);
}

/* `alignof(<type or expr>)` - mirrors parseSizeof but folds to the
 * type's alignment. Always a compile-time constant. */
Ast *parseAlignof(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    Lexeme *peek = cctrlTokenPeek(cc);
    AstType *type = NULL;

    /* Same EOF-recursion hazard as parseSizeof. */
    if (tok == NULL) {
        cctrlRaiseException(cc, "Unexpected end of input after `alignof`");
    }
    if (tokenPunctIs(tok,'(') && peek &&
        (cctrlGetTypeOfToken(cc,peek) != NULL)) {
        type = parseFullType(cc);
        cctrlTokenExpect(cc,')');
    } else {
        cctrlTokenRewind(cc);
        type = parseExpr(cc, 4)->type;
    }

    return astI64Type(astTypeAlign(type));
}

/* `typeof(<type or expr>)` - same operand handling as sizeof/alignof
 * but folds to a string literal naming the type: typeof(1+1) == "I64",
 * typeof("s") == "U8[2]", typeof(&f) == "F64 *". The expression is
 * only type-checked, never evaluated. */
Ast *parseTypeof(Cctrl *cc) {
    Lexeme *tok = cctrlTokenGet(cc);
    Lexeme *peek = cctrlTokenPeek(cc);
    AstType *type = NULL;

    if (tokenPunctIs(tok,'(') && (cctrlGetTypeOfToken(cc,peek) != NULL)) {
        type = parseFullType(cc);
        cctrlTokenExpect(cc,')');
    } else {
        cctrlTokenRewind(cc);
        Ast *ast = parseExpr(cc, 4);
        type = ast ? ast->type : NULL;
    }

    if (!type) {
        cctrlRaiseException(cc,
                "typeof: could not determine the type of the operand");
    }

    AoStr *name = astTypeToAoStr(type);
    /* real_len is the unescaped byte length + NUL; type names contain
     * no escapes so it's just len + 1. */
    return cctrlGetOrSetString(cc, name->data, name->len, name->len + 1);
}

static Ast *parsePostFixTail(Cctrl *cc, Ast *ast, int with_subscript);

Ast *parsePostFixExpr(Cctrl *cc) {
    Ast *ast;

    /* parse primary rightly or wrongly, amongst other things, either gets a 
     * variable or parses a function call. */
    if ((ast = parsePrimary(cc)) == NULL) {
        return NULL;
    }

    if (parseIsFunctionCall(ast) && !(cc->flags & CCTRL_C_SOURCE) &&
        !(ast->type && ast->type->kind == AST_TYPE_FUNC &&
          tokenPunctIs(cctrlTokenPeek(cc), '(')))
    {
        /* HolyC: nothing follows a call, unless it returned a function
         * pointer that is called in turn: `GetOp(1)(6, 7)` */
        return ast;
    }

    return parsePostFixTail(cc, ast, 0);
}

/* The postfix operators after an operand: calls, `.`, `->`, `++`, `--`,
 * HolyC's postfix cast and, with_subscript, `[`. After a parenthesised
 * expression they bind before any prefix operator: `*(*pp)++` is
 * `*((*pp)++)`, `!(p)->ok` is `!((p)->ok)`. */
static Ast *parsePostFixTail(Cctrl *cc, Ast *ast, int with_subscript) {
    Lexeme *tok, *peek;
    AstType *type;

    while (1) {
        tok = cctrlTokenGet(cc);

        if (with_subscript && tokenPunctIs(tok,'[') && ast->type &&
            (ast->type->kind == AST_TYPE_POINTER ||
             ast->type->kind == AST_TYPE_ARRAY))
        {
            ast = parseSubscriptExpr(cc, ast);
            continue;
        }

        if ((cc->flags & CCTRL_C_SOURCE) && tokenPunctIs(tok,'(') &&
            ast->kind != AST_CLASS_REF)
        {
            Ast *call = parseCallValue(cc, ast);
            if (call) {
                ast = call;
                continue;
            }
        }

        if (tokenPunctIs(tok,'.')) {
            ast = parseGetClassField(cc,ast);
            continue;
        }

        /* Postfix type cast OR function pointer on a class */
        if (tokenPunctIs(tok,'(')) {
            peek = cctrlTokenPeek(cc);
            if (peek == NULL) {
                cctrlRaiseException(cc,
                        "Unexpected end of input after '('");
            }
            if ((cctrlGetTypeOfToken(cc,peek) != NULL)) {
                type = parseDeclSpec(cc);
                cctrlTokenExpect(cc,')');
                ast = astCast(ast,type);
                continue;
            } else if (ast->kind != AST_CLASS_REF && ast->type &&
                       ast->type->kind == AST_TYPE_FUNC) {
                /* Not a type, so not a cast: call the function pointer */
                Ast *call = parseCallValue(cc, ast);
                if (call) {
                    ast = call;
                    continue;
                }
            } else if (ast->kind == AST_CLASS_REF) { 
                int len = strlen(ast->field);
                Vec *argv = parseArgv(cc,ast,')',ast->field,len);
                parseFunctionArgumentCheck(cc,ast,argv,ast->field,len);
                parseCoerceArgs(ast, argv);
                ast = astFunctionPtrCall(
                        ast->type->rettype,
                        ast->field,
                        len,
                        argv,
                        ast);
                continue;
            }
        }

        if (tokenPunctIs(tok,TK_ARROW)) {
            if (ast->type->kind != AST_TYPE_POINTER &&
                ast->type->kind != AST_TYPE_ARRAY) {
                char *type_str = astTypeToString(ast->type);
                char *var_str = astLValueToString(ast,0);
                cctrlRaiseException(cc,"Pointer expected got a %s `%s %s`",
                                        astTypeKindToHumanReadable(ast->type),
                                        type_str, 
                                        var_str);
            }
            ast = astUnaryOperator(ast->type->ptr,AST_UN_OP_DEREF,ast);
            ast->deref_symbol = TK_ARROW;
            ast = parseGetClassField(cc,ast);
            continue;
        }

        if (tokenPunctIs(tok,TK_PLUS_PLUS) || 
            tokenPunctIs(tok,TK_MINUS_MINUS)) {
            if (!assertLValue(ast)) {
                char *ast_str = astLValueToString(ast,0);
                cctrlRaiseException(cc,"Expected an L-Value however got a %s - `%s`",
                        astKindToHumanReadable(ast), ast_str);
            }
            if (ast->bitfield) {
                return parseBitfieldUpdate(cc, ast, 0, tok->i64 == TK_PLUS_PLUS
                        ? AST_BIN_OP_ADD : AST_BIN_OP_SUB, astI64Type(1), 1);
            }
            if (tok->i64 == TK_PLUS_PLUS) {
                return astUnaryOperator(ast->type,AST_UN_OP_POST_INC,ast);
            } else {
                return astUnaryOperator(ast->type,AST_UN_OP_POST_DEC,ast);
            }
        }

        cctrlTokenRewind(cc);
        tok = cctrlTokenPeek(cc);
        return ast;
    }
}

Ast *parseUnaryExpr(Cctrl *cc) {
    Lexeme *tok;
    Ast *ast;

    if ((tok = cctrlTokenGet(cc)) == NULL) {
        cctrlRaiseException(cc,"Unexpected end of input");
    }

    if (tok->tk_type == TK_KEYWORD) {
        switch (tok->i64) {
            case KW_SIZEOF: return parseSizeof(cc);
            case KW_ALIGNOF: return parseAlignof(cc);
            case KW_TYPEOF: return parseTypeof(cc);
            case KW_DEFINED: {
                cctrlTokenExpect(cc,'(');
                tok = cctrlTokenGet(cc);

                if (tok->i64 != ')') {
                    ast = astI64Type(1);
                } else {
                    ast = astI64Type(0);
                }
                if (tok->i64 != ')') {
                    cctrlTokenExpect(cc,')');
                }
                return ast;
            }
            default: {
                cctrlTokenRewind(cc);
                cctrlRaiseException(cc,"Unexpected keyword: %.*s while parsing unary expression",
                        tok->len,tok->start);
            }
        }
    }

    if (tokenPunctIs(tok,'(') && tokenPunctIs(cctrlTokenPeek(cc),'{') &&
        cc->tmp_locals)
    {
        /* GNU statement expression `({ int t = f(); t * 2; })`: the
         * value is the last statement's, if that is an expression */
        cctrlTokenGet(cc);
        Ast *block = parseCompoundStatement(cc);
        cctrlTokenExpect(cc,')');
        AstType *type = ast_void_type;
        Ast *last = listEmpty(block->stms) ? NULL
                                           : (Ast *)block->stms->prev->value;
        if (last && last->type) {
            switch (last->kind) {
                case AST_DECL: case AST_IF: case AST_FOR: case AST_WHILE:
                case AST_DO_WHILE: case AST_SWITCH: case AST_RETURN:
                case AST_COMPOUND_STMT: case AST_JUMP: case AST_GOTO:
                case AST_LABEL: case AST_BREAK: case AST_CONTINUE:
                case AST_CASE: case AST_DEFAULT: case AST_ASM_STMT:
                case AST_TRY: case AST_THROW: case AST_COMMENT:
                case AST_LOCK:
                    break;
                default:
                    type = last->type;
                    break;
            }
        }
        return astSeq(block->stms, type);
    }

    if (tokenPunctIs(tok,'(')) {
        Lexeme *peek = cctrlTokenPeek(cc);
        /* C cast: `(T)expr` - a type name in parentheses, unless the
         * name is also a variable in scope */
        int stars = 1;
        while (tokenPunctIs(cctrlTokenPeekBy(cc, stars), '*')) stars++;
        /* ...or one followed by nothing but `*`s: `(stat *)0` names the
         * class `stat`, beside the function stat() */
        int only_stars = stars > 1 &&
                         tokenPunctIs(cctrlTokenPeekBy(cc, stars), ')');
        if (peek && parseIsTypeStart(cc, peek) &&
            (only_stars ||
             !(peek->tk_type == TK_IDENT &&
               cctrlGetVar(cc, peek->start, peek->len))))
        {
            AstType *type = parseTypeName(cc);
            cctrlTokenExpect(cc,')');
            if (tokenPunctIs(cctrlTokenPeek(cc), '{')) {
                return parseCompoundLiteral(cc, type);
            }
            /* The whole postfix chain binds first: `(int)a[2].f` casts
             * `a[2].f`, not `a`. Priority 3 stops before any binary
             * operator, the same cut the prefix operators use. */
            Ast *operand = parseExpr(cc, 4);
            if (!operand) {
                cctrlRaiseException(cc, "Expected an expression after the cast to `%s`",
                        astTypeToString(type));
            }
            return astCast(operand, type);
        }
        ast = parseCommaExprIf(cc, 1);
        cctrlTokenExpect(cc,')');
        return parsePostFixTail(cc, ast, 1);
    }

    if (tok->tk_type == TK_PUNCT) {
        AstUnOp unary_op;
        if (!astUnaryOpFromToken(tok->i64, &unary_op)) {
            cctrlTokenRewind(cc);
            return parsePostFixExpr(cc);
        }

        if (unary_op == AST_UN_OP_POST_INC) {
            unary_op = AST_UN_OP_PRE_INC;
        } else if (unary_op == AST_UN_OP_POST_DEC) {
            unary_op = AST_UN_OP_PRE_DEC;
        }

        Lexeme *peek = cctrlTokenPeekBy(cc,1);
        Ast *operand = NULL;
        AstType *type = NULL;

        /* The operand of `!arr[0][1][2]` is the whole postfix chain and
         * nothing after it: `-v[0] * 10` is `(-v[0]) * 10`. Priority 3 is
         * the last that binds tighter than a binary operator. */
        if (tokenPunctIs(peek, '[') && !(unary_op == AST_UN_OP_ADDR_OF ||
                                         unary_op == AST_UN_OP_DEREF)) {
            operand = parseExpr(cc,4);
            if (!operand) {
                cctrlRaiseException(cc,
                    "Expected expression after unary '%s'",
                    lexemePunctToString(tok->i64));
            }
        } else {
            operand = parseUnaryExpr(cc);
            /* parsePrimary returns NULL when it sees a punct that
             * can't start an expression. Such as a stray
             * slash left over from a malformed block-comment close.
             * Bail with a real error rather than dereffing `NULL`. */
            if (!operand) {
                cctrlRaiseException(cc,
                    "Expected expression after unary '%s'",
                    lexemePunctToString(tok->i64));
            }
            peek = cctrlTokenPeek(cc);
            /* So do `->`, `.` and `[` after a call: `!!f(c)->w` is
             * `!!(f(c)->w)`. A HolyC call is parsed apart from the
             * postfix chain, which then has to be taken up here. */
            /* And after a postfix step: `&p++->val` is `&((p++)->val)`. */
            if ((operand->kind == AST_FUNCALL ||
                 operand->kind == AST_FUNPTR_CALL ||
                 operand->kind == AST_ASM_FUNCALL ||
                 (operand->kind == AST_UNOP &&
                  (operand->unop == AST_UN_OP_POST_INC ||
                   operand->unop == AST_UN_OP_POST_DEC))) &&
                (tokenPunctIs(peek, TK_ARROW) || tokenPunctIs(peek, '.') ||
                 tokenPunctIs(peek, '['))) {
                operand = parsePostFixTail(cc, operand, 1);
                peek = cctrlTokenPeek(cc);
            }
            /* Subscript binds tighter than the unary op (C precedence), so
             * `&t[i]` / `*t[i]` is `&(t[i])` / `*(t[i])`. This must apply to
             * a POINTER operand too, not just arrays/class-refs: otherwise
             * `&ptr[i]` parsed as `(&ptr)[i]` = `*((&ptr)+i)`, indexing the
             * pointer variable's address by sizeof(ptr) instead of computing
             * `ptr + i*sizeof(*ptr)` - garbage for any non-array pointer.
             * After the first subscript, keep consuming the postfix chain
             * (`.field`, `->field`, further `[]`) so `&t[i].x` is
             * `&(t[i].x)` rather than `(&t[i]).x`. */
            if (tokenPunctIs(peek, '[') && operand->type &&
                (operand->kind == AST_CLASS_REF ||
                 operand->type->kind == AST_TYPE_ARRAY ||
                 operand->type->kind == AST_TYPE_POINTER)) {
                cctrlTokenGet(cc);
                operand = parseSubscriptExpr(cc, operand);
                while (1) {
                    peek = cctrlTokenPeek(cc);
                    if (tokenPunctIs(peek, '[')) {
                        cctrlTokenGet(cc);
                        operand = parseSubscriptExpr(cc, operand);
                    } else if (tokenPunctIs(peek, '.')) {
                        cctrlTokenGet(cc);
                        operand = parseGetClassField(cc, operand);
                    } else if (tokenPunctIs(peek, TK_ARROW)) {
                        cctrlTokenGet(cc);
                        if (operand->type->kind != AST_TYPE_POINTER) {
                            cctrlRaiseException(cc,
                                "Pointer expected before '->' got a %s",
                                astTypeKindToHumanReadable(operand->type));
                        }
                        operand = astUnaryOperator(operand->type->ptr,
                                                   AST_UN_OP_DEREF, operand);
                        operand->deref_symbol = TK_ARROW;
                        operand = parseGetClassField(cc, operand);
                    } else {
                        break;
                    }
                }
            }
        }

        if (operand && operand->bitfield) {
            if (unary_op == AST_UN_OP_ADDR_OF) {
                cctrlRaiseException(cc, "Cannot take the address of a bitfield");
            }
            if (unary_op == AST_UN_OP_PRE_INC || unary_op == AST_UN_OP_PRE_DEC) {
                return parseBitfieldUpdate(cc, operand, 0,
                        unary_op == AST_UN_OP_PRE_INC ? AST_BIN_OP_ADD
                                                      : AST_BIN_OP_SUB,
                        astI64Type(1), 0);
            }
        }

        switch (unary_op) {
            case AST_UN_OP_ADDR_OF: {
                if (operand->kind == AST_UNOP &&
                    operand->unop == AST_UN_OP_ADDR_OF &&
                    parseIsFunction(operand->operand)) {
                    /* `&fn` in C mode: fn already decayed to its address */
                    return operand;
                }
                if (parseIsFunction(operand)) {
                    /* TODO;
                     * Making this a pointer type effects the return type of 
                     * the function. It's hard in this parser to say we want
                     * a pointer to a function not mutate the return value to 
                     * a pointer. This does work however and the "hack" does not
                     * leak. So perhaps we can delete this comment at a later
                     * date */
                    type = operand->type;
                } else {
                    type = astMakePointerType(operand->type);
                }
                break;
            }
            case AST_UN_OP_DEREF:
                if (operand->type->kind == AST_TYPE_FUNC) {
                    /* `*fp` is the function fp points at, which decays
                     * straight back to fp (C, and HolyC's `(*fp)(v)`) */
                    return operand;
                }
                type = operand->type->ptr;
                break;
            case AST_UN_OP_BIT_NOT:
                type = astIsU64(operand->type) ? ast_uint_type : ast_int_type;
                break;
            case AST_UN_OP_LOG_NOT:
                type = (cc->flags & CCTRL_C_SOURCE) ? ast_i32_type
                                                    : ast_int_type;
                break;
            case AST_UN_OP_MINUS:
            case AST_UN_OP_PLUS:
                /* C promotes a narrow operand to int: `-b` on a bool
                 * is -1, on an unsigned char 200 it is -200 */
                type = operand->type;
                if ((cc->flags & CCTRL_C_SOURCE) && type &&
                    (type->kind == AST_TYPE_CHAR || type->kind == AST_TYPE_INT) &&
                    type->size < 4) {
                    type = ast_i32_type;
                }
                break;
            default:                type = operand->type; break;
        }

        if ((cc->flags & CCTRL_C_SOURCE) && parseIsU32(operand->type) &&
            (unary_op == AST_UN_OP_MINUS || unary_op == AST_UN_OP_BIT_NOT))
        {
            /* `-u`, `~u` on an unsigned int wrap at 32 bits */
            return parseWrapU32(astUnaryOperator(type, unary_op, operand));
        }
        return astUnaryOperator(type, unary_op, operand);
    }
    
    cctrlTokenRewind(cc);
    return parsePostFixExpr(cc);
}
