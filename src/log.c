#include "blackbox.h"
#include <zephyr/fs/fs.h>
#include <zephyr/storage/disk_access.h>
#include <ff.h>
#include <stdio.h>
#include <string.h>

#define DISK_DRIVE_NAME "SD"
#define DISK_MOUNT_PT "/SD:"
#define LOG_FILE "/SD:/blackbox.log"

static FATFS fat_fs;
static struct fs_mount_t mp = {
    .type = FS_FATFS,
    .fs_data = &fat_fs,
    .mnt_point = DISK_MOUNT_PT,
};

static bool sd_mounted = false;

static int sd_init(void)
{
    disk_access_ioctl(DISK_DRIVE_NAME, DISK_IOCTL_CTRL_DEINIT, NULL);
    int ret = disk_access_ioctl(DISK_DRIVE_NAME, DISK_IOCTL_CTRL_INIT, NULL);
    if (ret != 0) return ret;

    ret = fs_mount(&mp);
    if (ret != 0) return ret;

    printk("[LOG] SD card mounted!\n");
    sd_mounted = true;
    k_event_post(&system_events, EVENT_SD_MOUNTED);
    return 0;
}

static void write_log(const char *line)
{
    if (!sd_mounted) return;

    struct fs_file_t file;
    fs_file_t_init(&file);

    int ret = fs_open(&file, LOG_FILE, FS_O_CREATE | FS_O_APPEND | FS_O_WRITE);
    if (ret != 0) {
        printk("[LOG] Failed to open log file: %d\n", ret);
        sd_mounted = false;
        return;
    }

    fs_write(&file, line, strlen(line));
    fs_close(&file);
}

void log_thread(void *a, void *b, void *c)
{
    printk("[LOG] Thread started\n");

    /* Try to mount SD card once */
    // SD disabled temporarily
    if (0 && sd_init() == 0) {
        printk("[LOG] SD card ready!\n");
    } else {
        printk("[LOG] No SD card - logging to console\n");
    }

    struct sensor_data sdata;
    struct gps_data gdata;
    char line[256];
    static uint32_t last_print = 0;

    while (1) {
        bool do_print = (k_uptime_get_32() - last_print >= 5000);

        /* Drain sensor queue */
        while (k_msgq_get(&sensor_msgq, &sdata, K_NO_WAIT) == 0) {
            snprintf(line, sizeof(line),
                "%02d:%02d:%02d | Accel: %.2f %.2f %.2f | Gyro: %.2f %.2f %.2f\n",
                latest_time.hour, latest_time.min, latest_time.sec,
                sdata.accel_x, sdata.accel_y, sdata.accel_z,
                sdata.gyro_x, sdata.gyro_y, sdata.gyro_z);

            if (sd_mounted) {
                write_log(line);
            } else if (do_print) {
                printk("[LOG] %s", line);
                last_print = k_uptime_get_32();
                do_print = false;
            }
        }

        /* Drain GPS queue */
        while (k_msgq_get(&gps_msgq, &gdata, K_NO_WAIT) == 0) {
            if (gdata.valid) {
                snprintf(line, sizeof(line),
                    "%02d:%02d:%02d | GPS: %.6f %.6f | Speed: %.2f kts\n",
                    latest_time.hour, latest_time.min, latest_time.sec,
                    gdata.latitude, gdata.longitude, gdata.speed_knots);

                if (sd_mounted) {
                    write_log(line);
                } else if (do_print) {
                    printk("[LOG] %s", line);
                }
            }
        }

        k_msleep(500);
    }
}
