#ifndef UTILS_H
#define UTILS_H

#include <stdint.h>

#include <soc/dport_reg.h>

// Primitives around asm instructions

static inline uint32_t
get_CCOUNT(void) {
    uint32_t value;
    __asm__ __volatile__("rsr %0, CCOUNT" : "=a"(value));
    return value;
}


static inline uint32_t
get_INTERRUPT(void) {
    uint32_t value;
    __asm__ __volatile__("rsr %0, INTERRUPT" : "=a"(value));
    return value;
}


static inline uint32_t
get_INTENABLE(void) {
    uint32_t value;
    __asm__ __volatile__("rsr %0, INTENABLE" : "=a"(value));
    return value;
}


static inline void
set_INTENABLE(uint32_t value) {
    __asm__ __volatile__("wsr %0, INTENABLE\n\trsync" :: "a"(value));
}


static inline void
WAITI0(void) {
    __asm__ __volatile__("waiti 0");
}


static inline void
MEMW(void) {
    __asm__ __volatile__("memw");
}


// Placing variables into the specific section

// inter-core communication area, usage: MAILBOX uint32_t yadda, boo;
#define MAILBOX volatile __attribute__((section(".mailbox")))

// into the code. HIGHLY discouraged, as it supports only 32-bit operations,
// and anything else silently crashes the system.
#define TEXT __attribute__((section(".text")))


// Interrupt dispatching

typedef void (*isr_fn_t)(void);
void core1_register_isr(uint32_t cpu_int, isr_fn_t fn);
isr_fn_t core1_unregister_isr(uint32_t cpu_int);


// Inter-core notifications

#define CORE1_IPI_CPU_INUM  18

static inline void
ipi_notify_core0(void) {
    // trigger irq on core0 from core1 using IPI channel 2
    DPORT_REG_WRITE(DPORT_CPU_INTR_FROM_CPU_2_REG, DPORT_CPU_INTR_FROM_CPU_0);
}

static inline void
ipi_register_handler(void (*fn)(void)) {
    core1_register_isr(CORE1_IPI_CPU_INUM, fn);
    DPORT_REG_WRITE(DPORT_CPU_INTR_FROM_CPU_3_REG, 0); // clear any stale latch
    DPORT_REG_WRITE(DPORT_APP_CPU_INTR_FROM_CPU_3_MAP_REG, CORE1_IPI_CPU_INUM); // route ETS_FROM_CPU_INTR3_SOURCE -> core1 (APP_CPU) CPU interrupt CORE1_IPI_CPU_INUM

}


// Miscellaneous

// busy-loop delay
// DON'T use `ets_delay_us()`, it relies on a calibration value that is incompatible with our memory schema.
static inline void
delay_us(uint32_t us) {
    uint32_t start = get_CCOUNT();
    uint32_t cycles = us * 240U; // 240 cycles @ 240 MHz = 1 us
    while ((get_CCOUNT() - start) < cycles) {
        // busy-wait
    }
}

#endif // UTILS_H
