#include "blackbox.h"
#include <zephyr/usb/usbd.h>

/* ============================================================
 * USB CDC setup
 * ============================================================ */
USBD_DEVICE_DEFINE(sample_usbd,
    DEVICE_DT_GET(DT_NODELABEL(zephyr_udc0)),
    0x2fe3, 0x0001);

USBD_DESC_LANG_DEFINE(sample_lang);
USBD_DESC_MANUFACTURER_DEFINE(sample_mfr, "Zephyr");
USBD_DESC_PRODUCT_DEFINE(sample_product, "Zephyr Black Box");
USBD_DESC_SERIAL_NUMBER_DEFINE(sample_sn);

USBD_CONFIGURATION_DEFINE(sample_config, USB_SCD_SELF_POWERED, 200, NULL);

static const char *const blocklist[] = {"dfu_dfu", NULL};

/* ============================================================
 * MESSAGE QUEUES
 * ============================================================ */
K_MSGQ_DEFINE(sensor_msgq, sizeof(struct sensor_data), 10, 4);
K_MSGQ_DEFINE(gps_msgq, sizeof(struct gps_data), 5, 4);
K_MSGQ_DEFINE(alert_msgq, sizeof(struct alert_msg), 5, 4);

/* ============================================================
 * SYNCHRONIZATION
 * ============================================================ */
K_SEM_DEFINE(alert_sem, 0, 5);
K_MUTEX_DEFINE(rtc_mutex);
K_EVENT_DEFINE(system_events);

/* ============================================================
 * SHARED STATE
 * ============================================================ */
struct gps_data latest_gps = {0};
struct sensor_data latest_sensor = {0};
struct rtc_time_data latest_time = {0};

/* ============================================================
 * THREAD DEFINITIONS
 * ============================================================ */
K_THREAD_STACK_DEFINE(sensor_stack, SENSOR_STACK_SIZE);
K_THREAD_STACK_DEFINE(gps_stack, GPS_STACK_SIZE);
K_THREAD_STACK_DEFINE(gsm_stack, GSM_STACK_SIZE);
K_THREAD_STACK_DEFINE(monitor_stack, MONITOR_STACK_SIZE);
K_THREAD_STACK_DEFINE(log_stack, LOG_STACK_SIZE);

struct k_thread log_thread_data;
struct k_thread sensor_thread_data;
struct k_thread gps_thread_data;
struct k_thread gsm_thread_data;
struct k_thread monitor_thread_data;

/* ============================================================
 * MAIN
 * ============================================================ */
int main(void)
{
    usbd_add_descriptor(&sample_usbd, &sample_lang);
    usbd_add_descriptor(&sample_usbd, &sample_mfr);
    usbd_add_descriptor(&sample_usbd, &sample_product);
    usbd_add_descriptor(&sample_usbd, &sample_sn);
    usbd_add_configuration(&sample_usbd, USBD_SPEED_FS, &sample_config);
    usbd_register_all_classes(&sample_usbd, USBD_SPEED_FS, 1, blocklist);
    usbd_init(&sample_usbd);
    usbd_enable(&sample_usbd);

    k_msleep(3000);
    printk("=== Zephyr Black Box ===\n");
    printk("Starting threads...\n");

    /* Init hall effect interrupt */
    hall_init();
    
    /* Start sensor thread */
    k_thread_create(&sensor_thread_data, sensor_stack,
        K_THREAD_STACK_SIZEOF(sensor_stack),
        sensor_thread, NULL, NULL, NULL,
        SENSOR_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&sensor_thread_data, "sensor");

    /* Start GPS thread */
    k_thread_create(&gps_thread_data, gps_stack,
        K_THREAD_STACK_SIZEOF(gps_stack),
        gps_thread, NULL, NULL, NULL,
        GPS_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&gps_thread_data, "gps");

    /* Start GSM thread */
    k_thread_create(&gsm_thread_data, gsm_stack,
        K_THREAD_STACK_SIZEOF(gsm_stack),
        gsm_thread, NULL, NULL, NULL,
        GSM_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&gsm_thread_data, "gsm");

    /* Start monitor thread */
    k_thread_create(&monitor_thread_data, monitor_stack,
        K_THREAD_STACK_SIZEOF(monitor_stack),
        monitor_thread, NULL, NULL, NULL,
        MONITOR_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&monitor_thread_data, "monitor");
    
    /* Start logging thread */
    k_thread_create(&log_thread_data, log_stack,
        K_THREAD_STACK_SIZEOF(log_stack),
        log_thread, NULL, NULL, NULL,
        LOG_PRIORITY, 0, K_NO_WAIT);
    k_thread_name_set(&log_thread_data, "log");

    printk("All threads started!\n");
    return 0;
}
