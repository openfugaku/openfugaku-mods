/* electronic-level X-Processor Pro provider: stock's level task (levelsens) at 20 ms.
 *
 * Stock samples every 100 ms and takes the median of five samples per axis. Two constants change
 * that to 20 ms and three samples. The rest keeps the five times higher rate cheap: stock copies
 * and sorts each axis, divides twice in 64 bits per angle and takes an integer square root per
 * sample.
 *
 * The card's mod region is partly out of ARM branch range of the task, so each block starts with
 * a two-word long branch. No replaced word is replayed: the thunk does the whole block's work and
 * continues in stock after it. Stock calls functions in each block, so r0-r3, ip and lr are free. */
#include "x70mod.h"

/* Stock's level state, as offsets from its base. */
#define LEVEL_SAMPLES_X 0x46
#define LEVEL_SAMPLES_Y 0x5a
#define LEVEL_SAMPLES_Z 0x6e
#define LEVEL_MAGNITUDE_HIGH 0xec
#define LEVEL_MAGNITUDE_LOW 0xed

/* The last entry of stock's arcsine tables, two entries per input step. */
#define LEVEL_ANGLE_LAST 1880
/* Stock's status for a camera that is being moved: the level is hidden. */
#define LEVEL_STATUS_MOVING 4

    .syntax unified
    .arm
    .text

    /* Timer period: the configured count * 10 ms becomes 20 ms. */
    fm_hook_code_word (level_start_timer + 0x24), 0xe3a00014, 0xe0800100   /* mov r0, #20 */
    fm_hook_code_word (level_start_timer + 0x28), 0xe1a00000, 0xe1a00080   /* mov r0, r0 */
    /* Samples per median: the configured count becomes FM_LEVEL_FILTER_SAMPLES. */
    fm_hook_code_word level_sample_count_site, 0xe3a00003, 0xeb01785c      /* mov r0, #3 */

    fm_hook_long_branch level_median_site, FM_ElectronicLevelXpp_median, 0xe1a00005, 0xe2841046
    fm_hook_long_branch (level_angle_microradians + 8), FM_ElectronicLevelXpp_microradians, 0xe0900000, 0xe0a11001
    fm_hook_long_branch (level_angle_centidegrees + 8), FM_ElectronicLevelXpp_centidegrees, 0xe0900000, 0xe0a11001
    fm_hook_long_branch level_magnitude_site, FM_ElectronicLevelXpp_magnitude, 0xe0030696, 0xe0233494

.macro level_entry name
    .balign 4
    .global \name
    .type \name, %function
\name:
.endm

/* r4: the level state. Stock continues with the x, y, z medians in r1, r2, r3. */
level_entry FM_ElectronicLevelXpp_median
    sub sp, sp, #16
    add r0, r4, #LEVEL_SAMPLES_X
    add r1, r4, #LEVEL_SAMPLES_Y
    add r2, r4, #LEVEL_SAMPLES_Z
    mov r3, sp
    bl FM_LevelFilter_medians
    pop {r1, r2, r3, ip}
    ldr pc, =level_median_site + 0xb8
    .size FM_ElectronicLevelXpp_median, . - FM_ElectronicLevelXpp_median

/* r0:r1: a sine, signed 64-bit. Stock multiplies it by 10 and divides by 5 to index the table;
 * that is twice the value. Stock reads the entry at r0, or its own default past the end. */
.macro level_angle name, function, table
level_entry \name
    adds r0, r0, r0
    adc r1, r1, r1
    movw r2, #LEVEL_ANGLE_LAST
    mov r3, #0
    cmp r2, r0
    sbcs ip, r3, r1
    ldrlt pc, =\function + 0x58
    ldr r3, =\table
    add r0, r3, r0, lsl #3
    ldr pc, =\function + 0x50
    .size \name, . - \name
.endm
level_angle FM_ElectronicLevelXpp_microradians, level_angle_microradians, level_arcsine_microradians
level_angle FM_ElectronicLevelXpp_centidegrees, level_angle_centidegrees, level_arcsine_centidegrees

/* r3: the level state; r4, r6, r8: the axes. The limits are in tens. */
level_entry FM_ElectronicLevelXpp_magnitude
    mul r0, r6, r6
    mla r0, r4, r4, r0
    mla r0, r8, r8, r0
    ldrb r1, [r3, #LEVEL_MAGNITUDE_LOW]
    ldrb r2, [r3, #LEVEL_MAGNITUDE_HIGH]
    mov ip, #10
    mul r1, r1, ip
    mul r2, r2, ip
    bl FM_LevelFilter_magnitudeInRange
    cmp r0, #0
    ldrne pc, =level_magnitude_site + 0x14c
    mov r2, #LEVEL_STATUS_MOVING
    ldr pc, =level_set_status
    .size FM_ElectronicLevelXpp_magnitude, . - FM_ElectronicLevelXpp_magnitude

level_entry FM_ElectronicLevel_fastSampling
    mov r0, #1
    bx lr
    .size FM_ElectronicLevel_fastSampling, . - FM_ElectronicLevel_fastSampling
    .ltorg
