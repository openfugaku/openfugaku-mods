/* The saved roll: every key either camera family has written, read and written back. */
#undef NDEBUG
#include <assert.h>
#include <string.h>
#include "disposable.h"
#include "x70_json.h"

int x70_settings_start(struct x70_settings_file *file, int period) { (void)file; (void)period; return 0; }
static int loaded;
void disposable_loaded(void) { ++loaded; }

static int load(const char *text) { return disposable_settings.decode(text, (int)strlen(text)); }
static const char *save(void)
{
    static char out[2048];
    struct x70_json_writer writer = X70_JSON_WRITER(out, sizeof out - 1);
    assert(disposable_settings.encode(&writer) == 0);
    out[writer.length] = 0;
    return out;
}

static void saved_roll(void)
{
    assert(load("{}") == 1);
    assert(loaded == 1);                                            /* successful decode notifies the live roll */
    assert(disposable.size == 0 && disposable.slot == 0 && disposable.left == 0 && disposable.test_size == 0);
    assert(disposable.options[ROLL_SCREEN] == 1);                   /* FILM SCREEN ON when absent */
    assert(!strcmp(save(), "{\"roll\":0,\"left\":0,\"screen\":1}"));
    assert(load("{\"roll\":24,\"recipe\":4,\"left\":13}") == 1);
    assert(disposable.size == 24 && disposable.slot == 4 && disposable.left == 13);
    assert(!strcmp(save(), "{\"roll\":24,\"recipe\":4,\"left\":13,\"screen\":1}"));
    assert(load("{\"roll\":36,\"left\":2,\"test_roll\":2}") == 1);       /* test_roll is read, never written */
    assert(disposable.test_size == 2 && !strcmp(save(), "{\"roll\":36,\"left\":2,\"screen\":1}"));
    /* The roll's look file, the pre-roll look and the options. */
    assert(load("{\"roll\":72,\"left\":40,\"look\":\"REC00003.JSN\",\"was\":\"A.JSN\",\"was_slot\":2,"
                "\"stamp\":2,\"grain\":3,\"border\":5,\"focus\":1,\"zone\":2,\"screen\":1}") == 1);
    assert(disposable.size == 72 && disposable.left == 40 && !strcmp(disposable.look, "REC00003.JSN"));
    assert(!strcmp(disposable.was, "A.JSN") && disposable.was_slot == 2);
    assert(disposable.options[ROLL_STAMP] == 2 && disposable.options[ROLL_GRAIN] == 3 &&
           disposable.options[ROLL_LEAKS] == 0 && disposable.options[ROLL_BORDER] == 5 &&
           disposable.options[ROLL_FOCUS] == 1 && disposable.options[ROLL_ZONE] == 2 && disposable.options[ROLL_SCREEN] == 1);
    assert(!strcmp(save(), "{\"roll\":72,\"left\":40,\"look\":\"REC00003.JSN\",\"was\":\"A.JSN\",\"was_slot\":2,"
                           "\"stamp\":2,\"grain\":3,\"border\":5,\"focus\":1,\"zone\":2,\"screen\":1}"));
    /* An option out of range reads as FOLLOW; unknown keys are ignored. */
    assert(load("{\"roll\":24,\"left\":3,\"stamp\":7,\"future\":1}") == 1);
    assert(disposable.options[ROLL_STAMP] == 0 && disposable.look[0] == 0 && disposable.left == 3);
    assert(load("{\"roll\":24,\"look\":\"A/B\"}") < 0);                 /* not a file name */
    assert(load("{\"roll\":36,\"left\":4,\"diptych\":1}") == 1 && disposable.diptych == 1);   /* DIPTYCH */
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"diptych\":1,\"screen\":1}"));
    assert(load("{\"roll\":36,\"diptych\":2}") < 0);
    assert(load("{\"roll\":36,\"left\":2}") == 1 && disposable.diptych == 0);
    /* An explicit FILM SCREEN OFF is kept and written. */
    assert(load("{\"roll\":36,\"left\":4,\"screen\":0}") == 1 && disposable.options[ROLL_SCREEN] == 0);
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"screen\":0}"));
    /* A paused roll stays paused; a roll without "paused" runs (FILM MODE). */
    assert(load("{\"roll\":24,\"left\":5,\"paused\":1}") == 1 && disposable.paused == 1);
    assert(!roll_running(&disposable) && roll_active(&disposable) && roll_override(&disposable, ROLL_STAMP) == 0);
    assert(!strcmp(save(), "{\"roll\":24,\"left\":5,\"paused\":1,\"screen\":1}"));
    assert(load("{\"roll\":24,\"left\":0,\"paused\":1}") == 1 && disposable.paused == 0);   /* no roll to pause */
    assert(load("{\"roll\":24,\"left\":5,\"paused\":2}") < 0);
    assert(load("{\"roll\":36,\"left\":2}") == 1 && disposable.paused == 0);
    /* UI STYLE: PEEK is written, CANISTER (the default) is omitted; a roll change keeps it unset. */
    assert(load("{\"roll\":36,\"left\":4,\"style\":1}") == 1 && disposable.options[ROLL_STYLE] == 1);
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"screen\":1,\"style\":1}"));
    assert(load("{\"roll\":36,\"left\":4,\"style\":2}") == 1 && disposable.options[ROLL_STYLE] == 0);
    assert(load("{\"roll\":36,\"left\":2}") == 1 && disposable.options[ROLL_STYLE] == 0);
    /* WIND: the option and the unwound film are saved; unwound needs a roll and WIND. */
    assert(load("{\"roll\":36,\"left\":4,\"wind\":1,\"unwound\":1}") == 1);
    assert(disposable.options[ROLL_WIND] == 1 && disposable.unwound == 1);
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"unwound\":1,\"screen\":1,\"wind\":1}"));
    assert(load("{\"roll\":36,\"left\":4,\"wind\":1}") == 1 && disposable.unwound == 0);
    assert(load("{\"roll\":36,\"left\":4,\"unwound\":1}") == 1 && disposable.unwound == 0);   /* WIND OFF */
    assert(load("{\"roll\":36,\"left\":0,\"wind\":1,\"unwound\":1}") == 1 && disposable.unwound == 0);
    assert(load("{\"roll\":36,\"left\":4,\"wind\":1,\"unwound\":2}") < 0);
    assert(load("{\"roll\":36,\"left\":4,\"wind\":5}") == 1 && disposable.options[ROLL_WIND] == 0);
    assert(load("{\"roll\":24,\"left\":5,\"wind\":1,\"unwound\":1,\"paused\":1}") == 1 && disposable.unwound == 1);
    assert(!strcmp(save(), "{\"roll\":24,\"left\":5,\"paused\":1,\"unwound\":1,\"screen\":1,\"wind\":1}"));
    assert(load("{\"roll\":36,\"left\":4,\"color\":1}") == 1 && disposable.options[ROLL_COLOR] == 1);
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"screen\":1,\"color\":1}"));
    assert(load("{\"roll\":36,\"left\":4,\"color\":2}") == 1 && disposable.options[ROLL_COLOR] == 0);
    /* LIVE VIEW: OFF (0) is the default and not written; VIEWFINDER 1, FULL 2; out of range is OFF. */
    assert(load("{\"roll\":36,\"left\":4}") == 1 && disposable.options[ROLL_LIVE] == 0);
    assert(load("{\"roll\":36,\"left\":4,\"live\":1}") == 1 && disposable.options[ROLL_LIVE] == 1);
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"screen\":1,\"live\":1}"));
    assert(load("{\"roll\":36,\"left\":4,\"live\":2}") == 1 && disposable.options[ROLL_LIVE] == 2);
    assert(!strcmp(save(), "{\"roll\":36,\"left\":4,\"screen\":1,\"live\":2}"));
    assert(load("{\"roll\":36,\"left\":4,\"live\":3}") == 1 && disposable.options[ROLL_LIVE] == 0);
    assert(load("{\"roll\":36,\"left\":2}") == 1 && disposable.unwound == 0 && disposable.options[ROLL_WIND] == 0);
    /* Rejected documents leave the live roll alone. */
    assert(load("{\"roll\":30}") < 0);
    assert(load("{\"roll\":24,\"left\":73}") < 0);
    assert(load("{\"roll\":24,\"recipe\":8}") < 0);
    assert(load("[]") < 0);
    assert(disposable.size == 36 && disposable.left == 2);
    /* A roll cannot be in progress with ROLL OFF. */
    assert(load("{\"left\":9}") == 1 && disposable.left == 0);
    /* Another card: its own roll replaces this one. */
    assert(load("{\"roll\":27,\"left\":5}") == 1);
    assert(load("{}") == 1 && disposable.left == 0);
    /* The pre-roll settings and a pending restore live in the roll's section. */
    assert(load("{\"roll\":24,\"left\":0,\"restore\":1,\"ended_look\":\"A.JSN\",\"ended_slot\":3,"
                "\"pre_roll\":\"{\\\"v\\\":1,\\\"name\\\":\\\"PRE ROLL\\\"}\"}") == 1);
    assert(!strcmp(save(), "{\"roll\":24,\"left\":0,\"restore\":1,\"ended_look\":\"A.JSN\",\"ended_slot\":3,"
                           "\"screen\":1,\"pre_roll\":\"{\\\"v\\\":1,\\\"name\\\":\\\"PRE ROLL\\\"}\"}"));
    /* A running roll gives nothing back yet: no restore is armed. */
    assert(load("{\"roll\":24,\"left\":5,\"restore\":1,\"pre_roll\":\"{}\"}") == 1 && !strcmp(save(), "{\"roll\":24,\"left\":5,\"screen\":1,\"pre_roll\":\"{}\"}"));
    assert(load("{\"roll\":24,\"left\":5,\"paused\":1,\"restore\":1}") == 1 && strstr(save(), "\"restore\":1"));
    assert(load("{\"roll\":24,\"restore\":2}") < 0 && load("{\"roll\":24,\"ended_slot\":8}") < 0);
    /* Another card (or none): nothing of this card's pre-roll state stays. */
    assert(load("{}") == 1);
    assert(!strcmp(save(), "{\"roll\":0,\"left\":0,\"screen\":1}"));
}

int main(void)
{
    assert(disposable.options[ROLL_SCREEN] == 1);       /* before an SD card is read */
    saved_roll();
    return 0;
}
