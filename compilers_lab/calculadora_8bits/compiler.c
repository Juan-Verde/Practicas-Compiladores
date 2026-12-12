#include "compiler.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SYMBOLS 512
#define MAX_LABELS 512
#define TAC_CAPACITY 131072
#define NAME_CAPACITY 256

typedef struct Symbol {
    char *name;
    ValueType type;
    int line;
} Symbol;

typedef struct Label {
    char *name;
    int defined;
    int first_reference_line;
    int first_reference_column;
} Label;

typedef struct TypedValue {
    ValueType type;
    int is_constant;
    long long number;
    char place[NAME_CAPACITY];
    int valid;
} TypedValue;

static Symbol symbols[MAX_SYMBOLS];
static size_t symbol_count;
static Label labels[MAX_LABELS];
static size_t label_count;
static unsigned long temporary_count;
static char tac_buffer[TAC_CAPACITY];
static size_t tac_length;

unsigned long compiler_syntax_error_count = 0;
unsigned long compiler_semantic_error_count = 0;

static char *copy_string(const char *source)
{
    size_t length = strlen(source);
    char *copy = malloc(length + 1);

    if (copy == NULL) {
        fprintf(stderr, "Error: memoria insuficiente.\n");
        exit(EXIT_FAILURE);
    }

    memcpy(copy, source, length + 1);
    return copy;
}

static void append_tac(const char *format, ...)
{
    va_list args;
    int written;

    if (tac_length >= TAC_CAPACITY) {
        fprintf(stderr, "Error interno: el búfer de TAC está lleno.\n");
        ++compiler_semantic_error_count;
        return;
    }

    va_start(args, format);
    written = vsnprintf(tac_buffer + tac_length,
                        TAC_CAPACITY - tac_length, format, args);
    va_end(args);

    if (written < 0 || (size_t)written >= TAC_CAPACITY - tac_length) {
        fprintf(stderr, "Error interno: no se pudo almacenar más código TAC.\n");
        ++compiler_semantic_error_count;
        return;
    }

    tac_length += (size_t)written;
}

static void semantic_error_at(int line, int column, const char *format, ...)
{
    va_list args;

    ++compiler_semantic_error_count;
    fprintf(stderr, "Error semántico en línea %d, columna %d: ", line, column);
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
    fputc('\n', stderr);
}

void compiler_report_syntax_error(int line, int column, const char *message)
{
    ++compiler_syntax_error_count;
    fprintf(stderr, "Error sintáctico/gramatical en línea %d, columna %d: %s\n",
            line, column, message);
}

const char *compiler_type_name(ValueType type)
{
    switch (type) {
        case VALUE_SIGNED:     return "s";
        case VALUE_UNSIGNED:   return "u";
        case VALUE_POLYMORPHIC:return "literal";
        default:               return "inválido";
    }
}

static Symbol *find_symbol(const char *name)
{
    size_t i;

    for (i = 0; i < symbol_count; ++i) {
        if (strcmp(symbols[i].name, name) == 0) {
            return &symbols[i];
        }
    }

    return NULL;
}

static Symbol *insert_symbol(const char *name, ValueType type, int line)
{
    Symbol *symbol;

    if (symbol_count >= MAX_SYMBOLS) {
        semantic_error_at(line, 1, "se excedió el máximo de %d variables globales",
                          MAX_SYMBOLS);
        return NULL;
    }

    symbol = &symbols[symbol_count++];
    symbol->name = copy_string(name);
    symbol->type = type;
    symbol->line = line;
    return symbol;
}

static int parse_literal_value(const Expr *expr, unsigned long long *value)
{
    char *end = NULL;
    unsigned long long parsed;
    int base = (expr->kind == EXPR_HEXADECIMAL) ? 16 : 10;

    errno = 0;
    parsed = strtoull(expr->text, &end, base);
    if (errno == ERANGE || end == expr->text || *end != '\0') {
        semantic_error_at(expr->line, expr->column,
                          "literal numérico demasiado grande o inválido '%s'",
                          expr->text);
        return 0;
    }

    if (parsed > 255ULL) {
        semantic_error_at(expr->line, expr->column,
                          "constante fuera del rango de 8 bits: '%s' (máximo 255)",
                          expr->text);
        return 0;
    }

    *value = parsed;
    return 1;
}

static int is_concrete_type(ValueType type)
{
    return type == VALUE_SIGNED || type == VALUE_UNSIGNED;
}

/*
 * Infiere el tipo sin generar TAC. Los literales de 0 a 127 permanecen
 * polimórficos hasta conocer el contexto; los de 128 a 255 son unsigned.
 */
static ValueType infer_expression(const Expr *expr, ValueType expected)
{
    ValueType left_type;
    ValueType right_type;

    if (expr == NULL) {
        return VALUE_INVALID;
    }

    switch (expr->kind) {
        case EXPR_IDENTIFIER: {
            Symbol *symbol = find_symbol(expr->text);
            if (symbol == NULL) {
                semantic_error_at(expr->line, expr->column,
                                  "variable '%s' no declarada", expr->text);
                return VALUE_INVALID;
            }
            return symbol->type;
        }

        case EXPR_DECIMAL:
        case EXPR_HEXADECIMAL: {
            unsigned long long value;
            if (!parse_literal_value(expr, &value)) {
                return VALUE_INVALID;
            }
            if (value <= 127ULL) {
                return is_concrete_type(expected) ? expected : VALUE_POLYMORPHIC;
            }
            return VALUE_UNSIGNED;
        }

        case EXPR_UNARY_MINUS: {
            unsigned long long magnitude;
            const Expr *operand = expr->left;

            /* La especificación exige literales negativos; no define -variable. */
            if (operand == NULL ||
                (operand->kind != EXPR_DECIMAL &&
                 operand->kind != EXPR_HEXADECIMAL)) {
                semantic_error_at(expr->line, expr->column,
                                  "el menos unario se admite únicamente delante de un literal numérico");
                return VALUE_INVALID;
            }

            /* Para -128 se permite la magnitud 128, aunque 128 positivo sea unsigned. */
            errno = 0;
            magnitude = strtoull(operand->text, NULL,
                                 operand->kind == EXPR_HEXADECIMAL ? 16 : 10);
            if (errno == ERANGE || magnitude > 128ULL) {
                semantic_error_at(expr->line, expr->column,
                                  "literal negativo fuera del rango entero (-128 a -1)");
                return VALUE_INVALID;
            }
            return VALUE_SIGNED;
        }

        case EXPR_ADD:
        case EXPR_SUBTRACT:
            left_type = infer_expression(expr->left, VALUE_INVALID);
            right_type = infer_expression(expr->right, VALUE_INVALID);

            if (left_type == VALUE_INVALID || right_type == VALUE_INVALID) {
                return VALUE_INVALID;
            }

            if (left_type == VALUE_POLYMORPHIC && is_concrete_type(right_type)) {
                left_type = infer_expression(expr->left, right_type);
            }
            if (right_type == VALUE_POLYMORPHIC && is_concrete_type(left_type)) {
                right_type = infer_expression(expr->right, left_type);
            }

            if (left_type == VALUE_POLYMORPHIC &&
                right_type == VALUE_POLYMORPHIC) {
                if (is_concrete_type(expected)) {
                    left_type = infer_expression(expr->left, expected);
                    right_type = infer_expression(expr->right, expected);
                } else {
                    return VALUE_POLYMORPHIC;
                }
            }

            if (left_type != right_type) {
                semantic_error_at(expr->line, expr->column,
                                  "suma/resta incompatible: los operandos deben ser del mismo tipo (se recibió %s y %s)",
                                  compiler_type_name(left_type),
                                  compiler_type_name(right_type));
                return VALUE_INVALID;
            }
            return left_type;

        case EXPR_AND:
        case EXPR_OR:
        case EXPR_XOR:
            left_type = infer_expression(expr->left, VALUE_INVALID);
            right_type = infer_expression(expr->right, VALUE_INVALID);

            if (left_type == VALUE_INVALID || right_type == VALUE_INVALID) {
                return VALUE_INVALID;
            }

            /* Convención del lenguaje: un literal pequeño sin contexto bit a bit es unsigned. */
            if (left_type == VALUE_POLYMORPHIC) {
                left_type = VALUE_UNSIGNED;
            }
            if (right_type == VALUE_POLYMORPHIC) {
                right_type = VALUE_UNSIGNED;
            }

            return (left_type == VALUE_SIGNED && right_type == VALUE_SIGNED)
                       ? VALUE_SIGNED
                       : VALUE_UNSIGNED;
    }

    return VALUE_INVALID;
}

static TypedValue invalid_value(void)
{
    TypedValue value;
    memset(&value, 0, sizeof(value));
    value.type = VALUE_INVALID;
    value.valid = 0;
    return value;
}

static TypedValue literal_value(const Expr *expr, ValueType expected)
{
    TypedValue value = invalid_value();
    unsigned long long parsed;

    if (!parse_literal_value(expr, &parsed)) {
        return value;
    }

    value.type = (parsed <= 127ULL && is_concrete_type(expected))
                     ? expected
                     : VALUE_UNSIGNED;
    value.is_constant = 1;
    value.number = (long long)parsed;
    (void)snprintf(value.place, sizeof(value.place), "%s", expr->text);
    value.valid = 1;
    return value;
}

static unsigned long long unary_magnitude(const Expr *expr)
{
    return strtoull(expr->left->text, NULL,
                    expr->left->kind == EXPR_HEXADECIMAL ? 16 : 10);
}

static TypedValue generate_expression(const Expr *expr, ValueType expected);

static void materialize_constant(TypedValue *value)
{
    char temporary[NAME_CAPACITY];

    if (!value->valid || !value->is_constant) {
        return;
    }

    ++temporary_count;
    (void)snprintf(temporary, sizeof(temporary), "t%lu", temporary_count);
    append_tac("%s (%s) = %s\n", temporary,
               compiler_type_name(value->type), value->place);
    (void)snprintf(value->place, sizeof(value->place), "%s", temporary);
    value->is_constant = 0;
}

static TypedValue generate_expression(const Expr *expr, ValueType expected)
{
    TypedValue value = invalid_value();
    ValueType inferred;

    if (expr == NULL) {
        return value;
    }

    switch (expr->kind) {
        case EXPR_IDENTIFIER: {
            Symbol *symbol = find_symbol(expr->text);
            if (symbol == NULL) {
                return value;
            }
            value.type = symbol->type;
            value.valid = 1;
            (void)snprintf(value.place, sizeof(value.place), "%s", expr->text);
            return value;
        }

        case EXPR_DECIMAL:
        case EXPR_HEXADECIMAL:
            return literal_value(expr, expected);

        case EXPR_UNARY_MINUS: {
            long long number = -(long long)unary_magnitude(expr);
            value.type = VALUE_SIGNED;
            value.valid = 1;
            value.is_constant = 1;
            value.number = number;
            (void)snprintf(value.place, sizeof(value.place), "%lld", number);
            return value;
        }

        case EXPR_ADD:
        case EXPR_SUBTRACT:
        case EXPR_AND:
        case EXPR_OR:
        case EXPR_XOR: {
            TypedValue left;
            TypedValue right;
            ValueType left_expected;
            ValueType right_expected;
            char operator_text[8];

            inferred = infer_expression(expr, expected);
            if (inferred == VALUE_INVALID) {
                return value;
            }

            if (expr->kind == EXPR_ADD || expr->kind == EXPR_SUBTRACT) {
                left_expected = inferred;
                right_expected = inferred;
            } else {
                left_expected = infer_expression(expr->left, VALUE_INVALID);
                right_expected = infer_expression(expr->right, VALUE_INVALID);
                if (left_expected == VALUE_POLYMORPHIC) {
                    left_expected = VALUE_UNSIGNED;
                }
                if (right_expected == VALUE_POLYMORPHIC) {
                    right_expected = VALUE_UNSIGNED;
                }
            }

            left = generate_expression(expr->left, left_expected);
            right = generate_expression(expr->right, right_expected);
            if (!left.valid || !right.valid) {
                return value;
            }

            materialize_constant(&left);
            materialize_constant(&right);

            switch (expr->kind) {
                case EXPR_ADD:      (void)snprintf(operator_text, sizeof(operator_text), "+"); break;
                case EXPR_SUBTRACT: (void)snprintf(operator_text, sizeof(operator_text), "-"); break;
                case EXPR_AND:      (void)snprintf(operator_text, sizeof(operator_text), "AND"); break;
                case EXPR_OR:       (void)snprintf(operator_text, sizeof(operator_text), "OR"); break;
                case EXPR_XOR:      (void)snprintf(operator_text, sizeof(operator_text), "XOR"); break;
                default:            operator_text[0] = '\0'; break;
            }

            ++temporary_count;
            value.type = inferred;
            value.valid = 1;
            value.is_constant = 0;
            (void)snprintf(value.place, sizeof(value.place), "t%lu", temporary_count);
            append_tac("%s (%s) = %s %s %s\n",
                       value.place, compiler_type_name(value.type),
                       left.place, operator_text, right.place);
            return value;
        }
    }

    return value;
}

static int assignment_is_valid(ValueType destination, ValueType source,
                               int line, int column)
{
    if (source == VALUE_INVALID) {
        return 0;
    }

    if (source == VALUE_POLYMORPHIC) {
        source = destination;
    }

    if (destination == VALUE_UNSIGNED && source == VALUE_SIGNED) {
        semantic_error_at(line, column,
                          "asignación incompatible: no se permite natural <- entero");
        return 0;
    }

    return 1;
}

static void emit_assignment(const char *destination, Expr *expression,
                            ValueType destination_type, int line, int column)
{
    ValueType source_type = infer_expression(expression, destination_type);
    TypedValue value;

    if (!assignment_is_valid(destination_type, source_type, line, column)) {
        return;
    }

    value = generate_expression(expression, destination_type);
    if (!value.valid) {
        return;
    }

    materialize_constant(&value);
    append_tac("%s = %s\n", destination, value.place);
}

static Label *find_label(const char *name)
{
    size_t i;

    for (i = 0; i < label_count; ++i) {
        if (strcmp(labels[i].name, name) == 0) {
            return &labels[i];
        }
    }

    return NULL;
}

static Label *get_or_add_label(const char *name, int line, int column)
{
    Label *label = find_label(name);

    if (label != NULL) {
        return label;
    }

    if (label_count >= MAX_LABELS) {
        semantic_error_at(line, column,
                          "se excedió el máximo de %d etiquetas", MAX_LABELS);
        return NULL;
    }

    label = &labels[label_count++];
    label->name = copy_string(name);
    label->defined = 0;
    label->first_reference_line = line;
    label->first_reference_column = column;
    return label;
}

Expr *expr_identifier(const char *name, int line, int column)
{
    Expr *expr = calloc(1, sizeof(*expr));
    if (expr == NULL) {
        fprintf(stderr, "Error: memoria insuficiente al crear expresión.\n");
        exit(EXIT_FAILURE);
    }
    expr->kind = EXPR_IDENTIFIER;
    expr->text = copy_string(name);
    expr->line = line;
    expr->column = column;
    return expr;
}

Expr *expr_literal(const char *lexeme, ExprKind kind, int line, int column)
{
    Expr *expr = calloc(1, sizeof(*expr));
    if (expr == NULL) {
        fprintf(stderr, "Error: memoria insuficiente al crear expresión.\n");
        exit(EXIT_FAILURE);
    }
    expr->kind = kind;
    expr->text = copy_string(lexeme);
    expr->line = line;
    expr->column = column;
    return expr;
}

Expr *expr_unary_minus(Expr *operand, int line, int column)
{
    Expr *expr = calloc(1, sizeof(*expr));
    if (expr == NULL) {
        fprintf(stderr, "Error: memoria insuficiente al crear expresión.\n");
        exit(EXIT_FAILURE);
    }
    expr->kind = EXPR_UNARY_MINUS;
    expr->left = operand;
    expr->line = line;
    expr->column = column;
    return expr;
}

Expr *expr_binary(ExprKind kind, Expr *left, Expr *right,
                  int line, int column)
{
    Expr *expr = calloc(1, sizeof(*expr));
    if (expr == NULL) {
        fprintf(stderr, "Error: memoria insuficiente al crear expresión.\n");
        exit(EXIT_FAILURE);
    }
    expr->kind = kind;
    expr->left = left;
    expr->right = right;
    expr->line = line;
    expr->column = column;
    return expr;
}

void expr_free(Expr *expr)
{
    if (expr == NULL) {
        return;
    }
    free(expr->text);
    expr_free(expr->left);
    expr_free(expr->right);
    free(expr);
}

void compiler_reset(void)
{
    size_t i;

    for (i = 0; i < symbol_count; ++i) {
        free(symbols[i].name);
    }
    for (i = 0; i < label_count; ++i) {
        free(labels[i].name);
    }

    symbol_count = 0;
    label_count = 0;
    temporary_count = 0;
    tac_length = 0;
    tac_buffer[0] = '\0';
    compiler_syntax_error_count = 0;
    compiler_semantic_error_count = 0;
}

void compiler_declare(ValueType type, const char *name, Expr *initializer,
                      int line, int column)
{
    Symbol *existing = find_symbol(name);
    ValueType source_type = VALUE_INVALID;

    if (existing != NULL) {
        semantic_error_at(line, column,
                          "variable '%s' redeclarada (primera declaración en línea %d)",
                          name, existing->line);
        return;
    }

    if (initializer != NULL) {
        source_type = infer_expression(initializer, type);
    }

    if (insert_symbol(name, type, line) == NULL) {
        return;
    }

    if (initializer != NULL &&
        assignment_is_valid(type, source_type, line, column)) {
        TypedValue value = generate_expression(initializer, type);
        if (value.valid) {
            materialize_constant(&value);
            append_tac("%s = %s\n", name, value.place);
        }
    }
}

void compiler_assign(const char *name, Expr *value, int line, int column)
{
    Symbol *symbol = find_symbol(name);

    if (symbol == NULL) {
        semantic_error_at(line, column,
                          "asignación a variable no declarada '%s'", name);
        return;
    }

    emit_assignment(name, value, symbol->type, line, column);
}

void compiler_emit_goto(const char *label_name, int line, int column)
{
    if (get_or_add_label(label_name, line, column) != NULL) {
        append_tac("goto %s\n", label_name);
    }
}

static const char *relop_text(RelOp op)
{
    switch (op) {
        case RELOP_EQ:  return "==";
        case RELOP_NEQ: return "!=";
        case RELOP_LT:  return "<";
        case RELOP_LE:  return "<=";
        case RELOP_GT:  return ">";
        case RELOP_GE:  return ">=";
    }
    return "?";
}

void compiler_emit_conditional(Expr *left_expr, RelOp op, Expr *right_expr,
                               const char *label_name, int line, int column)
{
    ValueType left_type = infer_expression(left_expr, VALUE_INVALID);
    ValueType right_type = infer_expression(right_expr, VALUE_INVALID);
    TypedValue left;
    TypedValue right;

    if (left_type == VALUE_INVALID || right_type == VALUE_INVALID) {
        return;
    }

    if (left_type == VALUE_POLYMORPHIC && is_concrete_type(right_type)) {
        left_type = infer_expression(left_expr, right_type);
    }
    if (right_type == VALUE_POLYMORPHIC && is_concrete_type(left_type)) {
        right_type = infer_expression(right_expr, left_type);
    }
    if (left_type == VALUE_POLYMORPHIC && right_type == VALUE_POLYMORPHIC) {
        left_type = VALUE_UNSIGNED;
        right_type = VALUE_UNSIGNED;
    }

    if (left_type != right_type) {
        semantic_error_at(line, column,
                          "comparación incompatible: no se permite comparar entero con natural");
        return;
    }

    left = generate_expression(left_expr, left_type);
    right = generate_expression(right_expr, right_type);
    if (!left.valid || !right.valid) {
        return;
    }

    materialize_constant(&left);
    materialize_constant(&right);

    if (get_or_add_label(label_name, line, column) == NULL) {
        return;
    }

    append_tac("if %s %s %s (%s) goto %s\n",
               left.place, relop_text(op), right.place,
               compiler_type_name(left_type), label_name);
}

void compiler_define_label(const char *label_name, int line, int column)
{
    Label *label = get_or_add_label(label_name, line, column);

    if (label == NULL) {
        return;
    }
    if (label->defined) {
        semantic_error_at(line, column, "etiqueta '%s' definida más de una vez",
                          label_name);
        return;
    }

    label->defined = 1;
    append_tac("%s:\n", label_name);
}

void compiler_finalize(void)
{
    size_t i;

    for (i = 0; i < label_count; ++i) {
        if (!labels[i].defined) {
            semantic_error_at(labels[i].first_reference_line,
                              labels[i].first_reference_column,
                              "salto a etiqueta '%s' que nunca fue definida",
                              labels[i].name);
        }
    }
}

int compiler_has_errors(void)
{
    return compiler_syntax_error_count > 0 ||
           compiler_semantic_error_count > 0;
}

void compiler_print_tac(void)
{
    if (tac_length == 0) {
        puts("(El programa no genera instrucciones TAC.)");
        return;
    }
    fputs(tac_buffer, stdout);
}
