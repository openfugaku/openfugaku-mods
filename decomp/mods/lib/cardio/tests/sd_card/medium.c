/* The real medium.c, and the one work item the scheduler finds in it. */
#include "../../exr2/medium/medium.c"

FM_Work *FM_Work_hostFirst(void) { return (FM_Work *)&medium_work; }
FM_Work *FM_Work_hostEnd(void) { return (FM_Work *)&medium_work + 1; }
