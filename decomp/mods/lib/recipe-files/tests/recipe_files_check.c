/* Host check of lib/recipe-files over a stand-in for the SD card's queue. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fm_recipe_document.h"
#include "fm_recipe_listing.h"
#include "fm_recipe_places.h"

static int refuse, list_state = FM_CARDIO_DONE;
static char listed_folder[40];
int FM_Cardio_list(struct FM_CardioJob *job, const char *folder, const char *pattern,
                   struct FM_CardioEntry *entries, int capacity)
{
    if (refuse) return FM_CARDIO_REFUSED;
    assert(!strcmp(pattern, "*.*"));
    strcpy(listed_folder, folder);
    memset(entries, 0, sizeof *entries * (size_t)capacity);
    strcpy(entries[0].name, "one.jsn");
    strcpy(entries[1].name, "SAVING.TMP");
    strcpy(entries[2].name, "OLD.JSN");
    entries[2].attributes = 0x10;
    job->count = 3;
    job->seen = 4;
    job->state = list_state;
    return FM_CARDIO_STARTED;
}

static void names(void)
{
    static const char *const good[] = {"A.JSN", "a-b_c~1.jso", "12345678.JSN", "A&B$.JSN"};
    static const char *const bad[] = {"", ".JSN", "123456789.JSN", "A.TXT", "A.JSNX", "A B.JSN", "A/B.JSN", "A*.JSN", "A"};
    char file[FM_RECIPE_FILE_NAME] = "a-b.jsn", name[5];
    unsigned int i;
    for (i = 0; i < sizeof good / sizeof *good; ++i) assert(FM_RecipeFile_valid(good[i]));
    for (i = 0; i < sizeof bad / sizeof *bad; ++i) assert(!FM_RecipeFile_valid(bad[i]));
    FM_RecipeFile_upper(file);
    assert(!strcmp(file, "A-B.JSN"));
    assert(FM_RecipeName_equal("Pro-Neg Std", "pro neg STD") && !FM_RecipeName_equal("Provia", "Provia 2"));
    assert(FM_RecipeName_copy(name, "Four", sizeof name) && !strcmp(name, "Four"));
    assert(!FM_RecipeName_copy(name, "Five5", sizeof name) && !FM_RecipeName_copy(name, "", sizeof name) &&
           !FM_RecipeName_copy(name, "a\tb", sizeof name));
}

static void listing(void)
{
    static struct FM_CardioJob job;
    static struct FM_CardioEntry entries[3];
    struct FM_RecipeListing l = {&job, entries, 3, "*.*", 0, false};
    refuse = 1;
    assert(FM_RecipeListing_poll(&l) == FM_RECIPE_LISTING_REFUSED);
    refuse = 0;
    list_state = FM_CARDIO_BUSY;
    assert(FM_RecipeListing_poll(&l) == FM_RECIPE_LISTING && !strcmp(listed_folder, "FUJIMOD\\CSETTING"));
    assert(FM_RecipeListing_poll(&l) == FM_RECIPE_LISTING);
    job.state = FM_CARDIO_DONE;
    assert(FM_RecipeListing_poll(&l) == FM_RECIPE_LISTED && !FM_RecipeListing_whole(&l));
    assert(FM_RecipeListing_file(&l, 0) == &entries[0] && !FM_RecipeListing_file(&l, 1) && !FM_RecipeListing_file(&l, 2));
    assert(FM_RecipeListing_next(&l));
    list_state = FM_CARDIO_FAILED;
    assert(FM_RecipeListing_poll(&l) == FM_RECIPE_LISTING && !strcmp(listed_folder, "FUJIMOD\\RECIPES"));
    assert(FM_RecipeListing_poll(&l) == FM_RECIPE_LISTING_FAILED && !FM_RecipeListing_next(&l));
}

#define TEXT(s) s, (int)strlen(s)
static void document(void)
{
    static const char layered[] = "{\"schema_version\":2,\"name\":\"Mixed\",\"color\":1,\"protected\":true,\"source_url\":\"u\","
        "\"overrides\":{\"xprocessor4\":{\"color\":4}}}";
    static const char unknown[] = "{\"name\":\"New\",\"color\":2,\"not_yet\":{\"a\":[1]}}";
    static settings_recipe_t values;
    static struct FM_RecipeSummary summary;
    static char out[FM_RECIPE_FILE_BYTES + 1], large[FM_RECIPE_FILE_BYTES + 2];
    assert(FM_RecipeDocument_read("xprocessor4", TEXT(layered), FM_RECIPE_KNOWN_FIELDS, &values) > 0 && values.color == 4);
    assert(FM_RecipeDocument_read("exr2", TEXT(layered), FM_RECIPE_KNOWN_FIELDS, &values) > 0 && values.color == 1);
    assert(FM_RecipeDocument_check(TEXT(layered), &values) == 1 && FM_RecipeDocument_check(TEXT("{}"), &values) == 0);
    assert(FM_RecipeDocument_inherited("xprocessor4", TEXT(layered)) > 0 && strstr(FM_RecipeDocument_text(), "\"color\":1"));
    assert(FM_RecipeDocument_read("exr2", TEXT(unknown), FM_RECIPE_KNOWN_FIELDS, &values) == -22);
    assert(FM_RecipeDocument_read("exr2", TEXT(unknown), FM_RECIPE_ANY_FIELDS, &values) > 0 && values.color == 2);
    memset(large, ' ', sizeof large);
    assert(FM_RecipeDocument_resolve("exr2", large, FM_RECIPE_FILE_BYTES + 1) == -22);

    assert(!FM_RecipeDocument_summary("exr2", TEXT(layered), &summary));
    assert(!strcmp(summary.name, "Mixed") && !summary.film[0] && !summary.author[0] && summary.protected && summary.original);
    assert(!FM_RecipeDocument_summary("exr2", TEXT(
        "{\"name\":\"R \\\"Q\\\"\",\"author\":7,\"source_url\":\"u\",\"remixed_by\":\"x\"}"), &summary));
    assert(!strcmp(summary.name, "R \"Q\"") && !summary.author[0] && !summary.protected && !summary.original);
    assert(FM_RecipeDocument_summary("exr2", TEXT("{\"name\":3}"), &summary) == -22);
    assert(FM_RecipeDocument_summary("exr2", TEXT("{\"protected\":\"true\"}"), &summary) == -22);
    assert(FM_RecipeDocument_summary("exr2", TEXT("{\"name\":"), &summary) == -22);

    assert(FM_RecipeDocument_setName("exr2", layered, "Other", out, sizeof out) > 0);
    assert(!FM_RecipeDocument_summary("exr2", TEXT(out), &summary) && !strcmp(summary.name, "Other"));
    assert(FM_RecipeDocument_setProtected("exr2", layered, false, out, sizeof out) > 0);
    assert(!FM_RecipeDocument_summary("exr2", TEXT(out), &summary) && !summary.protected);
}

static char read_names[8][FM_RECIPE_FILE_NAME + 2];
static int read_count;
static int add(enum FM_RecipeMark mark, const char *file)
{
    if (!strcmp(file, "STOP.JSN")) return -28;
    sprintf(read_names[read_count++], "%d%s", (int)mark, file);
    return 0;
}
static void places(void)
{
    static settings_recipes_t p;
    char workspace[40];
    assert(!FM_RecipePlaces_decode(TEXT("{\"c1\":\"A.JSN\",\"c7\":\"G.JSN\",\"current\":\"nofile\",\"active\":7}"), &p));
    assert(!strcmp(FM_RecipePlaces_slot(&p, 1), "A.JSN") && !FM_RecipePlaces_slot(&p, 2)[0]);
    assert(FM_RecipePlaces_slot(&p, 7) == p.c7 && !strcmp(p.c7, "G.JSN") && !p.current[0] && p.active == 7);
    assert(!FM_RecipePlaces_slot(&p, 0) && !FM_RecipePlaces_slot(&p, 8));
    assert(FM_RecipePlaces_decode(TEXT("{\"c2\":\"A.TXT\"}"), &p) == -22 && FM_RecipePlaces_decode(TEXT("[]"), &p) == -22);

#define MARKS(s, wanted) (read_count = 0, FM_RecipeMarks_decode(TEXT(s), wanted, workspace, sizeof workspace, add))
    assert(!MARKS("{\"order\":\"C.JSN\",\"hidden\":\" A.JSN  B.JSN\",\"other\":1}", 7) && read_count == 3);
    assert(!strcmp(read_names[0], "1A.JSN") && !strcmp(read_names[1], "1B.JSN") && !strcmp(read_names[2], "2C.JSN"));
    assert(!MARKS("{\"order\":[],\"hidden\":\"A.JSN\"}", 1u << FM_RECIPE_HIDDEN) && read_count == 1);
    assert(MARKS("{\"hidden\":[\"A.JSN\"]}", 7) == -22 && MARKS("{\"hidden\":\"A.TXT\"}", 7) == -22 && MARKS("[]", 7) == -22);
    assert(MARKS("{\"hidden\":\"STOP.JSN\"}", 7) == -28);
    assert(MARKS("{\"hidden\":\"1234567.JSN 2234567.JSN 3234567.JSN 4234567.JSN\"}", 7) == -28);
}

int main(void)
{
    names();
    listing();
    document();
    places();
    puts("recipe files ok");
    return 0;
}
