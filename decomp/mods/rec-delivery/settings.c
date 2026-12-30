#include "fm_action_declare.h"
#include "fm_decimal.h"
#include "fm_menu_declare.h"
#include "x70_save_data.h"
#include "pair.h"
#include "settings.h"
#include "fm_qr_action.h"

static const struct FM_ActionChoiceDeclaration choices[] = {
    {"ON", 1, 0, "on"}, {"OFF", 0, 0, "off"},
};

static void changed(uint32_t item, int value)
{
    (void)item;
    FM_saveData_recAutoSendChanged(value);
    FM_RecDelivery_settingChanged();
}

static void scan(uint32_t item)
{
    (void)item;
    FM_QrActionScanRequested_emit();
}

static int paired(uint32_t item)
{
    (void)item;
    return FM_RecDelivery_phoneName(NULL, 0);
}

static int available(uint32_t item)
{
    return paired(item) && FM_RecDelivery_canConnect();
}

static void connect_now(uint32_t item)
{
    if (available(item)) FM_RecDelivery_connect();
}

static void forget(uint32_t item)
{
    (void)item;
    FM_RecDelivery_forgetPhone();
}

static int queued(uint32_t item)
{
    (void)item;
    return FM_RecDelivery_queueCount() != 0;
}

static void cancel(uint32_t item)
{
    (void)item;
    FM_RecDelivery_cancelQueue();
}

void FM_RecMenu_phoneIcon(struct FM_Icon *out)
{
    /* Stock SET-UP plate with a phone and Wi-Fi waves. */
    *out = (struct FM_Icon){FM_IconKind_GLYPH, 0xf227};
}

void FM_RecMenu_phoneText(struct FM_Text *out)
{
    out->resource = 0;
    if (!FM_RecDelivery_phoneName(out->utf8, sizeof out->utf8))
        *out = (struct FM_Text){.utf8 = "NOT PAIRED"};
}

void FM_RecMenu_countText(struct FM_Text *out)
{
    out->resource = 0;
    FM_putDecimal(out->utf8, FM_RecDelivery_queueCount());
}

void FM_RecMenu_statusText(struct FM_Text *out)
{
    const char *status = FM_RecDelivery_transferStatus();
    size_t n = 0;
    out->resource = 0;
    while (status && n + 1 < sizeof out->utf8 && status[n]) {
        out->utf8[n] = status[n];
        ++n;
    }
    out->utf8[n] = 0;
}

FM_ACTION(rec_scan, .label = "SCAN QR CODE", .run = scan);
FM_ACTION(rec_connect, .label = "CONNECT NOW", .run = connect_now, .enabled = available);
FM_ACTION(rec_forget, .label = "FORGET PHONE", .run = forget, .enabled = paired);
FM_ACTION(rec_auto_send, .label = "AUTO IMAGE TRANSFER", .value = &FM_recAutoSend,
          FM_CHOICES(choices), .changed = changed, .settings = &save_data_settings);
FM_ACTION(rec_cancel, .label = "CANCEL QUEUED ITEMS", .run = cancel, .enabled = queued);

FM_MENU(companion_setup,
    PAGE("COMPANION APP SETUP", ICON(FM_RecMenu_phoneIcon),
        COMMAND(rec_scan),
        INFO(phone, "PAIRED PHONE", FM_RecMenu_phoneText),
        COMMAND(rec_connect),
        INFO(status, "TRANSFER STATUS", FM_RecMenu_statusText),
        VALUE(rec_auto_send),
        INFO(count, "QUEUED IMAGES", FM_RecMenu_countText),
        COMMAND(rec_cancel),
        COMMAND(rec_forget)));
FM_MENU_ATTACH(companion_setup, IN(setup), ORDER(2));
