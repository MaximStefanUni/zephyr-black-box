#include "blackbox.h"

static uint8_t bcd2dec(uint8_t bcd)
{
    return (bcd >> 4) * 10 + (bcd & 0x0F);
}

static uint8_t dec2bcd(uint8_t dec)
{
    return ((dec / 10) << 4) | (dec % 10);
}

int rtc_get_time(const struct device *i2c_dev, struct rtc_time_data *t)
{
    uint8_t buf[3];
    uint8_t reg = 0x00;
    int ret = i2c_write_read(i2c_dev, DS3231_ADDR, &reg, 1, buf, 3);
    if (ret == 0) {
        t->sec  = bcd2dec(buf[0] & 0x7F);
        t->min  = bcd2dec(buf[1] & 0x7F);
        t->hour = bcd2dec(buf[2] & 0x3F);
    }
    return ret;
}

int rtc_set_time(const struct device *i2c_dev, uint8_t h, uint8_t m, uint8_t s)
{
    uint8_t buf[] = {0x00, dec2bcd(s), dec2bcd(m), dec2bcd(h)};
    int ret = i2c_write(i2c_dev, buf, sizeof(buf), DS3231_ADDR);
    if (ret == 0) {
        uint8_t reg = 0x0F;
        uint8_t status = 0;
        i2c_write_read(i2c_dev, DS3231_ADDR, &reg, 1, &status, 1);
        status &= ~0x80;
        uint8_t clr[] = {0x0F, status};
        i2c_write(i2c_dev, clr, sizeof(clr), DS3231_ADDR);
    }
    return ret;
}
