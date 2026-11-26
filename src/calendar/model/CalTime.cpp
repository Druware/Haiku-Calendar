/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalTime.h"

#include <string.h>
#include <time.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>


namespace {


// Days from 0001-01-01 to 1970-01-01.
const int64 kDaysBefore1970 = 719162;
// Days in 400, 100 and 4 Gregorian years and in one common year.
const int64 kDaysPer400Years = 146097;
const int64 kDaysPer100Years = 36524;
const int64 kDaysPer4Years = 1461;
const int64 kDaysPerYear = 365;

// Days before the first of each month in a common year.
const int32 kDaysBeforeMonth[12] = {
	0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334
};


int64
floor_div(int64 value, int64 divisor)
{
	int64 quotient = value / divisor;
	if ((value % divisor) != 0 && ((value < 0) != (divisor < 0)))
		quotient--;
	return quotient;
}


int64
floor_mod(int64 value, int64 divisor)
{
	return value - floor_div(value, divisor) * divisor;
}


int32
days_before_month(int32 year, int32 month)
{
	int32 days = kDaysBeforeMonth[month - 1];
	if (month > 2 && CalDate::IsLeapYear(year))
		days++;
	return days;
}


int
compare_dates(const CalDate& a, const CalDate& b)
{
	if (a.year != b.year)
		return a.year < b.year ? -1 : 1;
	if (a.month != b.month)
		return a.month < b.month ? -1 : 1;
	if (a.day != b.day)
		return a.day < b.day ? -1 : 1;
	return 0;
}


int
compare_date_times(const CalDateTime& a, const CalDateTime& b)
{
	int result = compare_dates(a.date, b.date);
	if (result != 0)
		return result;
	int32 left = a.SecondOfDay();
	int32 right = b.SecondOfDay();
	if (left != right)
		return left < right ? -1 : 1;
	return 0;
}


}	// namespace


// #pragma mark - CalDate


CalDate::CalDate()
	:
	year(1970),
	month(1),
	day(1)
{
}


CalDate::CalDate(int32 year, int32 month, int32 day)
	:
	year(year),
	month(month),
	day(day)
{
}


bool
CalDate::IsValid() const
{
	return year >= 1 && year <= 9999 && month >= 1 && month <= 12
		&& day >= 1 && day <= DaysInMonth(year, month);
}


int64
CalDate::DayNumber() const
{
	int64 yearsBefore = (int64)year - 1;
	int64 days = yearsBefore * kDaysPerYear + floor_div(yearsBefore, 4)
		- floor_div(yearsBefore, 100) + floor_div(yearsBefore, 400);
	return days + days_before_month(year, month) + day - 1 - kDaysBefore1970;
}


CalDate
CalDate::FromDayNumber(int64 dayNumber)
{
	// Days since 0001-01-01, split into whole 400-year cycles, then
	// centuries, four-year groups and years inside the cycle. The last
	// century of a cycle, the last group of a century and the last year of
	// a group may have one day more than the others, hence the cuts at 3.
	int64 days = dayNumber + kDaysBefore1970;
	int64 cycles = floor_div(days, kDaysPer400Years);
	days -= cycles * kDaysPer400Years;
	int64 centuries = days / kDaysPer100Years;
	if (centuries > 3)
		centuries = 3;
	days -= centuries * kDaysPer100Years;
	int64 groups = days / kDaysPer4Years;
	days -= groups * kDaysPer4Years;
	int64 years = days / kDaysPerYear;
	if (years > 3)
		years = 3;
	days -= years * kDaysPerYear;

	CalDate date;
	date.year = (int32)(cycles * 400 + centuries * 100 + groups * 4 + years
		+ 1);
	date.month = 12;
	while (date.month > 1 && days_before_month(date.year, date.month) > days)
		date.month--;
	date.day = (int32)(days - days_before_month(date.year, date.month)) + 1;
	return date;
}


CalDate
CalDate::AddDays(int64 days) const
{
	return FromDayNumber(DayNumber() + days);
}


CalDate
CalDate::AddMonths(int32 months) const
{
	int64 index = (int64)year * 12 + (month - 1) + months;
	CalDate date;
	date.year = (int32)floor_div(index, 12);
	date.month = (int32)floor_mod(index, 12) + 1;
	int32 last = DaysInMonth(date.year, date.month);
	date.day = day > last ? last : day;
	return date;
}


int32
CalDate::Weekday() const
{
	// 1970-01-01 was a Thursday.
	return (int32)floor_mod(DayNumber() + 4, 7);
}


/*static*/ int64
CalDate::DaysBetween(const CalDate& from, const CalDate& to)
{
	return to.DayNumber() - from.DayNumber();
}


/*static*/ int32
CalDate::DaysInMonth(int32 year, int32 month)
{
	static const int32 kDays[12] = {
		31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
	};
	if (month < 1 || month > 12)
		return 0;
	if (month == 2 && IsLeapYear(year))
		return 29;
	return kDays[month - 1];
}


/*static*/ bool
CalDate::IsLeapYear(int32 year)
{
	return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}


bool
CalDate::operator==(const CalDate& other) const
{
	return compare_dates(*this, other) == 0;
}


bool
CalDate::operator!=(const CalDate& other) const
{
	return compare_dates(*this, other) != 0;
}


bool
CalDate::operator<(const CalDate& other) const
{
	return compare_dates(*this, other) < 0;
}


bool
CalDate::operator<=(const CalDate& other) const
{
	return compare_dates(*this, other) <= 0;
}


bool
CalDate::operator>(const CalDate& other) const
{
	return compare_dates(*this, other) > 0;
}


bool
CalDate::operator>=(const CalDate& other) const
{
	return compare_dates(*this, other) >= 0;
}


// #pragma mark - CalDateTime


CalDateTime::CalDateTime()
	:
	hour(0),
	minute(0),
	second(0)
{
}


CalDateTime::CalDateTime(const CalDate& date, int32 hour, int32 minute,
	int32 second)
	:
	date(date),
	hour(hour),
	minute(minute),
	second(second)
{
}


bool
CalDateTime::IsValid() const
{
	return date.IsValid() && hour >= 0 && hour <= 23 && minute >= 0
		&& minute <= 59 && second >= 0 && second <= 59;
}


int32
CalDateTime::SecondOfDay() const
{
	return hour * 3600 + minute * 60 + second;
}


bool
CalDateTime::operator==(const CalDateTime& other) const
{
	return compare_date_times(*this, other) == 0;
}


bool
CalDateTime::operator!=(const CalDateTime& other) const
{
	return compare_date_times(*this, other) != 0;
}


bool
CalDateTime::operator<(const CalDateTime& other) const
{
	return compare_date_times(*this, other) < 0;
}


bool
CalDateTime::operator<=(const CalDateTime& other) const
{
	return compare_date_times(*this, other) <= 0;
}


bool
CalDateTime::operator>(const CalDateTime& other) const
{
	return compare_date_times(*this, other) > 0;
}


bool
CalDateTime::operator>=(const CalDateTime& other) const
{
	return compare_date_times(*this, other) >= 0;
}


// #pragma mark - UTC fields


CalDateTime
CalUtcFields(int64 utc)
{
	int64 days = floor_div(utc, kCalSecondsPerDay);
	int32 seconds = (int32)(utc - days * kCalSecondsPerDay);
	return CalDateTime(CalDate::FromDayNumber(days), seconds / 3600,
		seconds / 60 % 60, seconds % 60);
}


int64
CalUtcSeconds(const CalDateTime& fields)
{
	return fields.date.DayNumber() * kCalSecondsPerDay
		+ (int64)fields.hour * 3600 + (int64)fields.minute * 60
		+ fields.second;
}


// #pragma mark - CalZone


CalZone::~CalZone()
{
}


// #pragma mark - CalOffsetZone


CalDateTime
CalOffsetZone::ToLocal(int64 utc) const
{
	return CalUtcFields(utc + OffsetAt(utc));
}


int64
CalOffsetZone::ToUtc(const CalDateTime& local) const
{
	int64 wall = CalUtcSeconds(local);
	int32 before = OffsetAt(wall - kCalSecondsPerDay);
	int32 after = OffsetAt(wall + kCalSecondsPerDay);
	int64 asBefore = wall - before;
	if (before == after)
		return asBefore;

	int64 asAfter = wall - after;
	bool beforeFits = OffsetAt(asBefore) == before;
	bool afterFits = OffsetAt(asAfter) == after;
	if (beforeFits && afterFits) {
		// The repeated hour: the first occurrence.
		return asBefore < asAfter ? asBefore : asAfter;
	}
	if (afterFits)
		return asAfter;
	// A reading with the offset before the change fits, or none does (the
	// skipped hour), which reads with the offset before the change too.
	return asBefore;
}


// #pragma mark - CalFixedZone


CalFixedZone::CalFixedZone(int32 offsetSeconds)
	:
	fOffset(offsetSeconds)
{
}


int32
CalFixedZone::OffsetAt(int64 /*utc*/) const
{
	return fOffset;
}


// #pragma mark - CalSystemZone


int32
CalSystemZone::OffsetAt(int64 utc) const
{
	time_t value = (time_t)utc;
	struct tm fields;
	memset(&fields, 0, sizeof(fields));
	if (localtime_r(&value, &fields) == NULL)
		return 0;
	return (int32)fields.tm_gmtoff;
}


// #pragma mark - CalKitZone


CalKitZone::CalKitZone(const char* name)
	:
	fName(name),
	fStatus(name != NULL && CalEventZones::IsKnown(name)
		? B_OK : B_NAME_NOT_FOUND),
	fStandardOffset(0)
{
	if (fStatus != B_OK)
		return;
	int64 wall = CalUtcSeconds(CalDateTime(CalDate(2026, 1, 15), 12));
	fStandardOffset = (int32)(wall - ToUtc(CalUtcFields(wall)));
}


status_t
CalKitZone::InitCheck() const
{
	return fStatus;
}


const char*
CalKitZone::Name() const
{
	return fName.String();
}


CalDateTime
CalKitZone::ToLocal(int64 utc) const
{
	// The offsets in effect around the instant; when they differ, the one
	// whose local reading converts back to the instant. In the repeated
	// hour (neither does: the first reading wins in ToUtc) and in the hour
	// after a skipped one (both do) the instant is after the change.
	int32 before = _OffsetForWall(utc - kCalSecondsPerDay);
	int32 after = _OffsetForWall(utc + kCalSecondsPerDay);
	if (before == after)
		return CalUtcFields(utc + before);
	CalDateTime asBefore = CalUtcFields(utc + before);
	CalDateTime asAfter = CalUtcFields(utc + after);
	bool beforeFits = ToUtc(asBefore) == utc;
	bool afterFits = ToUtc(asAfter) == utc;
	if (beforeFits && !afterFits)
		return asBefore;
	return asAfter;
}


int64
CalKitZone::ToUtc(const CalDateTime& local) const
{
	int64 wall = CalUtcSeconds(local);
	if (fStatus != B_OK)
		return wall;

	CalDateTime fields = CalUtcFields(wall);
	CalICalDateTime value;
	value.year = fields.date.year;
	value.month = fields.date.month;
	value.day = fields.date.day;
	value.hour = fields.hour;
	value.minute = fields.minute;
	value.second = fields.second;
	int64 utc;
	if (CalEventZones::ToUtc(fName.String(), value, &utc) == B_OK)
		return utc;
	return wall - fStandardOffset;
}


int32
CalKitZone::_OffsetForWall(int64 wall) const
{
	return (int32)(wall - ToUtc(CalUtcFields(wall)));
}


// #pragma mark - Days and periods


void
CalLocalRange(const CalZone& zone, const CalDate& first, const CalDate& end,
	int64* from, int64* to)
{
	*from = zone.ToUtc(CalDateTime(first));
	*to = zone.ToUtc(CalDateTime(end));
}


void
CalDayRange(const CalZone& zone, const CalDate& date, int64* from, int64* to)
{
	CalLocalRange(zone, date, date.AddDays(1), from, to);
}


void
CalEventDays(const CalZone& zone, int64 start, int64 end, bool allDay,
	CalDate* first, CalDate* last)
{
	if (allDay) {
		int64 lastDay = end - kCalSecondsPerDay;
		if (lastDay < start)
			lastDay = start;
		*first = CalUtcFields(start).date;
		*last = CalUtcFields(lastDay).date;
		return;
	}
	int64 lastSecond = end > start ? end - 1 : start;
	*first = zone.ToLocal(start).date;
	*last = zone.ToLocal(lastSecond).date;
}


CalDate
CalWeekStart(const CalDate& date, int32 firstWeekday)
{
	return date.AddDays(-floor_mod(date.Weekday() - firstWeekday, 7));
}


void
CalPeriodDays(CalPeriod period, const CalDate& cursor, int32 firstWeekday,
	CalDate* first, CalDate* end)
{
	switch (period) {
		case CAL_PERIOD_DAY:
			*first = cursor;
			*end = cursor.AddDays(1);
			break;
		case CAL_PERIOD_WEEK:
			*first = CalWeekStart(cursor, firstWeekday);
			*end = first->AddDays(7);
			break;
		case CAL_PERIOD_MONTH:
			*first = CalDate(cursor.year, cursor.month, 1);
			*end = first->AddMonths(1);
			break;
		case CAL_PERIOD_YEAR:
			*first = CalDate(cursor.year, 1, 1);
			*end = CalDate(cursor.year + 1, 1, 1);
			break;
	}
}


CalDate
CalStepPeriod(CalPeriod period, const CalDate& cursor, int32 steps)
{
	switch (period) {
		case CAL_PERIOD_DAY:
			return cursor.AddDays(steps);
		case CAL_PERIOD_WEEK:
			return cursor.AddDays((int64)steps * 7);
		case CAL_PERIOD_MONTH:
			return cursor.AddMonths(steps);
		case CAL_PERIOD_YEAR:
			return cursor.AddMonths(steps * 12);
	}
	return cursor;
}
