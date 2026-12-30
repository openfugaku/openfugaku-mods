"""Read-only XPP hyperfocal snapshot against changing host fixtures."""
from pathlib import Path
import shutil
import subprocess

import pytest

PRESET = Path(__file__).resolve().parents[1]
LIB = PRESET.parents[2]
LIBRARY = LIB / 'hyperfocal'
DISTANCE = LIB / 'hyperfocal-distance'


def test_hyperfocal_snapshot_guards_inputs_context_and_output(tmp_path):
    cc = shutil.which('cc')
    if not cc:
        pytest.skip('needs host C compiler')
    source = tmp_path / 'hyperfocal_snapshot.c'
    source.write_text(f'''
#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "{PRESET / 'hyperfocal.c'}"
#include "{DISTANCE / 'hyperfocal_distance.c'}"
#include "{LIBRARY / 'xpp/optics.c'}"

struct test_record {{
    volatile unsigned int flags;
    unsigned char reserved[0x1da - sizeof(unsigned int)];
    volatile unsigned short f_number_100;
}};
struct test_lens_snapshot {{
    unsigned char reserved[0x83f1];
    volatile unsigned char bo_lens_execution;
}};
_Static_assert(offsetof(struct test_record, f_number_100) == 0x1da, "record fixture layout");
_Static_assert(offsetof(struct test_lens_snapshot, bo_lens_execution) == 0x83f1,
    "lens fixture layout");

volatile unsigned char ui_mode;
static volatile struct test_record record_a, record_b;
static volatile struct test_lens_snapshot lens_a, lens_b;
volatile unsigned int * volatile osd_record_state;
volatile unsigned char * volatile osd_lens_execution_snapshot;
volatile unsigned short lens_focal_length_raw;
volatile unsigned char osd_aperture_label_blocked;
volatile unsigned char info_bo_lens_execution;
volatile unsigned char info_lens_errors[4];
int snap_coc_um;

static struct FM_FocusXppFrameSample live_frame;
static unsigned int frame_calls, mutate_on_call, mutation, fail_on_call;

static void apply_mutation(void)
{{
    switch (mutation) {{
    case 1: record_a.f_number_100 = 800; break;
    case 2: lens_focal_length_raw = 550; break;
    case 3: snap_coc_um = 30; break;
    case 4: osd_record_state = (volatile unsigned int *)&record_b; break;
    case 5: osd_lens_execution_snapshot = (volatile unsigned char *)&lens_b; break;
    case 6: osd_aperture_label_blocked = 1; break;
    case 7: lens_a.bo_lens_execution = 0; break;
    case 8: info_bo_lens_execution = 0; break;
    case 9: info_lens_errors[2] = 1; break;
    case 10: live_frame.context++; break;
    case 11: live_frame.frame.iris++; break;
    case 12: live_frame.frame.context++; break;
    case 13: ui_mode = 6; break;
    case 14:
        live_frame.serial++;
        live_frame.frame.position++;
        live_frame.frame.direction ^= 1;
        break;
    default: break;
    }}
}}

int FM_FocusXpp_frameSnapshot(struct FM_FocusXppFrameSample *out)
{{
    ++frame_calls;
    if (frame_calls == mutate_on_call) apply_mutation();
    if (frame_calls == fail_on_call) return 0;
    *out = live_frame;
    return 1;
}}

static void reset_fixture(void)
{{
    memset((void *)&record_a, 0, sizeof record_a);
    memset((void *)&record_b, 0, sizeof record_b);
    memset((void *)&lens_a, 0, sizeof lens_a);
    memset((void *)&lens_b, 0, sizeof lens_b);
    record_a.f_number_100 = 560;
    record_b.f_number_100 = 560;
    lens_a.bo_lens_execution = lens_b.bo_lens_execution = 1;
    osd_record_state = (volatile unsigned int *)&record_a;
    osd_lens_execution_snapshot = (volatile unsigned char *)&lens_a;
    lens_focal_length_raw = 230;
    osd_aperture_label_blocked = 0;
    info_bo_lens_execution = 1;
    memset((void *)info_lens_errors, 0, sizeof info_lens_errors);
    snap_coc_um = 20;
    ui_mode = 3;
    live_frame = (struct FM_FocusXppFrameSample){{1, 8, {{32, 1, 0, 25}}}};
    frame_calls = mutate_on_call = mutation = fail_on_call = 0;
}}

struct guarded_sample {{
    uint32_t before;
    struct FM_FocusXppHyperfocalSample value;
    uint32_t after;
}};

int main(void)
{{
    struct guarded_sample out;
    struct FM_FocusXppHyperfocalSample saved;
    int target_guard[3];

    reset_fixture();
    memset(&out, 0xa5, sizeof out);
    assert(FM_FocusXpp_hyperfocalSnapshot(&out.value));
    assert(out.before == 0xa5a5a5a5u && out.after == 0xa5a5a5a5u);
    assert(out.value.frame.context == 1 && out.value.frame.frame.iris == 0 &&
        out.value.frame.frame.context == 25);
    assert(out.value.optics.focal_tenths == 230 && out.value.optics.f_number_100 == 560 &&
        out.value.coc_um == 20 && out.value.target == 4747);
    assert(out.value.optics.record == (const volatile unsigned int *)&record_a);
    assert(out.value.optics.lens_snapshot == (const volatile unsigned char *)&lens_a);
    saved = out.value;
    frame_calls = 0;
    live_frame.serial += 4;
    live_frame.frame.position += 7;
    live_frame.frame.direction ^= 1;
    assert(FM_FocusXpp_hyperfocalMatches(&saved));

    reset_fixture();
    target_guard[0] = 0x12345678;
    target_guard[1] = 77;
    target_guard[2] = 0x76543210;
    assert(FM_FocusPreset_hyperfocalTarget(&target_guard[1]));
    assert(target_guard[0] == 0x12345678 && target_guard[1] == 4747 &&
        target_guard[2] == 0x76543210);
    assert(frame_calls == 6);

    /* Every refusal retains the caller's complete output, including padding. */
    reset_fixture();
    for (unsigned int mode = 0; mode < 14; ++mode) {{
        memset(&out, 0xa5, sizeof out);
        ui_mode = (unsigned char)mode;
        if (mode == 3) continue;
        assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
        for (unsigned int i = 0; i < sizeof out; ++i)
            assert(((unsigned char *)&out)[i] == 0xa5);
    }}
    reset_fixture();
    osd_record_state = 0;
    memset(&out, 0xa5, sizeof out);
    assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    for (unsigned int i = 0; i < sizeof out; ++i)
        assert(((unsigned char *)&out)[i] == 0xa5);
    reset_fixture();
    osd_lens_execution_snapshot = 0;
    memset(&out, 0xa5, sizeof out);
    assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    for (unsigned int i = 0; i < sizeof out; ++i)
        assert(((unsigned char *)&out)[i] == 0xa5);

    for (unsigned int flags = 1; flags <= 3; ++flags) {{
        reset_fixture(); record_a.flags = flags;
        memset(&out, 0xa5, sizeof out);
        assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
        assert(((unsigned char *)&out)[0] == 0xa5);
    }}
    reset_fixture(); osd_aperture_label_blocked = 1;
    memset(&out, 0xa5, sizeof out);
    assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    assert(((unsigned char *)&out)[0] == 0xa5);
    reset_fixture(); lens_a.bo_lens_execution = 0;
    assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    reset_fixture(); info_bo_lens_execution = 2;
    assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    for (unsigned int error = 0; error < 4; ++error) {{
        reset_fixture(); info_lens_errors[error] = 1;
        assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    }}
    for (unsigned int invalid = 0; invalid < 6; ++invalid) {{
        reset_fixture();
        if (invalid == 0) lens_focal_length_raw = 0;
        if (invalid == 1) lens_focal_length_raw = 65535;
        if (invalid == 2) record_a.f_number_100 = 0;
        if (invalid == 3) record_a.f_number_100 = 65535;
        if (invalid == 4) snap_coc_um = 0;
        if (invalid == 5) snap_coc_um = -1;
        memset(&out, 0xa5, sizeof out);
        assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
        for (unsigned int i = 0; i < sizeof out; ++i)
            assert(((unsigned char *)&out)[i] == 0xa5);
    }}

    /* Changes between the two optical reads or across the frame snapshots
     * refuse. Refresh serial, physical position and direction are independent
     * request guards and may change without invalidating optical geometry. */
    for (unsigned int phase = 2; phase <= 3; ++phase)
    for (unsigned int change = 1; change <= 13; ++change) {{
        reset_fixture(); mutate_on_call = phase; mutation = change;
        memset(&out, 0xa5, sizeof out);
        assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
        for (unsigned int i = 0; i < sizeof out; ++i)
            assert(((unsigned char *)&out)[i] == 0xa5);
    }}
    reset_fixture(); mutate_on_call = 2; mutation = 14;
    assert(FM_FocusXpp_hyperfocalSnapshot(&saved));
    assert(saved.frame.serial == live_frame.serial &&
        saved.frame.frame.position == live_frame.frame.position &&
        saved.frame.frame.direction == live_frame.frame.direction);
    reset_fixture(); fail_on_call = 2;
    memset(&out, 0xa5, sizeof out);
    assert(!FM_FocusXpp_hyperfocalSnapshot(&out.value));
    for (unsigned int i = 0; i < sizeof out; ++i)
        assert(((unsigned char *)&out)[i] == 0xa5);

    /* A later optical change invalidates an old sample; callback refusal keeps
     * the target canary intact. */
    reset_fixture();
    assert(FM_FocusXpp_hyperfocalSnapshot(&saved));
    snap_coc_um = 30;
    frame_calls = 0;
    assert(!FM_FocusXpp_hyperfocalMatches(&saved));
    target_guard[1] = 77;
    assert(FM_FocusPreset_hyperfocalTarget(&target_guard[1]));
    assert(target_guard[1] == 3172); /* fresh CoC yields a new valid target */
    reset_fixture();
    target_guard[1] = 77;
    mutate_on_call = 2; mutation = 13;
    assert(!FM_FocusPreset_hyperfocalTarget(&target_guard[1]));
    assert(target_guard[1] == 77);
    return 0;
}}
''')
    executable = tmp_path / 'hyperfocal_snapshot'
    subprocess.run([cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer',
        '-I', str(LIBRARY / 'include'), '-I', str(DISTANCE / 'include'), str(source),
        '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
