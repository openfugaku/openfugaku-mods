/* BOOT SETUP on XP5 (projected onto SHOOTING MENU > FUJIMOD, and on FUJIMOD
 * SET-UP where the app that shows that page is linked): MANUAL or AUTOMATIC.
 * The stock-drawn menus have no dialog, so choosing a mode only selects it,
 * and the row below it, CONFIRM BOOT SETUP, switches the boot once the
 * selection differs from the boot in use. AUTOMATIC runs the mandatory internal flash backup first; the NOR install writer stays
 * disabled until the XP5 NOR writer gate and owner approval. */
#include "fm_action_declare.h"
#include "fm_event.h"
#include "fm_menu_declare.h"
#include "fm_nand_backup.h"
#include "fm_nand_bootloader.h"
#include "fm_setup.h"
#include "fm_xp5_projection.h"

volatile unsigned int boot_setup_confirmations, boot_setup_accepted;
volatile int boot_setup_requested = FM_SETUP_BOOT_UNKNOWN, boot_setup_result;
static int boot_setup_value = FM_SETUP_BOOT_MANUAL;

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"MANUAL", FM_SETUP_BOOT_MANUAL, 0, "manual"},
    {"AUTOMATIC", FM_SETUP_BOOT_AUTOMATIC, 0, "automatic"},
};

/* The selection follows the boot in use whenever that changes. */
static void boot_setup_sync(void)
{
    const enum FM_SetupBoot boot = FM_Setup_state()->boot;
    if (boot == FM_SETUP_BOOT_MANUAL || boot == FM_SETUP_BOOT_AUTOMATIC)
        boot_setup_value = boot;
}

/* The boot in use, or MANUAL while it is not known. */
static int boot_in_use(void)
{
    return FM_Setup_state()->boot == FM_SETUP_BOOT_AUTOMATIC ? FM_SETUP_BOOT_AUTOMATIC
                                                              : FM_SETUP_BOOT_MANUAL;
}

static int boot_setup_confirmable(uint32_t item)
{
    (void)item;
    return boot_setup_value != boot_in_use() && FM_Setup_state()->backup != FM_SETUP_BACKUP_RUNNING;
}

static void boot_setup_run(uint32_t item)
{
    if (!boot_setup_confirmable(item))
        return;
    enum FM_SetupBoot mode = boot_setup_value == FM_SETUP_BOOT_AUTOMATIC
                                 ? FM_SETUP_BOOT_AUTOMATIC
                                 : FM_SETUP_BOOT_MANUAL;
    ++boot_setup_confirmations;
    ++boot_setup_accepted;
    boot_setup_requested = mode;
    boot_setup_result = FM_Setup_setBoot(mode);
    boot_setup_sync();
}

FM_ON(FM_SetupChanged, boot_setup_sync);

FM_ACTION(boot_setup, .label = "BOOT SETUP", .value = &boot_setup_value,
          FM_CHOICES(choices));
FM_ACTION(boot_setup_confirm, .label = "CONFIRM BOOT SETUP", .run = boot_setup_run,
          .enabled = boot_setup_confirmable);
FM_MENU(boot_setup, VALUE(boot_setup));
FM_MENU_ATTACH(boot_setup, IN(fujimod_page), ORDER(10));
FM_MENU_ATTACH(boot_setup, OPTIONAL(IN(fujimod_setup.boot)), NAME(setup_boot_setup), ORDER(10));
FM_MENU(boot_setup_confirm, COMMAND(boot_setup_confirm));
FM_MENU_ATTACH(boot_setup_confirm, IN(fujimod_page), ORDER(11));
FM_MENU_ATTACH(boot_setup_confirm, OPTIONAL(IN(fujimod_setup.boot)), NAME(setup_boot_setup_confirm), ORDER(11));
