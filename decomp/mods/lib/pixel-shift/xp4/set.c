/* Pixel shift, the machine that takes a set: 20 single shots with a move of the image stabilizer between them, fired from inside the camera.
 *
 * One stock periodic timer (20 ms) runs ps_tick, which moves a state machine one step and returns. Nothing here waits, no function loops more than a fixed number of times, and every
 * state has a time limit. No flash is written.
 *
 * What starts a set (options.c): the shutter button with the drive dial on ADV. or HDR, whose key the scanner then reports as S; a function button; or a photo that a computer asks for over USB.
 *
 * What it writes outside its own data: the key byte and the state byte of that dial position's row in the scanner table; stock's release mask (1 at a half press on that position, 0
 * only to take that 1 back); three copies of the Clarity setting (0 for the photos of a set, then what the menu says; the setting itself is never changed); the state byte of the
 * transfer of the reduced picture (3 instead of 1, only for a photo that would never end, see watch_lost_stop); and the action word of a computer's request, for a set that a computer
 * started. What it calls: five stock functions (timer start, key event, stabilizer axis, value and mode; the last one only while the menu's IS MODE is off).
 *
 *  - with a computer that gives the orders ("PC priority") the camera's keys take no photo, so the photos of that set go out as the computer's do. With any computer connected every
 *    photo waits for room for it
 *  - the button of a cable release counts as the camera's own
 *  - no set begins with an almost empty battery, or when the memory card has no room for it; with the self-timer on a press ends with a message
 *  - with autofocus the focus is locked after photo 1 and free again after the set, with the key events of a button that has AF LOCK ONLY
 *  - with FOCUS STACK a press takes a set at each of several positions of the focus (focus_stack.c, focus_move.c). While the lens moves, no set begins and the button takes no photo
 *
 * Freestanding ARMv7-A, no floating point. */
#include "parts.h"
#include "pattern.h"



/* ---------------------------------------------------------------- stock functions */
#define START_TIMER ((i32 (*)(u32, u32, void (*)(void), u32 *))software_timer_start)      /* (ms, repeat, callback, &handle); 0 = started */
#define KEY_EVENT   ((i32 (*)(u32 *))ui_post_message)                               /* posts a 14-word key event; never blocks; negative = queue full */
#define STAB_SELECT ((void (*)(u8 *, void (*)(void)))stabilizer_axis_send)               /* {1,0,0} = axis 0 (vertical), {0,0,0} = axis 1 (horizontal); sends 0x186 */
#define STAB_VALUE  ((void (*)(u16 *, void (*)(void)))stabilizer_value_send)              /* value for the selected axis, 0x8000 = centre; sends 0x187 */
#define STAB_MODE   ((void (*)(u8 *, void (*)(void)))stabilizer_mode_send)               /* {mode,0,0}: 0 = off (centre), 1 = always, 2 = when shooting; what the menu sends */
#define TIMER_READY R8(software_timer_ready)                                             /* the stock timer service: 1 = running */

/* ---------------------------------------------------------------- stock state, read only */
#define SHOT_RUNNING   R8(still_running)      /* a shot was accepted and is running; 0 when complete */
#define SHOT_EXPOSED   R8(still_exposed)      /* exposure and readout are over */
#define RELEASE_READY  R8(still_next_ready)      /* the next photo may be taken although the last ones are still being processed; 0 again as soon as it is, and when nothing runs */
#define VIEW_READY     R8(still_review_over)      /* the image review of the last photo is over; stays 0 when it is switched off */
#define IMAGE_REVIEW   R16(input_image_review)     /* the menu's IMAGE DISP. */
#define REVIEW_OFF     0x86u
#define MODE_CHANGE_1  R8(mode_change_running)      /* 1 = stock refuses photos: a mode is being changed */
#define MODE_CHANGE_2  R8(mode_change_running_2)
#define REQUESTS       R32(ui_requests_out)     /* one bit per kind of request the UI task has out */
#define REQUEST_STILL  0x2000u              /* the photos themselves */
#define REQUEST_S1     0x400u               /* the half press (0x1000: the settings are sent to the pipeline) */
#define REQUEST_S1_UP  0x800u               /* its release: out for about 0.25 s; an S1 that comes in this time can get lost */
#define STILL_REQUEST  R32(still_request_id)     /* id of the last photo request: + 1 for every photo stock begins (0x01fb349c); bits 0..15 count */
#define IN_FLIGHT      R32(photos_in_flight)     /* photos not stored yet */
#define UI_LIVE        6u
#define UI_HALF_PRESS  0x0Du
#define UI_FULL_PRESS  0x12u
#define UI_MENU        0x29u
#define CONTINUOUS     R8(input_cont_mode)
/* copies of the Clarity setting (id 0x3BF, s8 -5..5), WRITTEN by clarity_zero / clarity_back */
#define CLARITY_JPEG   R8(clarity_photo_copy)      /* goes into the photo request: the JPEG, and "the next photo waits until this one is stored" */
#define CLARITY_VIEW   R8(clarity_live_view_copy)      /* the display sequence: the live view waits for the finished picture. Part of the block REC_INPUT points to */
#define CLARITY_UI     R8(clarity_ui_copy)      /* the UI's */
#define REC_INPUT      R32(rec_input_pointer)
#define REC_INPUT_AT   ((u32)rec_input_block)
#define CLARITY_MENU   R8(clarity_setting_byte)      /* the setting itself, value + 5. Only read, never written */
#define SELF_TIMER     R8(input_self_timer)
#define SHUTTER_TYPE   R8(input_shutter_type)      /* 1 = electronic */
#define SHUTTER_STEP   R32(input_shutter_step)     /* -1 looks like B / T */
#define IS_MODE        R8(input_is_mode)      /* the menu's setting: 0 off, 1 always, 2 when shooting */
/* the end of a still, in stock's sensor task; see watch_lost_stop */
#define STILL_STATE   R8(sensor_still_state)       /* 4 and 5: waiting for the first and the second sensor frame of the photo, 6: the RAW is being read out */
#define STILL_RAW     R8(sensor_raw_done)       /* 1 = the RAW is there */
#define STILL_SMALL   R8(sensor_reduced_done)       /* 1 = the reduced picture is there */
#define RECEIVER      R8(sensor_receiver_state)       /* 3 = the sensor's data is being received */
#define SMALL_DMA     R8(sensor_reduced_dma)       /* the transfer of the reduced picture: 0 off, 1 frame after frame, 3 stops after this frame; WRITTEN by watch_lost_stop */
/* a computer on the USB cable */
#define PC_RECORDING  R8(input_tether_recording)       /* 1 = a computer takes the photos over */
#define PC_CAMERA_KEYS R8(input_tether_camera_keys)      /* 0 = the computer gives the orders (UI_PC), 1 = the camera's keys do ("camera priority": UI_STATE as without a computer) */
#define PC_CARD       R8(input_tether_card_too)       /* 1 = every photo goes on the card as well */
#define PC_ACTION     R16(tether_action)      /* what event 0x8094 asks for (enum pc); WRITTEN by pc_action */
#define PC_REPLY_DUE  R8(tether_reply_due)       /* 1 = such an event has not been answered yet: at a half press, the focus is not ready */
#define PC_STATE      R16(tether_ui_state)      /* in UI_PC: 0 and 4 (exposure locked) live view, 6 and 8 half press, 0x0a exposure */
#define PC_ROOM       R32(tether_photos_left)      /* photos the camera can still take for the computer; at 0 stock refuses S1 and S2 */
#define UI_PC         0x37u                 /* UI_STATE while the computer gives the orders */
#define PC_EVENT      0x8094u
enum pc { PC_S1 = 0x200, PC_RELEASE = 0x304, PC_S1_UP = 4 };
#define PC_LIVE_VIEW  (PC_STATE == 0x0E)    /* the program shows the picture on the computer; it leaves this state for each photo of its own (camera, 12-26) */
#define PC_HALF_PRESS (PC_STATE == 6 || PC_STATE == 8)

#define FOCUS_MODE    R8(input_focus_mode)       /* 0 = manual focus */
#define FOCUS_LOCK    R8(focus_lock_state)       /* 2 = locked */
#define KEY_FOCUS     0x2011u               /* AF LOCK ONLY */

#define BATTERY       R8(battery_level)       /* 4 low, 5 nearly empty, 6 empty; 10 = mains. The others: tether-and-exposure.md */
#define QUALITY       R8(input_ccd_raw)       /* 0 JPEG, 1 RAW, 2 both */
#define CARD_LEFT     R32(card_photos_left)      /* RAW photos that fit on the card in slot 1 */
#define CARD_1_THERE  (R8(card_1_present) == 1 && R8(card_1_state) == 4)        /* a card that can be written to */
#define CARD_2_ABSENT (R8(card_2_present) == 2 && R8(card_2_state) != 3)        /* stock's own test for "no card" */

/* key scanner table 0x0172c034, 0x20 bytes per row: +0 the key it reports, +0x19 the debounced state (1 = pressed / dial is here) */
#define S1_HELD  (R8(key_scan_s1_state) == 1 || R8(key_scan_remote_s1_state) == 1)
#define S2_HELD  (R8(key_scan_s2_state) == 1 || R8(key_scan_remote_s2_state) == 1)
#define ROW_ADV  ((u32)key_scan_drive_dial_adv)
#define ROW_HDR  ((u32)key_scan_drive_dial_hdr)
static u32 dial_row, dial_key;              /* set by start_use */
#define ADV_KEY  R8(dial_row)
#define DIAL_ADV R8(dial_row + 0x19u)
#define KEY_IS_ADV dial_key
#define DIAL_STATE(i) ((u32)key_scan_drive_dial_states + 0x20u * (i))   /* the states of rows 29..35, the seven positions of the drive dial */
#define DIAL_ROWS 7u
#define KEY_IS_S   0x6Fu

/* ---------------------------------------------------------------- limits, in ticks of 20 ms */
#define TICK_MS 20u
#define SEC(n)  ((n) * 1000u / TICK_MS)
#define T_DELAY       SEC(2)                /* DELAY: from the end of the user's photo to the first move */
#define T_DELAY_MAX   SEC(10)
#define T_FINGER      SEC(10)               /* WAIT: the user's finger on the button after the photo is over */
#define T_COMMAND     SEC(1)                /* a stabilizer command must be answered within this */
#define T_SETTLE      (SEC(1) / 5)          /* 0.2 s from the answer of the stabilizer to the photo */
#define T_READY       SEC(5)                /* FIRE: live view back, nothing in flight */
#define T_ROOM        SEC(15)               /* FIRE with `overlap`: stock has room for another photo */
#define T_HALF_PRESS  (SEC(1) / 5)          /* 200 ms between S1 and S2 */
#define T_ACCEPT      SEC(2)
#define T_OVER        SEC(10)
#define T_LOST_STOP   2u                    /* ticks: a photo that would never end is seen this often before we help */
#define T_STORE       SEC(60)               /* one photo; with several in flight: since the last one was stored */
#define T_STORE_ALL   SEC(300)              /* and never longer than this */
#define T_S1_TAKEN    (SEC(1) / 10)         /* 100 ms: stock takes the half press within this */
#define T_UNMASK      SEC(1)                /* the release mask must be gone this long after S1 was released */
#define T_QUIET       (SEC(1) / 2)          /* STOP: no shot for this long before the sensor is centred */
#define T_S2_RECENT   SEC(2)                /* a shot counts as the user's only when S2 was down this recently */
#define T_ADV_WAIT    SEC(10)               /* after the boot: the scanner table must be there */
#define T_LABEL_OK    SEC(2)                /* how long the end of a set stays on the screen */
#define T_LABEL_STOP  SEC(4)
#define T_CLARITY_CALM (SEC(1) / 5)         /* 0.2 s without a photo, a request and a change of the copies: then Clarity may be switched off */
#define T_CLARITY_IDLE SEC(2)               /* FIRE waits so long for the copies when no photo is in flight, */
#define T_CLARITY_BUSY SEC(30)              /* and so long in all; then Clarity stays on for the rest of the set */

#define T_PC_VIEW     SEC(3)                /* the computer's live view is on although ps_pc_view_waits says no: the set ends */
#define T_PC_ROOM     SEC(30)               /* FIRE: room for another photo for the computer */
#define T_PC_FOCUS    SEC(5)                /* FIRE: from the half press to its answer */
#define T_PC_UP       (SEC(1) / 2)          /* a half press that is still there so long after the release is taken back */
#define T_PC_LATE     SEC(10)               /* a photo so soon after a release of ours that seemed lost starts no set: it may be that one */
#define T_TIMER       SEC(15)               /* a press with the self-timer on: its photo comes within this */
#define T_LOCK        SEC(1)                /* the focus is locked within this, or it stays free */
#define T_LOCK_GONE   (SEC(1) / 2)

enum { S_IDLE, S_WAIT, S_CHECK, S_DELAY, S_MOVE, S_SETTLE, S_FIRE, S_TAKEN, S_STORED, S_STOP, S_CENTRE, S_HOLD, S_UNHOLD };

#define IS_PASSING(e) ((e) >= E_SCREEN && (e) <= E_KEY_HELD)

/* ---------------------------------------------------------------- the record: what the machine does, for a debugger and the emulator tests, which know its layout */
enum { AT_MOVED, AT_S2, AT_ACCEPTED, AT_OVER, AT_STORED, AT_COUNT };
struct record {
    u32 magic, version;
    u32 not_used[4];
    u32 state, step, shots;                 /* 0x18 */
    u32 error;                              /* 0x24: of the last set */
    u32 ticks;                              /* 0x28 */
    u32 stab_status;                        /* 0x2c: 0x100 | what the last stabilizer callback got; 0 = still waiting for it */
    u32 dial;                               /* 0x30: bit 0 dial on ADV., bits 8..15: ADV. remap (enum adv) */
    u32 not_used_2;
    u32 sets;                               /* 0x38: sets that passed CHECK since the boot */
    u32 set;                                /* 0x3c: the running or last set: bits 0..7 number of shots, 8..15 pattern, 16..23 settle time in ticks, 24..25 hold,
                                             * 26..27 way of firing, 28..31 IS MODE when it began (15 = more); 0 = none yet */
    u32 dial_set;                           /* 0x40: what the shutter button takes on ADV.; bits 0..27 as in `set` */
    u32 press;                              /* 0x44: bits 0..7 how the last set began (enum press), bit 8 the release is masked by us now, bit 9 Clarity was switched off for the last set, 16..23 how often stock
                                             * did not take the mask back and we did, 24..31 how often we took it back at once (dial, screen, mode, power-off) */
    u32 asked;                              /* 0x48: bits 0..15 photos stock began since the set passed CHECK, by its own count (STILL_REQUEST); 16..31 photos of the
                                             * set that would never have ended without watch_lost_stop */
    u32 label;                              /* 0x4c: what the screen shows: bits 0..7 enum label, 8..15 shots taken or the error code, 16..23 number of shots */
    u32 clarity;                            /* 0x50: of the last set: bits 0..7 photos taken with Clarity on, 8..15 how often stock had put it back and we switched it off
                                             * again, 16..23 the value when the set began (s8), 24..31 why Clarity was left on (enum left) */
    u16 time[PS_SHOTS][AT_COUNT];       /* 0x54: ticks from the begin of the set to each step; 0 = not reached, 0xffff = 1310 s or more. With `overlap`
                                             * AT_STORED is known only when nothing else was in flight: at the end of the set, and when storing was faster */
};
X70_SHARED struct record ps_record __attribute__((aligned(32)));
#define MB ((volatile struct record *)&ps_record)
#define MB_MAGIC   0x48535850u              /* "PXSH" */
#define MB_VERSION 6u
_Static_assert(sizeof(struct record) == 0x11C, "the layout the tests know");
/* With IS MODE off the sensor is only parked. HOLD_ONCE: switch the stabilizer to "when shooting" at the start of the set and off again at its end;
 * HOLD_EACH: say it again in front of the moves of every shot. With IS MODE on, both do nothing. The menu's setting is never changed. */
enum hold { HOLD_NO, HOLD_ONCE, HOLD_EACH, HOLD_COUNT };

/* When the next move and the next photo come. STORED: the last photo is stored first. EXPOSED: the move as soon as the exposure is over, the photo when the
 * last one is stored. OVERLAP: the move as soon as the exposure is over, the photo as soon as stock takes one; stored photos are waited for only at the end. */
enum fire { FIRE_STORED, FIRE_EXPOSED, FIRE_OVERLAP };

enum adv { ADV_OFF, ADV_ON, ADV_WAIT, ADV_FAILED };
enum press { PRESS_NONE, PRESS_HIDDEN, PRESS_PHOTO, PRESS_BUTTON, PRESS_PC };    /* not used; by a press that took no photo; by a press with a normal photo; by a function button;
                                                                               * by a photo the computer has asked for */
enum label { LABEL_NONE, LABEL_RUNNING, LABEL_OK, LABEL_STOP };
/* why the set leaves Clarity alone: it does not; not used; it is 0 anyway; the copies are not what we know; the user has set another value during
 * the set; stock put it back and FIRE waited in vain for a moment to switch it off again */
enum left { LEFT_NOT, LEFT_ASKED, LEFT_ZERO, LEFT_UNKNOWN, LEFT_CHANGED, LEFT_BUSY };

/* ---------------------------------------------------------------- our own state (one thread: the stock timer task; except the two callback words) */
static u32 started, timer_handle;
static u32 state, in_state, phase;          /* in_state: ticks since the state was entered */
static u32 step, fire, by_dial;    /* fire: enum fire */
static u32 set_shots, settle, began;        /* of this set: number of shots; settle time in ticks; `ticks` when it was set up */
static u32 hold, holding, unhold_due;       /* what was asked for; this set does it (IS MODE was off when it began); mode 2 was sent and mode 0 not yet */
static u32 begun;                           /* the first command or shot of this set is allowed: from here on the set ends with CENTRE */
static u32 keys_down;                       /* K_S1 | K_S2: pressed by us and not released yet */
static u32 shot_due, was_running, store_due, exposed_low;
static u32 quiet, held;                     /* ticks without a shot; ticks with the user's finger on the button */
static u32 s2_time, s2_known;               /* when the user's finger was last on S2 */
static u32 adv_wanted, adv_state, adv_wait;
static u32 last_request, first_request;     /* STILL_REQUEST before our S2, and when the set passed CHECK */
static u32 no_room;                         /* FIRE with `overlap`: ticks in which stock had no room for another photo */
static u32 flight, flight_same;             /* IN_FLIGHT in the last tick; ticks since it changed */
static u32 s1_was, s2_was, press_ready;     /* the button in the last tick; a set could have begun just before S1 went down */
static u32 mask_soon;                       /* S1 went down where a set can begin: ticks until now, + 1; 0 = no mask is wanted */
static u32 mask_ours, mask_up;              /* the release mask is 1 because of us; ticks since S1 was released after that */
static u32 pressed, mask_late, mask_early;  /* the three parts of the word `press` */
static u32 clarity_left;                    /* enum left: this set leaves Clarity alone */
static u32 clarity_set;                     /* the value (u8) when the set passed CHECK */
static u32 clarity_was, clarity_changed;    /* what has to be put back (0 = nothing); it was switched off for the last set */
static u32 clarity_seen, clarity_calm;      /* the three copies in the last tick; ticks without a photo, a request and a change of the copies */
static u32 clarity_wait, clarity_idle;      /* FIRE waits for the copies: ticks in all; those without a photo in flight */
static u32 clarity_again, clarity_photos;   /* word `clarity` */
static u32 lost_stop, freed;                /* ticks in which a photo of ours looks like one that never ends; how many we helped in this set */
static u32 label_left;                      /* ticks the end of the last set stays on the screen */

static u32 start;                           /* what starts a set now; the setting counts from the moment the live view is back */
static u32 interval;                        /* of this set: extra ticks in front of every photo but the first */
static u32 start_dial;                        /* a set started by a function button: address of the state of the position the dial stood on; else 0 */
static volatile u32 start_pressed;          /* enum FM_PixelShift_Button, 0 = none. Set by the task of the key, taken by the tick */
_Static_assert(FM_PixelShift_BUTTON_STRIP == 0, "0 is no start");
static u32 no_stack;                        /* this set was to be a stack, but FOCUS STACK is OFF: it ends at CHECK */

static u32 pc_view;                         /* ticks in the computer's live view while a set runs */
static u32 pc_began;                        /* the computer started the running set */
static u32 pc_set;                          /* the running set was started by the computer: its photos go out as the computer's do */
static u32 pc_wait, pc_up;                  /* FIRE: ticks without room for a photo; keys_release: ticks until stock is done with the half press */
static u32 pc_late;                         /* ticks in which a photo in UI_PC starts no set */
static u32 timer_photo;                     /* the photo of a press with the self-timer on is being taken */
enum focus { FOCUS_FREE, FOCUS_WANTED, FOCUS_ASKED, FOCUS_OURS, FOCUS_LET_GO, FOCUS_CHECK, FOCUS_AGAIN, FOCUS_LAST };
static u32 focus, focus_ticks;              /* watch_focus */

/* the stabilizer: one command at a time */
#define UNKNOWN 0x7FFF
static i32 stab_at[2];                      /* the value each axis was last set to, UNKNOWN between the command and its answer */
static u32 stab_out, stab_dead, stab_wait;  /* a command is out; never answered; ticks since it went out */
static u32 move_axis, move_phase;
static volatile u32 answer_seen, answer_status;     /* written by the callback (link task) */

#define AT_REST (state == S_IDLE && !ps_stack_on())         /* between two sets of a stack the machine is in IDLE, but nothing else may begin */
#define FIRST_DELAY (ps_stack_place() ? 0 : T_DELAY)        /* DELAY is for the user's press */
#define PHOTOS_TO_COME (set_shots * ps_stack_left())
#define STACK_ON ps_stack_on()

CODE static void enter(u32 s) {
    state = s;
    in_state = 0;
    phase = 0;
    no_room = 0;
    clarity_wait = clarity_idle = 0;
    pc_wait = pc_up = 0;
    move_axis = move_phase = 0;
}

CODE static void mark(u32 shot, u32 what) {
    u32 t = MB->ticks - began;
    if (shot < PS_SHOTS && what < AT_COUNT)
        MB->time[shot][what] = (u16)(t < 0xFFFFu ? t : 0xFFFFu);
}

/* ---------------------------------------------------------------- conditions */

/* sleep (13), power-off (14) and forced power-off (15), pending or already running */
CODE static u32 power_off(void) {
    u8 next = UI_PENDING, now = UI_MODE;
    return (next >= 13 && next <= 15) || (now >= 13 && now <= 15);
}

/* the computer gives the orders now */
CODE static u32 pc_leads(void) {
    return PC_RECORDING == 1 && PC_CAMERA_KEYS == 0;
}

/* Capture One takes the orders for its photo only and gives the camera its keys back right after it (camera, 12-26). So a set that the computer started goes on in the way of the one who
 * has them now: asked for between two photos, with nothing pressed. The photos go to the computer either way */
CODE static void pc_follow(void) {
    if (pc_began && PC_RECORDING == 1 && !keys_down && !shot_due)
        pc_set = PC_CAMERA_KEYS == 0;
}

/* the computer that started the set is not there any more, or took the orders or gave them back in the middle of a photo */
CODE static u32 pc_gone(void) {
    return pc_began && (PC_RECORDING != 1 || (pc_set && !pc_leads()));
}

/* the live view, with nothing pressed: for a set of the computer's its own one */
CODE static u32 live_view(void) {
    u32 at = PC_STATE;
    if (!pc_set)
        return UI_STATE == UI_LIVE;
    return UI_STATE == UI_PC && (at == 0 || at == 4) && PC_REPLY_DUE == 0;
}

/* 0 = a set may start / the next shot may be fired. The codes that can go away by themselves come last. */
CODE static u32 conditions(void) {
    u8 is = IS_MODE, mode = RECORD_MODE;
    if (power_off())             return E_POWER_OFF;
    if (UI_MODE == 4)            return E_PLAYBACK;
    if (mode == 0x2D)            return E_MOVIE;
    if (UI_MODE != 3)            return E_NOT_REC;
    if (mode < 0x21 || mode > 0x24) return E_RECORD_MODE;
    if (CONTINUOUS != 0)         return E_CONTINUOUS;
    if (SELF_TIMER != 0)         return E_SELF_TIMER;
    if (SHUTTER_TYPE != 1)       return E_SHUTTER_TYPE;
    if (is > 2 || (is == 0 && !holding)) return E_IS_OFF;
    if (SHUTTER_STEP == 0xFFFFFFFFu) return E_BULB;
    if (stab_dead)               return E_STAB_DEAD;
    if (SHOT_RUNNING != 0 || IN_FLIGHT != 0) return E_BUSY;     /* first: during a shot the other two can be off as well */
    if (RELEASE_MASKED != 0)     return E_MASKED;
    if (!live_view() || UI_PENDING != 0) return E_SCREEN;
    return E_NONE;
}

CODE static u32 finger_on_button(void) {
    return S1_HELD == 1 || S2_HELD == 1;
}

/* the live view with nothing pressed, the camera's own or the computer's. Not live_view: before a stack that the computer starts pc_set is not there yet, and after it is unplugged the
 * lens still has to go back */
CODE static u32 any_view(void) {
    u32 at = PC_STATE;
    if (pc_leads())
        return UI_STATE == UI_PC && (at == 0 || at == 4) && PC_REPLY_DUE == 0;
    return UI_STATE == UI_LIVE;
}

CODE u32 ps_stack_seen(void) {
    u32 seen = (S1_HELD == 1 ? SEEN_S1 : 0) | (S2_HELD == 1 ? SEEN_S2 : 0);
    if (SHOT_RUNNING != 0)      seen |= SEEN_SHOT;
    if (IN_FLIGHT != 0)         seen |= SEEN_IN_FLIGHT;
    if (REQUESTS != 0)          seen |= SEEN_REQUEST;
    if (state != S_IDLE || mask_ours || mask_soon) seen |= SEEN_SET;
    if (UI_MODE != 3 || UI_PENDING != 0 || RECORD_MODE == 0x2D || !any_view()) seen |= SEEN_NO_VIEW;
    if (power_off())            seen |= SEEN_OFF;
    if (RELEASE_MASKED != 0)    seen |= SEEN_MASKED;
    if (FOCUS_MODE != 0)        seen |= SEEN_AF;
    if (UI_STATE == UI_HALF_PRESS) seen |= SEEN_HALF;       /* a key that a computer presses does not show in S1 and S2 */
    if (UI_STATE == UI_FULL_PRESS) seen |= SEEN_FULL;
    return seen;
}

/* The next shot of an `overlap` set: conditions(), but photos in flight are fine as soon as stock itself would take another one (its test is 0x01fbb164).
 * When its buffers are full RELEASE_READY simply stays 0. */
CODE static u32 conditions_overlap(void) {
    u32 e = conditions();
    if (e != E_BUSY)
        return e;
    if (RELEASE_READY != 1 || MODE_CHANGE_1 == 1 || MODE_CHANGE_2 == 1 || (REQUESTS & ~REQUEST_STILL) != 0)
        return E_BUSY;
    if (VIEW_READY != 1 && IMAGE_REVIEW != REVIEW_OFF)
        return E_BUSY;
    if (RELEASE_MASKED != 0)     return E_MASKED;
    if (!live_view() || UI_PENDING != 0) return E_SCREEN;
    return E_NONE;
}

/* ---------------------------------------------------------------- keys */
enum { K_S1 = 1, K_S2 = 2 };

CODE static i32 key_event(u32 code) {
    u32 ev[14];
    u32 i;
    for (i = 0; i < 14; i++)
        ((volatile u32 *)ev)[i] = 0;
    ev[0] = code;                           /* 7 = S1, 8 = S2, + 0x800 = released */
    return KEY_EVENT(ev);
}


/* In the computer's live view the camera takes no photo (PC_STATE 0x0E). Capture One switches it off for its own photo and then asks for it again, ten times a second, while the camera answers
 * "busy"; it fetches the photos meanwhile. So while its set runs the answer stays "busy" (the hook of 0x01fc19fc, "may the live view begin"), and the first question after the set brings the
 * view back. Never switch a running view off for it: a picture it asks for in that moment is refused, and then it does not talk to the camera any more (its log, 12-26) */
CODE u32 ps_pc_view_waits(void) {
    return pc_began;
}

CODE static void watch_pc_view(void) {
    pc_view = pc_began && pc_leads() && PC_LIVE_VIEW ? pc_view + 1 : 0;
}

/* what the USB task does for a release from the computer (0x02264708): the action, then the event. Stock answers the computer after each; nobody waits for the answer to one
 * of ours, and then stock drops it (0x022631a8, 0x02263210) */
CODE static i32 pc_action(enum pc action) {
    PC_ACTION = (u16)action;
    __asm__ volatile("dmb" ::: "memory");
    return key_event(PC_EVENT);
}

/* keys_release for a set of the computer's. PC_RELEASE takes the half press back by itself. When it did not (refused, or the set stops between the two) the half press is still
 * there and PC_S1_UP ends it; in any other state that would be an error. Waits at most T_PC_UP for stock to be done, in the ticks of the caller */
CODE static u32 pc_release(void) {
    u32 pending = PC_HALF_PRESS || (REQUESTS & REQUEST_S1) != 0;
    if (!keys_down)
        return 1;
    if (!power_off() && pending) {
        if (((keys_down & K_S2) || !PC_HALF_PRESS) && ++pc_up < T_PC_UP)
            return 0;
        if (PC_HALF_PRESS && pc_action(PC_S1_UP) < 0 && ++pc_up < 2 * T_PC_UP)
            return 0;
    }
    keys_down = 0;
    return 1;
}

/* the only place that presses a key; 0 = pressed, else an error code */
CODE static u32 key_press(u32 key) {
    if (power_off())
        return E_POWER_OFF;
    if (pc_set) {
        if (!pc_leads())
            return E_PC_GONE;
        if (pc_action(key == K_S2 ? PC_RELEASE : PC_S1) < 0)
            return E_KEY_QUEUE;
        keys_down |= key;
        return E_NONE;
    }
    if (key_event(key == K_S2 ? 8 : 7) < 0)
        return E_KEY_QUEUE;
    keys_down |= key;
    return E_NONE;
}

/* the only place that releases keys: what we pressed, S2 before S1. When the queue is full the key stays in keys_down and the next tick tries
 * again. Returns 1 when nothing is held any more. Allowed during a power-off. */
CODE static u32 keys_release(void) {
    if (pc_set)
        return pc_release();
    if (keys_down & K_S2) {
        if (key_event(0x808) < 0)
            return 0;
        keys_down &= ~(u32)K_S2;
    }
    if (keys_down & K_S1) {
        if (key_event(0x807) < 0)
            return 0;
        keys_down &= ~(u32)K_S1;
    }
    return 1;
}

/* ---------------------------------------------------------------- stabilizer */

/* called by the stock link task when a command was answered: only note it */
CODE void ps_answer(u32 status) {
    answer_status = status;
    __asm__ volatile("dmb" ::: "memory");
    answer_seen = 1;
}
void ps_answer_cb(void);
FM_ALIGNED_CALLBACK(ps_answer_cb, ps_answer)

enum { SEND_SELECT, SEND_VALUE, SEND_MODE };
#define MODE_OFF  0                         /* the only two modes that may be sent */
#define MODE_HOLD 2

/* the only place that sends a stabilizer command: axis 0 or 1, value within +-PS_LIMIT of the centre, mode 0 or 2, one command at a time, never after
 * a missing answer, never during a power-off. SEND_MODE: value = the mode, axis = 0. Returns 0 = sent, else an error code. */
CODE static u32 stab_send(u32 what, u32 axis, i32 value) {
    if (what > SEND_MODE || axis > 1 || value < -PS_LIMIT || value > PS_LIMIT)
        return E_STAB_REFUSED;
    if (what == SEND_MODE && value != MODE_OFF && value != MODE_HOLD)
        return E_STAB_REFUSED;
    if (stab_dead || stab_out)
        return E_STAB_REFUSED;
    if (power_off())
        return E_POWER_OFF;
    answer_seen = 0;
    stab_out = 1;
    stab_wait = 0;
    MB->stab_status = 0;
    __asm__ volatile("dmb" ::: "memory");
    if (what == SEND_MODE) {
        u8 mode[4];
        mode[0] = (u8)value;
        mode[1] = mode[2] = mode[3] = 0;
        STAB_MODE(mode, ps_answer_cb);
    } else if (what == SEND_VALUE) {
        u16 v = (u16)(0x8000 + value);
        stab_at[axis] = UNKNOWN;
        STAB_VALUE(&v, ps_answer_cb);
    } else {
        u8 sel[4];
        sel[0] = axis == 0;                 /* axis 0 (vertical) is selected with 1, axis 1 (horizontal) with 0 */
        sel[1] = sel[2] = sel[3] = 0;
        STAB_SELECT(sel, ps_answer_cb);
    }
    return E_NONE;
}

/* called every tick, in every state: takes the answer of the command that is out, or gives up on it (and on the stabilizer) */
CODE static void stab_poll(void) {
    if (!stab_out)
        return;
    if (answer_seen) {
        __asm__ volatile("dmb" ::: "memory");
        MB->stab_status = 0x100u | (answer_status & 0xFFu);
        stab_out = 0;
    } else if (++stab_wait >= T_COMMAND) {
        stab_dead = 1;
        stab_out = 0;
    }
}

/* Both axes to their values, one command after the other: select, answer, value, answer. all = 1 sends both axes in any case (shot 1 of every set, and
 * CENTRE); all = 0 leaves out an axis that is already there according to stab_at. Called every tick until *done is set or an error code comes back. */
CODE static u32 move_run(i32 v0, i32 v1, u32 all, u32 *done) {
    u32 err;
    i32 value;
    if (stab_dead)
        return E_STAB_NO_ANSWER;
    if (stab_out)
        return E_NONE;
    if (move_phase != 0 && answer_status != 0)
        return E_STAB_STATUS;
    if (move_phase == 2) {                  /* the value was taken */
        stab_at[move_axis] = move_axis ? v1 : v0;
        move_axis++;
        move_phase = 0;
    }
    if (move_phase == 0) {
        if (move_axis == 0 && !all && stab_at[0] == v0)
            move_axis = 1;
        if (move_axis == 1 && !all && stab_at[1] == v1)
            move_axis = 2;
        if (move_axis > 1) {
            *done = 1;
            return E_NONE;
        }
    }
    value = move_axis ? v1 : v0;
    err = stab_send(move_phase == 1 ? SEND_VALUE : SEND_SELECT, move_axis, value);
    if (err == E_NONE)
        move_phase++;
    return err;
}

/* The mode command and its answer; uses `phase` 0 and 1 of the state that calls it. Called every tick until *done is set or an error code comes back.
 * MODE_HOLD goes out only while IS MODE is off, so it never replaces a mode the menu has set. */
CODE static u32 mode_run(i32 mode, u32 *done) {
    u32 err;
    if (stab_dead)
        return E_HOLD_NO_ANSWER;
    if (stab_out)
        return E_NONE;
    if (phase != 0) {
        if (answer_status != 0)
            return E_HOLD_STATUS;
        *done = 1;
        return E_NONE;
    }
    if (mode == MODE_HOLD && IS_MODE != 0)
        return E_IS_CHANGED;
    err = stab_send(SEND_MODE, 0, mode);
    if (err == E_NONE) {
        phase = 1;
        begun = 1;
        unhold_due = mode == MODE_HOLD;
    }
    return err;
}

/* ---------------------------------------------------------------- the ADV. position of the drive dial */

/* IDLE only. Makes the ADV. row of the scanner table report "S" (or "ADV." again). The byte is changed only when it holds one of these two
 * values; clearing the row's state makes the scanner report the dial again, so the change also counts when the dial is already there. */
CODE static void adv_apply(void) {
    u8 want = adv_wanted ? KEY_IS_S : KEY_IS_ADV, now = ADV_KEY;
    if (adv_state == ADV_FAILED)
        return;
    if (now != want) {
        if (now != KEY_IS_ADV && now != KEY_IS_S) {
            if (++adv_wait >= T_ADV_WAIT) {
                adv_state = ADV_FAILED;
                MB->error = E_ADV_BYTE;
            }
            return;
        }
        ADV_KEY = want;
        if (DIAL_ADV == 1)
            DIAL_ADV = 0;
    }
    adv_state = adv_wanted ? ADV_ON : ADV_OFF;
}

CODE static void start_use(u32 choice) {
    u32 hdr = choice == FM_PixelShift_HDR;
    dial_row = hdr ? ROW_HDR : ROW_ADV;
    dial_key = hdr ? 0x70u : 0x71u;
    adv_wanted = hdr || choice == FM_PixelShift_ADV;
    adv_state = ADV_WAIT;
    adv_wait = 0;
    start = choice;
}

/* IDLE only. Another PIXEL SHIFT START was chosen: the old position is stock's again, then adv_apply takes the new one. Both make the scanner report the dial again when it
 * stands there. Not before the menu is closed and the live view is back, with nothing pressed and no photo in flight */
CODE static void take_start(void) {
    u32 choice = ps_start_choice();
    if (choice == start || UI_MODE != 3 || UI_PENDING != 0 || UI_STATE != UI_LIVE || mask_ours || finger_on_button() || SHOT_RUNNING != 0 || IN_FLIGHT != 0)
        return;
    adv_wanted = 0;
    adv_apply();
    start_use(choice);
}

/* ---------------------------------------------------------------- Clarity */

/* Clarity makes the camera wait with the next photo until the last one is developed and stored (2.3 s instead of 1.1 s per photo on the camera), and it only
 * changes the JPEGs. So its three copies are 0 for the photos of a set. The setting itself stays.
 *
 * Stock puts the setting back into the copies. Its UI compares its own copy with the setting at most of its events (0x0202a998); when they differ and it has no
 * request out, it sends itself event 0xa0c2, and that sends all settings to the pipeline again (0x01f118a8). The usual ones: about 0.3 s after S1 was released
 * without a photo (the press on ADV. that starts a set), and when the last photo in flight is stored. While a photo or a half press is out it does not. So the
 * copies are looked at again right in front of S1 of every photo.
 *
 * When may a copy change from 5 to 0? Stock takes a buffer for Clarity at the photo's request (0x021dac08) and gives it back when the last photo in flight is
 * done (0x021dacb4), both only when the first copy is not 0 at that moment. A 0 written in between loses the buffer. With `overlap` that is NOT after the
 * exposure: RELEASE_READY is 1 and FIRE goes on while the buffer is still out. So never while a photo is in flight, but only when all of this holds: no photo
 * runs, none is in flight, stock has no request out (it has one for a photo from before the buffer is taken until after it is back), for 0.2 s; and our keys are
 * up. FIRE waits for that when the copies are not 0. The other way round, 0 to 5, is harmless: giving back a buffer that was never taken does nothing. */
CODE static u32 no_photo(void) {
    return SHOT_RUNNING == 0 && IN_FLIGHT == 0;
}

CODE static u32 clarity_copies(void) {
    return CLARITY_JPEG | (u32)CLARITY_VIEW << 8 | (u32)CLARITY_UI << 16;
}

/* every tick */
CODE static void watch_clarity(void) {
    u32 now = clarity_copies();
    clarity_calm = now == clarity_seen && no_photo() && REQUESTS == 0 ? clarity_calm + 1 : 0;
    clarity_seen = now;
}

/* every tick without a set, and at CHECK, until it is done: a copy that is still 0 gets what the menu says now. A copy that stock has filled again is right */
CODE static void clarity_back(void) {
    u8 value = (u8)clarity_was, menu = CLARITY_MENU;
    if (value == 0 || !no_photo())
        return;
    if (menu <= 10)
        value = (u8)(menu - 5);
    if (CLARITY_JPEG == 0) CLARITY_JPEG = value;
    if (CLARITY_VIEW == 0) CLARITY_VIEW = value;
    if (CLARITY_UI == 0)   CLARITY_UI = value;
    clarity_was = 0;
}

/* at CHECK (nothing runs): what is there? When the copies are not what we know, Clarity stays as it is in the whole set */
CODE static void clarity_look(void) {
    clarity_back();                         /* when a photo was in flight since the end of the last set */
    clarity_set = CLARITY_JPEG;
    if (clarity_left != LEFT_NOT)
        return;
    if (clarity_copies() == 0)
        clarity_left = LEFT_ZERO;
    else if (clarity_copies() != clarity_set * 0x10101u || REC_INPUT != REC_INPUT_AT)
        clarity_left = LEFT_UNKNOWN;
}

/* the only place that writes the 0. All three together, and only from the value the set began with. 1 = done */
CODE static u32 clarity_zero(void) {
    if (clarity_left != LEFT_NOT || clarity_calm < T_CLARITY_CALM || keys_down || !no_photo() || REQUESTS != 0)
        return 0;
    if (clarity_copies() != clarity_set * 0x10101u || REC_INPUT != REC_INPUT_AT)
        return 0;
    if (clarity_was != 0 && clarity_again < 0xFFu)
        clarity_again++;
    clarity_was = clarity_set;
    clarity_changed = 1;
    CLARITY_JPEG = 0;
    CLARITY_VIEW = 0;
    CLARITY_UI = 0;
    return 1;
}

/* FIRE, right in front of S1. 1 = go: Clarity is off, or it stays on for the rest of the set; 0 = ask again in the next tick. With nothing in flight it wants
 * the quiet 0.2 s also when the copies are 0: stock may just have decided to put the setting back. With photos in flight stock does not do that, and a set that
 * overlaps loses no time here. Has its own limits: its ticks do not count for the ones of FIRE. With Clarity on stock takes no other photo before the last one is
 * stored anyway, so waiting for that loses nothing */
CODE static u32 clarity_ready(void) {
    u32 now = clarity_copies();
    if (clarity_left != LEFT_NOT || (now == 0 && !no_photo()))
        return 1;
    if (clarity_calm >= T_CLARITY_CALM) {
        if (now == 0 || clarity_zero())
            return 1;
        if (now == (now & 0xFFu) * 0x10101u && (now & 0xFFu) != clarity_set) {
            clarity_left = LEFT_CHANGED;    /* the user has set another value: that one counts */
            return 1;
        }
    }
    in_state--;
    clarity_idle += no_photo();
    if (++clarity_wait < T_CLARITY_BUSY && clarity_idle < T_CLARITY_IDLE)
        return 0;
    clarity_left = LEFT_BUSY;
    return 1;
}

/* ---------------------------------------------------------------- a set: begin, stop, finish */

/* bits 0..27 of the words `set` and `dial_set`; 2 is the number of the pattern in the tests */
#define SET_WORD (PS_SHOTS | 2u << 8 | T_SETTLE << 16 | (u32)HOLD_EACH << 24 | (u32)FIRE_OVERLAP << 26)

/* by: enum press */
CODE static void set_begin(u32 by) {
    volatile struct record *m = MB;
    u32 i, k, is = IS_MODE;
    fire = FIRE_OVERLAP;
    settle = T_SETTLE;
    hold = HOLD_EACH;
    holding = is == 0;
    unhold_due = 0;
    static const u8 seconds[] = {0, 1, 2, 5, 15};
    i = ps_chosen.interval;
    interval = i < sizeof(seconds) ? SEC(seconds[i]) : 0;
    by_dial = by == PRESS_HIDDEN || by == PRESS_PHOTO;
    start_dial = 0;
    for (i = 0; by == PRESS_BUTTON && i < DIAL_ROWS; i++)
        if (R8(DIAL_STATE(i)) == 1)
            start_dial = DIAL_STATE(i);
    pc_set = pc_began = by == PRESS_PC;
    by_dial |= pc_set;
    pressed = by;
    no_stack = 0;
    clarity_left = LEFT_NOT;
    clarity_changed = clarity_again = clarity_photos = clarity_set = 0;
    set_shots = PS_SHOTS;
    began = m->ticks;
    step = 0;
    begun = 0;
    quiet = held = 0;
    shot_due = store_due = 0;
    lost_stop = freed = 0;
    m->error = E_NONE;
    m->shots = 0;
    m->asked = 0;
    m->set = SET_WORD | (is < 15 ? is : 15) << 28;
    for (i = 0; i < PS_SHOTS; i++)
        for (k = 0; k < AT_COUNT; k++)
            m->time[i][k] = 0;
    enter(S_WAIT);
}

/* the next set begins a stack, if FOCUS STACK says so */
CODE static void arm_stack(void) {
    static const u8 places[] = {0, 2, 3, 5, 10, 15, 20, 30};
    static const u16 tenths[] = {2, 5, 10, 20, 50, 100, 200, 500};
    u32 i = ps_chosen.stack, k = ps_chosen.stack_step;
    if (i < sizeof(places) && k < sizeof(tenths) / 2)
        ps_stack_arm(places[i], tenths[k]);
    if (i == FM_PixelShift_NEAR_FAR)
        ps_stack_arm_points();
}

/* a set started by the shutter button on ADV. */
CODE static void set_begin_dial(u32 by) {
    arm_stack();
    set_begin(by);
}

/* back to IDLE; the keys are released and no command is out */
CODE static void set_finish(void) {
    pc_late = pc_set && shot_due ? T_PC_LATE : 0;
    if (!ps_stack_on())                     /* else ps_set_all_over does it: conditions() between two sets has to look at the computer's live view */
        pc_set = pc_began = 0;
    shot_due = 0;
    label_left = MB->error == E_NONE ? T_LABEL_OK : T_LABEL_STOP;
    enter(S_IDLE);
}

/* the way out of every state: the first reason counts */
CODE static void set_stop(u32 error) {
    if (error == E_SCREEN && pc_set && PC_LIVE_VIEW)
        error = E_PC_VIEW;
    if (MB->error == E_NONE)
        MB->error = error;
    quiet = 0;
    enter(S_STOP);
}

/* ---------------------------------------------------------------- one function per state */

/* The user's own photo is being taken and stored, and the finger is still on the button (while S1 is held the UI is not in its plain live view, so
 * CHECK has to come later). Limits: 60 s in all, 10 s for the finger after the photo, 5 s for the live view after that. When the time is up CHECK
 * names the reason. */
CODE static void do_wait(void) {
    u32 e = conditions(), finger = finger_on_button();
    if (SHOT_RUNNING != 0 && pressed == PRESS_HIDDEN)
        pressed = PRESS_PHOTO;              /* the press was faster than the mask: it took a normal photo after all */
    held = finger && e != E_BUSY ? held + 1 : 0;
    quiet = finger || e == E_BUSY ? 0 : quiet + 1;
    if (pc_set && quiet < T_PC_ROOM && IS_PASSING(e) && in_state < T_STORE)
        return;                             /* the program on the computer may still be busy with its photo */
    if (held >= T_FINGER)
        set_stop(E_KEY_HELD);
    else if ((!finger && !IS_PASSING(e)) || quiet >= T_READY || in_state >= T_STORE)
        enter(S_CHECK);
}

/* what would end a set in the middle: E_NONE = nothing we are sure of. Only the count of RAW photos in slot 1 is known, so the card counts when RAW is recorded and slot 2 is
 * empty (with a card there, what happens depends on the menu), and with a computer when the photos go on the card too. RAW + JPEG needs more room than this: the margin of 2 */
CODE static u32 worth_starting(void) {
    u32 battery = BATTERY, quality = QUALITY;
    if (battery >= 4 && battery <= 6)
        return E_BATTERY;
    if ((quality == 1 || quality == 2) && CARD_1_THERE && CARD_2_ABSENT && (PC_RECORDING != 1 || PC_CARD == 1) && CARD_LEFT < PHOTOS_TO_COME + 2)
        return E_CARD_FULL;
    return E_NONE;
}

CODE static void do_check(void) {
    u32 e = conditions();
    if (pc_set && PC_LIVE_VIEW)             /* watch_pc_view */
        return;
    if ((e == E_NONE || IS_PASSING(e)) && !ps_stack_ready())
        return;                             /* the lens is not back from the half press yet */
    if (e == E_NONE && no_stack)
        e = E_NO_STACK;
    if (e == E_NONE)
        e = ps_stack_points();
    if (e == E_NONE)
        e = worth_starting();
    if (e == E_NONE && ps_stack_goes_first()) {
        enter(S_IDLE);                      /* nothing has been sent yet; ps_set_again comes when the lens is at the first position */
        return;
    }
    if (e == E_NONE)
        e = ps_stack_check();
    if (e != E_NONE) {
        MB->error = e;
        set_finish();
        return;
    }
    MB->sets = MB->sets + 1;
    first_request = STILL_REQUEST;
    clarity_look();
    enter(S_DELAY);
}

CODE static void do_delay(void) {
    u32 held = finger_on_button(), busy = SHOT_RUNNING || IN_FLIGHT;
    if (pc_set && PC_LIVE_VIEW)             /* watch_pc_view */
        return;
    if (in_state >= FIRST_DELAY && !held && !busy) {
        clarity_zero();                     /* not at CHECK: stock would put it back when it has taken the release of the user's S1. FIRE looks again */
        begun = !holding;                   /* else from the first mode command on: before it there is nothing to centre */
        enter(holding ? S_HOLD : S_MOVE);
    } else if (in_state >= T_DELAY_MAX)
        set_stop(held ? E_KEY_HELD : E_BUSY);
}

/* `hold`: the mode command, its answer, then one settle time (phase 2) */
CODE static void do_hold(void) {
    u32 done = 0, e = E_NONE;
    if (phase == 2) {
        if (in_state >= settle)
            enter(S_MOVE);
        return;
    }
    e = mode_run(MODE_HOLD, &done);
    if (e != E_NONE)
        set_stop(e);
    else if (done) {
        phase = 2;
        in_state = 0;
    }
}

/* Shot 1 always sends both axes: nobody knows that a position we never commanded is 0x8000, so stab_at does not count there. HOLD_EACH: the mode
 * command comes first (phase 2 = answered), also when no axis changes */
CODE static void do_move(void) {
    u32 done = 0, e;
    if (holding && hold == HOLD_EACH && phase != 2) {
        e = mode_run(MODE_HOLD, &done);
        if (e != E_NONE)
            set_stop(e);
        else if (done)
            phase = 2;
        return;
    }
    e = move_run(ps_pattern[step][0], ps_pattern[step][1], step == 0, &done);
    if (e != E_NONE)
        set_stop(e);
    else if (done) {
        mark(step, AT_MOVED);
        enter(S_SETTLE);
    }
}

CODE static u32 pause(void) {
    return step != 0 ? interval : 0;
}

/* The settle time, then PIXEL SHIFT INTERVAL. The pause can be long, so what FIRE would refuse for good ends the set at once here, and so does the menu */
CODE static void do_settle(void) {
    u32 e;
    if (in_state >= settle + pause()) {
        enter(S_FIRE);
        return;
    }
    if (in_state < settle || pause() == 0)
        return;
    e = conditions();
    if (e != E_NONE && !IS_PASSING(e))
        set_stop(e);
    else if (UI_STATE == UI_MENU)
        set_stop(E_SCREEN);
}

/* phase 0: wait until the camera is ready, then S1. 1: 200 ms later S2. 2: wait until the shot is accepted, then release both. With `overlap` the time
 * without room for another photo has its own limit, and does not count for the other one */
CODE static void do_fire(void) {
    u32 e = E_NONE, limit;
    if (phase == 0) {
        if (PC_RECORDING == 1 && PC_ROOM == 0) {    /* its own limit; these ticks do not count for the others */
            in_state--;
            if (++pc_wait >= T_PC_ROOM)
                set_stop(E_PC_ROOM);
            return;
        }
        if (pc_set && PC_LIVE_VIEW) {       /* the set ends after T_PC_VIEW */
            in_state--;
            return;
        }
        e = fire == FIRE_OVERLAP ? conditions_overlap() : conditions();
        if ((e == E_NONE || IS_PASSING(e)) && finger_on_button())
            e = E_KEY_HELD;
        if (e == E_NONE && (REQUESTS & (REQUEST_S1 | REQUEST_S1_UP)) != 0)
            e = E_KEY_HELD;                 /* the finger has just let go and stock is not done with that: it would ignore our S1 */
        if (e == E_BUSY && fire == FIRE_OVERLAP) {
            if (++no_room < T_ROOM)
                return;
            e = E_NO_ROOM;
        } else if (IS_PASSING(e)) {
            limit = e == E_BUSY && fire == FIRE_EXPOSED ? T_STORE : T_READY;        /* "exposed": the last photo is stored during this wait */
            if (in_state - no_room < limit)
                return;
        }
        if (e == E_NONE && (focus == FOCUS_WANTED || focus == FOCUS_ASKED)) {      /* not longer than T_LOCK */
            in_state--;
            return;
        }
        if (e == E_NONE && !clarity_ready())
            return;
        if (e == E_NONE)
            e = key_press(K_S1);
        if (e == E_NONE) {
            phase = 1;
            in_state = 0;
        }
    } else if (phase == 1) {
        if (in_state < T_HALF_PRESS)
            return;
        /* A release before the half press is over is refused. Stock can answer the computer while the lens is still on its way to the stopped-down aperture's focus: its request says more */
        if (pc_set && PC_LIVE_VIEW && (REQUESTS & REQUEST_S1) == 0) {      /* the program was faster than our half press, which stock has refused then: once more */
            keys_down = 0;
            phase = 0;
            in_state = 0;
            return;
        }
        if (pc_set && !(PC_HALF_PRESS && PC_REPLY_DUE == 0 && (REQUESTS & REQUEST_S1) == 0)) {
            if (in_state >= T_PC_FOCUS)
                set_stop(E_NOT_ACCEPTED);
            return;
        }
        last_request = STILL_REQUEST;
        e = key_press(K_S2);
        if (e == E_NONE) {
            shot_due = 1;
            exposed_low = 0;
            mark(step, AT_S2);
            phase = 2;
            in_state = 0;
        }
    } else if (!shot_due) {
        if (keys_release())
            enter(S_TAKEN);
        else if (in_state >= T_ACCEPT)
            e = E_KEY_QUEUE;
    } else if (in_state >= T_ACCEPT)
        e = E_NOT_ACCEPTED;
    if (e != E_NONE)
        set_stop(e);
}

CODE static void next_shot(void) {
    step++;
    enter(step < set_shots ? S_MOVE : S_CENTRE);
}

CODE static void do_taken(void) {
    if (SHOT_EXPOSED == 0)
        exposed_low = 1;                    /* so that a flag left over from the last shot does not count */
    if ((exposed_low && SHOT_EXPOSED != 0) || SHOT_RUNNING == 0) {
        mark(step, AT_OVER);
        if (step == 0 && set_shots > 1 && !pc_set && FOCUS_MODE != 0 && FOCUS_LOCK != 2 && focus == FOCUS_FREE) {
            focus = FOCUS_WANTED;           /* photo 1 has focused. Locked already: the user's own lock, which stays */
            focus_ticks = 0;
        }
        if (fire != FIRE_STORED && step + 1 < set_shots)
            next_shot();
        else
            enter(S_STORED);
    } else if (in_state >= T_OVER)
        set_stop(E_NOT_OVER);
}

/* 1 = storing the photos in flight takes too long: none was finished for T_STORE, or the whole state lasts too long */
CODE static u32 storing_stuck(void) {
    return in_state >= T_STORE_ALL || (in_state >= T_STORE && flight_same >= T_STORE);
}

/* stored: every photo. exposed, overlap: only the last one, with everything that is still in flight */
CODE static void do_stored(void) {
    if (!store_due)
        next_shot();
    else if (fire == FIRE_OVERLAP) {
        if (storing_stuck()) {              /* all photos are taken: only the sensor is left to do */
            MB->error = E_NOT_ALL_STORED;
            enter(S_CENTRE);
        }
    } else if (in_state >= T_STORE)
        set_stop(E_NOT_STORED);
}

/* release the keys, wait for the answer of a command that is out, let a running shot end, then centre (once) */
CODE static void do_stop(void) {
    u32 calm = shot_due ? T_ACCEPT : T_QUIET;       /* S2 went out but nothing was accepted yet: it may still come */
    if (!keys_release())
        return;
    if (power_off()) {
        set_finish();
        return;
    }
    if (stab_out)
        return;
    quiet = SHOT_RUNNING || IN_FLIGHT ? 0 : quiet + 1;
    if (begun && quiet < calm && !storing_stuck())
        return;
    if (!begun || stab_dead)
        set_finish();
    else
        enter(S_CENTRE);
}

CODE static void do_centre(void) {
    u32 done = 0, e = move_run(0, 0, 1, &done);
    if (e != E_NONE && MB->error == E_NONE)
        MB->error = e;
    if ((e != E_NONE || done) && keys_release()) {
        if (unhold_due)
            enter(S_UNHOLD);
        else
            set_finish();
    }
}

/* The last step of every set that sent MODE_HOLD, however it ended: switch the stabilizer off again. Not when IS MODE is on by now: then the stock code
 * has already set the mode it should have. Not possible after a missing answer or during a power-off (stab_send). */
CODE static void do_unhold(void) {
    u32 done = 0, e = E_NONE;
    if (phase == 0 && IS_MODE != 0)
        done = 1;
    else
        e = mode_run(MODE_OFF, &done);
    if (e != E_NONE && MB->error == E_NONE)
        MB->error = e;
    if (e != E_NONE || done)
        set_finish();
}

/* ---------------------------------------------------------------- every tick */

/* The release mask: with it set, S1 and S2 do what they do, but no photo is taken. It is stock's own byte for a press that closes one of its
 * screens, and stock takes it back when S1 is released. We write 1 at most once per press and 0 only while our 1 is still there. */
CODE static void mask_set(void) {
    RELEASE_MASKED = 1;
    mask_ours = 1;
    mask_up = 0;
}

CODE static void mask_clear(u32 *count) {
    RELEASE_MASKED = 0;
    mask_ours = 0;
    if (*count < 0xFFu)
        *count = *count + 1;
}

CODE static u32 dial_ready(void) {
    return adv_state == ADV_ON && DIAL_ADV == 1;
}

/* While the mask is ours: is it still wanted? Every way out ends with 0 here or in stock: S1 released (stock, else we after T_UNMASK); the dial turned
 * away, playback, movie mode, another mode on its way, a menu, a changed setting, a power-off: we, at once. */
CODE static void mask_watch(u32 s1) {
    u32 e;
    if (!mask_ours)
        return;
    if (RELEASE_MASKED == 0) {
        mask_ours = 0;
        return;
    }
    e = conditions();
    if ((!dial_ready() && !STACK_ON) || (e != E_NONE && !IS_PASSING(e)) || UI_PENDING != 0 || UI_STATE == UI_MENU) {
        mask_clear(&mask_early);
        return;
    }
    if (!s1 || mask_up)                     /* counts from the first release on, also through a second press */
        if (++mask_up >= T_UNMASK)
            mask_clear(&mask_late);
}

/* The button on ADV. S1 goes down where a set could begin: mask the release, so that the full press takes no photo of its own; but only when stock has taken
 * the half press (it sent its request, or shows it). With the mask set before that, stock ignores the half press too: no focus, no exposure reading, and the
 * menu can open. S2 goes down while the mask is ours: the set begins (WAIT: the finger is still on the button). S2 before the mask: stock takes a normal
 * photo, and that photo starts the set (watch_shots). */
CODE static void watch_press(void) {
    u32 s1 = S1_HELD == 1, s2 = S2_HELD == 1, e = E_NONE;
    mask_watch(s1);
    if (ps_focus_busy() || (state == S_IDLE && ps_stack_on())) {        /* the release is masked for the focus, or stack.c looks at the button: this press starts nothing */
        press_ready = mask_soon = 0;
        s1_was = s1;
        s2_was = s2;
        return;
    }
    if (state == S_IDLE) {
        holding = IS_MODE == 0;             /* for conditions(): IS MODE may be off, a set holds the sensor by itself then */
        e = conditions();
        if (!s1 && !s2)
            press_ready = dial_ready() && e == E_NONE;
        else if (s1 && !s1_was && !s2 && press_ready)
            mask_soon = 1;
        else if (s2 && !s2_was && mask_ours)
            set_begin_dial(PRESS_HIDDEN);
    }
    if (mask_soon) {
        if (state != S_IDLE || !s1 || s2 || !dial_ready() || (e != E_NONE && e != E_SCREEN) || UI_PENDING != 0 || UI_STATE == UI_MENU)
            mask_soon = 0;                  /* E_SCREEN: the UI already shows the half press */
        else if ((REQUESTS & REQUEST_S1) != 0 || UI_STATE == UI_HALF_PRESS || mask_soon > T_S1_TAKEN) {
            mask_soon = 0;
            mask_set();
        } else
            mask_soon++;
    }
    s1_was = s1;
    s2_was = s2;
}

/* Is the photo of our S2 being taken now? stored, exposed: the rising edge of "a shot is running". overlap: that flag does not fall between two photos, so:
 * stock began another photo since our S2 (its own count), it runs, and RELEASE_READY fell for it. That holds from the acceptance to the end of the readout. */
CODE static u32 shot_accepted(u32 running) {
    if (fire != FIRE_OVERLAP)
        return running && !was_running;
    return running && STILL_REQUEST != last_request && RELEASE_READY == 0;
}

/* Photos without a finger on the button that start a set, or say why not. The computer's: with the computer in charge no key takes one, so it is the one it has asked for, unless
 * it comes so soon after a set whose last release seemed lost. The self-timer's: it is over first, then the set begins and CHECK names the reason (the timer is still on) */
CODE static void watch_other_photos(u32 running, u32 in_flight) {
    u32 pc = pc_leads();
    if (pc_late)
        pc_late--;
    if (!AT_REST || !dial_ready())
        timer_photo = 0;
    else if (running && !was_running) {
        if (SELF_TIMER != 0)
            timer_photo = pc || (s2_known && MB->ticks - s2_time <= T_TIMER);
        else if (pc && !pc_late)
            set_begin_dial(PRESS_PC);
    } else if (timer_photo && !running && in_flight == 0) {
        timer_photo = 0;
        if (SELF_TIMER != 0)
            set_begin_dial(pc ? PRESS_PC : PRESS_PHOTO);
    }
}

/* The focus of a set with autofocus: locked after photo 1 has focused, free after the set, however it ended; not during a power-off. The events are those of a button with AF LOCK
 * ONLY. When the menu's AE/AF LOCK MODE is the on/off switch, letting go of the button does nothing and a second press ends the lock: AGAIN and LAST. No lock within T_LOCK: the
 * set goes on without it. One event per step; what is waited for has a limit, except a menu or playback the user is in: a lock that is still there is taken back after it */
CODE static void watch_focus(void) {
    u32 at_rest = UI_MODE == 3 && UI_PENDING == 0 && UI_STATE == UI_LIVE;
    if (focus == FOCUS_FREE)
        return;
    if (power_off()) {
        focus = FOCUS_FREE;
        return;
    }
    if (state == S_IDLE && focus <= FOCUS_OURS)
        focus = focus == FOCUS_WANTED ? FOCUS_FREE : FOCUS_LET_GO;
    if (focus == FOCUS_WANTED) {
        if (keys_down || conditions_overlap() != E_NONE)
            return;                         /* stock ignores the key until it would take another photo. FIRE waits for the same and has the limits */
        if (key_event(KEY_FOCUS) >= 0) {
            focus = FOCUS_ASKED;
            focus_ticks = 0;
        } else if (++focus_ticks >= T_LOCK)
            focus = FOCUS_FREE;
    } else if (focus == FOCUS_ASKED) {
        if (FOCUS_LOCK == 2)
            focus = FOCUS_OURS;
        else if (++focus_ticks >= T_LOCK)
            focus = FOCUS_LET_GO;
    } else if (focus == FOCUS_LET_GO || focus == FOCUS_LAST) {
        if (key_event(KEY_FOCUS | 0x800u) < 0)
            return;
        focus = focus == FOCUS_LET_GO ? FOCUS_CHECK : FOCUS_FREE;
        focus_ticks = 0;
    } else if (focus == FOCUS_CHECK && at_rest) {
        if (++focus_ticks >= T_LOCK_GONE)
            focus = FOCUS_LOCK == 2 ? FOCUS_AGAIN : FOCUS_FREE;
    } else if (focus == FOCUS_AGAIN && at_rest) {
        if (key_event(KEY_FOCUS) >= 0)
            focus = FOCUS_LAST;
    }
}

/* our shots: accepted, stored. The user's own photo on ADV. (a press that was faster than the mask) starts a set */
CODE static void watch_shots(void) {
    u32 running = SHOT_RUNNING != 0, now = MB->ticks, in_flight = IN_FLIGHT;
    flight_same = in_flight == flight ? flight_same + 1 : 0;
    flight = in_flight;
    if (S2_HELD == 1) {
        s2_time = now;
        s2_known = 1;
    }
    if (shot_due) {
        if (shot_accepted(running)) {
            shot_due = 0;
            store_due = step + 1;
            exposed_low = fire == FIRE_OVERLAP;     /* the flag fell together with RELEASE_READY: from now on a 1 is this photo's */
            MB->shots = MB->shots + 1;
            clarity_photos += CLARITY_JPEG != 0;    /* it cannot have become 0 since S1 */
            mark(step, AT_ACCEPTED);
        }
    } else if (running && !was_running && AT_REST && dial_ready() && s2_known && now - s2_time <= T_S2_RECENT)
    {
        if (SELF_TIMER == 0 && !pc_leads())     /* else watch_other_photos */
            set_begin_dial(PRESS_PHOTO);
    }
    watch_other_photos(running, in_flight);
    was_running = running;
    if (store_due && !running && in_flight == 0) {
        mark(store_due - 1, AT_STORED);
        store_due = 0;
    }
}

/* A race in stock that ends with a photo that is never over and a camera that takes no other one.
 *
 * For every photo stock starts a second transfer next to the RAW's: the reduced picture. It would run on frame after frame; the live-view task starts it at the
 * first sensor frame of the photo (0x02427c78), and the sensor task tells it to stop at the next one (0x024255e8), about 10 ms later at short exposures.
 * When the live-view task is late, the stop comes first and does nothing. Then the transfer never stops, and the sensor task waits for its end without a limit
 * (0x023fd9a4). Late it is while stock cleans the caches of all four cores for photos in flight: seen in the emulator with this mod's `overlap`, in about 1 of 150
 * photos; the shutter button alone, without the mod, came close to it there.
 *
 * In that wait, and only there, both pictures are complete and the transfer is still at 1 while the photo is in state 6: the normal way sets 3 before
 * state 6. So when it looks like that in two ticks in a row, do what the stop would have done (0x022720f0: 1 becomes 3). The next frame ends the wait, and stock goes on
 * with the photo. Only for photos of a set, also when the set has stopped meanwhile. Sends nothing, so also during a power-off: the camera waits for the photo there too. */
CODE static void watch_lost_stop(void) {
    if (!store_due || SHOT_RUNNING == 0 || STILL_STATE != 6 || STILL_RAW != 1 || STILL_SMALL != 1 || RECEIVER != 3 || SMALL_DMA != 1) {
        lost_stop = 0;
        return;
    }
    if (++lost_stop < T_LOST_STOP)
        return;
    SMALL_DMA = 3;
    lost_stop = 0;
    if (freed < 0xFFFFu)
        freed++;
}



/* the sensor is on its way back already: no other reason to stop than a power-off */
CODE static u32 at_the_end(void) {
    return state == S_CENTRE || state == S_UNHOLD;
}


/* power-off, the dial left ADV., or IS MODE was switched on under a set that holds the sensor by itself: leave the running state now. STOP then releases the keys */
CODE static void watch_reasons_to_stop(void) {
    if (state == S_IDLE || state == S_STOP)
        return;
    pc_follow();
    if (power_off())
        set_stop(E_POWER_OFF);
    else if (by_dial && DIAL_ADV != 1 && !at_the_end())
        set_stop(E_DIAL);
    else if (pc_gone() && !at_the_end())
        set_stop(E_PC_GONE);
    else if (pc_view >= T_PC_VIEW && !at_the_end())
        set_stop(E_PC_VIEW);
    else if (start_dial != 0 && R8(start_dial) != 1 && !at_the_end())
        set_stop(E_DIAL);
    else if (holding && IS_MODE != 0 && !at_the_end())
        set_stop(E_IS_CHANGED);
}

/* one word for the screen, so that its painter (another task) never sees half of a change */
CODE static u32 label_word(void) {
    if (!AT_REST)
        return LABEL_RUNNING | MB->shots << 8 | set_shots << 16;
    if (label_left == 0)
        return LABEL_NONE;
    label_left--;
    return MB->error == E_NONE ? LABEL_OK : LABEL_STOP | MB->error << 8;
}

/* ---------------------------------------------------------------- for screen.c */
static volatile u32 screen, back_pressed;   /* the word below; set in the key scanner's task, taken here */

CODE static u32 all_taken(void) {
    return at_the_end() || (state == S_STORED && step + 1 >= set_shots);
}

/* seconds (rounded up) until S2 of the next photo; 0 when that wait is shorter than 1 s in all, or not known */
CODE static u32 seconds_left(void) {
    u32 move = settle + pause() + T_HALF_PRESS, left = 0;
    if (state == S_DELAY)
        left = move + (in_state < FIRST_DELAY ? FIRST_DELAY - in_state : 0);
    else if (step != 0 && move < SEC(1))
        return 0;                           /* photo 1 always comes after DELAY */
    else if (state == S_HOLD || state == S_MOVE)
        left = move;
    else if (state == S_SETTLE)
        left = in_state < move ? move - in_state : 0;
    else if (state == S_FIRE && phase == 1)
        left = in_state < T_HALF_PRESS ? T_HALF_PRESS - in_state : 0;
    return (left + SEC(1) - 1) / SEC(1);
}

/* bits 0..7 enum screen, 8..15 photos taken, 16..23 number of photos, 24..31 seconds until the next photo, or the error code */
CODE static u32 screen_word(void) {
    u32 counts = MB->shots << 8 | set_shots << 16, error = MB->error;
    if (state == S_IDLE && ps_stack_on()) {
        error = ps_stack_error();
        return error != E_NONE ? SCREEN_STOPPING | counts | error << 24 : SCREEN_MOVING | counts | ps_stack_left() << 24;       /* another word for every position: drawn again */
    }
    if (state == S_IDLE)
        return (MB->label & 0xFFu) == LABEL_STOP ? SCREEN_STOPPED | counts | error << 24 : SCREEN_NONE;
    if (error != E_NONE)
        return SCREEN_STOPPING | counts | error << 24;
    if (all_taken() && ps_stack_left() > 1)
        return SCREEN_SHOOTING | counts;    /* our screen stays between the sets */
    if (all_taken())
        return SCREEN_STORING | counts;
    return SCREEN_SHOOTING | counts | seconds_left() << 24;
}

CODE u32 ps_screen(void) {
    return screen;
}

/* the shutter button starts a set: the live view shows the SHIFT icon as its drive mode */
CODE u32 ps_on_adv(void) {
    return dial_ready();
}

/* for the strip */
CODE u32 ps_ready(void) {
    return (dial_ready() || ps_button_starts()) && AT_REST && SHOT_RUNNING == 0;
}

CODE u32 ps_dial_photos(void) {
    return PS_SHOTS;
}

/* DISP/BACK while the screen says BACK EXIT */
CODE void ps_screen_back(void) {
    back_pressed = 1;
}

CODE static void take_back(void) {
    if (!back_pressed)
        return;
    back_pressed = 0;
    if (state != S_IDLE && state != S_STOP && !all_taken())
        set_stop(E_STOPPED);
    else
        ps_stack_cancel();
}

/* A function button for a set or a stack goes down (key scanner's task or UI task), at any position of the dial. In the live view, not in movie mode: without a set it starts one, during a
 * set it does what DISP/BACK does. At a half press without a set, in a menu and in playback it does nothing */
CODE void ps_press(u32 what) {
    u32 ui = UI_STATE;
    if (UI_MODE != 3 || UI_PENDING != 0 || RECORD_MODE == 0x2D)
        return;
    if (!AT_REST && (ui == UI_LIVE || ui == UI_HALF_PRESS || ui == UI_FULL_PRESS))
        back_pressed = 1;
    else if (AT_REST && ui == UI_LIVE)
        start_pressed = what;
}

/* the set begins as one of the shutter button: WAIT, for a photo that is still being stored, then CHECK */
CODE static void take_press(void) {
    u32 what = start_pressed;
    if (what == 0)
        return;
    start_pressed = 0;
    if (!AT_REST)
        return;
    if (what == FM_PixelShift_BUTTON_STACK)
        arm_stack();
    set_begin(PRESS_BUTTON);
    no_stack = what == FM_PixelShift_BUTTON_STACK && ps_chosen.stack == 0;
}

/* ---------------------------------------------------------------- for focus_stack.c, in the same tick */
CODE u32 ps_set_running(void) {
    return state != S_IDLE;
}

CODE u32 ps_set_photos(void) {
    return MB->shots;
}

CODE u32 ps_set_first_over(void) {
    return MB->time[0][AT_OVER] != 0;
}

CODE u32 ps_set_error(void) {
    return MB->error;
}

/* another set as the last one */
CODE void ps_set_again(void) {
    set_begin(pressed);
}

/* between two sets: what would end a set now, but for what goes away by itself */
CODE u32 ps_set_breaks(void) {
    u32 e;
    if (power_off())
        return E_POWER_OFF;
    if ((by_dial && DIAL_ADV != 1) || (start_dial != 0 && R8(start_dial) != 1))
        return E_DIAL;
    pc_follow();
    if (pc_gone())
        return E_PC_GONE;
    if (pc_view >= T_PC_VIEW)
        return E_PC_VIEW;
    e = conditions();
    if (e != E_NONE && !IS_PASSING(e))
        return e;
    return UI_STATE == UI_MENU ? E_SCREEN : E_NONE;
}

CODE void ps_set_mask(void) {
    if (!mask_ours && RELEASE_MASKED == 0)
        mask_set();
}

CODE void ps_set_all_over(u32 error) {
    pc_set = pc_began = 0;
    MB->error = error;
    label_left = error == E_NONE ? T_LABEL_OK : T_LABEL_STOP;
}


CODE void ps_tick(void) {
    volatile struct record *m = MB;
    m->ticks = m->ticks + 1;
    in_state++;
    stab_poll();
    watch_clarity();
    if (state == S_IDLE)
        clarity_back();
    watch_pc_view();
    watch_press();
    watch_shots();
    watch_lost_stop();
    watch_focus();
    ps_focus_tick(m->ticks);
    take_back();
    take_press();
    if (AT_REST)
        take_start();
    ps_strip_tick();
    watch_reasons_to_stop();
    if (state == S_IDLE)        { if (!power_off()) adv_apply(); }
    else if (state == S_WAIT)   do_wait();
    else if (state == S_CHECK)  do_check();
    else if (state == S_DELAY)  do_delay();
    else if (state == S_MOVE)   do_move();
    else if (state == S_SETTLE) do_settle();
    else if (state == S_FIRE)   do_fire();
    else if (state == S_TAKEN)  do_taken();
    else if (state == S_STORED) do_stored();
    else if (state == S_STOP)   do_stop();
    else if (state == S_CENTRE) do_centre();
    else if (state == S_HOLD)   do_hold();
    else                        do_unhold();
    ps_stack_tick();
    ps_near_far_tick();
    ps_options_tick(AT_REST && no_photo() && !power_off());
    m->state = state;
    m->step = step;
    m->dial = (DIAL_ADV == 1) | adv_state << 8;
    m->dial_set = SET_WORD;
    m->press = pressed | mask_ours << 8 | clarity_changed << 9 | mask_late << 16 | mask_early << 24;
    m->clarity = clarity_photos | clarity_again << 8 | clarity_set << 16 | clarity_left << 24;
    if (state > S_CHECK)                    /* a set is on its way */
        m->asked = ((STILL_REQUEST - first_request) & 0xFFFFu) | freed << 16;
    m->label = label_word();
    screen = screen_word();
}
/* the stock timer dispatcher can enter a callback with sp 4 mod 8 (fm_hook.h): the registered address is an aligned thunk */
void ps_tick_cb(void);
FM_ALIGNED_CALLBACK(ps_tick_cb, ps_tick)


/* once, when the camera has started its timers */
CODE void ps_start(void) {
    volatile u32 *w = (volatile u32 *)MB;
    u32 i;
    if (started)
        return;
    started = 1;
    for (i = 0; i < sizeof(struct record) / 4; i++)
        w[i] = 0;
    start_use(ps_start_choice());
    MB->version = MB_VERSION;
    if (TIMER_READY != 1 || START_TIMER(TICK_MS, 1, ps_tick_cb, &timer_handle) != 0)
        MB->error = E_NO_TIMER;
    __asm__ volatile("dmb" ::: "memory");
    MB->magic = MB_MAGIC;
}
