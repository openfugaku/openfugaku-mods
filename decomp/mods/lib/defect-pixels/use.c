/* From the text to the camera's defect unit. */
#include "fm_defect_text.h"

int FM_DefectText_use(char *text, int length, struct FM_DefectReport *report)
{
    unsigned int *keys = (unsigned int *)(void *)text;
    int status = FM_DefectText_parse(text, length, FM_Development_defectArea(), keys, report);
    if (status != FM_DEFECT_TEXT_OK)
        return status;
    report->unique = FM_DefectText_sortUnique(keys, report->entries);
    report->duplicates = report->entries - report->unique;
    return report->status = FM_Development_setDefects(keys, report->unique, &report->counts);
}

void FM_DefectText_repair(bool on) { FM_Development_useDefects(on); }

bool FM_DefectText_withdraw(void) { return FM_Development_withdrawDefects(); }
