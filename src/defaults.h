/*
 * defaults: the built-in config (SPEC.md § Configuration file; § Built-in
 * data in Implementation; OP-13, OP-44, OP-66, OP-85).
 *
 * Every default value is written here in C, so marcii works with no files
 * at all (OP-13). defaults_config_text is the default config.yaml that
 * --init writes (OP-66). This source, not the example config in SPEC.md,
 * decides both (OP-85), and the two must agree:
 * tests/unit/test_config.c reads the text back and compares the values with
 * these, and checks the text against its golden copy,
 * tests/default-config.yaml, with which tests/config.sh compares the file
 * --init writes.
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
 * The dir of font_paths and theme_paths is set to NULL: config_load sets it
 * to the default config folder, which depends on the environment (OP-85).
 */
void defaults_config(struct config *cfg);

#endif
