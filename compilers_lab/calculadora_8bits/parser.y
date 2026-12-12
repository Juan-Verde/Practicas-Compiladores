%require "3.0"
%define parse.error detailed
%define parse.lac full
%locations

%code requires {
    #include "compiler.h"
}

%{
#include <stdio.h>
#include <stdlib.h>

#include "compiler.h"
#include "scanner.h"

int yylex(void);
void yyerror(const char *message);
static void report_missing_semicolon(const char *construct);
%}

%union {
    char *text;
    Expr *expr;
    ValueType value_type;
    RelOp relop;
}

%token <text> TOK_IDENTIFIER TOK_INT_LITERAL TOK_HEX_LITERAL
%token TOK_KW_SIGNED TOK_KW_UNSIGNED TOK_KW_IF TOK_KW_GOTO
%token TOK_ASSIGN TOK_EQ TOK_NEQ TOK_LT TOK_LE TOK_GT TOK_GE
%token TOK_PLUS TOK_MINUS TOK_AND TOK_OR TOK_XOR
%token TOK_LPAREN TOK_RPAREN TOK_SEMICOLON TOK_COLON

%type <value_type> type_specifier
%type <relop> relational_operator
%type <expr> expression

%destructor { free($$); } <text>
%destructor { expr_free($$); } <expr>

/* De menor a mayor precedencia: OR < XOR < AND < aritméticos < menos unario. */
%left TOK_OR
%left TOK_XOR
%left TOK_AND
%left TOK_PLUS TOK_MINUS
%right UMINUS

%start program

%%

program:
    declaration_list statement_list
    ;

declaration_list:
    %empty
    | declaration_list declaration
    ;

declaration:
    type_specifier TOK_IDENTIFIER TOK_SEMICOLON
    {
        compiler_declare($1, $2, NULL, @2.first_line, @2.first_column);
        free($2);
    }
    | type_specifier TOK_IDENTIFIER TOK_ASSIGN expression TOK_SEMICOLON
    {
        compiler_declare($1, $2, $4, @2.first_line, @2.first_column);
        free($2);
        expr_free($4);
    }
    /*
     * Recuperación específica de declaraciones: exige haber reconocido
     * primero entero/natural. Así no compite con la recuperación general
     * de sentencias y se evita el conflicto shift/reduce.
     */
    | type_specifier error TOK_SEMICOLON
    {
        yyerrok;
    }
    /* Diagnóstico específico: declaración sin ';' antes de otra construcción. */
    | type_specifier TOK_IDENTIFIER
    {
        report_missing_semicolon("la declaración");
        /* Registrar el símbolo evita un error secundario de variable no declarada. */
        compiler_declare($1, $2, NULL, @2.first_line, @2.first_column);
        free($2);
    }
    | type_specifier TOK_IDENTIFIER TOK_ASSIGN expression
    {
        report_missing_semicolon("la declaración");
        /* Conservar la tabla de símbolos para analizar las sentencias posteriores. */
        compiler_declare($1, $2, $4, @2.first_line, @2.first_column);
        free($2);
        expr_free($4);
    }
    ;

type_specifier:
    TOK_KW_SIGNED   { $$ = VALUE_SIGNED; }
    | TOK_KW_UNSIGNED { $$ = VALUE_UNSIGNED; }
    ;

statement_list:
    %empty
    | statement_list statement
    ;

statement:
    TOK_IDENTIFIER TOK_ASSIGN expression TOK_SEMICOLON
    {
        compiler_assign($1, $3, @1.first_line, @1.first_column);
        free($1);
        expr_free($3);
    }
    | TOK_KW_GOTO TOK_IDENTIFIER TOK_SEMICOLON
    {
        compiler_emit_goto($2, @2.first_line, @2.first_column);
        free($2);
    }
    | TOK_KW_IF expression relational_operator expression
      TOK_KW_GOTO TOK_IDENTIFIER TOK_SEMICOLON
    {
        compiler_emit_conditional($2, $3, $4, $6,
                                  @1.first_line, @1.first_column);
        expr_free($2);
        expr_free($4);
        free($6);
    }
    | TOK_IDENTIFIER TOK_COLON
    {
        compiler_define_label($1, @1.first_line, @1.first_column);
        free($1);
    }
    /* Diagnósticos específicos para sentencias completas sin ';'. */
    | TOK_IDENTIFIER TOK_ASSIGN expression
    {
        report_missing_semicolon("la asignación");
        compiler_assign($1, $3, @1.first_line, @1.first_column);
        free($1);
        expr_free($3);
    }
    | TOK_KW_GOTO TOK_IDENTIFIER
    {
        report_missing_semicolon("la instrucción ir");
        compiler_emit_goto($2, @2.first_line, @2.first_column);
        free($2);
    }
    | TOK_KW_IF expression relational_operator expression TOK_KW_GOTO TOK_IDENTIFIER
    {
        report_missing_semicolon("la instrucción condicional si ... ir");
        compiler_emit_conditional($2, $3, $4, $6,
                                  @1.first_line, @1.first_column);
        expr_free($2);
        expr_free($4);
        free($6);
    }
    | error TOK_SEMICOLON
    {
        yyerrok;
    }
    ;

relational_operator:
    TOK_EQ  { $$ = RELOP_EQ; }
    | TOK_NEQ { $$ = RELOP_NEQ; }
    | TOK_LT  { $$ = RELOP_LT; }
    | TOK_LE  { $$ = RELOP_LE; }
    | TOK_GT  { $$ = RELOP_GT; }
    | TOK_GE  { $$ = RELOP_GE; }
    ;

expression:
    TOK_IDENTIFIER
    {
        $$ = expr_identifier($1, @1.first_line, @1.first_column);
        free($1);
    }
    | TOK_INT_LITERAL
    {
        $$ = expr_literal($1, EXPR_DECIMAL, @1.first_line, @1.first_column);
        free($1);
    }
    | TOK_HEX_LITERAL
    {
        $$ = expr_literal($1, EXPR_HEXADECIMAL, @1.first_line, @1.first_column);
        free($1);
    }
    | TOK_MINUS expression %prec UMINUS
    {
        $$ = expr_unary_minus($2, @1.first_line, @1.first_column);
    }
    | expression TOK_PLUS expression
    {
        $$ = expr_binary(EXPR_ADD, $1, $3, @2.first_line, @2.first_column);
    }
    | expression TOK_MINUS expression
    {
        $$ = expr_binary(EXPR_SUBTRACT, $1, $3, @2.first_line, @2.first_column);
    }
    | expression TOK_AND expression
    {
        $$ = expr_binary(EXPR_AND, $1, $3, @2.first_line, @2.first_column);
    }
    | expression TOK_XOR expression
    {
        $$ = expr_binary(EXPR_XOR, $1, $3, @2.first_line, @2.first_column);
    }
    | expression TOK_OR expression
    {
        $$ = expr_binary(EXPR_OR, $1, $3, @2.first_line, @2.first_column);
    }
    | TOK_LPAREN expression TOK_RPAREN
    {
        $$ = $2;
    }
    ;

%%

/*
 * Las producciones específicas sin TOK_SEMICOLON llaman a esta función.
 * En ese momento yylloc corresponde al lookahead que sigue a la construcción
 * incompleta (o a EOF), por lo que el diagnóstico señala dónde se detectó
 * que faltaba el delimitador.
 */
static void report_missing_semicolon(const char *construct)
{
    char message[192];

    (void)snprintf(message, sizeof(message),
                   "falta ';' al final de %s", construct);
    compiler_report_syntax_error(yylloc.first_line,
                                 yylloc.first_column,
                                 message);
}

void yyerror(const char *message)
{
    /* No duplicar un error sintáctico causado directamente por un lexema
     * inválido que Flex ya reportó en esa misma posición de recuperación. */
    if (scanner_should_suppress_syntax_error(yylloc.first_line,
                                             yylloc.first_column)) {
        return;
    }

    compiler_report_syntax_error(yylloc.first_line,
                                 yylloc.first_column,
                                 message);
}
