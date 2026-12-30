#ifndef FOCAL_EDITOR_H
#define FOCAL_EDITOR_H

/* A value editor: a fixed row of fields edited together and applied at
 * once (DATE/TIME, TIME DIFFERENCE). The editor reads and writes stock's
 * state; the UI plugin owns focus, stepping and drawing. One editor per
 * stock screen, defined in its own file next to the body's other maps. */
#define FOCAL_EDITOR_FIELDS 8
/* Field pages one editor chains through `next`. */
#define FOCAL_EDITOR_PAGES 2
#define FOCAL_EDITOR_SECTIONS 3
#define FOCAL_EDITOR_AUXILIARY_ROWS 2
#define FOCAL_EDITOR_FOOTER_HINTS 4

#include "focal_footer.h"

struct Focal_Row;
struct Focal_Theme;

/* A field page's structure; the theme's value_editor style places it.
 * Sections run left to right with a divider between them, each a heading
 * above its row of fields. A page without headings is one row of fields,
 * then its caption. With `columns` the sections are that many columns of one
 * width across the page, each row of fields in the middle under its heading
 * (or none), as an X-Processor 4 body draws its wheels. Resources remain in
 * the body map. */
struct Focal_EditorSection {
    unsigned int heading, artwork;  /* stock caption and its stock icon, or 0 */
    unsigned char fields;           /* fields that follow the previous section's */
    unsigned char centered;         /* fields centered under the heading */
    const char *mark;               /* lists: the heading's own text (an icon's glyph) instead of a caption */
};
/* What a page of lists says besides its values; each may be empty. */
enum Focal_EditorLine {
    FOCAL_EDITOR_LINE_HEAD,             /* above the columns */
    FOCAL_EDITOR_LINE_BAND_LEFT,        /* on the band under them */
    FOCAL_EDITOR_LINE_BAND_RIGHT,
    FOCAL_EDITOR_LINE_NOTICE,           /* below the band: two lines at most */
    FOCAL_EDITOR_LINE_NOTICE_LAST,
};
/* A page of columns whose wheels are lists: the focused field's box holds its values above and below the
 * held one, every other field's box its held value alone. The theme's value_editor style (list_*, band_*)
 * draws it. */
struct Focal_EditorLists {
    unsigned char accent;               /* enum Focal_AccentKind of the held value's bar */
    unsigned char head, band;           /* the page keeps room for that line, and for the notices under a band */
    const char *confirm_key, *cancel_key;   /* the footer: each key's glyph and its caption */
    unsigned int confirm, cancel;
    /* Optional: 0 for a value that is on the list but refused now, which is dimmed. */
    int (*offered)(unsigned int field, int value);
    /* Optional: line `line`'s text, `capacity` bytes at most. */
    void (*text)(enum Focal_EditorLine line, const int values[FOCAL_EDITOR_FIELDS], char *out,
                 unsigned int capacity);
};
struct Focal_EditorPageLayout {
    struct Focal_EditorSection sections[FOCAL_EDITOR_SECTIONS];
    unsigned char columns;          /* <= FOCAL_EDITOR_SECTIONS, or 0 */
    const char *lead;               /* columns: text before the first field */
    unsigned int caption;           /* stock caption after the fields */
    unsigned char disclosure;       /* a › that accepts, ending the first section */
    unsigned char wheel_neighbors;
    unsigned int detail_resource;   /* the detail's caption; with columns it may be 0 */
    void (*detail)(const int values[FOCAL_EDITOR_FIELDS], char *out,
                   unsigned int capacity);
    const struct Focal_EditorLists *lists;  /* with columns: null draws the plain wheels */
};

struct Focal_Editor {
    unsigned int title;                    /* stock text resource */
    const struct Focal_FooterHint *footer_hints;
    unsigned char footer_hint_count;
    unsigned int field_count;              /* <= FOCAL_EDITOR_FIELDS */
    const struct Focal_EditorPageLayout *page_layout;
    /* Accept can advance to another field page. Only the last page requests
     * the stock action; cancellation never requests it. */
    const struct Focal_Editor *next;
    /* Optional, on the last page's accept, after apply: the stock action by
     * direct call (direct_actions.h). Nonzero when stock took it and leaves
     * its menu; zero keeps the page open. */
    int (*accepted)(const int values[FOCAL_EDITOR_FIELDS]);
    /* Fields sharing a line index are laid out together from left to right. */
    unsigned char line_index[FOCAL_EDITOR_FIELDS];
    /* A new group index inserts the theme's field-group gap before a field. */
    unsigned char group_index[FOCAL_EDITOR_FIELDS];
    /* Text shown after each field; null when no separator. */
    const char *(*separator)(unsigned int field);
    /* Optional stock rows shown above the fields. Returns the number filled. */
    unsigned int (*read_auxiliary_rows)(struct Focal_Row *rows);
    /* Optional value shown on the editor's menu row. */
    void (*summary)(struct Focal_Row *row);
    /* Current stock values of every field. */
    void (*read)(int values[FOCAL_EDITOR_FIELDS]);
    /* Inclusive range of one field, given the others (days per month). */
    void (*range)(unsigned int field, const int values[FOCAL_EDITOR_FIELDS],
                  int *min, int *max);
    /* One field's text ("2026", "+", "09"). */
    void (*format)(unsigned int field, int value, char *out,
                   unsigned int capacity);
    /* Optional owned vector shown instead of formatted field text. */
    unsigned int (*value_vector)(unsigned int field, int value);
    /* Commit all fields to stock. */
    void (*apply)(const int values[FOCAL_EDITOR_FIELDS]);
    /* Optional, after `field` stepped and before ranges apply: settings stock
     * writes as the field changes, and staged fields that follow it. */
    void (*stepped)(unsigned int field, int values[FOCAL_EDITOR_FIELDS]);
    /* Optional live setting publication after command-rocker adjustment. */
    void (*adjusted)(const int values[FOCAL_EDITOR_FIELDS]);
    /* Stock cleanup when backing out of this field page. */
    void (*cancel)(void);
    /* Body policy: accept staged values when leaving for playback. */
    unsigned char accept_on_playback;
};

#endif
