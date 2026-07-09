#include "blackbox.h"

#define HARD_BRAKE_THRESHOLD  2.5
#define SHARP_TURN_THRESHOLD  2.0
#define FALL_Z_RATIO          0.6
#define FALL_CONFIRM_MS       10000
#define ALERT_COOLDOWN_MS     30000

/* Hard brake confirmation:
 * - Need at least 3 Hall pulses before braking (wheel was spinning)
 * - Wheel must stop after deceleration detected
 */
#define HALL_MIN_PULSES_BEFORE_BRAKE  3

static const struct device *mpu = DEVICE_DT_GET_ONE(invensense_mpu9250);
static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c0));

static uint32_t last_alert_time = 0;
static uint32_t fall_start_time = 0;
static uint32_t hall_count_at_brake = 0;

enum fall_state {
    FALL_STATE_UPRIGHT,
    FALL_STATE_CONFIRMING,
    FALL_STATE_CONFIRMED,
};

static enum fall_state fall_state = FALL_STATE_UPRIGHT;

static void trigger_alert(enum alert_type type, struct sensor_data *data)
{
    uint32_t now = k_uptime_get_32();

    if (now - last_alert_time < ALERT_COOLDOWN_MS) {
        printk("[SENSOR] Alert suppressed (cooldown)\n");
        return;
    }

    last_alert_time = now;

    struct alert_msg alert = {
        .type = type,
        .sensor = *data,
        .gps = latest_gps,
        .time = latest_time
    };
    k_msgq_put(&alert_msgq, &alert, K_NO_WAIT);
    k_sem_give(&alert_sem);
}

void sensor_thread(void *a, void *b, void *c)
{
    printk("[SENSOR] Thread started\n");

    if (!device_is_ready(mpu)) {
        printk("[SENSOR] MPU6500 not ready!\n");
        return;
    }
    printk("[SENSOR] MPU6500 ready!\n");

    struct sensor_value accel[3], gyro[3];
    struct sensor_data data;

    while (1) {
        uint32_t start = k_uptime_get_32();

        k_msleep(5);
        sensor_sample_fetch(mpu);
        sensor_channel_get(mpu, SENSOR_CHAN_ACCEL_XYZ, accel);
        sensor_channel_get(mpu, SENSOR_CHAN_GYRO_XYZ, gyro);

        data.accel_x = sensor_value_to_double(&accel[0]);
        data.accel_y = sensor_value_to_double(&accel[1]);
        data.accel_z = sensor_value_to_double(&accel[2]);
        data.gyro_x  = sensor_value_to_double(&gyro[0]);
        data.gyro_y  = sensor_value_to_double(&gyro[1]);
        data.gyro_z  = sensor_value_to_double(&gyro[2]);
        data.timestamp_ms = k_uptime_get_32();

        latest_sensor = data;
        k_msgq_put(&sensor_msgq, &data, K_NO_WAIT);

        /* Update RTC time */
        k_mutex_lock(&rtc_mutex, K_FOREVER);
        rtc_get_time(i2c_dev, &latest_time);
        k_mutex_unlock(&rtc_mutex);

        /* Fall detection using Z ratio */
        double abs_z = data.accel_z < 0 ? -data.accel_z : data.accel_z;
        double z_ratio = abs_z / 9.81;
        bool fallen = z_ratio < FALL_Z_RATIO;

        switch (fall_state) {
        case FALL_STATE_UPRIGHT:
            if (fallen) {
                fall_state = FALL_STATE_CONFIRMING;
                fall_start_time = k_uptime_get_32();
                printk("[SENSOR] Possible fall, confirming...\n");
            }
            break;

        case FALL_STATE_CONFIRMING:
            if (!fallen) {
                fall_state = FALL_STATE_UPRIGHT;
                printk("[SENSOR] Fall cancelled - upright again\n");
            } else if (k_uptime_get_32() - fall_start_time >= FALL_CONFIRM_MS) {
                fall_state = FALL_STATE_CONFIRMED;
                printk("[SENSOR] FALL CONFIRMED!\n");
                trigger_alert(ALERT_FALL, &data);
            }
            break;

        case FALL_STATE_CONFIRMED:
            if (!fallen) {
                fall_state = FALL_STATE_UPRIGHT;
                printk("[SENSOR] Device upright after fall\n");
            }
            break;
        }

        /* Hard brake detection with Hall confirmation */
        double accel_z_corrected = data.accel_z - 9.81;
        double total_accel = data.accel_x * data.accel_x +
                             data.accel_y * data.accel_y +
                             accel_z_corrected * accel_z_corrected;
         /*printk("[SENSOR] accel=%.2f threshold=%.2f hall_pulses=%u stopped=%d\n",
            total_accel,
            HARD_BRAKE_THRESHOLD * HARD_BRAKE_THRESHOLD,
            hall_get_count() - hall_count_at_brake,
            hall_is_stopped()); */
        if (total_accel > HARD_BRAKE_THRESHOLD * HARD_BRAKE_THRESHOLD) {
            uint32_t current_hall = hall_get_count();
            uint32_t pulses_since_last = current_hall - hall_count_at_brake;

            if (pulses_since_last >= HALL_MIN_PULSES_BEFORE_BRAKE &&
                hall_is_stopped()) {
                printk("[SENSOR] HARD BRAKE CONFIRMED! (Hall + Accel)\n");
                trigger_alert(ALERT_HARD_BRAKE, &data);
                hall_count_at_brake = current_hall;
            } else if (pulses_since_last < HALL_MIN_PULSES_BEFORE_BRAKE) {
                printk("[SENSOR] Accel spike ignored - wheel not spinning\n");
            } else {
                printk("[SENSOR] Accel spike ignored - wheel still spinning\n");
            }
        }

        /* Sharp turn detection */
        if (data.gyro_z > SHARP_TURN_THRESHOLD) {
            printk("[SENSOR] SHARP TURN DETECTED!\n");
            trigger_alert(ALERT_SHARP_TURN, &data);
        }

        uint32_t elapsed = k_uptime_get_32() - start;
        if (elapsed < 500) {
            k_msleep(500 - elapsed);
        }
    }
}
