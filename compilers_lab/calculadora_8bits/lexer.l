%option noyywrap nodefault yylineno

%{
#include <stdlib.h>

#include "parser.tab.h"
#include "scanner.h"

/* Flex actualiza yylineno. Solo se mantiene la columna y la ubicación del token. */
#define YY_USER_ACTION                                                   \
    do {                                                                 \
        yylloc.first_line = yylineno;                                    \
        yylloc.last_line = yylineno;                                     \
        yylloc.first_column = scanner_column;                            \
        yylloc.last_column = scanner_column + (int)yyleng - 1;           \
        scanner_token_line = yylineno;                                   \
        scanner_token_column = scanner_column;                           \
        scanner_column += (int)yyleng;                                   \
    } while (0);

static int comment_start_line = 1;
static int comment_start_column = 1;

#define RETURN_TOKEN(token)                                               \
    do {                                                                   \
        scanner_prepare_parser_token(scanner_token_line,                  \
                                     scanner_token_column);                \
        return (token);                                                    \
    } while (0)

#define RETURN_EOF()                                                      \
    do {                                                                   \
        yylloc.first_line = yylloc.last_line = yylineno;                   \
        yylloc.first_column = yylloc.last_column = scanner_column;        \
        scanner_prepare_parser_token(yylineno, scanner_column);           \
        return 0;                                                          \
    } while (0)

#define RESET_SCANNER_COLUMN                                             \
    do {                                                                 \
        if (yyleng == 1 && yytext[0] == '\r') {                          \
            ++yylineno;                                                  \
        }                                                                \
        scanner_column = 1;                                              \
    } while (0)
%}

%x COMMENT

DIGIT        [0-9]
HEX_DIGIT    [0-9a-fA-F]
ID           [a-zA-Z_][a-zA-Z0-9_]*
DECIMAL      {DIGIT}+
HEX_VALID    0[xX]{HEX_DIGIT}+
HEX_INVALID  0[xX][0-9a-zA-Z_]*
WS           [ \t\f\v]+
NEWLINE      (\r\n|\r|\n)

%%

    /* Comentarios de bloque: {- ... -}. Se conserva la ubicación inicial. */
"{-"                    {
                            comment_start_line = scanner_token_line;
                            comment_start_column = scanner_token_column;
                            BEGIN(COMMENT);
                        }

<COMMENT>"-}"           { BEGIN(INITIAL); }
<COMMENT>{NEWLINE}      { RESET_SCANNER_COLUMN; }
<COMMENT>.              { /* descartar contenido del comentario */ }
<COMMENT><<EOF>>        {
                            BEGIN(INITIAL);
                            scanner_report_error_at(
                                comment_start_line,
                                comment_start_column,
                                "comentario de bloque sin cerrar"
                            );
                            RETURN_EOF();
                        }

    /* Comentario de línea (#) y espacios en blanco. */
"#"[^\r\n]*           { /* descartar comentario */ }
{WS}                    { /* ignorar espacios y tabuladores */ }
{NEWLINE}               { RESET_SCANNER_COLUMN; }

    /* Palabras reservadas antes de ID: en empate gana la primera regla. */
"entero"                { RETURN_TOKEN(TOK_KW_SIGNED); }
"natural"               { RETURN_TOKEN(TOK_KW_UNSIGNED); }
"si"                    { RETURN_TOKEN(TOK_KW_IF); }
"ir"                    { RETURN_TOKEN(TOK_KW_GOTO); }
"AND"                   { RETURN_TOKEN(TOK_AND); }
"OR"                    { RETURN_TOKEN(TOK_OR); }
"XOR"                   { RETURN_TOKEN(TOK_XOR); }

    /* La regla válida precede a la de error; la coincidencia más larga captura 0x1G completo. */
{HEX_VALID}             {
                            yylval.text = scanner_copy_lexeme(yytext);
                            RETURN_TOKEN(TOK_HEX_LITERAL);
                        }
{HEX_INVALID}           {
                            scanner_report_error(
                                "literal hexadecimal malformado '%s'",
                                yytext
                            );
                            /* No devuelve token: el análisis léxico continúa. */
                        }

    /* El signo menos siempre es independiente; Bison reconocerá el menos unario. */
{DECIMAL}               {
                            yylval.text = scanner_copy_lexeme(yytext);
                            RETURN_TOKEN(TOK_INT_LITERAL);
                        }

    /* Operadores relacionales de dos caracteres antes de los de uno. */
"=="                    { RETURN_TOKEN(TOK_EQ); }
"!="                    { RETURN_TOKEN(TOK_NEQ); }
"<="                    { RETURN_TOKEN(TOK_LE); }
">="                    { RETURN_TOKEN(TOK_GE); }
"<"                     { RETURN_TOKEN(TOK_LT); }
">"                     { RETURN_TOKEN(TOK_GT); }

"="                     { RETURN_TOKEN(TOK_ASSIGN); }
"+"                     { RETURN_TOKEN(TOK_PLUS); }
"-"                     { RETURN_TOKEN(TOK_MINUS); }

"("                     { RETURN_TOKEN(TOK_LPAREN); }
")"                     { RETURN_TOKEN(TOK_RPAREN); }
";"                     { RETURN_TOKEN(TOK_SEMICOLON); }
":"                     { RETURN_TOKEN(TOK_COLON); }

{ID}                    {
                            yylval.text = scanner_copy_lexeme(yytext);
                            RETURN_TOKEN(TOK_IDENTIFIER);
                        }

<<EOF>>                 { RETURN_EOF(); }

    /* Se consume el carácter inválido, se informa y se continúa escaneando. */
.                       {
                            scanner_report_error(
                                "carácter no reconocido '%s'",
                                yytext
                            );
                        }

%%
