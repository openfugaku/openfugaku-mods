/* SPDX-License-Identifier: GPL-2.0-only
 *
 * A movie from stills mode with one press of a button. */
#pragma once

/* From now on a press in live view of an Fn button for which films(fn_index) is not 0 starts a
 * movie, and the next one stops it. In stills mode the camera changes to movie mode first, and the
 * still settings come back after the recording. fn_index is the button's place in stock's Fn
 * assignments, as xpp_menu_fn_index_owner takes it. films is asked at each press, on the UI task.
 * Call it on the UI task (FM_BootSettings). 0, or a negative error. */
int FM_OneTouchMovie_useButtons(int (*films)(unsigned int fn_index));
