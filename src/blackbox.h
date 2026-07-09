#ifndef BLACKBOX_H
#define BLACKBOX_H

#include <zephyr/kernel.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>

/* ============================================================
 * PIN DEFINITIONS
 * ============================================================ */
#define SIM800L_DTR_PIN   15
#define SIM800L_RST_PIN   14
#define HALL_PIN          10
#define DS3231_ADDR       0x68

/* ============================================================
 * THREAD STACK SIZES
 * ============================================================ */
#define SENSOR_STACK_SIZE  2048
#define GPS_STACK_SIZE     2048
#define GSM_STACK_SIZE     4096
#define MONITOR_STACK_SIZE 1024

/* ============================================================
 * THREAD PRIORITIES
 * ============================================================ */
#define SENSOR_PRIORITY   2
#define GPS_PRIORITY      3
#define GSM_PRIORITY      4
#define MONITOR_PRIORITY  1

/* ============================================================
 * DATA STRUCTURES
 * ============================================================ */

struct sensor_data {
    double accel_x;
    double accel_y;
    double accel_z;
    double gyro_x;
    double gyro_y;
    double gyro_z;
    uint32_t timestamp_ms;
};

struct gps_data {
    double latitude;
    double longitude;
    double speed_knots;
    bool valid;
    uint32_t timestamp_ms;
};

struct rtc_time_data {
    uint8_t hour;
    uint8_t min;
    uint8_t sec;
};

enum alert_type {
    ALERT_HARD_BRAKE,
    ALERT_SHARP_TURN,
    ALERT_IMPACT,
    ALERT_TEST,
    ALERT_FALL
};

struct alert_msg {
    enum alert_type type;
    struct sensor_data sensor;
    struct gps_data gps;
    struct rtc_time_data time;
};

/* ============================================================
 * MESSAGE QUEUES
 * ============================================================ */
extern struct k_msgq sensor_msgq;
extern struct k_msgq gps_msgq;
extern struct k_msgq alert_msgq;

/* ============================================================
 * SYNCHRONIZATION
 * ============================================================ */
extern struct k_sem alert_sem;
extern struct k_mutex rtc_mutex;
extern struct k_event system_events;

/* System event flags */
#define EVENT_GPS_FIX      BIT(0)
#define EVENT_GSM_READY    BIT(1)
#define EVENT_SD_MOUNTED   BIT(2)
#define EVENT_IMPACT       BIT(3)

/* ============================================================
 * SHARED STATE
 * ============================================================ */
extern struct gps_data latest_gps;
extern struct sensor_data latest_sensor;
extern struct rtc_time_data latest_time;

/* ============================================================
 * FUNCTION DECLARATIONS
 * ============================================================ */
int rtc_get_time(const struct device *i2c_dev, struct rtc_time_data *t);
int rtc_set_time(const struct device *i2c_dev, uint8_t h, uint8_t m, uint8_t s);

void gsm_send_sms(const char *number, const char *message);
bool gsm_wait_for_network(void);

int hall_init(void);
uint32_t hall_get_count(void);
uint32_t hall_get_last_interval(void);
bool hall_is_stopped(void);

void sensor_thread(void *a, void *b, void *c);
void gps_thread(void *a, void *b, void *c);
void gsm_thread(void *a, void *b, void *c);
void monitor_thread(void *a, void *b, void *c);

#endif /* BLACKBOX_H */

/* ANSI color codes */
#define ANSI_RESET   "\033[0m"
#define ANSI_RED     "\033[31m"
#define ANSI_GREEN   "\033[32m"
#define ANSI_YELLOW  "\033[33m"
#define ANSI_BLUE    "\033[34m"
#define ANSI_MAGENTA "\033[35m"
#define ANSI_CYAN    "\033[36m"

/* Colored tags */
#define TAG_SENSOR  ANSI_BLUE    "[SENSOR]"  ANSI_RESET
#define TAG_GPS     ANSI_GREEN   "[GPS]"     ANSI_RESET
#define TAG_GSM     ANSI_YELLOW  "[GSM]"     ANSI_RESET
#define TAG_MONITOR ANSI_MAGENTA "[MONITOR]" ANSI_RESET
#define TAG_HALL    ANSI_RED     "[HALL]"    ANSI_RESET

/* Log thread */
void log_thread(void *a, void *b, void *c);
#define LOG_STACK_SIZE 4096
#define LOG_PRIORITY   5
