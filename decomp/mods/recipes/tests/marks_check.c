/* Host check of ../marks.c: what loads from SETTINGS.JSN's "recipe_marks". */
#include <stdio.h>
#include <string.h>
#include "../marks.c"

struct recipes_status recipes_status;
struct recipes_slots recipes_slots;
struct recipes_file recipes_files[RECIPES_FILES_MAX];
unsigned int film_children[2] = { FILM_CHOICE_END, 0 };

bool FM_Films_identity(FM_FilmId film, char identity[FM_FILMS_IDENTITY]) { (void)film; (void)identity; return false; }
int recipes_find_file(const char *file)
{
    int i;
    for (i = 0; i < recipes_status.count; ++i) if (FM_RecipeName_equal(file, recipes_files[i].file)) return i;
    return -1;
}
void recipes_wake(void) {}
void FM_NativeSettingsRequestSave(struct x70_settings_file *f, struct FM_NativeSettingsTicket *t) { (void)f; (void)t; }
void FM_NativeSettingsReleaseTicket(struct FM_NativeSettingsTicket *t) { (void)t; }
struct FM_SettingsTicketResult FM_NativeSettingsAskTicket(const struct FM_NativeSettingsTicket *t)
{ struct FM_SettingsTicketResult none = {0}; (void)t; return none; }

static int failures;
static void check(int ok, const char *what)
{
    if (!ok) { printf("FAIL %s\n", what); ++failures; }
}
static int decode(const char *text)
{
    recipes_marks_refusals = 0;
    return recipes_marks_decode(text, (int)strlen(text));
}

int main(void)
{
    static const char *const refused[] = {
        "{\"hidden\":[\"B.JSN\"]}", "{\"hidden\":[]}", "{\"hidden\":\"B.JSN B.JSN\"}", "{\"hidden\":\"NOTAFILE\"}", "[]",
    };
    unsigned int i;
    recipes_status.count = 2;
    strcpy(recipes_files[0].file, "A.JSN");
    strcpy(recipes_files[1].file, "B.JSN");
    for (i = 0; i < sizeof refused / sizeof refused[0]; ++i) {
        check(decode("{\"hidden\":\"B.JSN\"}") > 0 && !recipes_marks_refusals, "a stored list loads");
        check(recipes_is_hidden(1) && !recipes_is_hidden(0) && recipes_view_count(0) == 1, "the listed file is hidden");
        /* A negative result ends the recipe load before any name is read. */
        check(decode(refused[i]) > 0, refused[i]);
        check(recipes_marks_refusals & RECIPES_REFUSED_LIST, "a refusal is recorded");
        check(!recipes_hidden_files.count && recipes_view_count(0) == 2, "a refused list hides nothing");
    }
    return failures != 0;
}
