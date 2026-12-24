/*
 * parse_args.h -- CLI argument parsing for tr4mpass.
 *
 * Owns the cli_opts_t struct and the getopt_long loop.  Extracted
 * from main.c to keep the entry point under 300 lines.
 */

#ifndef TR4MPASS_CLI_PARSE_ARGS_H
#define TR4MPASS_CLI_PARSE_ARGS_H

#include <stdint.h>

/** Parsed CLI options passed through main's pipeline. */
typedef struct {
    int verbose;
    int dry_run;
    int detect_only;
    int activate_only;
    int probe_albert;
    int force_path_a;
    int force_path_b;
    int force_path_c;
    uint32_t cpid_override;
    uint64_t ecid_override;
    int has_cpid_override;
    int has_ecid_override;
} cli_opts_t;

/**
 * parse_args -- Parse argv into cli_opts_t.
 *
 * Returns 0 on success, >0 if --help was printed (caller should
 * exit 0), <0 on error (caller should exit 1).
 */
int parse_args(int argc, char *argv[], cli_opts_t *opts);

#endif /* TR4MPASS_CLI_PARSE_ARGS_H */
