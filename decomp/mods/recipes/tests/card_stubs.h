#ifndef RECIPES_TESTS_CARD_STUBS_H
#define RECIPES_TESTS_CARD_STUBS_H

struct fake_card {
    int ready, refuse, files, reads, writes;
    unsigned int epoch;
    struct { char name[13]; const char *text; } file[20];
    char written[13], text[4200];
};
extern struct fake_card fake_card;
void fake_card_finish(int ok);
void fake_card_sleep(void);             /* the camera sleeps: the request in flight is cut off */

#endif
