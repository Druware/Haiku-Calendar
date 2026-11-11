/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The UI-free parts of the event window (area calendar_editor): the date
// and time fields in the order and clock of the locale (en_US-like and
// en_GB-like fakes, which the calendar_time area pins to the Locale Kit),
// two-digit years, AM/PM markers, refusals; the repeat line from RRULE
// values; the text of every validation problem; the draft as a request
// message keeps its exact UTC times.


#include <set>

#include "EditorSupport.h"
#include "UnitTest.h"


namespace {


bool
date_is(const CalLocale& locale, const char* text, int32 year, int32 month,
	int32 day, const CalDate& reference = CalDate(2026, 11, 10))
{
	CalDate date;
	if (!CalParseDateField(locale, text, reference, &date)) {
		printf("    \"%s\" refused\n", text);
		return false;
	}
	if (date != CalDate(year, month, day)) {
		printf("    \"%s\" read as %d-%d-%d\n", text, (int)date.year,
			(int)date.month, (int)date.day);
		return false;
	}
	return true;
}


bool
date_refused(const CalLocale& locale, const char* text)
{
	CalDate date;
	return !CalParseDateField(locale, text, CalDate(2026, 11, 10), &date);
}


bool
time_is(const CalLocale& locale, const char* text, int32 hour, int32 minute)
{
	int32 h = -1;
	int32 m = -1;
	if (!CalParseTimeField(locale, text, &h, &m)) {
		printf("    \"%s\" refused\n", text);
		return false;
	}
	if (h != hour || m != minute) {
		printf("    \"%s\" read as %d:%d\n", text, (int)h, (int)m);
		return false;
	}
	return true;
}


bool
time_refused(const CalLocale& locale, const char* text)
{
	int32 h;
	int32 m;
	return !CalParseTimeField(locale, text, &h, &m);
}


}	// namespace


TEST(FieldsDateInLocaleOrder)
{
	FakeCalLocale gb = FakeCalLocale::GbLike();
	FakeCalLocale us = FakeCalLocale::UsLike();

	CHECK_STR_EQ(CalFormatDateField(gb, CalDate(2026, 11, 10)).String(),
		"10/11/2026");
	CHECK_STR_EQ(CalFormatDateField(us, CalDate(2026, 11, 10)).String(),
		"11/10/26");
	CHECK(date_is(gb, "10/11/2026", 2026, 11, 10));
	CHECK(date_is(gb, "1/2/26", 2026, 2, 1));
	CHECK(date_is(gb, " 10.11.2026 ", 2026, 11, 10));
	CHECK(date_is(us, "11/10/26", 2026, 11, 10));
	CHECK(date_is(us, "2/1/2027", 2027, 2, 1));
	// yyyy-mm-dd in every locale.
	CHECK(date_is(gb, "2026-11-10", 2026, 11, 10));
	CHECK(date_is(us, "2026-02-01", 2026, 2, 1));
	// A two-digit year in the century nearest the reference.
	CHECK(date_is(us, "1/1/01", 2101, 1, 1, CalDate(2099, 6, 1)));
	CHECK(date_is(us, "1/1/99", 1999, 1, 1, CalDate(2026, 6, 1)));
	CHECK(date_is(us, "1/1/70", 2070, 1, 1, CalDate(2026, 6, 1)));

	// Every day of a leap year round trips in both locales.
	for (CalDate date(2028, 1, 1); date < CalDate(2029, 1, 1);
			date = date.AddDays(1)) {
		CalDate back;
		CHECK(CalParseDateField(gb, CalFormatDateField(gb, date).String(),
			date, &back) && back == date);
		CHECK(CalParseDateField(us, CalFormatDateField(us, date).String(),
			date, &back) && back == date);
	}

	CHECK(date_refused(gb, "31/02/2026"));
	CHECK(date_refused(gb, "10/13/2026"));
	CHECK(date_refused(gb, "10 Nov 2026"));
	CHECK(date_refused(gb, "10/11"));
	CHECK(date_refused(gb, ""));
	CHECK(date_refused(gb, "1/2/3/4"));
	CHECK(date_refused(us, "13/1/26"));
}


TEST(FieldsTimeInLocaleClock)
{
	FakeCalLocale gb = FakeCalLocale::GbLike();
	FakeCalLocale us = FakeCalLocale::UsLike();

	CHECK_STR_EQ(CalFormatTimeField(gb, 13, 5).String(), "13:05");
	CHECK_STR_EQ(CalFormatTimeField(us, 13, 5).String(),
		"1:05\xe2\x80\xafPM");
	CHECK(time_is(us, "1:05\xe2\x80\xafPM", 13, 5));
	CHECK(time_is(us, "1:05 pm", 13, 5));
	CHECK(time_is(us, "12:00 AM", 0, 0));
	CHECK(time_is(us, "12 pm", 12, 0));
	CHECK(time_is(us, "9a", 9, 0));
	CHECK(time_is(us, "13:05", 13, 5));
	CHECK(time_is(gb, "13:05", 13, 5));
	CHECK(time_is(gb, "13.05", 13, 5));
	CHECK(time_is(gb, "1305", 13, 5));
	CHECK(time_is(gb, "905", 9, 5));
	CHECK(time_is(gb, "9", 9, 0));
	CHECK(time_is(gb, "0:00", 0, 0));
	CHECK(time_is(gb, "23:59", 23, 59));
	CHECK(time_is(gb, "2 PM", 14, 0));

	for (int32 hour = 0; hour < 24; hour++) {
		for (int32 minute = 0; minute < 60; minute += 7) {
			int32 h;
			int32 m;
			CHECK(CalParseTimeField(gb, CalFormatTimeField(gb, hour,
				minute).String(), &h, &m) && h == hour && m == minute);
			CHECK(CalParseTimeField(us, CalFormatTimeField(us, hour,
				minute).String(), &h, &m) && h == hour && m == minute);
		}
	}

	CHECK(time_refused(gb, "24:00"));
	CHECK(time_refused(gb, "12:60"));
	CHECK(time_refused(gb, "12:5"));
	CHECK(time_refused(gb, "13:05 PM"));
	CHECK(time_refused(gb, "0 AM"));
	CHECK(time_refused(gb, "noon"));
	CHECK(time_refused(gb, "1:2:3"));
	CHECK(time_refused(gb, "12345"));
	CHECK(time_refused(gb, ""));
}


TEST(FieldsRepeatLine)
{
	FakeCalLocale gb = FakeCalLocale::GbLike();
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=DAILY").String(),
		"Repeats every day");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=DAILY;INTERVAL=2").String(),
		"Repeats every 2 days");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=WEEKLY;BYDAY=MO,WE").String(),
		"Repeats every week on Monday, Wednesday");
	CHECK_STR_EQ(CalDescribeRepeat(gb,
		"freq=weekly;interval=3;byday=fr;until=20270101T000000Z").String(),
		"Repeats every 3 weeks on Friday");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=MONTHLY").String(),
		"Repeats every month");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=YEARLY;COUNT=5").String(),
		"Repeats every year");
	// More than the line can say, or nothing: just "Repeats".
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=MONTHLY;BYDAY=1MO").String(),
		"Repeats");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=MONTHLY;BYMONTHDAY=3").String(),
		"Repeats");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=HOURLY").String(), "Repeats");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "FREQ=DAILY;INTERVAL=0").String(),
		"Repeats");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "garbage").String(), "Repeats");
	CHECK_STR_EQ(CalDescribeRepeat(gb, "").String(), "Repeats");
	CHECK_STR_EQ(CalDescribeRepeat(gb, NULL).String(), "Repeats");
}


TEST(FieldsEveryProblemHasText)
{
	CHECK(CalDraftProblemText(CAL_DRAFT_VALID).IsEmpty());
	const CalDraftProblem problems[] = { CAL_DRAFT_BAD_START,
		CAL_DRAFT_BAD_END, CAL_DRAFT_END_BEFORE_START,
		CAL_DRAFT_LAST_DAY_BEFORE_FIRST, CAL_DRAFT_BAD_ALERT };
	std::set<std::string> texts;
	for (size_t i = 0; i < sizeof(problems) / sizeof(problems[0]); i++) {
		BString text = CalDraftProblemText(problems[i]);
		CHECK(!text.IsEmpty());
		texts.insert(text.String());
	}
	CHECK_EQ(texts.size(), sizeof(problems) / sizeof(problems[0]));
	CHECK_STR_EQ(CalDraftProblemText(CAL_DRAFT_END_BEFORE_START).String(),
		"The event ends before it starts.");
}


TEST(FieldsDraftMessageKeepsExactTimes)
{
	CalFixedZone zone(3600);
	CalEventDraft draft;
	// A start with seconds, as a file may have it: unchanged fields give
	// back these exact values.
	draft.SetTimes(kEdNoon + 30, kEdNoon + 3630, false, zone);
	draft.title = "Lunch";
	draft.location = "Canteen";
	draft.notes = "Bring\nthe list";
	draft.alertMinutes = kCalAlertCustom;
	BMessage message;
	CHECK_STATUS(CalEventIo::AddDraft(&message, draft, zone), B_OK);
	CalEventDraft back;
	CHECK_STATUS(CalEventIo::GetDraft(&message, zone, &back), B_OK);
	int64 start;
	int64 end;
	CHECK_STATUS(back.GetTimes(zone, &start, &end), B_OK);
	CHECK_EQ(start, kEdNoon + 30);
	CHECK_EQ(end, kEdNoon + 3630);
	CHECK(!back.allDay);
	CHECK_STR_EQ(back.title.String(), "Lunch");
	CHECK_STR_EQ(back.location.String(), "Canteen");
	CHECK_STR_EQ(back.notes.String(), "Bring\nthe list");
	CHECK_EQ(back.alertMinutes, kCalAlertCustom);

	// All-day: the UTC midnights, end exclusive.
	CalEventDraft allDay;
	allDay.allDay = true;
	allDay.start = CalDateTime(CalDate(2026, 11, 14));
	allDay.end = CalDateTime(CalDate(2026, 11, 15));
	BMessage dayMessage;
	CHECK_STATUS(CalEventIo::AddDraft(&dayMessage, allDay, zone), B_OK);
	CHECK_STATUS(CalEventIo::GetDraft(&dayMessage, zone, &back), B_OK);
	CHECK(back.allDay);
	CHECK(back.start.date == CalDate(2026, 11, 14));
	CHECK(back.end.date == CalDate(2026, 11, 15));

	// An invalid draft makes no message; a message without times no draft.
	CalEventDraft invalid = draft;
	invalid.end = CalDateTime(CalDate(2026, 11, 9), 10, 0);
	BMessage refused;
	CHECK_STATUS(CalEventIo::AddDraft(&refused, invalid, zone), B_BAD_VALUE);
	BMessage empty;
	CHECK_STATUS(CalEventIo::GetDraft(&empty, zone, &back), B_BAD_VALUE);
}
