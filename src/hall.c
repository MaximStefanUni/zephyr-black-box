#include "blackbox.h"

static const struct device *gpio_dev = DEVICE_DT_GET(DT_NODELABEL(gpio0));
static struct gpio_callback hall_cb_data;
static volatile uint32_t hall_count = 0;
static volatile uint32_t last_hall_time = 0;
static volatile uint32_t last_interval_ms = 0;

static void hall_isr(const struct device *dev,
                     struct gpio_callback *cb,
                     uint32_t pins)
{
    uint32_t now = k_uptime_get_32();
    if (last_hall_time > 0) {
        last_interval_ms = now - last_hall_time;
    }
    last_hall_time = now;
    hall_count++;
}

int hall_init(void)
{
    if (!device_is_ready(gpio_dev)) {
        printk("[HALL] GPIO not ready!\n");
        return -1;
    }

    gpio_pin_configure(gpio_dev, HALL_PIN, GPIO_INPUT | GPIO_PULL_UP);
    gpio_pin_interrupt_configure(gpio_dev, HALL_PIN, GPIO_INT_EDGE_FALLING);
    gpio_init_callback(&hall_cb_data, hall_isr, BIT(HALL_PIN));
    gpio_add_callback(gpio_dev, &hall_cb_data);

    printk("[HALL] Interrupt configured on GP%d\n", HALL_PIN);
    return 0;
}

uint32_t hall_get_count(void)
{
    return hall_count;
}

uint32_t hall_get_last_interval(void)
{
    return last_interval_ms;
}

bool hall_is_stopped(void)
{
    /* Consider wheel stopped if no pulse for 2 seconds */
    if (last_hall_time == 0) return true;
    return (k_uptime_get_32() - last_hall_time) > 2000;
}
