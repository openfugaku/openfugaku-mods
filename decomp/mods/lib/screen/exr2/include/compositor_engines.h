/* EXR II display output engines: 0 HDMI, 1 LCD. */
#ifndef COMPOSITOR_ENGINES_H
#define COMPOSITOR_ENGINES_H

#define COMPOSITOR_ENGINE_HDMI 0xfff6b000u
#define COMPOSITOR_ENGINE_LCD 0xfff6e000u
#define COMPOSITOR_ENGINE_REGISTERS(engine) \
    ((volatile unsigned int *)((engine) ? COMPOSITOR_ENGINE_LCD : COMPOSITOR_ENGINE_HDMI))

#endif
