/* made from MM-fix.BIN: our words of program slot 12 (word number, value), the checksums of the finished programs, of the stock program they start from and of the untouched slot */
#define MM_KINDS 1u
#define MM_BASE_SUM 0x4CAA0628u
#define MM_SLOT_SUM 0x06DB052Cu
static const unsigned int mm_sum[1] = {0x3B8CA533u};
static const unsigned int mm_n[1] = {731u};
#define MM_RUNS 8u
static const unsigned short mm_run[MM_RUNS][2] = {{620, 3}, {624, 296}, {922, 2}, {1680, 112}, {3472, 248}, {3723, 1}, {5716, 68}, {5787, 1}};
#define mm_at ((const unsigned short *)(FC_WORK + 0x5C0u))
#define mm_new ((const unsigned int *)FC_ENGINE_JOB)
