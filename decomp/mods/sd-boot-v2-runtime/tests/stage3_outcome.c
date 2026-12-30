/* A stage-3 stand-in for the runtime confirmation tests.
 *
 * The real stage 3 stages the release's boot patch and its resident part
 * fills the outcome record in firmware RAM. The runtime mod confirms a
 * release only when that record says every group applied, so this program
 * leaves a record behind: it marks the scratch word the tests read back and
 * writes the record header at the resident outcome offset.
 * FM_TEST_OUTCOME_STATE and FM_TEST_OUTCOME_GROUPS select how much of the
 * patch "applied". */
#define STAGE3_MARKER_ADDRESS 0x1d03ff00u
#define STAGE3_MARKER_VALUE 0x5a17c0deu
#define RESIDENT_OUTCOME_ADDRESS 0x1d040020u
#define OUTCOME_MAGIC 0x4354554fu
#define OUTCOME_VERSION 1u
#define OUTCOME_SIZE 64u
#define OUTCOME_GROUP_STATE 13u
#define GROUP_APPLIED 1u

#ifndef FM_TEST_OUTCOME_STATE
#define FM_TEST_OUTCOME_STATE 2u
#endif
#ifndef FM_TEST_OUTCOME_GROUPS
#define FM_TEST_OUTCOME_GROUPS 2u
#endif

void stage3_outcome_entry(const void *record)
{
    volatile unsigned *marker = (volatile unsigned *)STAGE3_MARKER_ADDRESS;
    volatile unsigned *outcome = (volatile unsigned *)RESIDENT_OUTCOME_ADDRESS;
    unsigned group;

    (void)record;
    marker[0] = STAGE3_MARKER_VALUE;
    outcome[0] = OUTCOME_MAGIC;
    outcome[1] = OUTCOME_VERSION;
    outcome[2] = OUTCOME_SIZE;
    outcome[3] = FM_TEST_OUTCOME_STATE;
    outcome[4] = FM_TEST_OUTCOME_GROUPS;
    for (group = 0; group < FM_TEST_OUTCOME_STATE; group++)
        outcome[OUTCOME_GROUP_STATE + group] = GROUP_APPLIED;
}
