#ifndef X70_RECORD_RENDERING_H
#define X70_RECORD_RENDERING_H

/* The capture owner calls begin before acquisition and end only after all
 * native profile consumers have returned. Never change ownership concurrently
 * with native profile construction. Zero is not a valid sequence identity.
 * The first developed source selects the rendering result, including Auto WB;
 * later sources use that result without replacing their exposure records. */
int x70_record_rendering_begin(unsigned int generation);
int x70_record_rendering_end(unsigned int generation);
/* 0 awaiting the first native profile, 1 retained, negative for stale identity. */
int x70_record_rendering_ready(unsigned int generation);

#endif
