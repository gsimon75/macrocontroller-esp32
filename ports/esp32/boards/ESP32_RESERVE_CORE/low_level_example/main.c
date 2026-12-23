#include <stdint.h>

#include <soc/soc.h>
#include <soc/gpio_reg.h>
#include <soc/gpio_sig_map.h>
#include <soc/io_mux_reg.h>
#include <soc/dport_reg.h>
#include <soc/timer_group_reg.h>

#include "utils.h"

// designate 2 dwords in our debug scratch region
#define DEBUG_COUNTER (*(volatile uint32_t *)0x3FFE0500)
#define DEBUG_MAGIC   (*(volatile uint32_t *)0x3FFE0504)
/* To check them on the python side:
    print(f"Counter:{machine.mem32[0x3FFE0500]}, Magic:0x{machine.mem32[0x3FFE0504] & 0xffffffff:08x}")
    or
    print("\n".join([f"mem[0x{i:08x}]=0x{machine.mem32[i]&0xffffffff:08x}" for i in range(0x3fffe0500,0x3ffe0510,4)]))
*/

// the interrupt line we'll route the timer interrupt source to
#define CPU1_TIMER_INT_NUM 9

// communication with core0
MAILBOX uint32_t mbx_cmd;
MAILBOX uint32_t mbx_status[0x10];

// the command we send periodically to the mcu
static uint32_t cmd;

// handle notifications from core0 (not needed for now)
void
my_ipi_isr(void) {
    // process irq on core1 from core0 using IPI channel 3
    DPORT_REG_WRITE(DPORT_CPU_INTR_FROM_CPU_3_REG, 0); // clear IPI channel 3 latch
    ++DEBUG_COUNTER;
}


void
my_timer_isr(void) {
    REG_WRITE(TIMG_INT_CLR_TIMERS_REG(1), TIMG_T0_INT_CLR); // clear TG1_T0 interrupt flag
    REG_SET_BIT(TIMG_T0CONFIG_REG(1), TIMG_T0_ALARM_EN); // re-enable alarm for the next auto-reload period

    /*  The output waveform is 62 ms long
        At the beginning there are 13 triplets each representing 1 input bit: 0 -> 101, 1 -> 100, msb first
        The start bit is 0->101, the stop bit is 1->100, between the packets it's 0.
        We sample the status every time we lower the command bit (mcu sets it at rising edge) */
    static uint32_t ms = 0;
    static uint32_t status = 0;

    // give a pulse on gpio18, it's a nice trigger source for a scope :)
    switch (ms) {
        case 0:
        status = 0;
        REG_WRITE(GPIO_OUT_W1TS_REG, BIT(18));
        break;

        case 1:
        REG_WRITE(GPIO_OUT_W1TC_REG, BIT(18));
        break;

    }

    if (ms < 39) {
        switch (ms % 3) {
            case 0:
            // triplet [1]0x
            REG_WRITE(GPIO_OUT_W1TS_REG, BIT(16));
            break;

            case 1:
            // triplet 1[0]x
            REG_WRITE(GPIO_OUT_W1TC_REG, BIT(16));
            // sample status
            status = (status << 1) | ((REG_READ(GPIO_IN_REG) & BIT(17)) ? 1 : 0);
            break;

            default: {
                // triplet 10[x]
                uint32_t bit_idx = ms / 3;
                if (bit_idx == 0) {         // start bit -> triplet 10[1]
                    REG_WRITE(GPIO_OUT_W1TS_REG, BIT(16));
                }
                else if (bit_idx == 12) {   // stop bit -> triplet 10[0]
                    //REG_WRITE(GPIO_OUT_W1TC_REG, BIT(16)); // no need, the prev bit was 0 anyway
                }
                else if (mbx_cmd & (0x800 >> bit_idx)) { // data bits, NOTE: bit_idx = 1..11, NOT 0..10
                    // 1 -> 10[0]
                    //REG_WRITE(GPIO_OUT_W1TC_REG, BIT(16)); // no need, the prev bit was 0 anyway
                }
                else {
                    // 0 -> 10[1]
                    REG_WRITE(GPIO_OUT_W1TS_REG, BIT(16));
                }
                break;
            }
        }
    }
    else if (ms == 39) {
        // accept command (now it's safe)
        cmd = mbx_cmd;

        // evaluate status
        uint32_t category = (status >> 8) & 0x0f;
        uint32_t arg = status & 0xff;
        int has_changed = (mbx_status[category] != arg);
        mbx_status[category] = arg;
        if (has_changed) {
            ipi_notify_core0();
        }
    }
    // between packets do nothing, the stop bit left it at 0

    if (++ms >= 62) {
        ms = 0;
    }
}


void __attribute__ ((noreturn))
main(void) {
    DEBUG_COUNTER = 0;
    DEBUG_MAGIC = 0x12345678;
    cmd = 0x500; // cmd=set_speed, arg=0

    // set up gpio16 as push-pull output for command
    REG_SET_FIELD(GPIO_FUNC16_OUT_SEL_CFG_REG, GPIO_FUNC16_OUT_SEL, SIG_GPIO_OUT_IDX);
    REG_WRITE(IO_MUX_GPIO16_REG,
        FIELD_TO_VALUE(FUN_DRV, 2) |
        FIELD_TO_VALUE(MCU_SEL, PIN_FUNC_GPIO));
    REG_CLR_BIT(GPIO_PIN16_REG, GPIO_PIN16_PAD_DRIVER);
    REG_WRITE(GPIO_ENABLE_W1TS_REG, BIT(16));

    // set up gpio17 as input for status
    REG_WRITE(GPIO_ENABLE_W1TC_REG, BIT(17));
    REG_WRITE(IO_MUX_GPIO17_REG,
        FUN_IE |
        FIELD_TO_VALUE(MCU_SEL, PIN_FUNC_GPIO));
    // REG_SET_BIT(IO_MUX_GPIO17_REG, FUN_PU); // enable pull-up
    // REG_SET_BIT(IO_MUX_GPIO17_REG, FUN_PD); // enable pull-down

    // set up gpio18 as push-pull output for the trigger signal
    REG_SET_FIELD(GPIO_FUNC18_OUT_SEL_CFG_REG, GPIO_FUNC18_OUT_SEL, SIG_GPIO_OUT_IDX);
    REG_WRITE(IO_MUX_GPIO18_REG,
        FIELD_TO_VALUE(FUN_DRV, 2) |
        FIELD_TO_VALUE(MCU_SEL, PIN_FUNC_GPIO));
    REG_CLR_BIT(GPIO_PIN18_REG, GPIO_PIN18_PAD_DRIVER);
    REG_WRITE(GPIO_ENABLE_W1TS_REG, BIT(18));

    // set up the timer
    // enable Timer Group 1 peripheral clock and release reset
    DPORT_SET_PERI_REG_MASK(DPORT_PERIP_CLK_EN_REG, DPORT_TIMERGROUP1_CLK_EN);
    REG_WRITE(TIMG_WDTWPROTECT_REG(1), TIMG_WDT_WKEY_V);
    REG_WRITE(TIMG_WDTCONFIG0_REG(1), 0);
    REG_WRITE(TIMG_WDTWPROTECT_REG(1), 0);
    DPORT_CLEAR_PERI_REG_MASK(DPORT_PERIP_RST_EN_REG, DPORT_TIMERGROUP1_RST);
    // configure TG1_T0: stop timer, divider=80 (80 MHz / 80 = 1 MHz), count up, auto-reload, level int
    REG_WRITE(TIMG_T0CONFIG_REG(1),
        (80U << TIMG_T0_DIVIDER_S) |
        TIMG_T0_INCREASE |
        TIMG_T0_AUTORELOAD |
        TIMG_T0_LEVEL_INT_EN
    );
    // load initial counter value = 0
    REG_WRITE(TIMG_T0LOADLO_REG(1), 0);
    REG_WRITE(TIMG_T0LOADHI_REG(1), 0);
    REG_WRITE(TIMG_T0LOAD_REG(1), 1);
    // set alarm = 1000 ticks (1000 us = 1.000 ms)
    REG_WRITE(TIMG_T0ALARMLO_REG(1), 1000);
    REG_WRITE(TIMG_T0ALARMHI_REG(1), 0);
    // clear any pending interrupt and enable TG1_T0 interrupt
    REG_WRITE(TIMG_INT_CLR_TIMERS_REG(1), TIMG_T0_INT_CLR);
    REG_SET_BIT(TIMG_INT_ENA_TIMERS_REG(1), TIMG_T0_INT_ENA);
    // register the timer isr handler
    DPORT_WRITE_PERI_REG(DPORT_APP_TG1_T0_LEVEL_INT_MAP_REG, CPU1_TIMER_INT_NUM);
    core1_register_isr(CPU1_TIMER_INT_NUM, my_timer_isr);
    // arm alarm and start TG1_T0
    REG_SET_BIT(TIMG_T0CONFIG_REG(1), TIMG_T0_ALARM_EN | TIMG_T0_EN);

    // register inter-core notification handler
    ipi_register_handler(my_ipi_isr);

    while (1) {
        WAITI0();
        //delay_us(10000000);
    }
}
