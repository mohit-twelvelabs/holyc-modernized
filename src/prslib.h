#ifndef PRS_LIB_H
#define PRS_LIB_H

#include "cctrl.h"

Ast *parseUnaryExpr(Cctrl *cc);
Ast *parseExpr(Cctrl *cc, int prec);
Ast *parseCommaExpr(Cctrl *cc);
Ast *parseCommaExprIf(Cctrl *cc, int allow);
Ast *parseTernary(Cctrl *cc, Ast *cond);
int parseIsTypeStart(Cctrl *cc, Lexeme *tok);
AstType *parseTypeName(Cctrl *cc);
AstType *parseMakePointerType(AstType *type);
int parseWantsCDeclarator(Cctrl *cc);
AstType *parseCDeclarator(Cctrl *cc, AstType *base, Lexeme **name,
                          Vec **fn_params);
AstType *parseCAdjustParamType(AstType *type);
Ast *parseFunctionArguments(Cctrl *cc, char *fname, int len, s64 terminator);
Vec *parseParams(Cctrl *cc, s64 terminator, int *has_var_args, int store);
void parseDeclInternal(Cctrl *cc, Lexeme **tok, AstType **type);
void parseAssignAuto(Cctrl *cc, Ast *ast);
AstType *parseReturnAuto(Cctrl *cc, Ast *retval);
AstType *parseArrayDimensions(Cctrl *cc, AstType *base_type);
AstType *parsePointerType(Cctrl *cc, AstType *type);
AstType *parseBaseDeclSpec(Cctrl *cc);
AstType *parseDeclSpec(Cctrl *cc);
/* Undo the enumerators defined since `mark` (a size of cc->enum_shadow):
 * at the end of the block that defined them */
void parseEnumScopeRestore(Cctrl *cc, u64 mark);
AstType *parseFullType(Cctrl *cc);
Ast *parseFunctionPointer(Cctrl *cc, AstType *rettype);
AstType *parseFunctionPointerType(Cctrl *cc,
        char **fnptr_name, int *fnptr_name_len, AstType *rettype);
Ast *findFunctionDecl(Cctrl *cc, char *fname, int len);
Ast *parseCreateBinaryOp(Cctrl *cc, AstBinOp operation, Ast *left, Ast *right);
Ast *parseSizeof(Cctrl *cc);
Ast *parseAlignof(Cctrl *cc);
Ast *parseTypeof(Cctrl *cc);

/* Defined in parser.c; used here by parseParams to honour `reg`/`noreg`
 * on parameter declarations as well as locals. */
void parseRegModifier(Cctrl *cc, int *kind_out, AoStr **reg_out);

#endif
