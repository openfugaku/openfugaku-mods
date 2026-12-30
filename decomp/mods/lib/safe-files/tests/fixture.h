#ifndef FM_SAFE_FILES_FIXTURE_H
#define FM_SAFE_FILES_FIXTURE_H

#include "safe_files_io.h"

enum FM_CardioTestPoint {
    FM_CARDIO_TEST_BEGIN,
    FM_CARDIO_TEST_INSPECT,
    FM_CARDIO_TEST_STAMP,
    FM_CARDIO_TEST_STAGE,
    FM_CARDIO_TEST_INSTALL,
    FM_CARDIO_TEST_RETIRE,
    FM_CARDIO_TEST_READ,
    FM_CARDIO_TEST_END,
};

enum FM_CardioTestRecord {
    FM_CARDIO_TEST_RECORD_INTACT,
    FM_CARDIO_TEST_RECORD_UNREADABLE,
    FM_CARDIO_TEST_RECORD_UNUSABLE,
    FM_CARDIO_TEST_RECORD_OUTSIDE_SCOPE,
};

struct FM_CardioTestStats {
    unsigned int mutations, installations, drains;
    bool has_record, holds_sealed, in_flight, holds_scope;
};

/* Implement this fixture against a provider to run the same scenarios. Seed
 * and inspect storage out of band. Inject errors and swaps through its job
 * execution, then observe durable state after the service returns. */
struct FM_SafeFiles *FM_CardioTestStart(void);
FM_SafeFilesMedium FM_CardioTestMedium(void);
void FM_CardioTestSelect(FM_SafeFilesMedium);
void FM_CardioTestSeed(FM_SafeFilesMedium, const char *target, const char *contents);
bool FM_CardioTestMatches(FM_SafeFilesMedium, const char *target, const char *contents);
struct FM_SafeFilesSealed FM_CardioTestSeal(const char *contents);
void FM_CardioTestRecord(FM_SafeFilesMedium, enum FM_CardioTestRecord);
void FM_CardioTestSetCapabilities(unsigned int enable, unsigned int disable);
void FM_CardioTestRefuseWrites(bool);
void FM_CardioTestFail(enum FM_CardioTestPoint, enum FM_SafeFilesStatus, bool partial_write);
void FM_CardioTestSwap(enum FM_CardioTestPoint, FM_SafeFilesMedium);
struct FM_CardioTestStats FM_CardioTestObserve(FM_SafeFilesMedium);

#endif
