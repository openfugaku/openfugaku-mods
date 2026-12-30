/* Host cases for the pure runtime confirmation decision. */
#include <stdio.h>
#include <string.h>
#include "x70_ota_runtime.h"

static int failures;

static void expect(const char *name, struct fm_stage2_boot_record *record,
                   const int slot_gen[2], const char *firmware,
                   int found, int action, int slot, int gen, int chained)
{
    struct x70_ota_runtime_plan plan;
    int result;
    memset(&plan, 0xff, sizeof plan);
    result = x70_ota_runtime_decide(record, firmware, slot_gen, &plan);
    if (result != found || (found && (plan.action != action || plan.slot != slot
            || plan.gen != gen || plan.chained != chained))) {
        fprintf(stderr, "%s: result %d action %d slot %d gen %d chained %d\n",
                name, result, plan.action, plan.slot, plan.gen, plan.chained);
        ++failures;
    }
}

static struct fm_stage2_boot_record valid(int slot, int gen, int chained, const char *firmware)
{
    struct fm_stage2_boot_record record;
    memset(&record, 0, sizeof record);
    fm_stage2_record_publish((volatile struct fm_stage2_boot_record *)&record,
                             firmware, (unsigned int)gen, (unsigned int)slot,
                             (unsigned int)chained);
    return record;
}

int main(void)
{
    const char *firmware = "X70-110";
    int both[2] = {7, 8};
    int a_only[2] = {7, -1};
    int b_only[2] = {-1, 8};
    struct fm_stage2_boot_record record;
    struct x70_ota_runtime_plan plan;

    record = valid(0, 7, 0, firmware);
    expect("A confirmed", &record, both, firmware, 1,
           X70_OTA_RUNTIME_CONFIRM, 0, 7, 0);

    record = valid(1, 8, 1, firmware);
    expect("B chained", &record, both, firmware, 1,
           X70_OTA_RUNTIME_CONFIRM | X70_OTA_RUNTIME_PROMOTE, 1, 8, 1);

    record = valid(0, 7, 0, firmware);
    record.magic ^= 1;
    expect("bad magic", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(0, 7, 0, firmware);
    record.version = 2;
    expect("bad version", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(0, 7, 0, firmware);
    record.size += 4;
    expect("bad size", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(0, 7, 0, firmware);
    record.check ^= 1;
    expect("bad check", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(0, 7, 0, "X70-111");
    expect("wrong firmware", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(2, 7, 0, firmware);
    expect("bad slot", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(0, 7, 2, firmware);
    record.chained = 2;
    record.check = fm_stage2_record_check(&record);
    expect("bad chained", &record, both, firmware, 0, 0, 0, 0, 0);

    record = valid(0, 7, 0, firmware);
    expect("stale A", &record, a_only, firmware, 1,
           X70_OTA_RUNTIME_CONFIRM, 0, 7, 0);
    expect("A missing", &record, b_only, firmware, 0, 0, 0, 0, 0);

    record = valid(1, 8, 1, firmware);
    expect("B missing", &record, a_only, firmware, 0, 0, 0, 0, 0);

    if (x70_ota_runtime_decide(0, firmware, both, 0)) {
        fprintf(stderr, "null plan accepted\n");
        ++failures;
    }
    if (x70_ota_runtime_decide(0, firmware, both, &plan)) {
        fprintf(stderr, "null record accepted\n");
        ++failures;
    }

    if (failures) {
        fprintf(stderr, "%d decision failures\n", failures);
        return 1;
    }
    puts("decision cases passed");
    return 0;
}
