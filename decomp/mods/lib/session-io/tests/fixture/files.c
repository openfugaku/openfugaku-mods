#include "x70mod.h"
#include "fm_cardio.h"
#include "x70_session_files.h"
/* Two complete records and one spare byte exercise capacity rounding. */
X70_SHARED unsigned char x70_file_buf[49];
const unsigned int x70_file_capacity = sizeof x70_file_buf;
X70_SHARED struct FM_CardioJob test_cardio_job;
X70_SHARED struct FM_CardioEntry test_cardio_entries[4];
/* The host client locates this ABI descriptor in the linked artifact. */
X70_SHARED static struct x70_file_api *volatile session_test_api = &x70_file_api;

__attribute__((section(".text.x70mod_runtime")))
int session_test_cardio_list(void)
{
    return FM_Cardio_list(&test_cardio_job, "FUJIMOD\\REPORTS", "R*.TAR", test_cardio_entries, 4);
}

__attribute__((section(".text.x70mod_runtime")))
void session_test_service(void)
{
    (void)session_test_api;
    x70_file_service();
}

__attribute__((section(".text.x70mod_runtime")))
const struct x70_file_api *session_test_file_api(void)
{
    return &x70_file_api;
}
