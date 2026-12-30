/* The media task's words are host words the check sets. */
extern unsigned int host_tokens[16], host_media_busy, host_media_last;
#define XPP_CARDIO_STOCK_TOKENS ((unsigned long)host_tokens)
#define XPP_CARDIO_MEDIA_BUSY ((unsigned long)&host_media_busy)
#define XPP_CARDIO_MEDIA_LAST ((unsigned long)&host_media_last)
#define XPP_CARDIO_MEDIA_QUIET_MS 2000
