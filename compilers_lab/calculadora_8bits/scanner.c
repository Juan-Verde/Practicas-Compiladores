#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scanner.h"

extern int yylineno;

int scanner_column = 1;
int scanner_token_line = 1;
int scanner_token_column = 1;
unsigned long scanner_error_count = 0;

/* Estado mínimo para asociar un error léxico con un posible error en cascada. */
static int lexical_error_pending = 0;
static int syntax_suppression_active = 0;
static int syntax_suppression_line = 0;
static int syntax_suppression_column = 0;

void scanner_reset_state(void)
{
    scanner_column = 1;
    scanner_token_line = 1;
    scanner_token_column = 1;
    scanner_error_count = 0;
    lexical_error_pending = 0;
    syntax_suppression_active = 0;
    syntax_suppression_line = 0;
    syntax_suppression_column = 0;
    yylineno = 1;
}

char *scanner_copy_lexeme(const char *text)
{
    size_t length = strlen(text);
    char *copy = malloc(length + 1);

    if (copy == NULL) {
        fprintf(stderr, "Error: memoria insuficiente al copiar un lexema.\n");
        exit(EXIT_FAILURE);
    }

    memcpy(copy, text, length + 1);
    return copy;
}

static void scanner_vreport_error_at(int line, int column,
                                     const char *format, va_list args)
{
    ++scanner_error_count;
    lexical_error_pending = 1;
    fprintf(stderr, "Error léxico en línea %d, columna %d: ", line, column);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
}

void scanner_report_error_at(int line, int column, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    scanner_vreport_error_at(line, column, format, args);
    va_end(args);
}

void scanner_report_error(const char *format, ...)
{
    va_list args;

    va_start(args, format);
    scanner_vreport_error_at(scanner_token_line, scanner_token_column,
                             format, args);
    va_end(args);
}


void scanner_prepare_parser_token(int line, int column)
{
    /* Si Bison pidió otro token, el anterior ya fue aceptado o descartado. */
    syntax_suppression_active = 0;

    if (lexical_error_pending) {
        syntax_suppression_active = 1;
        syntax_suppression_line = line;
        syntax_suppression_column = column;
        lexical_error_pending = 0;
    }
}

int scanner_should_suppress_syntax_error(int line, int column)
{
    int matches;

    if (!syntax_suppression_active) {
        return 0;
    }

    matches = (line == syntax_suppression_line &&
               column == syntax_suppression_column);
    syntax_suppression_active = 0;
    return matches;
}
