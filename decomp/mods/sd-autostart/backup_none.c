/* The step before an install on a body internal-data-backup has no adapter for: there is no backup to make, and the
 * install goes on as it did before there was one (README.md, "Backup before an install"). */
#include "sd_autostart.h"

void SdAutostart_backupBegin(void) {}
int SdAutostart_backupStep(void) { return 0; }
const char *SdAutostart_backupProgress(void) { return ""; }
