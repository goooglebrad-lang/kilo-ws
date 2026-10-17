/*
 * Irrigation system simulation - host entry point.
 *
 * Spawns the WC, PC and N VC firmware tasks (each as an OS task over the shared
 * RS-485 bus model) plus the world model thread, then runs. The Web UI server
 * is started by the WC firmware (HAL_HOST).
 *
 * Usage:
 *   sim [--vc N] [--scale P] [--dur seconds]
 *     --vc N    number of VC controllers (default 4, max 32)
 *     --scale P simulation time scale in % (default 100; 6000 ~ 1 min/s)
 *     --dur S   run for S seconds then print summary and exit (default: forever)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../shared/os/os.h"
#include "../hal/hal.h"
#include "bus.h"
#include "world.h"
#include "fault.h"
#include "../controllers/wc.h"
#include "../controllers/pc.h"
#include "../controllers/vc.h"

int main(int argc, char **argv)
{
    int vc_count = 4;
    uint32_t scale = 100;
    int dur_sec = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--vc") == 0 && i + 1 < argc) vc_count = atoi(argv[++i]);
        else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) scale = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--dur") == 0 && i + 1 < argc) dur_sec = atoi(argv[++i]);
    }
    if (vc_count < 0) vc_count = 0;
    if (vc_count > WORLD_MAX_VC) vc_count = WORLD_MAX_VC;

    os_init();

    rs485_bus_t bus;
    bus_init(&bus);

    world_t world;
    world_init(&world);
    world.scale_percent = scale;

    hal_host_init(&bus, &world);
    hal_sim_scale_set(scale);

    printf("[sim] irrigation simulation: WC + PC + %d VC, scale %u%%\n", vc_count, scale);
    printf("[sim] world time starts at day hour %.1f, tank %.0f/%.0f L\n",
           world.day_hours, world.tank_volume_l, world.tank_capacity_l);

    /* world model ticker */
    os_task_create((os_task_fn_t)world_run, "world", 1024, &world, 2, NULL);

    /* controllers: start slaves first so WC's initial discovery reaches them */
    pc_start();
    for (int i = 0; i < vc_count; i++)
        vc_start((uint8_t)i);
    wc_start();

    if (dur_sec > 0) {
        os_task_delay((uint32_t)dur_sec * 1000u);
        wc_status_t s;
        wc_status_snapshot(&s);
        printf("\n[sim] summary after %d s:\n", dur_sec);
        printf("  uptime       %u ms\n", s.uptime_ms);
        printf("  pc present   %u  mode %u  pressure %d kPa  flow %d ml/min  level %u%%\n",
               s.pc.present, s.pc_mode, s.pc.tele.pressure_kpa,
               s.pc.tele.flow_ml_min, s.pc.tele.level_pct);
        int present = 0;
        for (int i = 0; i < WORLD_MAX_VC; i++)
            if (s.vc[i].present) present++;
        printf("  vc present   %d  total_watered %u ml\n", present, s.total_watered_ml);
        printf("  bus: tx %u delivered %u dropped %u corrupt %u\n",
               bus.tx_count, bus.delivered_count, bus.drop_count, bus.corrupt_count);
        return 0;
    }

    os_start_scheduler();
    return 0;
}
