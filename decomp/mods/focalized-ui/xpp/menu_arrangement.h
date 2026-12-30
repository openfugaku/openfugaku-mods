#ifndef XPP_FOCAL_MENU_ARRANGEMENT_H
#define XPP_FOCAL_MENU_ARRANGEMENT_H


struct FM_XppFocalShootingRow {
    unsigned char tab, row, section;
    unsigned char rail;     /* the rail tab shown beside the row (FM_XppFocal_arrangeShooting) */
};

int FM_XppFocal_groupedShootingRequested(void);
void FM_XppFocal_menuApplyGrouping(void);
unsigned int FM_XppFocal_arrangeShooting(void);
void FM_XppFocal_releaseShooting(void);
const struct FM_XppFocalShootingRow *FM_XppFocal_shootingRow(unsigned int index);
const char *FM_XppFocal_shootingHeading(unsigned int index);

#endif
