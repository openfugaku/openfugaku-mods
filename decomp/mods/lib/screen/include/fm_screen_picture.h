#ifndef FM_SCREEN_PICTURE_H
#define FM_SCREEN_PICTURE_H
struct FM_ScreenPicture {
    const volatile unsigned char *pixels;
    unsigned int width, height, padding;
    unsigned int size, source;
};
int FM_Screen_picture(struct FM_ScreenPicture *picture);
unsigned int FM_Screen_activeEngine(void);
typedef void (*FM_ScreenPictureCommit)(unsigned int engine, unsigned int processing);
/* One boot-time observer; null=-22, another owner=-28, duplicates succeed. */
int FM_Screen_observePicture(FM_ScreenPictureCommit observer);
/* Output owner publishes its active engine and real stock-processing commits.
 * Use processing=0 for engine changes, owned overlays and withheld output.
 * IRQ context: the observer must not allocate, wait or render. */
void FM_Screen_publishOutput(unsigned int active_engine, unsigned int engine,
                             unsigned int processing);
/* One display consumer's IRQ/task notification state. The platform owns
 * storage for the display lifetime and supplies the required shared alias. */
struct FM_ScreenPictureWatch {
    volatile unsigned int watching, changed;
};
struct FM_ScreenPictureWatch *FM_Screen_pictureWatch(void);
#endif
