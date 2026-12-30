#include "names.h"

/* FILM SIMULATION. Keys 7 and 20 are the menu's rows for the two groups;
 * a commit of one takes the filter stock remembers for the group. */
const struct FM_StockSettingsXp5Name FM_StockSettingsXp5_filmNames[] = {
    {0, 0, "PROVIA/STANDARD", "provia"},
    {1, 1, "ASTIA/SOFT", "astia"},
    {3, 3, "Velvia/VIVID", "velvia"},
    {5, 5, "SEPIA", "sepia"},
    {7, 7, "MONOCHROME", "monochrome"},
    {8, 7, "MONOCHROME", "monochrome"},
    {9, 7, "MONOCHROME+R", "monochrome-red"},
    {10, 7, "MONOCHROME+Ye", "monochrome-yellow"},
    {11, 7, "MONOCHROME+G", "monochrome-green"},
    {12, 12, "PRO Neg. Std", "pro-neg-std"},
    {13, 13, "PRO Neg. Hi", "pro-neg-hi"},
    {14, 14, "CLASSIC CHROME", "classic-chrome"},
    {15, 15, "CLASSIC Neg.", "classic-neg"},
    {16, 16, "NOSTALGIC Neg.", "nostalgic-neg"},
    {17, 17, "REALA ACE", "reala-ace"},
    {18, 18, "ETERNA/CINEMA", "eterna"},
    {19, 19, "ETERNA BLEACH BYPASS", "eterna-bleach-bypass"},
    {20, 20, "ACROS", "acros"},
    {21, 20, "ACROS", "acros"},
    {22, 20, "ACROS+R", "acros-red"},
    {23, 20, "ACROS+Ye", "acros-yellow"},
    {24, 20, "ACROS+G", "acros-green"},
};
const unsigned int FM_StockSettingsXp5_filmNameCount =
    sizeof FM_StockSettingsXp5_filmNames / sizeof FM_StockSettingsXp5_filmNames[0];

const struct FM_StockSettingsXp5Name FM_StockSettingsXp5_whiteBalanceNames[] = {
    {0, 0, "AUTO", "auto"},
    {1, 1, "AUTO WHITE PRIORITY", "auto-white-priority"},
    {2, 2, "AUTO AMBIENCE PRIORITY", "auto-ambience-priority"},
    {3, 3, "CUSTOM 1", "custom-1"},
    {4, 4, "CUSTOM 2", "custom-2"},
    {5, 5, "CUSTOM 3", "custom-3"},
    {6, 6, "COLOR TEMPERATURE", "color-temperature"},
    {7, 7, "DAYLIGHT", "daylight"},
    {8, 8, "SHADE", "shade"},
    {9, 9, "FLUORESCENT LIGHT-1", "fluorescent-1"},
    {10, 10, "FLUORESCENT LIGHT-2", "fluorescent-2"},
    {11, 11, "FLUORESCENT LIGHT-3", "fluorescent-3"},
    {12, 12, "INCANDESCENT", "incandescent"},
    {13, 13, "UNDERWATER", "underwater"},
};
const unsigned int FM_StockSettingsXp5_whiteBalanceNameCount =
    sizeof FM_StockSettingsXp5_whiteBalanceNames / sizeof FM_StockSettingsXp5_whiteBalanceNames[0];

const struct FM_StockSettingsXp5Name FM_StockSettingsXp5_dynamicRangeNames[] = {
    {0, 0, "AUTO", "auto"},
    {1, 1, "DR100", "dr100"},
    {2, 2, "DR200", "dr200"},
    {3, 3, "DR400", "dr400"},
};
const unsigned int FM_StockSettingsXp5_dynamicRangeNameCount =
    sizeof FM_StockSettingsXp5_dynamicRangeNames / sizeof FM_StockSettingsXp5_dynamicRangeNames[0];
