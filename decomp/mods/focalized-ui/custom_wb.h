#ifndef FOCALIZED_CUSTOM_WB_H
#define FOCALIZED_CUSTOM_WB_H

enum Focalized_CustomWbView {
    FOCALIZED_CWB_NONE,
    FOCALIZED_CWB_WAIT,
    FOCALIZED_CWB_MEASURE,
    FOCALIZED_CWB_RESULT,
    FOCALIZED_CWB_OVER,
    FOCALIZED_CWB_UNDER,
};

static inline int Focalized_customWbExposureWarning(enum Focalized_CustomWbView view)
{
    return view == FOCALIZED_CWB_OVER || view == FOCALIZED_CWB_UNDER;
}

/* The EXR2 bodies have a direct measurement controller behind the picker. */
int Focalized_customWbBegin(unsigned int key) __attribute__((weak));
void Focalized_customWbTick(void) __attribute__((weak));
enum Focalized_CustomWbView Focalized_customWbView(void) __attribute__((weak));
void Focalized_customWbAnswer(int accept) __attribute__((weak));

static inline int Focalized_customWbActive(void)
{
    return Focalized_customWbView && Focalized_customWbView() != FOCALIZED_CWB_NONE;
}

#endif
