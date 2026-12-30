#ifndef X70_REGISTRATION_OWNER_H
#define X70_REGISTRATION_OWNER_H
extern unsigned int dispatch_current_task(void);
extern volatile unsigned int kernel0_interrupt_nesting,kernel1_interrupt_nesting;
static unsigned int x70_registration_core(void)
{
    unsigned int value;
    __asm__ volatile("mrc p14,0,%0,c2,c0,0":"=r"(value));return value;
}
static int x70_registration_task_context(void)
{
    unsigned int mode,cpu=x70_registration_core();
    __asm__ volatile("mrs %0,cpsr":"=r"(mode));mode&=31;
    if(mode!=0x10 && mode!=0x13 && mode!=0x1f)return 0;
    if(cpu==0x4003)return kernel0_interrupt_nesting==0;
    if(cpu==0x5003)return kernel1_interrupt_nesting==0;
    return 0;
}
#endif
