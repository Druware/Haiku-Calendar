/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalDate and CalDateTime arithmetic, the UTC fields and the periods
// (section 7 of docs/design/calendar-app.md, area calendar_time).


#include "UnitTest.h"

#include "../../../src/calendar/model/CalTime.h"


static int64
utc(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0,
	int32 second = 0)
{
	return CalUtcSeconds(CalDateTime(CalDate(year, month, day), hour, minute,
		second));
}


TEST(CalDateLeapYears)
{
	CHECK(!CalDate::IsLeapYear(1900));
	CHECK(CalDate::IsLeapYear(2000));
	CHECK(!CalDate::IsLeapYear(2100));
	CHECK(CalDate::IsLeapYear(1600));
	CHECK(CalDate::IsLeapYear(2024));
	CHECK(!CalDate::IsLeapYear(2026));
	CHECK(!CalDate::IsLeapYear(2023));
}


TEST(CalDateMonthEnds)
{
	const int32 kCommon[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30,
		31 };
	for (int32 month = 1; month <= 12; month++) {
		CHECK_EQ(CalDate::DaysInMonth(2026, month), kCommon[month - 1]);
		CHECK_EQ(CalDate::DaysInMonth(2024, month),
			month == 2 ? 29 : kCommon[month - 1]);
	}
	CHECK_EQ(CalDate::DaysInMonth(1900, 2), 28);
	CHECK_EQ(CalDate::DaysInMonth(2000, 2), 29);
	CHECK_EQ(CalDate::DaysInMonth(2100, 2), 28);
	CHECK_EQ(CalDate::DaysInMonth(2026, 0), 0);
	CHECK_EQ(CalDate::DaysInMonth(2026, 13), 0);
}


TEST(CalDateValidity)
{
	CHECK(CalDate(2026, 11, 10).IsValid());
	CHECK(CalDate(2024, 2, 29).IsValid());
	CHECK(!CalDate(2026, 2, 29).IsValid());
	CHECK(!CalDate(1900, 2, 29).IsValid());
	CHECK(CalDate(2000, 2, 29).IsValid());
	CHECK(!CalDate(2100, 2, 29).IsValid());
	CHECK(!CalDate(2026, 4, 31).IsValid());
	CHECK(!CalDate(2026, 0, 1).IsValid());
	CHECK(!CalDate(2026, 13, 1).IsValid());
	CHECK(!CalDate(2026, 1, 0).IsValid());
	CHECK(CalDate(1, 1, 1).IsValid());
	CHECK(CalDate(9999, 12, 31).IsValid());
	CHECK(!CalDate(0, 12, 31).IsValid());
	CHECK(!CalDate(10000, 1, 1).IsValid());
	CHECK(CalDate().IsValid());
	CHECK(CalDate() == CalDate(1970, 1, 1));
}


TEST(CalDateKnownDayNumbers)
{
	// Epoch seconds of these midnights are well known; the day number is
	// the seconds divided by 86400.
	CHECK_EQ(CalDate(1970, 1, 1).DayNumber(), (int64)0);
	CHECK_EQ(CalDate(1969, 12, 31).DayNumber(), (int64)-1);
	CHECK_EQ(CalDate(2000, 1, 1).DayNumber(), (int64)(946684800LL / 86400));
	CHECK_EQ(CalDate(2100, 1, 1).DayNumber(),
		(int64)(4102444800LL / 86400));
	CHECK_EQ(CalDate(1900, 1, 1).DayNumber(),
		(int64)(-2208988800LL / 86400));
	CHECK_EQ(CalDate(1, 1, 1).DayNumber(), (int64)(-62135596800LL / 86400));
	CHECK_EQ(CalDate(9999, 12, 31).DayNumber(),
		(int64)(253402214400LL / 86400));
	CHECK_EQ(utc(2026, 11, 11, 3, 28, 16), (int64)1794367696);
	CHECK_EQ(utc(2026, 3, 8, 10, 30), (int64)1772965800);

	CHECK(CalDate::FromDayNumber(0) == CalDate(1970, 1, 1));
	CHECK(CalDate::FromDayNumber(-1) == CalDate(1969, 12, 31));
	CHECK(CalDate::FromDayNumber(-62135596800LL / 86400) == CalDate(1, 1, 1));
	CHECK(CalDate::FromDayNumber(253402214400LL / 86400)
		== CalDate(9999, 12, 31));
}


TEST(CalDateEveryDayRoundTrips)
{
	// Walks day by day from 1599-12-25 to 2401-01-07 with a hand-made
	// calendar increment and checks the day numbers and back.
	CalDate walk(1599, 12, 25);
	int64 number = walk.DayNumber();
	CHECK(CalDate::FromDayNumber(number) == walk);
	while (walk < CalDate(2401, 1, 8)) {
		CalDate next = walk;
		next.day++;
		if (next.day > CalDate::DaysInMonth(next.year, next.month)) {
			next.day = 1;
			next.month++;
			if (next.month > 12) {
				next.month = 1;
				next.year++;
			}
		}
		number++;
		CHECK_EQ(next.DayNumber(), number);
		CHECK(CalDate::FromDayNumber(number) == next);
		CHECK(walk.AddDays(1) == next);
		CHECK(next.AddDays(-1) == walk);
		CHECK_EQ(next.Weekday(), (walk.Weekday() + 1) % 7);
		walk = next;
	}
}


TEST(CalDateWeekdays)
{
	CHECK_EQ(CalDate(1970, 1, 1).Weekday(), 4);		// Thursday
	CHECK_EQ(CalDate(2026, 11, 10).Weekday(), 2);	// Tuesday
	CHECK_EQ(CalDate(2000, 1, 1).Weekday(), 6);		// Saturday
	CHECK_EQ(CalDate(1900, 1, 1).Weekday(), 1);		// Monday
	CHECK_EQ(CalDate(2100, 1, 1).Weekday(), 5);		// Friday
	CHECK_EQ(CalDate(2024, 2, 29).Weekday(), 4);	// Thursday
	CHECK_EQ(CalDate(1, 1, 1).Weekday(), 1);		// Monday (proleptic)
	CHECK_EQ(CalDate(1969, 12, 28).Weekday(), 0);	// Sunday
}


TEST(CalDateAddDaysAndDaysBetween)
{
	CalDate date(2026, 11, 10);
	CHECK(date.AddDays(0) == date);
	CHECK(date.AddDays(21) == CalDate(2026, 12, 1));
	CHECK(date.AddDays(52) == CalDate(2027, 1, 1));
	CHECK(date.AddDays(-10) == CalDate(2026, 10, 31));
	CHECK(date.AddDays(-314) == CalDate(2025, 12, 31));
	CHECK(CalDate(2024, 2, 28).AddDays(1) == CalDate(2024, 2, 29));
	CHECK(CalDate(2100, 2, 28).AddDays(1) == CalDate(2100, 3, 1));
	CHECK(CalDate(2000, 3, 1).AddDays(-1) == CalDate(2000, 2, 29));
	CHECK(CalDate(1900, 3, 1).AddDays(-1) == CalDate(1900, 2, 28));
	CHECK(CalDate(1970, 1, 1).AddDays(-366) == CalDate(1968, 12, 31));

	CHECK_EQ(CalDate::DaysBetween(CalDate(2026, 1, 1), CalDate(2027, 1, 1)),
		(int64)365);
	CHECK_EQ(CalDate::DaysBetween(CalDate(2024, 1, 1), CalDate(2025, 1, 1)),
		(int64)366);
	CHECK_EQ(CalDate::DaysBetween(CalDate(2027, 1, 1), CalDate(2026, 1, 1)),
		(int64)-365);
	CHECK_EQ(CalDate::DaysBetween(date, date), (int64)0);
	CHECK_EQ(CalDate::DaysBetween(CalDate(1900, 1, 1), CalDate(2100, 1, 1)),
		(int64)73049);
}


TEST(CalDateAddMonths)
{
	CHECK(CalDate(2026, 1, 31).AddMonths(1) == CalDate(2026, 2, 28));
	CHECK(CalDate(2024, 1, 31).AddMonths(1) == CalDate(2024, 2, 29));
	CHECK(CalDate(2026, 3, 31).AddMonths(-1) == CalDate(2026, 2, 28));
	CHECK(CalDate(2026, 11, 10).AddMonths(2) == CalDate(2027, 1, 10));
	CHECK(CalDate(2026, 1, 15).AddMonths(-1) == CalDate(2025, 12, 15));
	CHECK(CalDate(2026, 1, 15).AddMonths(-13) == CalDate(2024, 12, 15));
	CHECK(CalDate(2024, 2, 29).AddMonths(12) == CalDate(2025, 2, 28));
	CHECK(CalDate(2024, 2, 29).AddMonths(48) == CalDate(2028, 2, 29));
	CHECK(CalDate(2026, 5, 31).AddMonths(0) == CalDate(2026, 5, 31));
}


TEST(CalDateOrdering)
{
	CalDate a(2026, 11, 10);
	CalDate b(2026, 11, 11);
	CalDate c(2026, 12, 1);
	CalDate d(2027, 1, 1);
	CHECK(a < b && b < c && c < d);
	CHECK(a <= a && a >= a && a == a);
	CHECK(b > a && !(a > b) && a != b);
	CHECK(CalDate(2025, 12, 31) < CalDate(2026, 1, 1));
	CHECK(CalDate(2026, 2, 1) > CalDate(2026, 1, 31));
}


TEST(CalDateTimeOrderingAndFields)
{
	CalDateTime morning(CalDate(2026, 11, 10), 9, 0);
	CalDateTime later(CalDate(2026, 11, 10), 9, 0, 1);
	CalDateTime nextDay(CalDate(2026, 11, 11), 0, 0);
	CHECK(morning < later && later < nextDay);
	CHECK(morning <= morning && morning >= morning);
	CHECK(nextDay > later && morning != later);
	CHECK(CalDateTime(CalDate(2026, 11, 10), 9) == morning);
	CHECK_EQ(morning.SecondOfDay(), (int32)32400);
	CHECK(morning.IsValid());
	CHECK(!CalDateTime(CalDate(2026, 11, 10), 24).IsValid());
	CHECK(!CalDateTime(CalDate(2026, 11, 10), 9, 60).IsValid());
	CHECK(!CalDateTime(CalDate(2026, 11, 10), 9, 0, 60).IsValid());
	CHECK(!CalDateTime(CalDate(2026, 2, 30), 9).IsValid());
	CHECK(CalDateTime() == CalDateTime(CalDate(1970, 1, 1)));
}


TEST(CalUtcFieldsAndSeconds)
{
	CHECK(CalUtcFields(0) == CalDateTime(CalDate(1970, 1, 1)));
	CHECK(CalUtcFields(-1) == CalDateTime(CalDate(1969, 12, 31), 23, 59,
		59));
	CHECK(CalUtcFields(1794367696) == CalDateTime(CalDate(2026, 11, 11), 3,
		28, 16));
	CHECK(CalUtcFields(-2208945600LL) == CalDateTime(CalDate(1900, 1, 1),
		12));
	for (int64 value = -200000; value < 200000; value += 997)
		CHECK_EQ(CalUtcSeconds(CalUtcFields(value)), value);
	// Fields outside their ranges add up.
	CHECK_EQ(utc(2026, 11, 10, 24), utc(2026, 11, 11));
	CHECK_EQ(utc(2026, 11, 10, 0, -1), utc(2026, 11, 9, 23, 59));
}


TEST(CalWeekStartForBothFirstWeekdays)
{
	CalDate tuesday(2026, 11, 10);
	CHECK(CalWeekStart(tuesday, 0) == CalDate(2026, 11, 8));
	CHECK(CalWeekStart(tuesday, 1) == CalDate(2026, 11, 9));
	CHECK(CalWeekStart(tuesday, 6) == CalDate(2026, 11, 7));
	CHECK(CalWeekStart(tuesday, 2) == tuesday);
	CHECK(CalWeekStart(tuesday, 3) == CalDate(2026, 11, 4));
	CalDate sunday(2026, 11, 8);
	CHECK(CalWeekStart(sunday, 0) == sunday);
	CHECK(CalWeekStart(sunday, 1) == CalDate(2026, 11, 2));
	// Across a year boundary.
	CHECK(CalWeekStart(CalDate(2027, 1, 1), 1) == CalDate(2026, 12, 28));
}


TEST(CalPeriodDaysForTheFourViews)
{
	CalDate cursor(2026, 11, 10);
	CalDate first;
	CalDate end;
	CalPeriodDays(CAL_PERIOD_DAY, cursor, 1, &first, &end);
	CHECK(first == cursor && end == CalDate(2026, 11, 11));
	CalPeriodDays(CAL_PERIOD_WEEK, cursor, 1, &first, &end);
	CHECK(first == CalDate(2026, 11, 9) && end == CalDate(2026, 11, 16));
	CalPeriodDays(CAL_PERIOD_WEEK, cursor, 0, &first, &end);
	CHECK(first == CalDate(2026, 11, 8) && end == CalDate(2026, 11, 15));
	CalPeriodDays(CAL_PERIOD_MONTH, cursor, 0, &first, &end);
	CHECK(first == CalDate(2026, 11, 1) && end == CalDate(2026, 12, 1));
	CalPeriodDays(CAL_PERIOD_MONTH, CalDate(2026, 12, 31), 0, &first, &end);
	CHECK(first == CalDate(2026, 12, 1) && end == CalDate(2027, 1, 1));
	CalPeriodDays(CAL_PERIOD_YEAR, cursor, 0, &first, &end);
	CHECK(first == CalDate(2026, 1, 1) && end == CalDate(2027, 1, 1));
}


TEST(CalStepPeriodForwardAndBack)
{
	CalDate cursor(2026, 1, 31);
	CHECK(CalStepPeriod(CAL_PERIOD_DAY, cursor, 1) == CalDate(2026, 2, 1));
	CHECK(CalStepPeriod(CAL_PERIOD_DAY, cursor, -31)
		== CalDate(2025, 12, 31));
	CHECK(CalStepPeriod(CAL_PERIOD_WEEK, cursor, 1) == CalDate(2026, 2, 7));
	CHECK(CalStepPeriod(CAL_PERIOD_WEEK, cursor, -5)
		== CalDate(2025, 12, 27));
	CHECK(CalStepPeriod(CAL_PERIOD_MONTH, cursor, 1) == CalDate(2026, 2, 28));
	CHECK(CalStepPeriod(CAL_PERIOD_MONTH, cursor, -2)
		== CalDate(2025, 11, 30));
	CHECK(CalStepPeriod(CAL_PERIOD_YEAR, CalDate(2024, 2, 29), 1)
		== CalDate(2025, 2, 28));
	CHECK(CalStepPeriod(CAL_PERIOD_YEAR, CalDate(2024, 2, 29), -4)
		== CalDate(2020, 2, 29));
	CHECK(CalStepPeriod(CAL_PERIOD_MONTH, cursor, 0) == cursor);
}
