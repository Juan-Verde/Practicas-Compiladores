#include <stdio.h>
#include <stdlib.h>

#include "compiler.h"
#include "scanner.h"

extern FILE *yyin;
extern int yyparse(void);

int main(int argc, char **argv)
{
    int parse_result;

    if (argc > 2) {
        fprintf(stderr, "Uso: %s [archivo_fuente]\n", argv[0]);
        return EXIT_FAILURE;
    }

    if (argc == 2) {
        yyin = fopen(argv[1], "r");
        if (yyin == NULL) {
            perror(argv[1]);
            return EXIT_FAILURE;
        }
    }

    scanner_reset_state();
    compiler_reset();

    parse_result = yyparse();
    compiler_finalize();

    if (scanner_error_count > 0 || compiler_has_errors() || parse_result != 0) {
        fprintf(stderr, "\nCompilación rechazada:\n");
        fprintf(stderr, "  Errores léxicos:    %lu\n", scanner_error_count);
        fprintf(stderr, "  Errores sintácticos: %lu\n", compiler_syntax_error_count);
        fprintf(stderr, "  Errores semánticos:  %lu\n", compiler_semantic_error_count);
        if (argc == 2) {
            fclose(yyin);
        }
        return EXIT_FAILURE;
    }

    puts("Compilación correcta.");
    puts("Código intermedio de tres direcciones (TAC):");
    compiler_print_tac();

    if (argc == 2) {
        fclose(yyin);
    }
    return EXIT_SUCCESS;
}
