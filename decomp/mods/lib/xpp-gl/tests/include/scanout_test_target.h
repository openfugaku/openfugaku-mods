#define XPP_GL_EVF_PAGE_WIDTH 768u
#define XPP_GL_EVF_PAGE_HEIGHT 800u
#define XPP_GL_SCANOUT_SCANOUT_BACK_BASE 0x10000000u
#define XPP_GL_SCANOUT_SCANOUT_BACK_END (0x10000000u + 768u * 800u * 4u)
extern volatile unsigned char boot_complete;
#define XPP_GL_SCANOUT_SCANOUT_BOOT_COMPLETION ((uintptr_t)&boot_complete)
