"""The face list a chooser sees and what its answer does to it, with stock's sort and move replaced by C twins."""
import shutil
import subprocess
from pathlib import Path

import pytest

PROVIDER = Path(__file__).resolve().parents[1] / "provider.c"
MAIN = r'''
#include <assert.h>
#include <string.h>
#include "provider.c"

const char face_result_sort_call[1];
volatile unsigned char face_main_keep_enable = 1;
volatile unsigned short face_main_previous_id = 7;
static unsigned char list[LIST_RECORDS + FM_FACES_MAX * RECORD];
static unsigned int seen, sorted;
static int answer;
static struct FM_Face first;

void face_list_sort(unsigned char *faces, unsigned int mode) { assert(faces == list && mode == 1); ++sorted; }
void face_list_move_to_front(unsigned int unused, unsigned char *faces, unsigned int index)
{
    unsigned char record[RECORD];
    (void)unused;
    memcpy(record, faces + LIST_RECORDS + index * RECORD, RECORD);
    memmove(faces + LIST_RECORDS + RECORD, faces + LIST_RECORDS, index * RECORD);
    memcpy(faces + LIST_RECORDS, record, RECORD);
}
static int choose(const struct FM_Face *faces, unsigned int count)
{
    seen = count;
    if (count) first = faces[0];
    return answer;
}
static void result(unsigned int count)
{
    unsigned int i;
    memset(list, 0, sizeof list);
    list[0] = (unsigned char)count;
    for (i = 0; i < count; ++i) {
        unsigned char *record = list + LIST_RECORDS + i * RECORD;
        record[0] = (unsigned char)(i + 1);
        record[CENTER_X] = 0x34; record[CENTER_X + 1] = (unsigned char)(0x10 + i);
        record[CENTER_Y] = 0x78; record[CENTER_Y + 1] = 0x56;
    }
    sortAndChoose(list, 1);
}
static int main_face(void) { return list[LIST_RECORDS]; }
static int chosen(unsigned int x)
{
    struct FM_Face face = {0, 0};
    return FM_Faces_chosen(&face) && face.x == x && face.y == 0x5678;
}
static int none_chosen(void)
{
    struct FM_Face face;
    return !FM_Faces_chosen(&face);
}

int main(void)
{
    result(3);                                  /* no chooser: stock's order and stock's keep step */
    assert(sorted == 1 && main_face() == 1 && face_main_keep_enable == 1 && face_main_previous_id == 7);
    assert(none_chosen());
    FM_Faces_setChooser(choose);
    answer = FM_FACES_CAMERA_CHOICE;
    result(3);
    assert(seen == 3 && first.x == 0x1034 && first.y == 0x5678 && main_face() == 1 && face_main_keep_enable == 1);
    assert(none_chosen());
    answer = 2;
    result(3);
    assert(main_face() == 3 && list[LIST_RECORDS + RECORD] == 1 && list[LIST_RECORDS + 2 * RECORD] == 2);
    assert(face_main_keep_enable == 0 && face_main_previous_id == 7 && chosen(0x1234));
    answer = 0;
    result(3);
    assert(main_face() == 1 && face_main_keep_enable == 0 && chosen(0x1034));
    answer = 5;                                 /* not in this result: stock decides again */
    result(3);
    assert(main_face() == 1 && face_main_keep_enable == 1 && face_main_previous_id == 0xffff);
    assert(none_chosen());
    answer = 1;
    result(0);
    assert(seen == 0 && face_main_keep_enable == 1 && none_chosen());
    result(FM_FACES_MAX);
    assert(seen == FM_FACES_MAX && main_face() == 2 && face_main_keep_enable == 0);
    FM_Faces_setChooser(0);
    result(2);
    assert(main_face() == 1 && face_main_keep_enable == 1);
    return 0;
}
'''


def test_chooser(tmp_path):
    compiler = shutil.which("cc")
    if not compiler:
        pytest.skip("needs a host C compiler")
    source, program = tmp_path / "main.c", tmp_path / "main"
    source.write_text(MAIN)
    subprocess.run([compiler, "-std=gnu99", "-Wall", "-Wextra", "-Werror", f"-I{PROVIDER.parent / 'tests/stubs'}",
                    f"-I{PROVIDER.parent}", "-o", program, source], check=True)
    subprocess.run([program], check=True)
