/* Link alongside picker-probe: a consumer-style stock table extension. */
#include "api.h"
#include "x70_picker.h"
static const struct x70_picker_entry extended_entries[]={
    {X70_STOCK_BITMAP(0x709),"EXTENDED","PATCHED STOCK TABLE"},
};
static const struct x70_picker_entry unresolved_entries[]={
    {X70_STOCK_BITMAP(0x70a),"UNRESOLVED","OUTSIDE THE PATCHED TABLE"},
};
X70_PICKER_STORAGE(extended_storage,extended_entries);
X70_PICKER_STORAGE(unresolved_storage,unresolved_entries);
const struct x70_picker extended_picker={extended_entries,1,&extended_storage,0,0,0,0};
const struct x70_picker unresolved_picker={unresolved_entries,1,&unresolved_storage,0,0,0,0};
__attribute__((section(".text.x70mod_runtime"))) int picker_extended_probe(unsigned int operation)
{
    return x70_picker_open(operation ? &unresolved_picker : &extended_picker,0);
}
