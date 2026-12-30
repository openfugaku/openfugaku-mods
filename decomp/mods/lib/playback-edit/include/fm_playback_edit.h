#ifndef FM_PLAYBACK_EDIT_H
#define FM_PLAYBACK_EDIT_H

/* A picture in playback memory: packed YCbCr 4:2:2, two bytes per pixel,
 * `stride` pixels from one row to the next. `pixels` is where a processor reads
 * and writes it: uncached where the processors' caches do not agree (EXR II),
 * cached where they do (X-Processor Pro). FM_Caches_claim suits both. */
struct FM_PlaybackEditPicture {
    unsigned char *pixels;
    unsigned int width, height, stride;
};

/* Memory stock playback does not use, for as long as the edit lasts. An
 * address like `pixels`; its contents are undefined, and recording overwrites it. */
struct FM_PlaybackEditMemory {
    unsigned char *start;
    unsigned int bytes;
};

/* Called on the playback task when stock RESIZE has decoded the photo at full
 * size and is about to reduce it. It must return at once: 1 takes the edit, and
 * stock waits until FM_PlaybackEdit_finish; 0 leaves RESIZE as stock does it. */
typedef int (*FM_PlaybackEditResize)(const struct FM_PlaybackEditPicture *decoded,
                                     const struct FM_PlaybackEditMemory *memory);

/* Install the handler; 0 restores stock RESIZE. Returns the one before it, which the new one may call. */
FM_PlaybackEditResize FM_PlaybackEditOnResize(FM_PlaybackEditResize handler);

/* A photo on the SD card: its folder from the root with \\ between names, and its 8.3 name. */
struct FM_PlaybackEditFile {
    char folder[40], name[16];
};

/* From the handler only: the photo RESIZE runs on. 0 when its path does not fit. */
int FM_PlaybackEdit_photo(struct FM_PlaybackEditFile *file);

/* From the task that does the edit, which waits: decode a whole JPEG file in memory, aligned to 32 bytes, into `picture`.
 * Its width and height must be multiples of 16 and 8, its stride the width. 0 when the file is damaged or of another
 * size. Neither buffer may have dirty cache lines. */
int FM_PlaybackEdit_decode(const void *jpeg, unsigned int bytes, const struct FM_PlaybackEditPicture *picture);

/* How an edit ends. SAVE: the decoded picture as it now is in memory, at full
 * size, FINE, under the next file number. STOCK: RESIZE saves its reduced copy
 * as stock does. DISCARD: RESIZE ends as on stock's own error, with no new file. */
enum FM_PlaybackEditEnd { FM_PLAYBACK_EDIT_STOCK, FM_PLAYBACK_EDIT_SAVE, FM_PLAYBACK_EDIT_DISCARD };

/* UI task: press stock's PLAY button, which shows the newest photo, or leaves playback. `shown`, when given, is called on
 * the UI task once playback has shown the photo and taken its last request; RESIZE asked for before then leaves playback taking
 * no keys. 0 when stock refused the press. */
int FM_PlaybackEdit_play(void (*shown)(void));

/* The UI event code of that button's press. */
unsigned int FM_PlaybackEdit_playKey(void);

/* UI task: stop waiting for stock's answer to the last PLAY, or to RESIZE, which it sometimes never gives;
 * `shown` or `ended` is not called. */
void FM_PlaybackEdit_forgetShown(void);

/* Whether stock shows a message of its own after DISCARD. */
int FM_PlaybackEdit_discardSays(void);

/* UI task, in playback, after an edit saved a new photo: show it. */
int FM_PlaybackEdit_showSaved(void);

/* UI task, in playback, on any playback page: display the shown photo as the plain page does, then start RESIZE on it
 * as its OK does, without its screens. The handler is called once the photo is decoded; `ended` on the UI task once
 * stock has answered the request, saved or not, when playback takes keys again, or has refused it. 0 while a request
 * still waits. */
int FM_PlaybackEdit_resizeShown(void (*ended)(void));

/* Every UI event while one of the calls above waits for stock, as lib/menu's input observer sees it: the callback to
 * call on the UI task after this event, or 0. */
void (*FM_PlaybackEdit_answered(unsigned int code, unsigned int argument))(void);

/* End the edit the handler took, once, from any task on its core. */
void FM_PlaybackEdit_finish(enum FM_PlaybackEditEnd end);

#endif
