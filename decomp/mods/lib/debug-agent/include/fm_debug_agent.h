#ifndef FM_DEBUG_AGENT_H
#define FM_DEBUG_AGENT_H
/* The resident debug agent (decomp/mods/wifi-debug/DESIGN.md). A feature that
 * is the loader's payload passes the loader's three calls on; the agent then
 * owns the mod payload, the network and the deployment state. UI task only. */
#include "xh2_payload.h"

int FM_DebugAgent_start(unsigned int ticks, const struct xh2_payload_services *services);
int FM_DebugAgent_event(unsigned int id, unsigned int parameter, unsigned int ticks);
/* The next wait in milliseconds, always positive: the agent never finishes. */
int FM_DebugAgent_idle(unsigned int ticks);
#endif
