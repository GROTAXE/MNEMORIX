#pragma once

#include <cstddef>
#include <cstdint>

namespace mnx {

enum class DateFormat : uint8_t { Dot, Slash, MonthFirst, Iso, DayName, MonthName, Count };
enum class TimeFormat : uint8_t { Minutes, Seconds, TwelveHour, Count };
enum class ClockStyle : uint8_t { WeekdayDayMonth, DayMonthWeekday, MonthDayWeekday, WeekdayNumeric, NumericWeekday, TimeOnly, Count };

struct ClockDisplay {
    DateFormat date = DateFormat::Iso;
    TimeFormat time = TimeFormat::Minutes;
    ClockStyle style = ClockStyle::WeekdayDayMonth;
    bool clock = true, battery = true, storage = true, power = true, quality = true;
};

struct DateTime {
    int year = 2026, month = 1, day = 1, hour = 0, minute = 0, second = 0, offset = 0;
};

constexpr int MinYear = 2000, MaxYear = 2099;
constexpr int64_t FirstEpoch = 946684800, EndEpoch = 4102444800LL;

int daysInMonth(int year, int month);
int weekday(const DateTime& date);
bool toUtc(const DateTime& date, int64_t& utc);
bool fromUtc(int64_t utc, int offset, DateTime& date);
void adjustDate(DateTime& date, int field, int direction);
const char* monthName(int month);
const char* weekdayName(int day);
const char* dateFormatName(DateFormat format);
const char* timeFormatName(TimeFormat format);
const char* clockStyleName(ClockStyle style);
void formatDate(const DateTime& date, DateFormat format, char* output, size_t size);
void formatClock(const DateTime& date, TimeFormat format, char* output, size_t size);
void formatStatus(const DateTime& date, const ClockDisplay& display, bool estimated, char* output, size_t size);
void formatOffset(int offset, char* output, size_t size);

}
