#ifndef FOCAL_BANNERS_H
#define FOCAL_BANNERS_H

/* Short-lived components placed over Focal's shooting display. */

/* Banners float above everything else on screen. */
#define FOCAL_BANNER_Z 1000
#define FOCAL_BANNER_PROPS_MAX 64u
/* Capacity shared by column and alert banners; the screen placement has one
 * independent slot because a new screen banner replaces the current one. */
#define FOCAL_BANNER_CAPACITY 8u

enum Focal_BannerPlacement {
    FOCAL_BANNER_COLUMN,
    FOCAL_BANNER_ALERTS,
    FOCAL_BANNER_SCREEN,
};

enum Focal_BannerOutcome {
    FOCAL_BANNER_TIMED_OUT,
    FOCAL_BANNER_DISMISSED,
    FOCAL_BANNER_REPLACED,
    FOCAL_BANNER_ACTION,
};

struct Focal_Banner {
    const char *topic; /* A static string; banners with the same topic update in place. */
    enum Focal_BannerPlacement placement;
    unsigned int duration_ms; /* 0 keeps the banner until dismissed. */
    void (*component)(const void *props);
    const void *props;
    unsigned int props_bytes; /* At most FOCAL_BANNER_PROPS_MAX. */
    void (*outcome)(const char *topic, enum Focal_BannerOutcome outcome, void *context);
    void *context;
    /* Shown over every screen, playback included, not only the shooting display. */
    unsigned char any_screen;
};

/* Any task. Queues the banner for the UI task, which installs it on its next
 * banner pass; props are copied. Returns 0 when queued, or a negative value
 * for invalid input or a full request ring. No caller waits for the UI task,
 * so a caller that preempts it cannot deadlock the display. */
int Focal_bannerRaise(const struct Focal_Banner *banner);
/* Any task. Queues a dismissal for the UI task; unknown topics are ignored.
 * Outcome callbacks run on the UI task. */
void Focal_bannerDismiss(const char *topic);

/* The shooting-display host uses this to mount its root while banners,
 * queued requests or pending outcomes exist. Components call Focal_Banners
 * from that root's Clay pass. */
int Focal_BannersShown(void);
/* UI task: a banner other than `topic` is shown or queued. */
int Focal_bannersShownBesides(const char *topic);
/* Any task: a banner raised with any_screen is shown or queued. */
int Focal_bannersCoverAnyScreen(void);
void Focal_Banners(void);

#endif
