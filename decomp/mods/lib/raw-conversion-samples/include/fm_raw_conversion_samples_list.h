#ifndef FM_RAW_CONVERSION_SAMPLES_LIST_H
#define FM_RAW_CONVERSION_SAMPLES_LIST_H

/* Runs each time the camera enters the list of playback RAW CONVERSION, on the
 * UI task and before the list is drawn. `opened` is 1 when a conversion starts
 * for a picture, where stock sets its rows from that picture and an added row
 * starts over too; it is 0 on the way back from the preview, with the rows as
 * the user left them. */
typedef void (*FM_RawConversionSamplesListHandler)(int opened);

/* One handler at a time; 0 removes it. */
void FM_RawConversionSamples_setListHandler(FM_RawConversionSamplesListHandler handler);

#endif
