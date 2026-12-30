#ifndef TEST_DISPLAY_INPUT_STATE_H
#define TEST_DISPLAY_INPUT_STATE_H
struct TestSavedBank { unsigned int contexts[2][105]; };
extern volatile struct TestSavedBank display_saved_bank;
#endif
