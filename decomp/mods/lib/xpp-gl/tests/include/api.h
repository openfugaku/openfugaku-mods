#ifndef XPP_GL_TEST_API_H
#define XPP_GL_TEST_API_H

int dispatch_get_milliseconds(int *milliseconds);
int dispatch_delay_request(int request);
void gles_finish(void);
void gles_bind_texture(unsigned int target, unsigned int name);
void gles_tex_image2d(unsigned int target, int level, unsigned int internal,
    int width, int height, int border, unsigned int format, unsigned int type, const void *pixels);
void gles_framebuffer_texture2d(unsigned int target, unsigned int attachment,
    unsigned int textarget, unsigned int texture, int level);
unsigned int gles_check_framebuffer_status(unsigned int target);
unsigned int gles_get_current_error(void);

#endif
