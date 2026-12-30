/* Shared declarations of the C hooks, the .S thunks and the hdmi-rec mod's
 * integration tests (its tests/test_hdmi_rec.py decode these layouts from
 * the manifest's symbol sizes). */
#ifndef HDMI_REC_H
#define HDMI_REC_H

extern unsigned int hdmi_rec_enabled;
extern unsigned int hdmi_rec_options;

/* hdmi_rec_options bits: same meanings and values as OPTION_NAMES in
 * tools/x70_hdmi_rec_patch.py. Bits marked "reserved" belong to option
 * families this mod does not port (README.md); they are accepted and ignored. */
#define HDMI_REC_OPT_IMMEDIATE  0x0001u  /* MOVDC 0x4002: clear the display-reconfigured deferral */
#define HDMI_REC_OPT_COLD       0x0002u  /* SACLAC through start: HDMI restarts cold */
#define HDMI_REC_OPT_PANEL1     0x0004u  /* reserved (SACLAC panel 0 -> 1, not ported) */
#define HDMI_REC_OPT_TV0        0x0008u  /* reserved (SACLAC TV type -> 0, not ported) */
#define HDMI_REC_OPT_FORMAT8    0x0010u  /* REC builder: driver format 8 for both HDMI UI formats */
#define HDMI_REC_OPT_KEEPLCD    0x0020u  /* reserved (not ported) */
#define HDMI_REC_OPT_PANELON    0x0040u  /* reserved (not ported) */
#define HDMI_REC_OPT_KEEPLAYERS 0x0080u  /* reserved (not ported) */
#define HDMI_REC_OPT_LCDVIDEO   0x0100u  /* reserved (not ported) */
#define HDMI_REC_OPT_MOVDCALL   0x0200u  /* MOVDC 0x4003/0x4004: panel 0 with AV on starts too */
#define HDMI_REC_OPT_LCDSOURCE  0x0400u  /* reserved (not ported) */
#define HDMI_REC_OPT_LCDSYNC    0x0800u  /* reserved (not ported) */
#define HDMI_REC_OPT_FOLLOW     0x1000u  /* HDMI mirrors the LCD without a stock AV switch */
#define HDMI_REC_DEFAULT_OPTIONS \
    HDMI_REC_OPT_FOLLOW

/* Hook logs. Same words, in the same order, as the patch's state logs
 * (offsets in patch.S); racy counters, diagnostic only. */
struct hdmi_rec_policy_log {        /* patch state +0x200 */
    unsigned int calls;
    unsigned int granted;
    unsigned int last_ui_mode;
    unsigned int last_inhibit;
    unsigned int last_result;
    unsigned int last_key;          /* frame_policy +0 */
    unsigned int last_key_state;    /* frame_policy +8 (halfword) */
    unsigned int last_cpu;          /* CP14 CPU identity */
};

struct hdmi_rec_format_log {        /* patch state +0x240 */
    unsigned int entries;
    unsigned int mapped;
    unsigned int last_index;        /* UI format - 0xd3 */
    unsigned int last_rec_mode;
    unsigned int last_av_output;
    unsigned int last_movdc_state;
};

struct hdmi_rec_movdc_log {         /* patch state +0x260 */
    unsigned int calls;
    unsigned int accepted;
    unsigned int last_panel;
    unsigned int last_av_output;
    unsigned int last_tv_type;
    unsigned int movdc_state_before;
};

struct hdmi_rec_immediate_log {     /* patch state +0x258 */
    unsigned int cleared;
    unsigned int last_flag;         /* deferral flag before an accepted start */
};

struct hdmi_rec_cold_log {          /* patch state +0x220 */
    unsigned int calls;
    unsigned int made_cold;
    unsigned int last_value;
    unsigned int last_av_output;
};

struct hdmi_rec_movdc_alt_log {     /* patch state +0x2e0 (0x4003), +0x2f0 (0x4004) */
    unsigned int calls;
    unsigned int accepted;
    unsigned int last_panel;
    unsigned int movdc_state_before;
};

struct hdmi_rec_follow_log {
    unsigned int starts, step;
    int result;
    unsigned int phy_waits, active, mirrored, vic_waits, timing_header;
};

/* C hook bodies called from thunks.S. */
int hdmi_rec_record_format(unsigned int index, const unsigned int *output, unsigned int rec_mode);
int hdmi_rec_movdc_start(unsigned int panel);
int hdmi_rec_movdc_start_4003(unsigned int panel);
int hdmi_rec_movdc_start_4004(unsigned int panel);
void hdmi_rec_cold_start(unsigned int *request);

#endif
