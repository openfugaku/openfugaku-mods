#ifndef FM_STILL_LIGHT_TABLES_H
#define FM_STILL_LIGHT_TABLES_H
/* When light.c builds its tables: included after build_tables(), which leaves
 * them alone while a shot reads them (halation_applying). A separate file so
 * tests/light_tables_check.c runs it on the host. */

/* The UI task and the end of a shot both ask for a build; one of them builds
 * at a time. A request that meets a running build returns, and the builder
 * runs again for it, so the last setting always gets its tables. */
X70_SHARED static volatile unsigned int build_requests, build_held;
static void prepare(void)
{
    unsigned int served;
    __sync_add_and_fetch(&build_requests, 1);
    do {
        if (__sync_lock_test_and_set(&build_held, 1))
            return;
        served = build_requests;
        build_tables();
        __sync_lock_release(&build_held);
        __sync_synchronize();
    } while (served != build_requests);
}

/* The shot no longer reads the tables. A setting changed meanwhile could not
 * build its own, so build them now. */
static void release_tables(void)
{
    halation_applying = 0;
    __sync_synchronize();
    const FM_StillLightLook look = chosen;
    if (wants_glow(&look) ? halation_ready != ready_key(&look) : halation_tables != NULL)
        prepare();
}

#endif
