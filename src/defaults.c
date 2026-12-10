/*
 * defaults: the built-in config. See defaults.h.
 */
#include "defaults.h"

/*
 * OP-66: the file --init writes. Its values are the ones defaults_config
 * sets below; tests/default-config.yaml is its golden copy. Long lines are
 * split only to fit this source file.
 */
const char defaults_config_text[] =
    "# marcii configuration: $XDG_CONFIG_HOME/marcii/config.yaml, or"
    " ~/.config/marcii/config.yaml (OP-14).\n"
    "# A missing key uses the built-in default shown here.\n"
    "# Relative paths start from the folder this file is in (OP-54).\n"
    "\n"
    "font_paths:                    # searched in order; first match wins"
    " (OP-06, OP-50)\n"
    "  - fonts\n"
    "theme_paths:                   # themes found the same way as fonts\n"
    "  - themes\n"
    "\n"
    "default_theme: none            # used for -t default; \"none\" until"
    " you add a theme\n"
    "ask_for_theme: no              # yes = ask when neither -t nor -a is"
    " given; no = use default_theme\n"
    "default_font: [Standard]       # font list; entries may carry"
    " layouts, e.g. { name: Big, layout: full }\n"
    "\n"
    "list_limit:                    # entries per page in prompts (OP-50,"
    " OP-55)\n"
    "  fonts: 32\n"
    "  themes: 32\n"
    "\n"
    "indent:                        # OP-17\n"
    "  spaces: 2                    # source spaces per indent level\n"
    "  columns: 8                   # rendered columns per indent level\n"
    "\n"
    "list_marker: [\"*\"]             # default marker when the theme"
    " gives none (OP-56)\n"
    "\n"
    "align: leading                 # alignment at the start of each input"
    " file (OP-63)\n"
    "\n"
    "wrap: word                     # word | char | chop | none, or a"
    " combination (OP-28)\n"
    "width:                         # OP-30\n"
    "  terminal: auto               # auto = current terminal width, or a"
    " number\n"
    "  other: 128                   # when output is not a terminal; none"
    " = unlimited\n"
    "\n"
    "spacing:                       # gap in rendered lines; may be"
    " negative (OP-20, OP-26, OP-59)\n"
    "  line: 1                      # after a single newline\n"
    "  paragraph: 3                 # after one or more blank lines\n"
    "  wrapped: 1                   # between the pieces of one wrapped"
    " line\n"
    "\n"
    "color: auto                    # auto | always | never (OP-32)\n";

const size_t defaults_config_length = sizeof defaults_config_text - 1;

/*
 * OP-06, OP-85: the default search paths are the fonts and themes folders
 * of the default config folder. They are relative, as in the default file,
 * and config_load sets the default config folder as their dir.
 */
static const char *const font_paths[] = { "fonts" };
static const char *const theme_paths[] = { "themes" };

/* OP-53: the config's default list; Standard is also the built-in font. */
static const struct config_font default_font[] = {
    { "Standard", CONFIG_LAYOUT_UNSET }
};

/* OP-56: the marker used when the theme gives none. */
static const char *const list_marker[] = { "*" };

void defaults_config(struct config *cfg)
{
    cfg->font_paths.list.items = font_paths;
    cfg->font_paths.list.count = sizeof font_paths / sizeof font_paths[0];
    cfg->font_paths.dir = NULL;
    cfg->font_paths.builtin = 1;
    cfg->theme_paths.list.items = theme_paths;
    cfg->theme_paths.list.count = sizeof theme_paths / sizeof theme_paths[0];
    cfg->theme_paths.dir = NULL;
    cfg->theme_paths.builtin = 1;

    /* "none" until the user adds a theme. */
    cfg->default_theme = "none";
    cfg->ask_for_theme = 0;
    cfg->default_font.items = default_font;
    cfg->default_font.count = sizeof default_font / sizeof default_font[0];

    /* OP-50, OP-55: entries per page in prompts. */
    cfg->list_limit.fonts = 32;
    cfg->list_limit.themes = 32;

    /* OP-17: source spaces per indent level, rendered columns per level. */
    cfg->indent.spaces = 2;
    cfg->indent.columns = 8;

    cfg->list_marker.items = list_marker;
    cfg->list_marker.count = sizeof list_marker / sizeof list_marker[0];

    /* OP-63: the alignment at the start of each input file. */
    cfg->align = CONFIG_ALIGN_LEADING;

    /* OP-28: word wrap at the terminal width. */
    cfg->wrap.modes = CONFIG_WRAP_WORD;
    cfg->wrap.width = 0;

    /* OP-30: the terminal's own width, and 128 for other output. */
    cfg->width.terminal = CONFIG_WIDTH_AUTO;
    cfg->width.other = 128;

    /* OP-20, OP-26: blank rendered lines between lines. */
    cfg->spacing.line = 1;
    cfg->spacing.paragraph = 3;
    cfg->spacing.wrapped = 1;

    /* OP-32. */
    cfg->color = CONFIG_COLOR_AUTO;
}
