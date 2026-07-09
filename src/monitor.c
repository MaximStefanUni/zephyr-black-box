#include "blackbox.h"

extern struct k_thread sensor_thread_data;
extern struct k_thread gps_thread_data;
extern struct k_thread gsm_thread_data;
extern struct k_thread log_thread_data;
extern struct k_thread monitor_thread_data;

void monitor_thread(void *a, void *b, void *c)
{
    printk("[MONITOR] Thread started\n");
    k_msleep(5000);

    while (1) {
        printk("\n=== SYSTEM MONITOR ===\n");

        size_t sensor_unused, gps_unused, gsm_unused, monitor_unused, log_unused;

        k_thread_stack_space_get(&sensor_thread_data, &sensor_unused);
        k_thread_stack_space_get(&gps_thread_data, &gps_unused);
        k_thread_stack_space_get(&gsm_thread_data, &gsm_unused);
        k_thread_stack_space_get(&monitor_thread_data, &monitor_unused);
        k_thread_stack_space_get(&log_thread_data, &log_unused);

        printk("[MONITOR] Stack unused:\n");
        printk("  sensor:  %u / %d bytes\n", sensor_unused, SENSOR_STACK_SIZE);
        printk("  gps:     %u / %d bytes\n", gps_unused, GPS_STACK_SIZE);
        printk("  gsm:     %u / %d bytes\n", gsm_unused, GSM_STACK_SIZE);
        printk("  monitor: %u / %d bytes\n", monitor_unused, MONITOR_STACK_SIZE);
        printk("  log:     %u / %d bytes\n", log_unused, LOG_STACK_SIZE);

        uint32_t events = k_event_test(&system_events,
            EVENT_GPS_FIX | EVENT_GSM_READY);
        printk("[MONITOR] GPS fix: %s | GSM ready: %s\n",
            (events & EVENT_GPS_FIX)   ? "YES" : "NO",
            (events & EVENT_GSM_READY) ? "YES" : "NO");

        printk("[MONITOR] Queue usage:\n");
        printk("  sensor_msgq: %u pending\n", k_msgq_num_used_get(&sensor_msgq));
        printk("  gps_msgq:    %u pending\n", k_msgq_num_used_get(&gps_msgq));
        printk("  alert_msgq:  %u pending\n", k_msgq_num_used_get(&alert_msgq));

        printk("[MONITOR] Uptime: %llu ms\n", k_uptime_get());
        printk("[MONITOR] Hall count: %u\n", hall_get_count());

        printk("======================\n\n");
        k_msleep(15000);
    }
}
