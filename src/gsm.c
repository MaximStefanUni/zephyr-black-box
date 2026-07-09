#include "blackbox.h"
#include <stdio.h>
#include <string.h>

#define ALERT_PHONE_NUMBER "+40787656130"
#define AT_BUF_SIZE 2048

static const struct device *uart0 = DEVICE_DT_GET(DT_NODELABEL(uart0));

static uint8_t sim_ring[AT_BUF_SIZE];
static uint16_t sim_head = 0;
static uint16_t sim_tail = 0;

static void uart0_cb(const struct device *dev, void *user_data)
{
    uint8_t c;
    uart_irq_update(dev);
    while (uart_irq_rx_ready(dev)) {
        uart_fifo_read(dev, &c, 1);
        uint16_t next = (sim_head + 1) % AT_BUF_SIZE;
        if (next != sim_tail) {
            sim_ring[sim_head] = c;
            sim_head = next;
        }
    }
}

static int sim_buf_get(uint8_t *c)
{
    if (sim_head == sim_tail) return -1;
    *c = sim_ring[sim_tail];
    sim_tail = (sim_tail + 1) % AT_BUF_SIZE;
    return 0;
}

static void sim_buf_clear(void)
{
    sim_tail = sim_head;
}

static void flush_print(void)
{
    uint8_t c;
    while (sim_buf_get(&c) == 0) printk("%c", c);
}

static bool sim_send_check(const char *cmd, const char *expected, int wait_ms)
{
    sim_buf_clear();
    printk("[GSM] >> %s\n", cmd);
    while (*cmd) uart_poll_out(uart0, *cmd++);
    uart_poll_out(uart0, '\r');
    uart_poll_out(uart0, '\n');
    k_msleep(wait_ms);

    char buf[AT_BUF_SIZE];
    int i = 0;
    uint16_t tail = sim_tail;
    while (tail != sim_head && i < AT_BUF_SIZE - 1) {
        buf[i++] = sim_ring[tail];
        tail = (tail + 1) % AT_BUF_SIZE;
    }
    buf[i] = '\0';
    printk("[GSM] << %s\n", buf);
    return strstr(buf, expected) != NULL;
}

static bool wait_for_network(void)
{
    printk("[GSM] Waiting for network...\n");
    for (int i = 0; i < 120; i++) {
        if (sim_send_check("AT+CREG?", "+CREG: 0,1", 3000) ||
            sim_send_check("AT+CREG?", "+CREG: 0,5", 3000)) {
            printk("[GSM] Network registered!\n");
            k_event_post(&system_events, EVENT_GSM_READY);
            return true;
        }
        sim_send_check("AT+CSQ", "+CSQ", 2000);
        printk("[GSM] Searching... %d/120\n", i + 1);
        k_msleep(5000);
    }
    return false;
}

void gsm_send_sms(const char *number, const char *message)
{
    sim_send_check("AT+CMGF=1", "OK", 2000);

    char cmd[64];
    snprintf(cmd, sizeof(cmd), "AT+CMGS=\"%s\"", number);
    sim_buf_clear();
    const char *p = cmd;
    while (*p) uart_poll_out(uart0, *p++);
    uart_poll_out(uart0, '\r');
    uart_poll_out(uart0, '\n');
    k_msleep(2000);
    flush_print();

    sim_buf_clear();
    const char *m = message;
    while (*m) uart_poll_out(uart0, *m++);
    uart_poll_out(uart0, 0x1A);
    k_msleep(5000);
    flush_print();
    printk("[GSM] SMS sent!\n");
}

static const char *alert_type_str(enum alert_type type)
{
    switch (type) {
        case ALERT_HARD_BRAKE:  return "HARD BRAKE";
        case ALERT_SHARP_TURN:  return "SHARP TURN";
        case ALERT_FALL:        return "BICYCLE FALL";
        case ALERT_TEST:        return "TEST";
        default:                return "UNKNOWN";
    }
}

void gsm_thread(void *a, void *b, void *c)
{
    printk("[GSM] Thread started\n");

    uart_irq_callback_set(uart0, uart0_cb);
    uart_irq_rx_enable(uart0);

    k_msleep(5000);
    sim_buf_clear();

    sim_send_check("AT", "OK", 2000);

    if (!wait_for_network()) {
        printk("[GSM] ERROR: No network!\n");
        return;
    }

    while (1) {
        if (k_sem_take(&alert_sem, K_FOREVER) == 0) {
            struct alert_msg alert;
            if (k_msgq_get(&alert_msgq, &alert, K_NO_WAIT) == 0) {
                char msg[160];

                if (alert.gps.valid) {
                    snprintf(msg, sizeof(msg),
                        "BLACK BOX ALERT!\n"
                        "Type: %s\n"
                        "Time: %02d:%02d:%02d\n"
                        "maps.google.com/?q=%.4f,%.4f\n"
                        "Speed: %.1f kts",
                        alert_type_str(alert.type),
                        alert.time.hour,
                        alert.time.min,
                        alert.time.sec,
                        alert.gps.latitude,
                        alert.gps.longitude,
                        alert.gps.speed_knots);
                } else {
                    snprintf(msg, sizeof(msg),
                        "BLACK BOX ALERT!\n"
                        "Type: %s\n"
                        "Time: %02d:%02d:%02d\n"
                        "GPS: No fix",
                        alert_type_str(alert.type),
                        alert.time.hour,
                        alert.time.min,
                        alert.time.sec);
                }
                if (!sim_send_check("AT+CREG?", "+CREG: 0,1", 3000) &&
                    !sim_send_check("AT+CREG?", "+CREG: 0,5", 3000)) {
                    printk("[GSM] Network lost, re-registering...\n");
                    if (!wait_for_network()) {
                        printk("[GSM] Failed to re-register, SMS not sent!\n");
                        continue;
                    }
                }

                printk("[GSM] Sending alert: %s\n", alert_type_str(alert.type));
                gsm_send_sms(ALERT_PHONE_NUMBER, msg);
            }
        }
    }
}
