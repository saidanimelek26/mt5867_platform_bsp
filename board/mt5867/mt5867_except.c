#include <stdint.h>
#include "mt5867_drivers.h"

static const char *const g_exc_names[7] = {
    "UNDEFINED INSTRUCTION",
    "SWI",
    "PREFETCH ABORT",
    "DATA ABORT",
    "NOT USED",
    "IRQ",
    "FIQ",
};

void mt5867_exception_dump(uint32_t exc_id, const uint32_t *regs)
{
    const char *name = (exc_id < 7U) ? g_exc_names[exc_id] : "UNKNOWN";

    kprintf("\n*** EXCEPTION: %s ***\n", name);
    kprintf("r0=0x%08x r1=0x%08x r2=0x%08x r3=0x%08x\n",
            regs[0], regs[1], regs[2], regs[3]);
    kprintf("r4=0x%08x r5=0x%08x r6=0x%08x r7=0x%08x\n",
            regs[4], regs[5], regs[6], regs[7]);
    kprintf("r8=0x%08x r9=0x%08x sl=0x%08x fp=0x%08x\n",
            regs[8], regs[9], regs[10], regs[11]);
    kprintf("ip=0x%08x sp=0x%08x lr=0x%08x pc=0x%08x\n",
            regs[12], regs[13], regs[14], regs[15]);
    kprintf("cpsr=0x%08x spsr=0x%08x dfsr=0x%08x dfar=0x%08x\n",
            regs[16], regs[17], cpu_read_dfsr(), cpu_read_dfar());
}
