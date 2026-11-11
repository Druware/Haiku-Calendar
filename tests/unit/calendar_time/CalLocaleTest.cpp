/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalLocale: the pattern helper, period titles over fakes with first
// weekday 0 and 1 and both clocks, CalSystemLocale over the Locale Kit for
// named languages and conventions, and the fake checked against the real
// thing (section 7 of docs/design/calendar-app.md, area calendar_time;
// docs/spikes/calendar-time.md).


#include "UnitTest.h"

#include "../../../src/calendar/model/CalLocale.h"
#include "support/FakeCalLocale.h"


TEST(CalPatternWithoutTable)
{
	struct {
		const char* pattern;
		char field;
		const char* expected;
	} cases[] = {
		{ "MMMM d, y", 'y', "MMMM d" },
		{ "MMMM d, y", 'd', "MMMM y" },
		{ "d MMMM y", 'y', "d MMMM" },
		{ "d MMMM y", 'd', "MMMM y" },
		{ "d. MMMM y", 'y', "d. MMMM" },
		{ "d. MMMM y", 'd', "MMMM y" },
		{ "d 'de' MMMM 'de' y", 'y', "d 'de' MMMM" },
		{ "d 'de' MMMM 'de' y", 'd', "MMMM 'de' y" },
		{ "d MMMM y 'г'.", 'y', "d MMMM" },
		{ "y年M月d日", 'd', "y年M月" },
		{ "y年M月d日", 'y', "M月d日" },
		{ "y년 M월 d일", 'd', "y년 M월" },
		{ "y. MMMM d.", 'd', "y. MMMM" },
		{ "y. MMMM d.", 'y', "MMMM d." },
		{ "EEEE, MMMM d, y", 'y', "EEEE, MMMM d" },
		{ "dd/MM/yyyy", 'y', "dd/MM" },
		{ "MMMM y", 'd', "MMMM y" },
		{ "'o''clock' d", 'd', "'o''clock'" },
		{ "", 'd', "" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CHECK_STR_EQ(CalPatternWithout(cases[i].pattern, cases[i].field)
			.String(), cases[i].expected);
	}
}


TEST(CalPeriodTitlesDayFirstMondayFirst)
{
	FakeCalLocale locale = FakeCalLocale::GbLike();
	CalDate cursor(2026, 11, 10);
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_DAY, cursor).String(),
		"10 November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK, cursor).String(),
		"9 – 15 November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_MONTH, cursor).String(),
		"November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_YEAR, cursor).String(),
		"2026");
	// A week across two months and one across two years.
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK,
		CalDate(2026, 10, 28)).String(), "26 October – 1 November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK,
		CalDate(2027, 1, 1)).String(), "28 December 2026 – 3 January 2027");
}


TEST(CalPeriodTitlesMonthFirstSundayFirst)
{
	FakeCalLocale locale = FakeCalLocale::UsLike();
	CalDate cursor(2026, 11, 10);
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_DAY, cursor).String(),
		"November 10, 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK, cursor).String(),
		"November 8 – November 14, 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_MONTH, cursor).String(),
		"November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_YEAR, cursor).String(),
		"2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK,
		CalDate(2026, 11, 1)).String(), "November 1 – November 7, 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK,
		CalDate(2026, 12, 31)).String(),
		"December 27, 2026 – January 2, 2027");
}


TEST(CalPeriodTitleWeekFollowsTheFirstWeekday)
{
	// The same cursor, the same formats, first weekday Sunday and Monday:
	// the week shown is the locale's.
	FakeCalLocale sunday(true, 0, true);
	FakeCalLocale monday(true, 1, true);
	CalDate cursor(2026, 11, 8);	// a Sunday
	CHECK_STR_EQ(CalPeriodTitle(sunday, CAL_PERIOD_WEEK, cursor).String(),
		"8 – 14 November 2026");
	CHECK_STR_EQ(CalPeriodTitle(monday, CAL_PERIOD_WEEK, cursor).String(),
		"2 – 8 November 2026");
}


TEST(CalSystemLocaleEnglishUs)
{
	CalSystemLocale locale("en", "en_US");
	CalDate date(2026, 11, 10);
	CHECK_EQ(locale.FirstWeekday(), 0);
	CHECK(!locale.Use24HourClock());
	CHECK(!locale.DayBeforeMonth());
	CHECK_STR_EQ(locale.MonthName(11, CAL_NAME_FULL).String(), "November");
	CHECK_STR_EQ(locale.MonthName(11, CAL_NAME_ABBREVIATED).String(), "Nov");
	CHECK_STR_EQ(locale.MonthName(11, CAL_NAME_NARROW).String(), "N");
	CHECK_STR_EQ(locale.MonthName(0, CAL_NAME_FULL).String(), "");
	CHECK_STR_EQ(locale.MonthName(13, CAL_NAME_FULL).String(), "");
	CHECK_STR_EQ(locale.WeekdayName(0, CAL_NAME_FULL).String(), "Sunday");
	CHECK_STR_EQ(locale.WeekdayName(2, CAL_NAME_FULL).String(), "Tuesday");
	CHECK_STR_EQ(locale.WeekdayName(2, CAL_NAME_ABBREVIATED).String(), "Tu");
	CHECK_STR_EQ(locale.WeekdayName(6, CAL_NAME_NARROW).String(), "S");
	CHECK_STR_EQ(locale.WeekdayName(7, CAL_NAME_FULL).String(), "");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_FULL).String(),
		"Tuesday, November 10, 2026");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_LONG).String(),
		"November 10, 2026");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_SHORT).String(),
		"11/10/26");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_DAY_MONTH).String(),
		"November 10");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_MONTH_YEAR).String(),
		"November 2026");
	// U+202F (narrow no-break space) before the marker, as the Locale Kit
	// writes it.
	CHECK_STR_EQ(locale.FormatTime(13, 5).String(), "1:05\xe2\x80\xaf" "PM");
	CHECK_STR_EQ(locale.FormatTime(0, 0).String(), "12:00\xe2\x80\xaf" "AM");
	CHECK_STR_EQ(locale.FormatTime(12, 30).String(),
		"12:30\xe2\x80\xaf" "PM");
}


TEST(CalSystemLocaleUserChose24Hours)
{
	// The user's 24 hour choice on 12 hour conventions: the Locale Kit
	// leaves the space that stood before "PM" at the end; it is cut.
	BFormattingConventions conventions("en_US");
	conventions.SetExplicitUse24HourClock(true);
	CalSystemLocale locale(BLanguage("en"), conventions);
	CHECK(locale.Use24HourClock());
	CHECK_STR_EQ(locale.FormatTime(13, 5).String(), "13:05");
	CHECK_STR_EQ(locale.FormatTime(23, 59).String(), "23:59");
}


TEST(CalSystemLocaleEnglishGb)
{
	CalSystemLocale locale("en", "en_GB");
	CalDate date(2026, 11, 10);
	CHECK_EQ(locale.FirstWeekday(), 1);
	CHECK(locale.Use24HourClock());
	CHECK(locale.DayBeforeMonth());
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_FULL).String(),
		"Tuesday 10 November 2026");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_LONG).String(),
		"10 November 2026");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_SHORT).String(),
		"10/11/2026");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_DAY_MONTH).String(),
		"10 November");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_MONTH_YEAR).String(),
		"November 2026");
	CHECK_STR_EQ(locale.FormatTime(13, 5).String(), "13:05");
	CHECK_STR_EQ(locale.FormatTime(0, 0).String(), "00:00");
	// The design's example titles (section 2.1).
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_DAY, date).String(),
		"10 November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_WEEK, date).String(),
		"9 – 15 November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_MONTH, date).String(),
		"November 2026");
	CHECK_STR_EQ(CalPeriodTitle(locale, CAL_PERIOD_YEAR, date).String(),
		"2026");
}


TEST(CalSystemLocaleGerman)
{
	CalSystemLocale locale("de", "de_DE");
	CalDate date(2026, 11, 10);
	CHECK_EQ(locale.FirstWeekday(), 1);
	CHECK(locale.Use24HourClock());
	CHECK(locale.DayBeforeMonth());
	CHECK_STR_EQ(locale.MonthName(3, CAL_NAME_FULL).String(), "März");
	CHECK_STR_EQ(locale.WeekdayName(2, CAL_NAME_FULL).String(), "Dienstag");
	CHECK_STR_EQ(locale.WeekdayName(2, CAL_NAME_ABBREVIATED).String(),
		"Di.");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_LONG).String(),
		"10. November 2026");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_DAY_MONTH).String(),
		"10. November");
	CHECK_STR_EQ(locale.FormatDate(date, CAL_DATE_MONTH_YEAR).String(),
		"November 2026");
	CHECK_STR_EQ(locale.FormatTime(13, 5).String(), "13:05");
}


TEST(CalSystemLocaleDatesAreCivil)
{
	// Formatting never shifts a date, whatever the process's zone: the
	// first and last days of a year and a leap day.
	CalSystemLocale locale("en", "en_GB");
	CHECK_STR_EQ(locale.FormatDate(CalDate(2026, 1, 1), CAL_DATE_LONG)
		.String(), "1 January 2026");
	CHECK_STR_EQ(locale.FormatDate(CalDate(2026, 12, 31), CAL_DATE_LONG)
		.String(), "31 December 2026");
	CHECK_STR_EQ(locale.FormatDate(CalDate(2024, 2, 29), CAL_DATE_LONG)
		.String(), "29 February 2024");
}


TEST(FakeCalLocaleWritesWhatTheLocaleKitWrites)
{
	struct {
		const char* conventions;
		FakeCalLocale fake;
	} cases[] = {
		{ "en_US", FakeCalLocale::UsLike() },
		{ "en_GB", FakeCalLocale::GbLike() },
	};
	const CalDateFormat kFormats[] = { CAL_DATE_FULL, CAL_DATE_LONG,
		CAL_DATE_SHORT, CAL_DATE_DAY_MONTH, CAL_DATE_MONTH_YEAR };
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CalSystemLocale real("en", cases[i].conventions);
		const FakeCalLocale& fake = cases[i].fake;
		CHECK_EQ(fake.FirstWeekday(), real.FirstWeekday());
		CHECK_EQ(fake.Use24HourClock(), real.Use24HourClock());
		CHECK_EQ(fake.DayBeforeMonth(), real.DayBeforeMonth());
		for (int32 month = 1; month <= 12; month++) {
			CHECK_STR_EQ(fake.MonthName(month, CAL_NAME_FULL).String(),
				real.MonthName(month, CAL_NAME_FULL).String());
			CHECK_STR_EQ(fake.MonthName(month, CAL_NAME_NARROW).String(),
				real.MonthName(month, CAL_NAME_NARROW).String());
			if (month != 9) {
				// en_GB abbreviates September as "Sept".
				CHECK_STR_EQ(fake.MonthName(month, CAL_NAME_ABBREVIATED)
					.String(), real.MonthName(month, CAL_NAME_ABBREVIATED)
					.String());
			}
		}
		for (int32 weekday = 0; weekday < 7; weekday++) {
			CHECK_STR_EQ(fake.WeekdayName(weekday, CAL_NAME_FULL).String(),
				real.WeekdayName(weekday, CAL_NAME_FULL).String());
			CHECK_STR_EQ(fake.WeekdayName(weekday, CAL_NAME_ABBREVIATED)
				.String(), real.WeekdayName(weekday, CAL_NAME_ABBREVIATED)
				.String());
			CHECK_STR_EQ(fake.WeekdayName(weekday, CAL_NAME_NARROW).String(),
				real.WeekdayName(weekday, CAL_NAME_NARROW).String());
		}
		for (CalDate date(2026, 1, 3); date < CalDate(2027, 1, 1);
				date = date.AddDays(17)) {
			for (size_t f = 0; f < sizeof(kFormats) / sizeof(kFormats[0]);
					f++) {
				CHECK_STR_EQ(fake.FormatDate(date, kFormats[f]).String(),
					real.FormatDate(date, kFormats[f]).String());
			}
		}
		for (int32 hour = 0; hour < 24; hour++) {
			CHECK_STR_EQ(fake.FormatTime(hour, 5).String(),
				real.FormatTime(hour, 5).String());
		}
		for (CalDate date(2026, 1, 1); date < CalDate(2027, 1, 1);
				date = date.AddDays(5)) {
			CHECK_STR_EQ(CalPeriodTitle(fake, CAL_PERIOD_WEEK, date).String(),
				CalPeriodTitle(real, CAL_PERIOD_WEEK, date).String());
		}
	}
}


TEST(CalSystemLocaleOfTheUser)
{
	// The user's settings are whatever they are: only the ranges and that
	// every format gives text.
	CalSystemLocale locale;
	CHECK(locale.FirstWeekday() >= 0 && locale.FirstWeekday() <= 6);
	CalDate date(2026, 11, 10);
	CHECK(locale.MonthName(11, CAL_NAME_FULL).Length() > 0);
	CHECK(locale.WeekdayName(2, CAL_NAME_FULL).Length() > 0);
	CHECK(locale.FormatDate(date, CAL_DATE_LONG).Length() > 0);
	CHECK(locale.FormatDate(date, CAL_DATE_MONTH_YEAR).Length() > 0);
	CHECK(locale.FormatTime(13, 5).Length() > 0);
	CHECK(CalPeriodTitle(locale, CAL_PERIOD_WEEK, date).Length() > 0);
}
