/*
 * defaults: the built-in config (SPEC.md § Configuration file; § Built-in
 * data in Implementation; OP-13, OP-44, OP-66).
 *
 * Every default value is written here in C, so marcii works with no files
 * at all (OP-13). defaults_config_text is the default config.yaml that
 * --init writes (OP-66): SPEC.md's reference config, byte for byte. The two
 * must agree, and the tests check both: tests/unit/test_config.c reads the
 * text back and compares the values with these, and tests/config.sh
 * compares the file --init writes with the reference in SPEC.md.
 */
#ifndef MARCII_DEFAULTS_H
#define MARCII_DEFAULTS_H

#include <stddef.h>

#include "config.h"

/* The default config.yaml, and its length in bytes. */
extern const char defaults_config_text[];
extern const size_t defaults_config_length;

/*
 * Sets every key of *cfg to its built-in default. The strings and lists are
 * static, so nothing is allocated; file, dir and the arena are left alone.
 */
void defaults_config(struct config *cfg);

#endif
