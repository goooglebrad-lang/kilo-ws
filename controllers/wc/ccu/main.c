/* CCU (communication/control unit) memory-feasibility placeholder main.
 *
 * This skeleton only proves that a Cortex-M33 image links within the RP2350
 * regions. The real CCU startup uses the Pico SDK boot stage 2, FreeRTOS and
 * lwIP; those are integrated at the CCU networking step, not in S02.
 */

#include "hal/mcu/codec_exercise.h"
#include "hal/mcu/link_exercise.h"

extern int irr_wc_coordinator_selfcheck(void);
extern int irr_check_coordinator_selfcheck(void);
extern int irr_history_selfcheck(void);
extern int irr_query_selfcheck(void);
extern int irr_persist_selfcheck(void);
extern int irr_hash_selfcheck(void);
extern int irr_update_selfcheck(void);

int main(void)
{
    volatile int codec_ok = irr_codec_selfcheck();
    volatile int link_ok = irr_link_selfcheck();
    volatile int ccu_ok = irr_wc_coordinator_selfcheck();
    volatile int check_ok = irr_check_coordinator_selfcheck();
    volatile int history_ok = irr_history_selfcheck();
    volatile int query_ok = irr_query_selfcheck();
    volatile int persist_ok = irr_persist_selfcheck();
    volatile int hash_ok = irr_hash_selfcheck();
    volatile int update_ok = irr_update_selfcheck();
    (void)codec_ok;
    (void)link_ok;
    (void)ccu_ok;
    (void)check_ok;
    (void)history_ok;
    (void)query_ok;
    (void)persist_ok;
    (void)hash_ok;
    (void)update_ok;

    for (;;) {
    }
}
