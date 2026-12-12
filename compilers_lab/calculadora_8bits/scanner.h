#ifndef SCANNER_H
#define SCANNER_H

/* Posición del lexema actual. Flex administra yylineno; aquí se conserva la columna. */
extern int scanner_column;
extern int scanner_token_line;
extern int scanner_token_column;

/* Se conserva para impedir que el compilador produzca TAC tras errores léxicos. */
extern unsigned long scanner_error_count;

void scanner_reset_state(void);
char *scanner_copy_lexeme(const char *text);
void scanner_report_error_at(int line, int column, const char *format, ...);
void scanner_report_error(const char *format, ...);

/* Vincula el error léxico con el siguiente token para suprimir un diagnóstico
 * sintáctico secundario si Bison falla exactamente en ese token. */
void scanner_prepare_parser_token(int line, int column);
int scanner_should_suppress_syntax_error(int line, int column);

#endif /* SCANNER_H */
