#include "Clock.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace mnx {
namespace {
bool leap(int year) { return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0); }

int daysSince2000(const DateTime& date) {
    int days = date.day - 1;
    if (date.year == MinYear - 1) days -= 365;
    for (int year = MinYear; year < date.year; ++year) days += leap(year) ? 366 : 365;
    for (int month = 1; month < date.month; ++month) days += daysInMonth(date.year, month);
    return days;
}

int wrap(int value, int lo, int hi, int direction) {
    return value + direction < lo ? hi : value + direction > hi ? lo : value + direction;
}
}

int daysInMonth(int year, int month) {
    constexpr int sizes[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month < 1 || month > 12 ? 0 : sizes[month - 1] + (month == 2 && leap(year));
}

int weekday(const DateTime& date) {
    if (date.year < MinYear - 1 || date.year > MaxYear + 1
        || date.day < 1 || date.day > daysInMonth(date.year, date.month)) return -1;
    const auto value = (daysSince2000(date) + 6) % 7;
    return (value + 7) % 7;
}

bool toUtc(const DateTime& date, int64_t& utc) {
    if (date.year < MinYear || date.year > MaxYear || date.day < 1 || date.day > daysInMonth(date.year, date.month)
        || date.hour < 0 || date.hour > 23 || date.minute < 0 || date.minute > 59
        || date.second < 0 || date.second > 59 || date.offset < -840 || date.offset > 840) return false;
    utc = FirstEpoch + int64_t(daysSince2000(date)) * 86400
        + (date.hour * 60 + date.minute - date.offset) * 60 + date.second;
    // Leave room for the first and last local day at nonzero UTC offsets.
    return utc >= FirstEpoch - 50400 && utc < EndEpoch + 50400;
}

bool fromUtc(int64_t utc, int offset, DateTime& date) {
    if (utc < FirstEpoch - 2 * 86400 || utc >= EndEpoch + 2 * 86400 || offset < -840 || offset > 840)
        return false;
    const auto local = utc + int64_t(offset) * 60;
    if (local < FirstEpoch - 86400 || local >= EndEpoch + 86400) return false;
    DateTime result;
    const auto base = local < FirstEpoch ? FirstEpoch - 365 * 86400 : FirstEpoch;
    result.year = local < FirstEpoch ? MinYear - 1 : MinYear;
    result.offset = offset;
    int days = (local - base) / 86400;
    const auto time = (local - base) % 86400;
    while (days >= (leap(result.year) ? 366 : 365)) {
        days -= leap(result.year) ? 366 : 365;
        ++result.year;
    }
    while (days >= daysInMonth(result.year, result.month)) {
        days -= daysInMonth(result.year, result.month);
        ++result.month;
    }
    result.day = days + 1;
    result.hour = time / 3600;
    result.minute = time / 60 % 60;
    result.second = time % 60;
    date = result;
    return true;
}

void adjustDate(DateTime& date, int field, int direction) {
    date.year = std::max(MinYear, std::min(date.year, MaxYear));
    date.month = std::max(1, std::min(date.month, 12));
    date.day = std::max(1, std::min(date.day, daysInMonth(date.year, date.month)));
    date.hour = std::max(0, std::min(date.hour, 23));
    date.minute = std::max(0, std::min(date.minute, 59));
    date.second = std::max(0, std::min(date.second, 59));
    date.offset = std::max(-840, std::min(date.offset, 840));
    direction = (direction > 0) - (direction < 0);
    switch (field) {
        case 0: date.day = wrap(date.day, 1, daysInMonth(date.year, date.month), direction); break;
        case 1: date.month = wrap(date.month, 1, 12, direction); break;
        case 2: date.year = wrap(date.year, MinYear, MaxYear, direction); break;
        case 3: date.hour = wrap(date.hour, 0, 23, direction); break;
        case 4: date.minute = wrap(date.minute, 0, 59, direction); break;
        case 5: date.second = wrap(date.second, 0, 59, direction); break;
        case 6: date.offset = wrap(date.offset, -840, 840, direction); break;
    }
    date.day = std::min(date.day, daysInMonth(date.year, date.month));
}

const char* monthName(int month) {
    constexpr const char* names[] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    return month >= 1 && month <= 12 ? names[month - 1] : "---";
}

const char* weekdayName(int day) {
    constexpr const char* names[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
    return day >= 0 && day < 7 ? names[day] : "---";
}

const char* dateFormatName(DateFormat format) {
    constexpr const char* names[] = {"DD.MM.YYYY", "DD/MM/YYYY", "MM/DD/YYYY", "YYYY-MM-DD", "DD MMM YYYY", "MMM DD, YYYY"};
    return unsigned(format) < sizeof(names) / sizeof(*names) ? names[unsigned(format)] : "--";
}

const char* timeFormatName(TimeFormat format) {
    constexpr const char* names[] = {"HH:MM", "HH:MM:SS", "HH:MM AM/PM"};
    return unsigned(format) < sizeof(names) / sizeof(*names) ? names[unsigned(format)] : "--";
}

const char* clockStyleName(ClockStyle style) {
    constexpr const char* names[] = {"SAT 12 DEC", "12 DEC SAT", "DEC 12 SAT", "SAT 12.12", "12.12 SAT", "TIME ONLY"};
    return unsigned(style) < sizeof(names) / sizeof(*names) ? names[unsigned(style)] : "--";
}

void formatDate(const DateTime& d, DateFormat format, char* output, size_t size) {
    switch (format) {
        case DateFormat::Dot: snprintf(output, size, "%02d.%02d.%04d", d.day, d.month, d.year); break;
        case DateFormat::Slash: snprintf(output, size, "%02d/%02d/%04d", d.day, d.month, d.year); break;
        case DateFormat::MonthFirst: snprintf(output, size, "%02d/%02d/%04d", d.month, d.day, d.year); break;
        case DateFormat::DayName: snprintf(output, size, "%02d %s %04d", d.day, monthName(d.month), d.year); break;
        case DateFormat::MonthName: snprintf(output, size, "%s %02d, %04d", monthName(d.month), d.day, d.year); break;
        default: snprintf(output, size, "%04d-%02d-%02d", d.year, d.month, d.day); break;
    }
}

void formatClock(const DateTime& d, TimeFormat format, char* output, size_t size) {
    switch (format) {
        case TimeFormat::Seconds: snprintf(output, size, "%02d:%02d:%02d", d.hour, d.minute, d.second); break;
        case TimeFormat::TwelveHour:
            snprintf(output, size, "%02d:%02d %s", d.hour % 12 ? d.hour % 12 : 12, d.minute, d.hour >= 12 ? "PM" : "AM");
            break;
        default: snprintf(output, size, "%02d:%02d", d.hour, d.minute); break;
    }
}

void formatStatus(const DateTime& d, const ClockDisplay& display, bool estimated, char* output, size_t size) {
    char date[16] = {}, time[12];
    const auto day = weekdayName(weekday(d));
    const auto month = monthName(d.month);
    switch (display.style) {
        case ClockStyle::WeekdayDayMonth: snprintf(date, sizeof(date), "%s %02d %s ", day, d.day, month); break;
        case ClockStyle::DayMonthWeekday: snprintf(date, sizeof(date), "%02d %s %s ", d.day, month, day); break;
        case ClockStyle::MonthDayWeekday: snprintf(date, sizeof(date), "%s %02d %s ", month, d.day, day); break;
        case ClockStyle::WeekdayNumeric: snprintf(date, sizeof(date), "%s %02d.%02d ", day, d.day, d.month); break;
        case ClockStyle::NumericWeekday: snprintf(date, sizeof(date), "%02d.%02d %s ", d.day, d.month, day); break;
        default: break;
    }
    formatClock(d, display.time, time, sizeof(time));
    snprintf(output, size, "%s%s%s", estimated ? "~" : "", date, time);
}

void formatOffset(int offset, char* output, size_t size) {
    if (offset < -840 || offset > 840) { snprintf(output, size, "%s", "--:--"); return; }
    const unsigned magnitude = std::abs(offset);
    snprintf(output, size, "%c%02u:%02u", offset < 0 ? '-' : '+', magnitude / 60, magnitude % 60);
}

}
