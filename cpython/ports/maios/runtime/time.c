#include <errno.h>
#include <stdint.h>
#include <time.h>
#include <sys/time.h>

#include "../../../../../scheduler.h"

static inline void outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static uint8_t rtc_read(uint8_t reg)
{
    outb(0x70, reg);
    return inb(0x71);
}

static int rtc_snapshot(struct tm *result, int *year)
{
    uint8_t second, minute, hour, day, month, short_year, century, status;
    for (unsigned attempt = 0; attempt < 100000; ++attempt) {
        if (rtc_read(0x0A) & 0x80) continue;
        second = rtc_read(0x00);
        minute = rtc_read(0x02);
        hour = rtc_read(0x04);
        day = rtc_read(0x07);
        month = rtc_read(0x08);
        short_year = rtc_read(0x09);
        century = rtc_read(0x32);
        status = rtc_read(0x0B);
        if (!(rtc_read(0x0A) & 0x80) && second == rtc_read(0x00)) break;
        if (attempt == 99999) return -1;
    }

    int pm = (hour & 0x80) != 0;
    hour &= 0x7F;
    if (!(status & 0x04)) {
        second = (uint8_t)((second & 0x0F) + ((second >> 4) * 10));
        minute = (uint8_t)((minute & 0x0F) + ((minute >> 4) * 10));
        hour = (uint8_t)((hour & 0x0F) + ((hour >> 4) * 10));
        day = (uint8_t)((day & 0x0F) + ((day >> 4) * 10));
        month = (uint8_t)((month & 0x0F) + ((month >> 4) * 10));
        short_year = (uint8_t)((short_year & 0x0F) + ((short_year >> 4) * 10));
        century = (uint8_t)((century & 0x0F) + ((century >> 4) * 10));
    }
    if (!(status & 0x02)) {
        hour %= 12;
        if (pm) hour += 12;
    }
    *year = century >= 19 && century <= 99 ? century * 100 + short_year :
            (short_year >= 70 ? 1900 + short_year : 2000 + short_year);
    result->tm_sec = second;
    result->tm_min = minute;
    result->tm_hour = hour;
    result->tm_mday = day;
    result->tm_mon = month - 1;
    result->tm_year = *year - 1900;
    result->tm_isdst = 0;
    return 0;
}

static int leap_year(int year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static int days_in_year(int year) { return leap_year(year) ? 366 : 365; }

static int rtc_epoch(time_t *seconds)
{
    struct tm rtc;
    int year;
    if (rtc_snapshot(&rtc, &year) < 0 || year < 1970 || rtc.tm_mon < 0 ||
        rtc.tm_mon > 11 || rtc.tm_mday < 1 || rtc.tm_mday > 31 ||
        rtc.tm_hour > 23 || rtc.tm_min > 59 || rtc.tm_sec > 60) {
        errno = EIO;
        return -1;
    }
    int64_t days = 0;
    for (int y = 1970; y < year; ++y) days += days_in_year(y);
    static const uint8_t month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    for (int m = 0; m < rtc.tm_mon; ++m)
        days += month_days[m] + (m == 1 && leap_year(year));
    days += rtc.tm_mday - 1;
    int64_t value = ((days * 24 + rtc.tm_hour) * 60 + rtc.tm_min) * 60 + rtc.tm_sec;
    if (value > INT32_MAX) { errno = EOVERFLOW; return -1; }
    *seconds = (time_t)value;
    return 0;
}

int clock_gettime(clockid_t clock_id, struct timespec *result)
{
    if (!result) { errno = EINVAL; return -1; }
    if (clock_id == CLOCK_MONOTONIC) {
        uint32_t ticks = scheduler_ticks();
        result->tv_sec = (time_t)(ticks / 100u);
        result->tv_nsec = (long)(ticks % 100u) * 10000000L;
        return 0;
    }
    if (clock_id == CLOCK_REALTIME) {
        if (rtc_epoch(&result->tv_sec) < 0) return -1;
        result->tv_nsec = 0;
        return 0;
    }
    errno = EINVAL;
    return -1;
}

int clock_getres(clockid_t clock_id, struct timespec *result)
{
    if (clock_id != CLOCK_REALTIME && clock_id != CLOCK_MONOTONIC) {
        errno = EINVAL;
        return -1;
    }
    if (result) {
        result->tv_sec = 0;
        result->tv_nsec = clock_id == CLOCK_MONOTONIC ? 10000000L : 1000000000L;
    }
    return 0;
}

time_t time(time_t *result)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) < 0) return (time_t)-1;
    if (result) *result = ts.tv_sec;
    return ts.tv_sec;
}

clock_t clock(void)
{
    return (clock_t)(scheduler_ticks() * 10u);
}

int gettimeofday(struct timeval *result, void *timezone)
{
    (void)timezone;
    if (!result) { errno = EINVAL; return -1; }
    if (time(&result->tv_sec) == (time_t)-1) return -1;
    result->tv_usec = 0;
    return 0;
}

struct tm *gmtime_r(const time_t *timep, struct tm *result)
{
    if (!timep || !result || *timep < 0) { errno = EINVAL; return 0; }
    int64_t days = *timep / 86400;
    int seconds = (int)(*timep % 86400);
    int year = 1970;
    while (days >= days_in_year(year)) days -= days_in_year(year++);
    static const uint8_t month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int yday = (int)days;
    int month = 0;
    while (month < 11) {
        int length = month_days[month] + (month == 1 && leap_year(year));
        if (days < length) break;
        days -= length;
        ++month;
    }
    result->tm_sec = seconds % 60;
    result->tm_min = (seconds / 60) % 60;
    result->tm_hour = seconds / 3600;
    result->tm_mday = (int)days + 1;
    result->tm_mon = month;
    result->tm_year = year - 1900;
    result->tm_wday = (int)((*timep / 86400 + 4) % 7);
    result->tm_yday = yday;
    result->tm_isdst = 0;
    return result;
}

struct tm *localtime_r(const time_t *timep, struct tm *result)
{
    return gmtime_r(timep, result);
}

static int append_text(char *buffer, size_t capacity, size_t *used, const char *text)
{
    while (*text) {
        if (*used + 1 >= capacity) return 0;
        buffer[(*used)++] = *text++;
    }
    return 1;
}

static int append_number(char *buffer, size_t capacity, size_t *used,
                         int value, unsigned width)
{
    char digits[12];
    unsigned count = 0;
    unsigned number = value < 0 ? (unsigned)-value : (unsigned)value;
    do { digits[count++] = (char)('0' + number % 10); number /= 10; } while (number);
    while (count < width) digits[count++] = '0';
    if (value < 0) {
        if (*used + 1 >= capacity) return 0;
        buffer[(*used)++] = '-';
    }
    while (count) {
        if (*used + 1 >= capacity) return 0;
        buffer[(*used)++] = digits[--count];
    }
    return 1;
}

size_t strftime(char *buffer, size_t capacity, const char *format,
                const struct tm *value)
{
    static const char *const weekdays[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char *const short_weekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[] = {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"};
    static const char *const short_months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!buffer || !capacity || !format || !value) return 0;
    size_t used = 0;
    while (*format) {
        if (*format != '%') {
            if (used + 1 >= capacity) return 0;
            buffer[used++] = *format++;
            continue;
        }
        ++format;
        int ok = 1;
        switch (*format++) {
        case '%': ok = append_text(buffer, capacity, &used, "%"); break;
        case 'Y': ok = append_number(buffer, capacity, &used, value->tm_year + 1900, 4); break;
        case 'y': ok = append_number(buffer, capacity, &used, (value->tm_year + 1900) % 100, 2); break;
        case 'm': ok = append_number(buffer, capacity, &used, value->tm_mon + 1, 2); break;
        case 'd': ok = append_number(buffer, capacity, &used, value->tm_mday, 2); break;
        case 'H': ok = append_number(buffer, capacity, &used, value->tm_hour, 2); break;
        case 'M': ok = append_number(buffer, capacity, &used, value->tm_min, 2); break;
        case 'S': ok = append_number(buffer, capacity, &used, value->tm_sec, 2); break;
        case 'j': ok = append_number(buffer, capacity, &used, value->tm_yday + 1, 3); break;
        case 'w': ok = append_number(buffer, capacity, &used, value->tm_wday, 1); break;
        case 'Z': ok = append_text(buffer, capacity, &used, "UTC"); break;
        case 'z': ok = append_text(buffer, capacity, &used, "+0000"); break;
        case 'a': ok = value->tm_wday >= 0 && value->tm_wday < 7 && append_text(buffer, capacity, &used, short_weekdays[value->tm_wday]); break;
        case 'A': ok = value->tm_wday >= 0 && value->tm_wday < 7 && append_text(buffer, capacity, &used, weekdays[value->tm_wday]); break;
        case 'b': case 'h': ok = value->tm_mon >= 0 && value->tm_mon < 12 && append_text(buffer, capacity, &used, short_months[value->tm_mon]); break;
        case 'B': ok = value->tm_mon >= 0 && value->tm_mon < 12 && append_text(buffer, capacity, &used, months[value->tm_mon]); break;
        case '\0': --format; break;
        default:
            if (used + 2 >= capacity) return 0;
            buffer[used++] = '%';
            buffer[used++] = format[-1];
            break;
        }
        if (!ok) return 0;
    }
    buffer[used] = '\0';
    return used;
}
