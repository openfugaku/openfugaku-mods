/* DRIVE root entry (menu_tree_roots[0x80]) and its AE BKT child key, for the
 * AE BKT DRIVE place (anchors.c). X70 1.10 and X-E2 4.11 keep the same
 * nine-category DRIVE tree there (lib/drive-modes/exr2): on X-E2 4.11
 * menu_tree_roots[0x80] is 0x00aa1550, whose key-7 row has the AE BKT step
 * child. */
const unsigned short FM_StockMenuExr2_driveAeBkt[2] = {0x80, 7};
