#include "comment.h"

struct writer {
    unsigned char *out;
    int size, capacity;
};

static void put(struct writer *w, char c)
{
    if (w->size < w->capacity) w->out[w->size++] = (unsigned char)c;
}

static void text(struct writer *w, const char *s)
{
    while (*s) put(w, *s++);
}

static void number(struct writer *w, int value, int sign)
{
    char digits[12];
    int count = 0;
    unsigned int magnitude = value < 0 ? 0u - (unsigned int)value : (unsigned int)value;
    if (value < 0) put(w, '-');
    else if (sign) put(w, '+');
    do { digits[count++] = (char)('0' + magnitude % 10); magnitude /= 10; } while (magnitude);
    while (count) put(w, digits[--count]);
}

static int present(int value) { return value != FM_RECIPE_ABSENT; }

/* " H-1" or " H-0.5" for a nonzero step. */
static void step(struct writer *w, char label, int value, int tenths)
{
    unsigned int magnitude;
    if (!present(value) || !value) return;
    put(w, ' ');
    put(w, label);
    if (!tenths) {
        number(w, value, 1);
        return;
    }
    put(w, value < 0 ? '-' : '+');
    magnitude = value < 0 ? 0u - (unsigned int)value : (unsigned int)value;
    number(w, (int)(magnitude / 10), 0);
    if (magnitude % 10) {
        put(w, '.');
        put(w, (char)('0' + magnitude % 10));
    }
}

/* " CC Strong" for a level of 1 (weak) or 2 (strong); off stays out. */
static void level(struct writer *w, const char *label, int value, const char *const *names)
{
    if (value <= 0) return;
    put(w, ' ');
    text(w, label);
    put(w, ' ');
    text(w, names[value - 1]);
}

/* The settings after the film simulation, each preceded by a space. */
static void settings(struct writer *w, const struct FM_RecipeInUse *f)
{
    static const char *const white_balance[] = {"Auto", "Daylight", "Shade", "Fluorescent 1",
        "Fluorescent 2", "Fluorescent 3", "Incandescent", "Underwater", "Custom 1", "Custom 2"};
    static const char *const strength[] = {"Weak", "Strong"};
    static const char *const halation[] = {"Weak", "Medium", "Strong", "Ultra"};
    static const char *const halation_colors[] = {"Warm", "Neutral", "Red"};
    static const char *const halation_sizes[] = {"Realistic", "Medium", "Large"};
    static const char *const priority[] = {"Auto", "Weak", "Strong"};
    if (present(f->dynamic_range)) {
        put(w, ' ');
        if (f->dynamic_range >= 1 && f->dynamic_range <= 3) {
            text(w, "DR");
            number(w, 100 << (f->dynamic_range - 1), 0);
        } else text(w, "DR-Auto");
    }
    if (present(f->white_balance)) {
        text(w, " WB ");
        if (f->white_balance == 10) {
            number(w, f->kelvin, 0);
            put(w, 'K');
        } else text(w, white_balance[f->white_balance >= 0 && f->white_balance < 10 ? f->white_balance : 0]);
    }
    step(w, 'R', f->red, 0);
    step(w, 'B', f->blue, 0);
    step(w, 'H', f->highlight, f->tones_in_tenths);
    step(w, 'S', f->shadow, f->tones_in_tenths);
    step(w, 'C', f->color, 0);
    if (present(f->sharpness) && f->sharpness) { text(w, " Sharp"); number(w, f->sharpness, 1); }
    if (present(f->noise_reduction) && f->noise_reduction) { text(w, " NR"); number(w, f->noise_reduction, 1); }
    if (f->grain_roughness > 0) {
        text(w, " Grain ");
        text(w, strength[f->grain_roughness > 1]);
        if (!f->grain_size_unknown) {
            put(w, '/');
            text(w, f->grain_size ? "Large" : "Small");
        }
    }
    level(w, "CC", f->chrome_effect > 2 ? 2 : f->chrome_effect, strength);
    level(w, "FXB", f->chrome_blue > 2 ? 2 : f->chrome_blue, strength);
    if (f->halation_strength > 0) {
        text(w, " Halation ");
        text(w, halation[f->halation_strength > 4 ? 3 : f->halation_strength - 1]);
        if (f->halation_color > 0 || f->halation_size > 0) {
            put(w, '/');
            text(w, halation_colors[f->halation_color > 2 ? 2 : f->halation_color < 0 ? 0 : f->halation_color]);
        }
        if (f->halation_size > 0) {
            put(w, '/');
            text(w, halation_sizes[f->halation_size > 2 ? 2 : f->halation_size]);
        }
    }
    if (f->mist_grade > 0) {
        static const char *const mist_types[] = {"Black", "White", "Warm"};
        static const char *const mist_grades[] = {"1/8", "1/4", "1/2", "1"};
        text(w, " Mist ");
        text(w, mist_types[f->mist_type > 0 && f->mist_type < 3 ? f->mist_type : 0]);
        put(w, ' ');
        text(w, mist_grades[f->mist_grade > 4 ? 3 : f->mist_grade - 1]);
    }
    level(w, "DRP", f->priority > 3 ? 3 : f->priority, priority);
    if (f->mono && f->mono[0]) { put(w, ' '); text(w, f->mono); }
    if (f->tone && f->tone[0]) { put(w, ' '); text(w, f->tone); }
}

static int length(const char *s)
{
    int n = 0;
    while (s[n]) n++;
    return n;
}

int recipe_exif_comment(unsigned char *value, const struct FM_RecipeInUse *fields)
{
    static const char label[] = "FujiMod Recipe: ";
    static const unsigned char prefix[RECIPE_EXIF_PREFIX_SIZE] = {'A', 'S', 'C', 'I', 'I', 0, 0, 0};
    unsigned char body[RECIPE_EXIF_TEXT_MAX];
    struct writer rest = {body, 0, RECIPE_EXIF_TEXT_MAX}, w;
    const char *name = fields->name && fields->name[0] ? fields->name : "Custom";
    int edited = fields->name && fields->name[0] && fields->edited;
    const char *film = fields->film && fields->film[0] ? fields->film : 0;
    int skip, name_length = length(name), film_length = film ? length(film) : 0;
    int tail_length, room, i;
    settings(&rest, fields);
    skip = rest.size ? 1 : 0;    /* the leading space of the first setting */
    for (i = 0; i < RECIPE_EXIF_PREFIX_SIZE; i++) value[i] = prefix[i];
    w.out = value + RECIPE_EXIF_PREFIX_SIZE;
    w.size = 0;
    w.capacity = RECIPE_EXIF_TEXT_MAX;
    text(&w, label);
    /* The name yields to the edited mark, film and settings: cut with dots to what remains. */
    tail_length = (edited ? 1 : 0) + (film ? 3 + film_length : 0) + (rest.size ? 3 + rest.size - skip : 0);
    room = RECIPE_EXIF_TEXT_MAX - (int)(sizeof label - 1) - tail_length;
    if (room < 0) room = 0;
    if (name_length > room) {
        int keep = room > 3 ? room - 3 : 0;
        for (i = 0; i < keep; i++) put(&w, name[i]);
        for (i = 0; i < (room < 3 ? room : 3); i++) put(&w, '.');
    } else text(&w, name);
    if (edited) put(&w, '*');
    if (film) {
        text(&w, " | ");
        text(&w, film);
    }
    if (rest.size) {
        text(&w, " | ");
        for (i = skip; i < rest.size; i++) put(&w, (char)body[i]);
    }
    return RECIPE_EXIF_PREFIX_SIZE + w.size;
}

static int starts_with(const char *s, unsigned int len, const char *prefix)
{
    unsigned int i = 0;
    while (prefix[i]) {
        if (i >= len || s[i] != prefix[i]) return 0;
        ++i;
    }
    return 1;
}

static int equals_slice(const char *s, unsigned int len, const char *word)
{
    unsigned int i = 0;
    while (word[i]) {
        if (i >= len || s[i] != word[i]) return 0;
        ++i;
    }
    return i == len;
}

static int find_sep(const char *s, unsigned int len)
{
    unsigned int i;
    for (i = 0; i + 2 < len; ++i)
        if (s[i] == ' ' && s[i + 1] == '|' && s[i + 2] == ' ') return (int)i;
    return -1;
}

static int contains(const char *s, unsigned int len, const char *needle)
{
    unsigned int i, j;
    for (i = 0; i < len; ++i) {
        for (j = 0; needle[j]; ++j) {
            if (i + j >= len || s[i + j] != needle[j]) break;
        }
        if (!needle[j]) return 1;
    }
    return 0;
}

static int looks_like_settings(const char *s, unsigned int len)
{
    static const char *const prefixes[] = {
        "DR100", "DR200", "DR400", "DR-Auto", "WB ", "R+", "R-", "B+", "B-",
        "H+", "H-", "S+", "S-", "C+", "C-", "Sharp", "NR", "Grain ", "CC ",
        "FXB ", "Halation ", "Mist ", "DRP "
    };
    unsigned int i;
    for (i = 0; i < sizeof prefixes / sizeof prefixes[0]; ++i)
        if (starts_with(s, len, prefixes[i])) return 1;
    if (contains(s, len, " DR") || contains(s, len, " WB ")) return 1;
    return 0;
}

static void copy_slice(char *dst, unsigned int cap, const char *src, unsigned int len)
{
    unsigned int n = len < cap - 1 ? len : cap - 1, i;
    for (i = 0; i < n; ++i) dst[i] = src[i];
    dst[n] = '\0';
}

int recipe_exif_parse(const unsigned char *value, unsigned int length,
                      struct recipe_exif_parsed *out)
{
    static const char label[] = "FujiMod Recipe: ";
    const unsigned int label_len = (unsigned int)(sizeof label - 1);
    const char *text_ptr;
    unsigned int text_len, i;
    int sep, sep2;

    if (!out) return 0;
    for (i = 0; i < sizeof *out; ++i) ((unsigned char *)out)[i] = 0;
    if (!value || !length) return 0;

    if (length >= RECIPE_EXIF_PREFIX_SIZE &&
        value[0] == 'A' && value[1] == 'S' && value[2] == 'C' &&
        value[3] == 'I' && value[4] == 'I' &&
        !value[5] && !value[6] && !value[7]) {
        value += RECIPE_EXIF_PREFIX_SIZE;
        length -= RECIPE_EXIF_PREFIX_SIZE;
    } else if (length >= RECIPE_EXIF_PREFIX_SIZE &&
               !value[0] && !value[1] && !value[2] && !value[3] &&
               !value[4] && !value[5] && !value[6] && !value[7]) {
        return 0;
    }

    text_ptr = (const char *)value;
    text_len = length;
    while (text_len > 0 && (text_ptr[text_len - 1] == '\0' || text_ptr[text_len - 1] == ' '))
        --text_len;
    if (!starts_with(text_ptr, text_len, label)) return 0;

    text_ptr += label_len;
    text_len -= label_len;
    sep = find_sep(text_ptr, text_len);
    {
        unsigned int name_len = sep >= 0 ? (unsigned int)sep : text_len;
        if (name_len > 1 && text_ptr[name_len - 1] == '*') {
            out->edited = 1;
            --name_len;
        }
        copy_slice(out->name, sizeof out->name, text_ptr, name_len);
        if (!out->edited && equals_slice(text_ptr, name_len, "Custom")) out->is_custom = 1;
    }

    if (sep >= 0) {
        const char *seg2 = text_ptr + (unsigned int)sep + 3;
        unsigned int seg2_len = text_len - (unsigned int)sep - 3;
        sep2 = find_sep(seg2, seg2_len);
        if (sep2 > 0) {
            copy_slice(out->film, sizeof out->film, seg2, (unsigned int)sep2);
            out->has_film = 1;
        } else if (seg2_len > 0 && !looks_like_settings(seg2, seg2_len)) {
            copy_slice(out->film, sizeof out->film, seg2, seg2_len);
            out->has_film = 1;
        }
    }
    return 1;
}
