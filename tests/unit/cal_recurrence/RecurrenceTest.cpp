/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalRecurrence (src/libcal/Recurrence.cpp, standalone-calendar.md 5.6,
// phase 10), area cal_recurrence: the RFC 5545 section 3.8.5 examples of
// the supported subset (with floating times: the rule arithmetic does not
// depend on the zone, and the built-in US rules start in 2007), EXDATE and
// RDATE, overrides that move and cancel, wall-clock time across DST in
// Europe/Berlin and America/Los_Angeles, a series before the window, the
// 2000 and 20000 caps, the time bound on hostile rules, and the refusals
// that make the mirror keep the master as a single event.


#include <HaikuCalendar/Recurrence.h>

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include <OS.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>

#include "UnitTest.h"


namespace {


int64
utc(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0)
{
	CalICalDateTime value;
	value.year = year;
	value.month = month;
	value.day = day;
	value.hour = hour;
	value.minute = minute;
	value.utc = true;
	int64 seconds = 0;
	CalICalendar::ToEpoch(value, &seconds);
	return seconds;
}


std::string
vevent(const std::string& lines, const std::string& uid = "s")
{
	return "BEGIN:VEVENT\r\nUID:" + uid + "\r\nDTSTAMP:20261101T000000Z\r\n"
		+ lines + "END:VEVENT\r\n";
}


// A feed's VEVENTs of one UID: the master (no RECURRENCE-ID) and the
// overrides, expanded on demand.
struct Series {
	explicit Series(const std::string& events)
		:
		master(NULL),
		status(B_ERROR)
	{
		std::string text = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n" + events
			+ "END:VCALENDAR\r\n";
		BString error;
		if (CalICalendar::Parse(text.data(), text.size(), &root, &error)
				!= B_OK) {
			printf("    parse failed: %s\n", error.String());
			return;
		}
		std::vector<const CalICalComponent*> list
			= root.ComponentsNamed("VEVENT");
		for (size_t i = 0; i < list.size(); i++) {
			if (list[i]->Property("RECURRENCE-ID") == NULL)
				master = list[i];
			else
				overrides.push_back(list[i]);
		}
	}

	status_t Expand(int64 from, int64 to, CalRecurrenceLimits* limits = NULL)
	{
		CalRecurrenceLimits own;
		CalRecurrenceWindow window;
		window.from = from;
		window.to = to;
		if (master == NULL)
			return B_ERROR;
		status = CalRecurrence::Expand(*master, overrides, window, NULL,
			limits != NULL ? limits : &own, &instances, &error);
		return status;
	}

	// The local dates (yyyymmdd) of the instances, space separated.
	std::string Dates() const
	{
		std::string text;
		for (size_t i = 0; i < instances.size(); i++) {
			BString value = CalICalendar::FormatDateTime(instances[i].start);
			if (!text.empty())
				text += " ";
			text.append(value.String(), 8);
		}
		return text;
	}

	CalICalComponent			root;
	const CalICalComponent*		master;
	std::vector<const CalICalComponent*> overrides;
	std::vector<CalRecurrenceInstance> instances;
	BString						error;
	status_t					status;
};


const int64 kWideFrom = utc(1990, 1, 1);
const int64 kWideTo = utc(2040, 1, 1);


std::string
expand_dates(const char* start, const char* rule, int64 to = kWideTo,
	const char* extra = "")
{
	Series series(vevent(std::string("DTSTART:") + start + "\r\nRRULE:"
		+ rule + "\r\n" + extra));
	status_t status = series.Expand(kWideFrom, to);
	if (status != B_OK) {
		printf("    %s: %s\n", rule, series.error.String());
		return "(refused)";
	}
	return series.Dates();
}


}	// namespace


// #pragma mark - RFC 5545 3.8.5


TEST(RecurrenceRfcExamples)
{
	struct Case {
		const char*	start;
		const char*	rule;
		int64		to;
		const char*	expected;
	};
	const Case cases[] = {
		// Daily for 10 occurrences.
		{ "19970902T090000", "FREQ=DAILY;COUNT=10", kWideTo,
			"19970902 19970903 19970904 19970905 19970906 19970907 19970908 "
			"19970909 19970910 19970911" },
		// Every other day, forever (to the window).
		{ "19970902T090000", "FREQ=DAILY;INTERVAL=2", utc(1997, 10, 1),
			"19970902 19970904 19970906 19970908 19970910 19970912 19970914 "
			"19970916 19970918 19970920 19970922 19970924 19970926 19970928 "
			"19970930" },
		// Every 10 days, 5 occurrences.
		{ "19970902T090000", "FREQ=DAILY;INTERVAL=10;COUNT=5", kWideTo,
			"19970902 19970912 19970922 19971002 19971012" },
		// Weekly for 10 occurrences.
		{ "19970902T090000", "FREQ=WEEKLY;COUNT=10", kWideTo,
			"19970902 19970909 19970916 19970923 19970930 19971007 19971014 "
			"19971021 19971028 19971104" },
		// Weekly on Tuesday and Thursday for five weeks, both forms.
		{ "19970902T090000",
			"FREQ=WEEKLY;UNTIL=19971007T000000Z;WKST=SU;BYDAY=TU,TH", kWideTo,
			"19970902 19970904 19970909 19970911 19970916 19970918 19970923 "
			"19970925 19970930 19971002" },
		{ "19970902T090000", "FREQ=WEEKLY;COUNT=10;WKST=SU;BYDAY=TU,TH",
			kWideTo,
			"19970902 19970904 19970909 19970911 19970916 19970918 19970923 "
			"19970925 19970930 19971002" },
		// Every other week on Monday, Wednesday and Friday until 24 Dec.
		{ "19970901T090000",
			"FREQ=WEEKLY;INTERVAL=2;UNTIL=19971224T000000Z;WKST=SU;"
			"BYDAY=MO,WE,FR", kWideTo,
			"19970901 19970903 19970905 19970915 19970917 19970919 19970929 "
			"19971001 19971003 19971013 19971015 19971017 19971027 19971029 "
			"19971031 19971110 19971112 19971114 19971124 19971126 19971128 "
			"19971208 19971210 19971212 19971222" },
		// Every other week on Tuesday and Thursday, 8 occurrences.
		{ "19970902T090000",
			"FREQ=WEEKLY;INTERVAL=2;COUNT=8;WKST=SU;BYDAY=TU,TH", kWideTo,
			"19970902 19970904 19970916 19970918 19970930 19971002 19971014 "
			"19971016" },
		// Monthly on the first Friday, 10 occurrences.
		{ "19970905T090000", "FREQ=MONTHLY;COUNT=10;BYDAY=1FR", kWideTo,
			"19970905 19971003 19971107 19971205 19980102 19980206 19980306 "
			"19980403 19980501 19980605" },
		// Every other month on the first and last Sunday.
		{ "19970907T090000", "FREQ=MONTHLY;INTERVAL=2;COUNT=10;BYDAY=1SU,-1SU",
			kWideTo,
			"19970907 19970928 19971102 19971130 19980104 19980125 19980301 "
			"19980329 19980503 19980531" },
		// Monthly on the second-to-last Monday for 6 months.
		{ "19970922T090000", "FREQ=MONTHLY;COUNT=6;BYDAY=-2MO", kWideTo,
			"19970922 19971020 19971117 19971222 19980119 19980216" },
		// Monthly on the third-to-last day, forever (to the window).
		{ "19970928T090000", "FREQ=MONTHLY;BYMONTHDAY=-3", utc(1998, 3, 1),
			"19970928 19971029 19971128 19971229 19980129 19980226" },
		// Monthly on the 2nd and 15th, 10 occurrences.
		{ "19970902T090000", "FREQ=MONTHLY;COUNT=10;BYMONTHDAY=2,15", kWideTo,
			"19970902 19970915 19971002 19971015 19971102 19971115 19971202 "
			"19971215 19980102 19980115" },
		// Monthly on the first and last day, 10 occurrences.
		{ "19970930T090000", "FREQ=MONTHLY;COUNT=10;BYMONTHDAY=1,-1", kWideTo,
			"19970930 19971001 19971031 19971101 19971130 19971201 19971231 "
			"19980101 19980131 19980201" },
		// Every 18 months on the 10th to 15th, 10 occurrences.
		{ "19970910T090000",
			"FREQ=MONTHLY;INTERVAL=18;COUNT=10;BYMONTHDAY=10,11,12,13,14,15",
			kWideTo,
			"19970910 19970911 19970912 19970913 19970914 19970915 19990310 "
			"19990311 19990312 19990313" },
		// Every Tuesday, every other month.
		{ "19970902T090000", "FREQ=MONTHLY;INTERVAL=2;BYDAY=TU",
			utc(1998, 2, 1),
			"19970902 19970909 19970916 19970923 19970930 19971104 19971111 "
			"19971118 19971125 19980106 19980113 19980120 19980127" },
		// Yearly in June and July, 10 occurrences.
		{ "19970610T090000", "FREQ=YEARLY;COUNT=10;BYMONTH=6,7", kWideTo,
			"19970610 19970710 19980610 19980710 19990610 19990710 20000610 "
			"20000710 20010610 20010710" },
		// Every other year in January, February and March.
		{ "19970310T090000", "FREQ=YEARLY;INTERVAL=2;COUNT=10;BYMONTH=1,2,3",
			kWideTo,
			"19970310 19990110 19990210 19990310 20010110 20010210 20010310 "
			"20030110 20030210 20030310" },
		// Every 20th Monday of the year.
		{ "19970519T090000", "FREQ=YEARLY;BYDAY=20MO", utc(2000, 1, 1),
			"19970519 19980518 19990517" },
		// Every Thursday in March.
		{ "19970313T090000", "FREQ=YEARLY;BYMONTH=3;BYDAY=TH", utc(2000, 1, 1),
			"19970313 19970320 19970327 19980305 19980312 19980319 19980326 "
			"19990304 19990311 19990318 19990325" },
		// Every Thursday, only in June, July and August.
		{ "19970605T090000", "FREQ=YEARLY;BYDAY=TH;BYMONTH=6,7,8",
			utc(1998, 1, 1),
			"19970605 19970612 19970619 19970626 19970703 19970710 19970717 "
			"19970724 19970731 19970807 19970814 19970821 19970828" },
		// The first Saturday that follows the first Sunday of the month.
		{ "19970913T090000",
			"FREQ=MONTHLY;BYDAY=SA;BYMONTHDAY=7,8,9,10,11,12,13",
			utc(1998, 7, 1),
			"19970913 19971011 19971108 19971213 19980110 19980207 19980307 "
			"19980411 19980509 19980613" },
		// Every 4 years, the first Tuesday after a Monday in November.
		{ "19961105T090000",
			"FREQ=YEARLY;INTERVAL=4;BYMONTH=11;BYDAY=TU;"
			"BYMONTHDAY=2,3,4,5,6,7,8", utc(2005, 1, 1),
			"19961105 20001107 20041102" },
		// WKST changes the weeks.
		{ "19970805T090000", "FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=MO",
			kWideTo, "19970805 19970810 19970819 19970824" },
		{ "19970805T090000", "FREQ=WEEKLY;INTERVAL=2;COUNT=4;BYDAY=TU,SU;WKST=SU",
			kWideTo, "19970805 19970817 19970819 19970831" },
		// An invalid date (30 February) is no instance.
		{ "20070115T090000", "FREQ=MONTHLY;BYMONTHDAY=15,30;COUNT=5", kWideTo,
			"20070115 20070130 20070215 20070315 20070330" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		std::string dates = expand_dates(cases[i].start, cases[i].rule,
			cases[i].to);
		if (dates != cases[i].expected)
			printf("    case %d: %s\n", (int)i, cases[i].rule);
		CHECK_EQ(dates, std::string(cases[i].expected));
	}

	// Every Friday the 13th, DTSTART excluded.
	CHECK_EQ(expand_dates("19970902T090000", "FREQ=MONTHLY;BYDAY=FR;BYMONTHDAY=13",
			utc(2001, 1, 1), "EXDATE:19970902T090000\r\n"),
		std::string("19980213 19980313 19981113 19990813 20001013"));
}


TEST(RecurrenceRfcExamplesUntil)
{
	// Daily until 24 December 1997: 113 instances.
	Series daily(vevent("DTSTART:19970902T090000\r\n"
		"RRULE:FREQ=DAILY;UNTIL=19971224T000000Z\r\n"));
	CHECK_STATUS(daily.Expand(kWideFrom, kWideTo), B_OK);
	CHECK_EQ(daily.instances.size(), (size_t)113);
	CHECK_EQ(daily.Dates().substr(daily.Dates().size() - 8),
		std::string("19971223"));

	// Every day in January for 3 years, as YEARLY and as DAILY.
	const char* const rules[] = {
		"FREQ=YEARLY;UNTIL=20000131T140000Z;BYMONTH=1;"
			"BYDAY=SU,MO,TU,WE,TH,FR,SA",
		"FREQ=DAILY;UNTIL=20000131T140000Z;BYMONTH=1"
	};
	for (size_t i = 0; i < 2; i++) {
		Series january(vevent(std::string("DTSTART:19980101T090000\r\nRRULE:")
			+ rules[i] + "\r\n"));
		CHECK_STATUS(january.Expand(kWideFrom, kWideTo), B_OK);
		CHECK_EQ(january.instances.size(), (size_t)93);
		std::string dates = january.Dates();
		CHECK_EQ(dates.substr(0, 8), std::string("19980101"));
		CHECK_EQ(dates.substr(dates.size() - 8), std::string("20000131"));
		CHECK(dates.find("19990201") == std::string::npos);
	}
}


// #pragma mark - EXDATE, RDATE, overrides


TEST(RecurrenceExdateAndRdate)
{
	CHECK_EQ(expand_dates("19970902T090000", "FREQ=DAILY;COUNT=3", kWideTo,
			"RDATE:19970910T090000,19970912T090000\r\n"
			"EXDATE:19970903T090000\r\n"),
		std::string("19970902 19970904 19970910 19970912"));
	// An RDATE on an instance is not a second one; a DATE EXDATE removes
	// that day of a timed series.
	CHECK_EQ(expand_dates("19970902T090000", "FREQ=DAILY;COUNT=3", kWideTo,
			"RDATE:19970903T090000\r\nEXDATE;VALUE=DATE:19970904\r\n"),
		std::string("19970902 19970903"));
	// An all-day series.
	CHECK_EQ(expand_dates("20261224", "FREQ=YEARLY;COUNT=3", kWideTo),
		std::string("20261224 20271224 20281224"));
	// RDATE alone makes a series.
	Series rdates(vevent("DTSTART:20261110T090000Z\r\n"
		"RDATE:20261117T090000Z\r\n"));
	CHECK(CalRecurrence::IsSeries(*rdates.master));
	CHECK_STATUS(rdates.Expand(kWideFrom, kWideTo), B_OK);
	CHECK_EQ(rdates.Dates(), std::string("20261110 20261117"));
}


TEST(RecurrenceOverridesMoveAndCancel)
{
	Series series(vevent("DTSTART:20261110T090000Z\r\n"
			"DTEND:20261110T100000Z\r\nSUMMARY:Standup\r\n"
			"RRULE:FREQ=DAILY;COUNT=5\r\n")
		+ vevent("RECURRENCE-ID:20261111T090000Z\r\n"
			"DTSTART:20261111T150000Z\r\nDTEND:20261111T160000Z\r\n"
			"SUMMARY:Moved\r\n")
		+ vevent("RECURRENCE-ID:20261112T090000Z\r\n"
			"DTSTART:20261112T090000Z\r\nSTATUS:CANCELLED\r\n"));
	CHECK_EQ(series.overrides.size(), (size_t)2);
	CHECK_STATUS(series.Expand(kWideFrom, kWideTo), B_OK);
	CHECK_EQ(series.Dates(), std::string("20261110 20261111 20261113 20261114"));
	CHECK(series.instances[0].override == NULL);
	CHECK(series.instances[1].override == series.overrides[0]);
	CHECK_EQ(series.instances[1].startUtc, utc(2026, 11, 11, 9));
	CHECK(series.instances[2].override == NULL);

	// The VEVENT of a generated instance.
	CalICalComponent occurrence;
	CHECK_STATUS(CalRecurrence::Occurrence(*series.master,
		series.instances[2], NULL, &occurrence), B_OK);
	CHECK(occurrence.Property("RRULE") == NULL);
	CHECK_STR_EQ(occurrence.Property("DTSTART")->Value().String(),
		"20261113T090000Z");
	CHECK_STR_EQ(occurrence.Property("DTEND")->Value().String(),
		"20261113T100000Z");
	CHECK_STR_EQ(occurrence.Property("RECURRENCE-ID")->Value().String(),
		"20261113T090000Z");
	CHECK_STR_EQ(occurrence.Property("SUMMARY")->Text().String(), "Standup");
	CHECK_STR_EQ(occurrence.Property("UID")->Text().String(), "s");
}


// #pragma mark - DST


namespace {


// The UTC starts of a daily series at 09:00 in zone, and the attributes
// Derive gives one occurrence file of it.
bool
check_wall_clock(const char* zone, const char* first, int32 count,
	const std::vector<int64>& expected)
{
	std::string tz = std::string(";TZID=") + zone + ":";
	char rule[64];
	snprintf(rule, sizeof(rule), "RRULE:FREQ=DAILY;COUNT=%d\r\n", (int)count);
	Series series(vevent("DTSTART" + tz + first + "T090000\r\nDTEND" + tz
		+ first + "T100000\r\n" + rule));
	if (series.Expand(kWideFrom, kWideTo) != B_OK
		|| series.instances.size() != expected.size()) {
		printf("    %s: %s\n", zone, series.error.String());
		return false;
	}
	for (size_t i = 0; i < expected.size(); i++) {
		const CalRecurrenceInstance& instance = series.instances[i];
		if (instance.startUtc != expected[i] || instance.start.hour != 9
			|| instance.start.tzid != zone) {
			printf("    %s: instance %d at %lld\n", zone, (int)i,
				(long long)instance.startUtc);
			return false;
		}
		CalICalComponent calendar("VCALENDAR");
		CalICalComponent event;
		CalEventAttributes derived;
		BString error;
		if (CalRecurrence::Occurrence(*series.master, instance, NULL, &event)
				!= B_OK)
			return false;
		calendar.AddComponent(event);
		if (CalEventAttributes::Derive(calendar, "Feed", &derived, &error)
				!= B_OK
			|| derived.start != expected[i] || derived.end != expected[i] + 3600
			|| !derived.hasRecurrenceId || derived.recurrenceId != expected[i]
			|| !derived.rrule.IsEmpty()) {
			printf("    %s: occurrence %d derived %lld: %s\n", zone, (int)i,
				(long long)derived.start, error.String());
			return false;
		}
	}
	return true;
}


}	// namespace


TEST(RecurrenceKeepsWallClockAcrossDst)
{
	// Europe/Berlin: summer time from 29 March 2026 01:00 UTC.
	std::vector<int64> berlin;
	for (int32 day = 25; day <= 31; day++)
		berlin.push_back(utc(2026, 3, day, day < 29 ? 8 : 7));
	CHECK(check_wall_clock("Europe/Berlin", "20260325", 7, berlin));
	// And back on 25 October 2026.
	std::vector<int64> autumn;
	for (int32 day = 23; day <= 26; day++)
		autumn.push_back(utc(2026, 10, day, day < 25 ? 7 : 8));
	CHECK(check_wall_clock("Europe/Berlin", "20261023", 4, autumn));
	// America/Los_Angeles: daylight time from 8 March 2026 10:00 UTC.
	std::vector<int64> la;
	for (int32 day = 5; day <= 10; day++)
		la.push_back(utc(2026, 3, day, day < 8 ? 17 : 16));
	CHECK(check_wall_clock("America/Los_Angeles", "20260305", 6, la));

	// A UTC UNTIL against a zoned series is compared in UTC: 07:00Z on
	// 30 March is 09:00 in Berlin, the last instance.
	Series until(vevent("DTSTART;TZID=Europe/Berlin:20260325T090000\r\n"
		"RRULE:FREQ=DAILY;UNTIL=20260330T070000Z\r\n"));
	CHECK_STATUS(until.Expand(kWideFrom, kWideTo), B_OK);
	CHECK_EQ(until.Dates(),
		std::string("20260325 20260326 20260327 20260328 20260329 20260330"));
}


// #pragma mark - Window and caps


TEST(RecurrenceSeriesBeforeTheWindow)
{
	const char* const rules[] = {
		"FREQ=DAILY;UNTIL=20200101T000000Z", "FREQ=WEEKLY;COUNT=10"
	};
	for (size_t i = 0; i < 2; i++) {
		Series series(vevent(std::string("DTSTART:20190101T090000Z\r\nRRULE:")
			+ rules[i] + "\r\n"));
		CHECK_STATUS(series.Expand(utc(2026, 10, 11), utc(2027, 12, 15)), B_OK);
		CHECK(series.instances.empty());
	}
	// Only the window's part of an endless series (Tuesdays).
	Series endless(vevent("DTSTART:20190101T090000Z\r\n"
		"RRULE:FREQ=WEEKLY\r\n"));
	CHECK_STATUS(endless.Expand(utc(2026, 11, 1), utc(2026, 11, 15)), B_OK);
	CHECK_EQ(endless.Dates(), std::string("20261103 20261110"));
}


TEST(RecurrencePerSeriesCap)
{
	CalRecurrenceLimits limits;
	Series exact(vevent("DTSTART:20260101T090000Z\r\n"
		"RRULE:FREQ=DAILY;COUNT=2000\r\n"));
	CHECK_STATUS(exact.Expand(kWideFrom, kWideTo, &limits), B_OK);
	CHECK_EQ(exact.instances.size(), (size_t)2000);
	CHECK_EQ(limits.usedTotal, (int32)2000);

	Series over(vevent("DTSTART:20260101T090000Z\r\n"
		"RRULE:FREQ=DAILY\r\n"));
	CHECK_STATUS(over.Expand(utc(2026, 1, 1), utc(2033, 1, 1), &limits),
		B_BUFFER_OVERFLOW);
	CHECK(over.instances.empty());
	CHECK_STR_EQ(over.error.String(), "more than 2000 occurrences");
	CHECK_EQ(limits.usedTotal, (int32)2000);

	// RDATEs count too.
	std::string rdate = "RDATE:";
	for (int32 i = 0; i < 2100; i++) {
		CalICalDateTime at;
		CalICalendar::FromEpoch(utc(2026, 1, 1, 9) + i * 3600LL, &at);
		rdate += (i == 0 ? "" : ",");
		rdate += CalICalendar::FormatDateTime(at).String();
	}
	Series many(vevent("DTSTART:20260101T090000Z\r\n" + rdate + "\r\n"));
	CHECK_STATUS(many.Expand(kWideFrom, kWideTo), B_BUFFER_OVERFLOW);
}


TEST(RecurrencePerCalendarCap)
{
	CalRecurrenceLimits limits;
	for (int32 i = 0; i < 10; i++) {
		Series series(vevent("DTSTART:20260101T090000Z\r\n"
			"RRULE:FREQ=DAILY;COUNT=2000\r\n"));
		CHECK_STATUS(series.Expand(kWideFrom, kWideTo, &limits), B_OK);
	}
	CHECK_EQ(limits.usedTotal, (int32)20000);
	Series one(vevent("DTSTART:20260101T090000Z\r\n"
		"RRULE:FREQ=DAILY;COUNT=1\r\n"));
	CHECK_STATUS(one.Expand(kWideFrom, kWideTo, &limits), B_BUFFER_OVERFLOW);
	CHECK_STR_EQ(one.error.String(),
		"more than 20000 occurrences in the calendar");
	CHECK_EQ(limits.usedTotal, (int32)20000);
	// A series with nothing in the window still expands.
	Series none(vevent("DTSTART:20260101T090000Z\r\n"
		"RRULE:FREQ=DAILY;COUNT=1\r\n"));
	CHECK_STATUS(none.Expand(utc(2027, 1, 1), utc(2028, 1, 1), &limits), B_OK);
}


TEST_WITH_TIMEOUT(RecurrenceHostileRulesAreBounded, 120)
{
	// A rule that never matches walked from year 1 for COUNT: the window's
	// end stops it.
	const char* const never = "DTSTART:00010101T090000Z\r\n"
		"RRULE:FREQ=DAILY;COUNT=2000000000;BYMONTH=2;BYMONTHDAY=30\r\n";
	CalRecurrenceLimits limits;
	bigtime_t began = system_time();
	Series one(vevent(never));
	CHECK_STATUS(one.Expand(utc(2026, 10, 11), utc(2027, 12, 15), &limits),
		B_OK);
	CHECK(one.instances.empty());
	CHECK(limits.usedSteps > 700000 && limits.usedSteps <= 1000000);
	printf("    one hostile series: %lld steps in %lld ms\n",
		(long long)limits.usedSteps, (long long)(system_time() - began) / 1000);

	// Forty of them in one calendar: the step budget ends the expansion.
	limits = CalRecurrenceLimits();
	began = system_time();
	int32 refused = 0;
	for (int32 i = 0; i < 40; i++) {
		Series series(vevent(never));
		if (series.Expand(utc(2026, 10, 11), utc(2027, 12, 15), &limits)
				== B_BUFFER_OVERFLOW)
			refused++;
	}
	bigtime_t elapsed = system_time() - began;
	printf("    40 hostile series: %lld steps, %d refused, %lld ms\n",
		(long long)limits.usedSteps, (int)refused,
		(long long)elapsed / 1000);
	CHECK(refused >= 10);
	CHECK(limits.usedSteps <= limits.maxSteps + 1000);
	CHECK(elapsed < 60000000);

	// A series over its own step budget.
	limits = CalRecurrenceLimits();
	limits.maxSeriesSteps = 1000;
	Series slow(vevent("DTSTART:20260101T090000Z\r\n"
		"RRULE:FREQ=DAILY;COUNT=5000\r\n"));
	CHECK_STATUS(slow.Expand(kWideFrom, kWideTo, &limits), B_BUFFER_OVERFLOW);
	CHECK_STR_EQ(slow.error.String(), "the rule takes too long to expand");

	// A huge INTERVAL and a huge COUNT end at the window or year 9999.
	CHECK_EQ(expand_dates("20260101T090000Z", "FREQ=YEARLY;INTERVAL=2147483647"),
		std::string("20260101"));
	Series monthly(vevent("DTSTART:20260101T090000Z\r\n"
		"RRULE:FREQ=MONTHLY;INTERVAL=1000;COUNT=2000000000\r\n"));
	CHECK_STATUS(monthly.Expand(kWideFrom, utc(9999, 1, 1)), B_OK);
	CHECK_EQ(monthly.instances.size(), (size_t)96);
	CHECK_EQ(monthly.Dates().substr(0, 26),
		std::string("20260101 21090501 21920901"));
}


// #pragma mark - Refusals


TEST(RecurrenceRefusesUnsupportedAndBadRules)
{
	const char* const unsupported[] = {
		"FREQ=MONTHLY;BYDAY=TU,WE,TH;BYSETPOS=3",
		"FREQ=YEARLY;BYWEEKNO=20;BYDAY=MO",
		"FREQ=YEARLY;BYYEARDAY=1,100,200",
		"FREQ=DAILY;BYHOUR=9,10",
		"FREQ=DAILY;BYMINUTE=0,20,40",
		"FREQ=DAILY;BYSECOND=0",
		"FREQ=HOURLY;INTERVAL=3",
		"FREQ=MINUTELY",
		"RSCALE=GREGORIAN;FREQ=YEARLY",
		"FREQ=DAILY;X-FOO=1",
	};
	for (size_t i = 0; i < sizeof(unsupported) / sizeof(unsupported[0]);
			i++) {
		Series series(vevent(std::string("DTSTART:20261110T090000Z\r\nRRULE:")
			+ unsupported[i] + "\r\n"));
		if (series.Expand(kWideFrom, kWideTo) != B_NOT_SUPPORTED)
			printf("    %s\n", unsupported[i]);
		CHECK_STATUS(series.status, B_NOT_SUPPORTED);
		CHECK(series.instances.empty());
		CHECK(!series.error.IsEmpty());
	}
	const char* const bad[] = {
		"", "COUNT=3", "FREQ=", "FREQ=FORTNIGHTLY", "FREQ=DAILY;COUNT=0",
		"FREQ=DAILY;COUNT=abc", "FREQ=DAILY;INTERVAL=0",
		"FREQ=DAILY;COUNT=3;UNTIL=20270101T000000Z", "FREQ=DAILY;FREQ=DAILY",
		"FREQ=WEEKLY;BYDAY=1MO", "FREQ=WEEKLY;BYMONTHDAY=1",
		"FREQ=MONTHLY;BYMONTH=13", "FREQ=MONTHLY;BYMONTHDAY=0",
		"FREQ=MONTHLY;BYMONTHDAY=32", "FREQ=MONTHLY;BYDAY=0MO",
		"FREQ=MONTHLY;BYDAY=XX", "FREQ=YEARLY;BYDAY=54MO",
		"FREQ=DAILY;UNTIL=tomorrow", "FREQ=DAILY;WKST=XX", "FREQ=DAILY;;",
		"FREQ=DAILY;COUNT=99999999999",
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
		Series series(vevent(std::string("DTSTART:20261110T090000Z\r\nRRULE:")
			+ bad[i] + "\r\n"));
		if (series.Expand(kWideFrom, kWideTo) != B_BAD_DATA)
			printf("    '%s'\n", bad[i]);
		CHECK_STATUS(series.status, B_BAD_DATA);
		CHECK(series.instances.empty());
	}
	// Two RRULEs, EXRULE, a PERIOD RDATE, an override with RANGE.
	const char* const others[] = {
		"RRULE:FREQ=DAILY;COUNT=2\r\nRRULE:FREQ=WEEKLY;COUNT=2\r\n",
		"RRULE:FREQ=DAILY;COUNT=2\r\nEXRULE:FREQ=WEEKLY\r\n",
		"RDATE;VALUE=PERIOD:20261120T090000Z/PT1H\r\n",
	};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++) {
		Series series(vevent(std::string("DTSTART:20261110T090000Z\r\n")
			+ others[i]));
		CHECK_STATUS(series.Expand(kWideFrom, kWideTo), B_NOT_SUPPORTED);
	}
	Series range(vevent("DTSTART:20261110T090000Z\r\n"
			"RRULE:FREQ=DAILY;COUNT=5\r\n")
		+ vevent("RECURRENCE-ID;RANGE=THISANDFUTURE:20261112T090000Z\r\n"
			"DTSTART:20261112T100000Z\r\n"));
	CHECK_STATUS(range.Expand(kWideFrom, kWideTo), B_NOT_SUPPORTED);

	// An unknown zone with no resolver.
	Series zone(vevent("DTSTART;TZID=Mars/Olympus:20261110T090000\r\n"
		"RRULE:FREQ=DAILY;COUNT=2\r\n"));
	CHECK_STATUS(zone.Expand(kWideFrom, kWideTo), B_NOT_SUPPORTED);
	CHECK(!CalRecurrence::IsSeries(*Series(vevent(
		"DTSTART:20261110T090000Z\r\n")).master));
}
