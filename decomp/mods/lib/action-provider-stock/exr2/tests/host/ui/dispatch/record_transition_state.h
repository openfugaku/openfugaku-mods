/* Host stand-in for stock's record transition state: the checks set the one
 * field the body reads, machine 28's state. */
#ifndef HOST_RECORD_TRANSITION_STATE_H
#define HOST_RECORD_TRANSITION_STATE_H

struct shared_record_transition_state {
    unsigned short field_0038;
};
extern struct shared_record_transition_state record_transition_state;

#endif
