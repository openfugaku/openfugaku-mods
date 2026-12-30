/* Shared storage works with the host object format and repeated includes. */
#include "x70mod.h"
#include "x70mod.h"

X70_SHARED volatile unsigned int shared_count;
X70_SHARED unsigned int shared_value = 17;

int main(void)
{
    if (shared_count != 0 || shared_value != 17) return 1;
    shared_count = shared_value;
    ++shared_value;
    return shared_count != 17 || shared_value != 18;
}
