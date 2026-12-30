#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
/* FM_Recipes_importDocument (xpp/catalog.c, included so the check can
 * set the catalog's card state) against rx_import_settings, its save
 * path before the document path, and every preloaded recipe document. */
#include "../xpp/catalog.c"

static int failures;
#define EXPECT(c) do { if(!(c)){ fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); ++failures; } } while(0)

static void reset_queue(void) {
    if (save_import) { free(save_import); save_import = 0; }
    rx_save_pending = 0;
    rx_save_result = 0;
}

int main(void) {
    static const char doc[] =
        "{\"schema_version\":2,\"name\":\"Soft Color\",\"film_simulation\":\"Astia\","
        "\"highlight\":-1,\"color\":-2,\"shooting\":{\"iso\":\"auto_1\"}}";
    struct rx_recipe parsed, before;
    int result = -99, rc;
    rx_state = RX_READY;
    files_writable = 1;
    rx_count = 1;
    memset(&rx_recipes[0], 0, sizeof rx_recipes[0]);
    strcpy(rx_recipes[0].name, "Soft Color");

    /* Old path: parse, then rx_import_settings with the document's mask. */
    rc = rx_parse(&parsed, doc, (int)sizeof doc - 1);
    EXPECT(rc == 0);
    {
        unsigned int mask = named;
        EXPECT(rx_import_settings(&v, "Soft Color 2", mask) == 0);
    }
    before = save_values;
    reset_queue();

    /* New path: the document itself, name clash gives " 2". */
    rc = FM_Recipes_importDocument(doc, (int)sizeof doc - 1);
    EXPECT(rc == 0);
    EXPECT(rx_save_pending == 1);
    EXPECT(strcmp(save_values.name, "Soft Color 2") == 0);
    EXPECT(save_values.present == before.present);
    EXPECT(memcmp(save_values.value, before.value, sizeof before.value) == 0);
    EXPECT(save_values.iso == before.iso);
    EXPECT(save_values.ev_present == before.ev_present && save_values.ev_thirds == before.ev_thirds);
    EXPECT(FM_Recipes_importPoll(&result) == 1);
    rx_save_pending = 0; rx_save_result = 1;
    EXPECT(FM_Recipes_importPoll(&result) == 0 && result == 0);
    reset_queue();

    /* No clash: the document's own name. */
    rx_count = 0;
    EXPECT(FM_Recipes_importDocument(doc, (int)sizeof doc - 1) == 0);
    EXPECT(strcmp(save_values.name, "Soft Color") == 0);
    reset_queue();

    /* Refusals. */
    EXPECT(FM_Recipes_importDocument(NULL, 3) == -22);
    EXPECT(FM_Recipes_importDocument(doc, 0) == -22);
    EXPECT(FM_Recipes_importDocument("{\"name\":1}", 11) == -22);
    EXPECT(FM_Recipes_importDocument("{\"film_simulation\":\"Astia\"}", 29) == -22);

    /* A version 1 file as the catalog and a save read it: SEPIAXT's NR -2 and AUTO 1
     * used to load as 0 and 200, and nothing refused it. */
    {
        static char old[RX_TEXT];
        FILE *f = fopen("decomp/mods/recipes/tests/upgrade/version1/SEPIAXT.JSN", "rb");
        int n = f ? (int)fread(old, 1, sizeof old, f) : 0;
        if (f) fclose(f);
        EXPECT(n > 0);
        rc = recipe_text(old, n);
        EXPECT(rc > 0 && rc == (int)strlen(text));
        EXPECT(rx_parse(&parsed, text, rc) == 0);
        EXPECT(v.noise_reduction == -2);
        EXPECT(v.shooting.iso == SETTINGS_RECIPE_SHOOTING_ISO_AUTO_1);
        EXPECT(v.shooting.auto_iso.preset_1.maximum == 6400);
        EXPECT(recipe_text(doc, (int)sizeof doc - 1) == (int)sizeof doc - 1 && !strcmp(text, doc));
        EXPECT(recipe_text(old, 0) == -22 && recipe_text(old, RX_TEXT) == -22);
    }

    /* Every preloaded recipe document imports, under its own name. */
    {
        DIR *dir = opendir("decomp/mods/recipes/optional/preloaded/FUJIMOD/RECIPES");
        struct dirent *ent;
        unsigned int files = 0;
        EXPECT(dir != NULL);
        while (dir && (ent = readdir(dir)) != NULL) {
            char path[512];
            char text[RX_TEXT];
            FILE *f;
            size_t len;
            if (!strstr(ent->d_name, ".JSN")) continue;
            snprintf(path, sizeof path, "decomp/mods/recipes/optional/preloaded/FUJIMOD/RECIPES/%s", ent->d_name);
            f = fopen(path, "rb");
            EXPECT(f != NULL);
            if (!f) continue;
            len = fread(text, 1, sizeof text - 1, f);
            fclose(f);
            text[len] = 0;
            rx_count = 0;
            rc = FM_Recipes_importDocument(text, (int)len);
            if (rc != 0) fprintf(stderr, "preloaded %s rc=%d\n", ent->d_name, rc);
            EXPECT(rc == 0);
            EXPECT(strcmp(save_values.name, v.name) == 0);
            reset_queue();
            ++files;
        }
        if (dir) closedir(dir);
        EXPECT(files >= 50);
    }

    if (failures) { fprintf(stderr, "%d import checks failed\n", failures); return 1; }
    printf("import document passed\n");
    return 0;
}
