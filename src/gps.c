#include "blackbox.h"
#include <string.h>
#include <stdlib.h>

#define NMEA_BUF_SIZE 128
#define RING_BUF_SIZE 512

static const struct device *gps_uart = DEVICE_DT_GET(DT_NODELABEL(uart1));

static uint8_t gps_ring[RING_BUF_SIZE];
static uint16_t gps_head = 0;
static uint16_t gps_tail = 0;

static void uart1_cb(const struct device *dev, void *user_data)
{
    uint8_t c;
    uart_irq_update(dev);
    while (uart_irq_rx_ready(dev)) {
        uart_fifo_read(dev, &c, 1);
        gps_ring[gps_head] = c;
        gps_head = (gps_head + 1) % RING_BUF_SIZE;
    }
}

static int gps_buf_get(uint8_t *c)
{
    if (gps_head == gps_tail) return -1;
    *c = gps_ring[gps_tail];
    gps_tail = (gps_tail + 1) % RING_BUF_SIZE;
    return 0;
}

static char *nmea_field(char *sentence, int n, char *out, int maxlen)
{
    int field = 0, i = 0;
    out[0] = '\0';
    for (int j = 0; sentence[j] != '\0' && sentence[j] != '*'; j++) {
        if (sentence[j] == ',') {
            if (field == n) { out[i] = '\0'; return out; }
            field++; i = 0;
        } else if (field == n && i < maxlen - 1) {
            out[i++] = sentence[j];
        }
    }
    if (field == n) out[i] = '\0';
    return out;
}

static double nmea_to_decimal(const char *coord, const char *dir)
{
    if (strlen(coord) < 4) return 0.0;
    double raw = atof(coord);
    int degrees = (int)(raw / 100);
    double minutes = raw - (degrees * 100);
    double decimal = degrees + (minutes / 60.0);
    if (dir[0] == 'S' || dir[0] == 'W') decimal = -decimal;
    return decimal;
}

static void parse_gprmc(char *sentence, struct gps_data *data)
{
    char lat[15], lat_dir[3], lon[15], lon_dir[3];
    char status[3], speed[10];

    nmea_field(sentence, 2, status, sizeof(status));
    if (status[0] != 'A') {
        data->valid = false;
        k_event_clear(&system_events, EVENT_GPS_FIX);
        return;
    }

    nmea_field(sentence, 3, lat, sizeof(lat));
    nmea_field(sentence, 4, lat_dir, sizeof(lat_dir));
    nmea_field(sentence, 5, lon, sizeof(lon));
    nmea_field(sentence, 6, lon_dir, sizeof(lon_dir));
    nmea_field(sentence, 7, speed, sizeof(speed));

    if (strlen(lat) < 4 || strlen(lon) < 4) return;

    data->latitude    = nmea_to_decimal(lat, lat_dir);
    data->longitude   = nmea_to_decimal(lon, lon_dir);
    data->speed_knots = atof(speed);
    data->valid       = true;
    data->timestamp_ms = k_uptime_get_32();

    k_event_post(&system_events, EVENT_GPS_FIX);
}

void gps_thread(void *a, void *b, void *c)
{
    printk("[GPS] Thread started\n");

    if (!device_is_ready(gps_uart)) {
        printk("[GPS] UART1 not ready!\n");
        return;
    }

    uart_irq_callback_set(gps_uart, uart1_cb);
    uart_irq_rx_enable(gps_uart);
    printk("[GPS] Listening for NMEA...\n");

    /* Wait up to 5 seconds for first byte from GPS */
    uint32_t gps_start = k_uptime_get_32();
    uint8_t gps_ch;
    bool gps_detected = false;
    while (k_uptime_get_32() - gps_start < 5000) {
    if (gps_buf_get(&gps_ch) == 0) {
        gps_detected = true;
        break;
    }
    k_msleep(100);
}
if (gps_detected) {
    printk("[GPS] NEO-6M detected and sending data!\n");
} else {
    printk("[GPS] WARNING: No data from NEO-6M - check wiring!\n");
}
    char nmea_line[NMEA_BUF_SIZE];
    int idx = 0;
    uint8_t ch;
    struct gps_data data = {0};
    uint32_t last_valid = 0;

    while (1) {
        /* Timeout warning if no fix for 60 seconds */
        if (k_uptime_get_32() - last_valid > 60000 && last_valid > 0) {
            printk("[GPS] No valid fix for 60 seconds\n");
            last_valid = k_uptime_get_32();
        }

        while (gps_buf_get(&ch) == 0) {
            if (ch == '\n') {
                nmea_line[idx] = '\0';
                if (strncmp(nmea_line, "$GPRMC", 6) == 0) {
                    parse_gprmc(nmea_line, &data);
                    latest_gps = data;
                    k_msgq_put(&gps_msgq, &data, K_NO_WAIT);

                    if (data.valid) {
                        last_valid = k_uptime_get_32();
                        printk("[GPS] %.6f, %.6f | %.2f knots\n",
                            data.latitude, data.longitude,
                            data.speed_knots);
                    }
                }
                idx = 0;
            } else if (ch != '\r' && idx < NMEA_BUF_SIZE - 1) {
                nmea_line[idx++] = ch;
            }
        }
        k_msleep(10);
    }
}
