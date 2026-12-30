/* The callbacks a provider hands to stock: four of each, one per bank, that
 * deliver to the shared steps. A source defines FM_CARDIO_DELIVER(bank, step,
 * a, b), how an answer reaches its step, before it uses these. */
#ifndef FM_CARDIO_CALLBACKS_H
#define FM_CARDIO_CALLBACKS_H

#include "fm_cardio_provider.h"

#define FM_CARDIO_STATUS_CALLBACKS(name, step) \
    static void name##_step(int bank, int a, int b) { (void)b; step(bank, a); } \
    static void name##_0(int a) { FM_CARDIO_DELIVER(0, name##_step, a, 0); } \
    static void name##_1(int a) { FM_CARDIO_DELIVER(1, name##_step, a, 0); } \
    static void name##_2(int a) { FM_CARDIO_DELIVER(2, name##_step, a, 0); } \
    static void name##_3(int a) { FM_CARDIO_DELIVER(3, name##_step, a, 0); } \
    const FM_CardioStatusCallback name[FM_CARDIO_BANKS] = { name##_0, name##_1, name##_2, name##_3 }

#define FM_CARDIO_VALUE_CALLBACKS(name, step) \
    static void name##_0(int a, int b) { FM_CARDIO_DELIVER(0, step, a, b); } \
    static void name##_1(int a, int b) { FM_CARDIO_DELIVER(1, step, a, b); } \
    static void name##_2(int a, int b) { FM_CARDIO_DELIVER(2, step, a, b); } \
    static void name##_3(int a, int b) { FM_CARDIO_DELIVER(3, step, a, b); } \
    const FM_CardioValueCallback name[FM_CARDIO_BANKS] = { name##_0, name##_1, name##_2, name##_3 }

/* A provider that counts bytes passes steps of its own that go on to the shared ones. */
#define FM_CARDIO_FILE_CALLBACKS(read_whole, read_range, wrote) \
    FM_CARDIO_VALUE_CALLBACKS(FM_cardioOpenedRead, FM_CardioStep_openedRead); \
    FM_CARDIO_VALUE_CALLBACKS(FM_cardioReadWhole, read_whole); \
    FM_CARDIO_VALUE_CALLBACKS(FM_cardioReadRange, read_range); \
    FM_CARDIO_VALUE_CALLBACKS(FM_cardioOpenedWrite, FM_CardioStep_openedWrite); \
    FM_CARDIO_VALUE_CALLBACKS(FM_cardioWrote, wrote); \
    FM_CARDIO_STATUS_CALLBACKS(FM_cardioSoughtRead, FM_CardioStep_soughtRead); \
    FM_CARDIO_STATUS_CALLBACKS(FM_cardioClosedRead, FM_CardioStep_closedRead); \
    FM_CARDIO_STATUS_CALLBACKS(FM_cardioProbedWrite, FM_CardioStep_probedWrite); \
    FM_CARDIO_STATUS_CALLBACKS(FM_cardioReopensWrite, FM_CardioStep_reopensWrite); \
    FM_CARDIO_STATUS_CALLBACKS(FM_cardioSoughtWrite, FM_CardioStep_soughtWrite); \
    FM_CARDIO_STATUS_CALLBACKS(FM_cardioClosedWrite, FM_CardioStep_closedWrite);

#endif
