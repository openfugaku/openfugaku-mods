#ifndef FM_LUT_CONVERT_H
#define FM_LUT_CONVERT_H

struct lut_entry;

enum FM_LutConversionState {
    FM_LUT_CONVERSION_IDLE,
    FM_LUT_CONVERSION_RUNNING,
    FM_LUT_CONVERSION_DONE,
    FM_LUT_CONVERSION_FAILED,
    FM_LUT_CONVERSION_CANCELLED,
};

struct FM_LutConvertStatus {
    enum FM_LutConversionState state;
    unsigned int percent;
    const char *error;
};

/* UI task. The converter owns a copy of the validated entry identity. */
int FM_LutConvert_start(const struct lut_entry *entry);
void FM_LutConvert_cancel(void);
struct FM_LutConvertStatus FM_LutConvert_status(void);
int FM_LutConvert_active(void);

#endif
