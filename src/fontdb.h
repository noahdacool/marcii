/*
 * fontdb: the font index (SPEC.md § Files and directories; § Fonts;
 * § Architecture, Fonts; OP-02, OP-06, OP-50, OP-54, OP-85, OP-86,
 * OP-120 to OP-122).
 *
 * fontdb_open indexes the font search paths: -p's folders when it is given,
 * otherwise the config's font_paths (OP-06). Only names are read then; a
 * font file is parsed the first time fontdb_find asks for it, and kept for
 * the rest of the run (§ Architecture, run sequence, step 5).
 *
 * Naming:
 *
 * - A font's name is its file name without the .flf or .tlf extension
 *   (OP-02). Names match case-insensitively, so "slant relief" finds
 *   "Slant Relief.flf"; the extension's case does not matter either
 *   (OP-121).
 * - Folders are searched in the order listed, and the first folder that
 *   holds a name wins, silently (OP-50). Within one folder, a .tlf file
 *   wins over a .flf file of the same name, and fontdb_find warns when the
 *   font is first used (OP-02, OP-121). Two files of one format whose names
 *   differ only in case are told apart the same way: the first in byte
 *   order wins (OP-121).
 * - A file whose name would hold a colon is skipped with a warning, since
 *   -f's layout suffix makes a colon impossible in a font name (OP-46,
 *   OP-121). Entries that are not regular files, such as folders, are not
 *   fonts.
 * - The built-in Standard font (OP-05) is in the index as "Standard",
 *   after every folder: a Standard font file in a search folder wins over
 *   it (OP-120). With no folders at all, it is the only font (OP-06).
 *
 * Search paths (OP-54):
 *
 * - A leading ~ and $VAR or ${VAR} are expanded; an entry that uses a
 *   variable that is not set is skipped with a warning (OP-122).
 * - A relative entry of config.yaml starts from the config file's folder,
 *   one of the built-in default from the config folder (OP-85), and one
 *   given to -p from the current directory. With no config folder (OP-82),
 *   the built-in default searches no folder.
 * - A missing or unreadable folder is skipped with a warning, except a
 *   built-in folder that does not exist, which is skipped silently
 *   (OP-86). Only the top level of each folder is searched.
 *
 * Every warning goes through diag (OP-43, OP-73).
 */
#ifndef MARCII_FONTDB_H
#define MARCII_FONTDB_H

#include <stddef.h>

#include "arena.h"
#include "config.h"
#include "figfont.h"

/*
 * One font of the index. name and path are read-only for users of the
 * module; the other members are fontdb's own.
 */
struct fontdb_entry {
    const char *name;   /* the file name without its extension (OP-02),
                           or "Standard" for the built-in font */
    const char *path;   /* the font file, or NULL for the built-in font */

    const char *key;    /* name, as names are matched (OP-02, OP-121) */
    const char *clash;  /* the warning fontdb_find prints the first time
                           the font is used, or NULL (OP-02, OP-121) */
    int state;          /* whether the file has been read, and how */
    struct figfont *font; /* the font, once read; NULL if it failed */
};

/*
 * The index. entries is sorted by name, case-insensitively, as -l and the
 * prompts list fonts (OP-42); no two entries match the same name.
 */
struct fontdb {
    struct fontdb_entry *entries;
    size_t count;
    struct figfont *builtin; /* the built-in Standard font, once read */
    struct arena arena;      /* holds the index's names, paths and keys */
};

/*
 * Indexes the fonts of the search path. With path_count > 0, the folders
 * are paths[0 .. path_count), -p's list, which replaces the config's for
 * the run (OP-06); otherwise they are cfg_paths, the config's font_paths,
 * or none when cfg_paths is NULL. Prints a warning for each folder that is
 * skipped (OP-54, OP-86, OP-122). Free the index with fontdb_free.
 */
void fontdb_open(struct fontdb *db, const struct config_paths *cfg_paths,
                 const char *const *paths, size_t path_count);

/*
 * The entry that name matches (OP-02, OP-121), or NULL. Reads no font
 * file and prints nothing.
 */
const struct fontdb_entry *fontdb_lookup(const struct fontdb *db,
                                         const char *name);

/*
 * The font name matches, read from its file the first time it is asked
 * for and kept for the run. Returns NULL, after a warning, when no font
 * has that name or its file cannot be used (OP-75); a font that failed
 * once is not read again. name is a real font's name: the special values
 * default, none and ask belong to the modules that read font lists.
 */
const struct figfont *fontdb_find(struct fontdb *db, const char *name);

/*
 * The built-in Standard font, whatever the search folders hold: the
 * meaning of default in the config's default list (OP-53) and the font of
 * last resort (OP-05).
 */
const struct figfont *fontdb_builtin(struct fontdb *db);

/* Frees the index and every font read through it. */
void fontdb_free(struct fontdb *db);

/*
 * OP-54, OP-122: expands a search path entry: a leading ~, alone or before
 * a slash, becomes $HOME, and $VAR and ${VAR}, VAR a name of letters,
 * digits and underscores that does not start with a digit, become the
 * variable's value. Any other ~ or $ is kept as written. Returns the
 * result, in a, which may still be a relative path. Returns NULL, with *why
 * set to the reason, in a, when it names no folder: a variable it uses is
 * not set, ~ is used while HOME is unset or empty, or it expands to
 * nothing.
 *
 * The theme search (theme.c) finds its folders the same way.
 */
char *fontdb_expand(struct arena *a, const char *entry, const char **why);

/*
 * OP-02, OP-121: name in the form names are matched in, in a: each
 * character in lower case, in every script; bytes that are not UTF-8 stay
 * as they are. Two names match when these forms are equal, and the index
 * is sorted by them, as -l and the prompts list fonts (OP-42).
 *
 * The theme search (theme.c) matches and sorts theme names the same way
 * (OP-132).
 */
char *fontdb_fold(struct arena *a, const char *name);

#endif
