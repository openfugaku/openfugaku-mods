#ifndef FM_BATTERY_SAMPLE_H
#define FM_BATTERY_SAMPLE_H

/* Cached by the stock task. Reading these does not start an ADC conversion. */
struct FM_BatterySample {
    unsigned short adc;
    unsigned char level; /* stock battery state, 255 on read failure */
};
struct FM_BatterySample FM_Battery_sample(void);

#endif
