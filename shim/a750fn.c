#include <stdint.h>
#include "console.h"
#include "loader.h"

#define PSCI_SYSTEM_RESET       0x84000009UL
#define PMU_SWRESET             0x11C80400UL
#define PMU_SYSIP_DAT0          0x11C80810UL
#define REBOOT_MODE_RECOVERY    0xFFU

#define rsr(r) ({ uint64_t _v; __asm__ volatile("mrs %0, " r : "=r"(_v)); _v; })
#define wsr(r, v) __asm__ volatile("msr " r ", %0" : : "r"((uint64_t)(v)))

static inline void wr32(uintptr_t a, uint32_t v) { *(volatile uint32_t *)a = v; }

static void __attribute__((noreturn)) soc_reset(void)
{
        wr32(PMU_SYSIP_DAT0, REBOOT_MODE_RECOVERY);
        __asm__ volatile("dsb sy" ::: "memory");
        register uint64_t x0 __asm__("x0") = PSCI_SYSTEM_RESET;
        __asm__ volatile("smc #0" : "+r"(x0) : : "memory");
        wr32(PMU_SWRESET, 1);
        __asm__ volatile("dsb sy" ::: "memory");
        for (;;)
                __asm__ volatile("wfe");
}

static void delay_ms(unsigned ms)
{
        uint64_t end = rsr("cntpct_el0") + rsr("cntfrq_el0") / 1000 * ms;
        while (rsr("cntpct_el0") < end)
                ;
}

extern char _head[];

void shim_main(uint64_t dtb)
{
        wsr("sctlr_el1", rsr("sctlr_el1") & ~(1ULL << 1));
        __asm__ volatile("isb" ::: "memory");

        con_clear(RED);
        con_str("SHIM", "a750fn (exynos7885) loader");
        con_hex2("LOAD", "img=", (uint32_t)(uintptr_t)_head, "dtb=", (uint32_t)dtb);
        con_skip();
        con_flush();

        const char *why = loader_boot(dtb);
        con_str("LOADER", why);
        con_str("RESET", "in 15s");
        con_flush();
        delay_ms(15000);
        soc_reset();
}

void secondary_main(uint64_t idx)
{
        (void)idx;
}

void exc_handler(uint64_t slot, uint64_t *regs)
{
        con_clear(BLUE);
        switch (slot & 3) {
        case 0: con_str("PANIC", "SYNC"); break;
        case 1: con_str("PANIC", "IRQ"); break;
        case 2: con_str("PANIC", "FIQ"); break;
        default: con_str("PANIC", "SERROR"); break;
        }
        con_hex2("SLOT", "n=", slot, "cpu=", rsr("mpidr_el1"));
        con_hex("ESR", rsr("esr_el1"));
        con_hex("ELR", rsr("elr_el1"));
        con_hex("FAR", rsr("far_el1"));
        con_hex("SPSR", rsr("spsr_el1"));
        con_hex("X0", regs[0]);
        con_hex("X1", regs[1]);
        con_flush();
        delay_ms(20000);
        soc_reset();
}
