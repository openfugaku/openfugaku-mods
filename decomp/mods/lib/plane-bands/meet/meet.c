/* X30: in the copy scheme the cores meet (plane-bands' include/x70_plane_bands.h);
 * overrides plane_bands.c's weak default. */
int x70_plane_bands_meet_enabled(void);

int x70_plane_bands_meet_enabled(void)
{
    return 1;
}
