#ifndef COMPILER_H
#define COMPILER_H

#include <stddef.h>

typedef enum ValueType {
    VALUE_INVALID = 0,
    VALUE_SIGNED,
    VALUE_UNSIGNED,
    VALUE_POLYMORPHIC
} ValueType;

typedef enum ExprKind {
    EXPR_IDENTIFIER,
    EXPR_DECIMAL,
    EXPR_HEXADECIMAL,
    EXPR_UNARY_MINUS,
    EXPR_ADD,
    EXPR_SUBTRACT,
    EXPR_AND,
    EXPR_OR,
    EXPR_XOR
} ExprKind;

typedef enum RelOp {
    RELOP_EQ,
    RELOP_NEQ,
    RELOP_LT,
    RELOP_LE,
    RELOP_GT,
    RELOP_GE
} RelOp;

typedef struct Expr {
    ExprKind kind;
    char *text;
    struct Expr *left;
    struct Expr *right;
    int line;
    int column;
} Expr;

Expr *expr_identifier(const char *name, int line, int column);
Expr *expr_literal(const char *lexeme, ExprKind kind, int line, int column);
Expr *expr_unary_minus(Expr *operand, int line, int column);
Expr *expr_binary(ExprKind kind, Expr *left, Expr *right,
                  int line, int column);
void expr_free(Expr *expr);

void compiler_reset(void);
void compiler_declare(ValueType type, const char *name, Expr *initializer,
                      int line, int column);
void compiler_assign(const char *name, Expr *value, int line, int column);
void compiler_emit_goto(const char *label, int line, int column);
void compiler_emit_conditional(Expr *left, RelOp op, Expr *right,
                               const char *label, int line, int column);
void compiler_define_label(const char *label, int line, int column);
void compiler_finalize(void);

void compiler_report_syntax_error(int line, int column, const char *message);
int compiler_has_errors(void);
void compiler_print_tac(void);
const char *compiler_type_name(ValueType type);

extern unsigned long compiler_syntax_error_count;
extern unsigned long compiler_semantic_error_count;

#endif /* COMPILER_H */
