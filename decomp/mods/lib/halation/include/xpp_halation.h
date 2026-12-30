/* lib/halation's X-Processor Pro additions (xpp/halation_regs.c). */
#ifndef XPP_HALATION_XPP_H
#define XPP_HALATION_XPP_H
#define X70_HALO_MASK_STEPS 18u
struct x70_halo_raster; struct x70_halo_tables; struct x70_halo_workspace;
int x70_halo_mask_step(const struct x70_halo_raster *, const struct x70_halo_tables *,
    const struct x70_halo_workspace *, unsigned int step);
#endif
