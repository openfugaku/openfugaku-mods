/* Hands lib/input this library's key poster (xpp/post.c) at boot, for
 * FM_Input_sendToStock: a key a filter gives back is delivered as the
 * camera's own, press then release, without waiting for the camera's other
 * keys. */
#include "fm_event.h"
#include "fm_input.h"
#include "target/fm_input_provider.h"

int xpp_menu_post_given_back_key(unsigned int code);   /* xpp/post.c */

static void hand_key_poster(void)
{
    FM_Input_providerKeyPoster(xpp_menu_post_given_back_key);
}
FM_ON(FM_BootSettings, hand_key_poster);
