#ifndef FM_LUT_CONVERT_NOTIFY_H
#define FM_LUT_CONVERT_NOTIFY_H

#include "fm_lut_convert.h"
#include "fm_lut_convert_model.h"
#include "fm_tasks.h"
#include "fm_tasks_lifetime.h"
#include "x70_lifetime.h"

struct FM_CardioJob;
struct FM_LutConvertProbe {
    enum FM_LutConversionState state;
    unsigned int percent, heap_bytes, steps;
    int io_status;
    enum FM_LutConvertResult model_result;
};

extern volatile struct FM_LutConvertProbe FM_LutConvertProbe;
struct FM_LutConvertWorkerOps {
    enum FM_LutConversionState (*run)(void);
    struct x70_timer *timer;
};
#define FM_TASK_STACK 8192 /* the converter task's stack (convert.c) */
void FM_LutConvert_workerEntry(void *argument);

extern FM_TaskId FM_lutConvertWorker;
extern struct x70_lifetime_drain FM_lutConvertDrain;
extern unsigned int FM_lutConvertCanceled;

int FM_LutConvert_recordMode(void);
int FM_LutConvert_cancelled(void);
int FM_LutConvert_canWrite(struct FM_CardioJob *);
void FM_LutConvert_wake(void);

#endif
