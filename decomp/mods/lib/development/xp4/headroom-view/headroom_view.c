#include "x70mod.h"
#include "headroom_tables.h"
#include "../../include/target/fm_development_headroom_provider.h"

unsigned int FM_Development_headroomWord(unsigned int address, unsigned int stock)
{
    return headroom_table_word(address, stock);
}
