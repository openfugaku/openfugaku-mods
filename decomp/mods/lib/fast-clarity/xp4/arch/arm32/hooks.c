/* Every word of the stock firmware that fast Clarity changes, with its old value; the build stops when one differs.
 * sites.h and tests/words.json list them all again. */
#include "x70mod.h"
#include "fast_clarity.h"

void FM_FastClarityBlend(void);
void FM_FastClarityCurve(void);
void FM_FastClarityDevelopment(void);
void FM_FastClarityDisplayAsks(void);
void FM_FastClarityFirstResize(void);
void FM_FastClaritySlotHaloStart(void);
void FM_FastClarityJob(void);
void FM_FastClarityJobBegin(void);
void FM_FastClarityJobWait(void);
void FM_FastClarityKeepAfter16(void);
void FM_FastClarityKeepAfter18(void);
void FM_FastClarityMask(void);
void FM_FastClarityMenuAsks(void);
void FM_FastClarityMergeAtLens(void);
void FM_FastClarityMergeAtWait(void);
void FM_FastClarityMergeAtWindow(void);
void FM_FastClarityMergeBorder(void);
void FM_FastClarityMixed(void);
void FM_FastClarityPass(void);
void FM_FastClarityPhotoFlag(void);
void FM_FastClarityPointAtPhoto(void);
void FM_FastClarityRecords(void);
void FM_FastClarityReleasePhoto(void);
extern const unsigned int FM_FastClarityRowJpeg[];
extern const unsigned int FM_FastClarityRowRaf[];
void FM_FastClarityReviewAdopt(void);
void FM_FastClarityReviewEarly(void);
void FM_FastClarityReviewLate(void);
void FM_FastClarityRules(void);
void FM_FastClaritySecondResize(void);
void FM_FastClarityStage84(void);
void FM_FastClarityStage88(void);
void FM_FastClarityStageOrder(void);
void FM_FastClarityViewClear(void);
void FM_FastClarityViewCopy1(void);
void FM_FastClarityViewCopy2(void);
void FM_FastClarityZero(void);

/* The stock instruction becomes a call: its thunk calls and goes on behind the site.  lr is free at both sites. */
#define CALL_AT(site, fn, next, old) \
    FM_ARM32_THUNK static void X70MOD_CAT(at_, fn)(void) \
    { \
        __asm__("bl " #fn "\n\tb " #next); \
    } \
    FM_HOOK_INSN(site, X70MOD_CAT(at_, fn), old)

FM_HOOK_INSN(0x01028154, FM_FastClarityRules, 0xe24b0014);
CALL_AT(0x01fcaac4, FM_FastClarityMenuAsks, 0x01fcaac8, 0xe5d335b5);
FM_HOOK_INSN(0x02191d14, FM_FastClarityDisplayAsks, 0xe5d305b5);
FM_HOOK_BL(0x021a64ec, FM_FastClarityPointAtPhoto);
FM_HOOK_BL(0x021a81b8, FM_FastClarityJob);
FM_HOOK_INSN(0x021ad3a4, FM_FastClarityMergeAtWindow, 0xe5832114);
FM_HOOK_B(0x021ad63c, FM_FastClarityMergeAtLens);
FM_HOOK_BL(0x021c7f34, FM_FastClarityRecords);
FM_HOOK_BL(0x021c8254, FM_FastClaritySlotHaloStart);     /* slot.c: goes on to FM_FastClarityHaloStart */
FM_HOOK_BL(0x021c826c, FM_FastClarityMergeAtWait);
FM_HOOK_BL(0x021c94e8, FM_FastClarityMixed);
FM_HOOK_BL(0x021cb5ac, FM_FastClarityJobBegin);
FM_HOOK_BL(0x021cb5bc, FM_FastClarityJobWait);
CALL_AT(0x021d4988, FM_FastClarityReviewEarly, 0x021d498c, 0xe5d639da);
CALL_AT(0x021db818, FM_FastClarityReviewLate, 0x021db81c, 0xe5d539da);
FM_HOOK_BL(0x021dd32c, FM_FastClarityReleasePhoto);
FM_HOOK_CODE_WORD(0x021e31a8, 0xe3a00001, 0xebffdf46);
FM_HOOK_BL(0x021ea35c, FM_FastClarityReviewAdopt);
FM_HOOK_BL(0x021f5d28, FM_FastClarityPhotoFlag);
FM_HOOK_BL(0x02213e28, FM_FastClarityDevelopment);
FM_HOOK_CODE_WORD(0x02217794, 0xea00003d, 0x0a00003d);
FM_HOOK_BL(0x022179b0, FM_FastClarityFirstResize);
FM_HOOK_BL(0x022179e8, FM_FastClarityMergeBorder);
FM_HOOK_BL(0x02217a28, FM_FastClaritySecondResize);
FM_HOOK_BL(0x02217a98, FM_FastClarityStage84);
FM_HOOK_BL(0x0221836c, FM_FastClarityPass);
FM_HOOK_BL(0x02218480, FM_FastClarityZero);
FM_HOOK_BL(0x022185a0, FM_FastClarityMask);
FM_HOOK_BL(0x022186a4, FM_FastClarityCurve);
FM_HOOK_BL(0x02218844, FM_FastClarityBlend);
FM_HOOK_BL(0x02218964, FM_FastClarityStage88);
CALL_AT(0x02219144, FM_FastClarityStageOrder, 0x02219148, 0xe5936004);
FM_HOOK_BL(0x02424ab4, FM_FastClarityViewClear);
FM_HOOK_BL(0x02424fb0, FM_FastClarityViewCopy2);
FM_HOOK_BL(0x02427dec, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x02428398, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x024283a8, FM_FastClarityViewCopy2);
FM_HOOK_BL(0x02429ec8, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x024316d8, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x024316e8, FM_FastClarityViewCopy2);
FM_HOOK_BL(0x02432400, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x02432f8c, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x02432f9c, FM_FastClarityViewCopy2);
FM_HOOK_BL(0x02433ea8, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x02433ec8, FM_FastClarityViewCopy2);
FM_HOOK_BL(0x0243580c, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x0243581c, FM_FastClarityViewCopy2);
FM_HOOK_BL(0x02435c10, FM_FastClarityViewCopy1);
FM_HOOK_BL(0x02435c20, FM_FastClarityViewCopy2);
FM_HOOK_WORD(0x025e3678, 0xecb00000, 0xf8d10000, FM_PHASE_STARTUP);
FM_HOOK_PTR(0x025ee9d0, FM_FastClarityRowJpeg, 0x025f1284, FM_PHASE_STARTUP);
FM_HOOK_PTR(0x025ee9dc, FM_FastClarityRowRaf, 0x025f128c, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025ee9f8, 0x00000067, 0x00000033, FM_PHASE_STARTUP);
FM_HOOK_PTR(0x025ef5d4, FM_FastClarityBurstList, 0x025ee93c, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f1f50, 0x8180827f, 0x8281807f, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f1fc0, 0x83818082, 0x83828180, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f2014, 0x83818082, 0x83828180, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f4038, 0x00000000, 0x0221a658, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f4860, 0x00000000, 0x0221a658, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f48e4, 0x13530288, 0x13530282, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f493c, 0x0f530288, 0x0f530287, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f4944, 0x11530288, 0x11530287, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f494c, 0x1b530288, 0x1b530287, FM_PHASE_STARTUP);
FM_HOOK_PTR(0x025f4ad0, FM_FastClarityKeepAfter16, 0x0221a6e4, FM_PHASE_STARTUP);
FM_HOOK_PTR(0x025f4af8, FM_FastClarityKeepAfter18, 0x0221a758, FM_PHASE_STARTUP);
FM_HOOK_WORD(0x025f4e68, 0x00000000, 0x0221a658, FM_PHASE_STARTUP);
