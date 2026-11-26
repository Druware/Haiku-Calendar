/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalEventDraft (sections 4.2 and 4.3 of docs/design/calendar-app.md,
// area calendar_edit): the validation table, the UTF-8 cuts, the draft of
// a parsed file, and the draft written into an existing parsed .ics keeping
// unknown properties, VTIMEZONE and other VEVENTs byte for byte; all-day
// versus timed writing; alarm add, change, remove and the custom alarm left
// alone; an edit in the repeated hour that leaves the time where it was.


#include <stdio.h>
#include <string.h>

#include <string>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>

#include "EditSupport.h"
#include "UnitTest.h"

#include "../../../src/calendar/model/CalEventDraft.h"
#include "../../../src/calendar/model/CalTime.h"


namespace {


CalDateTime
wall(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0)
{
	return CalDateTime(CalDate(year, month, day), hour, minute);
}


int64
utc(int32 year, int32 month, int32 day, int32 hour = 0, int32 minute = 0)
{
	return CalUtcSeconds(wall(year, month, day, hour, minute));
}


CalEventDraft
timed_draft(const CalDateTime& start, const CalDateTime& end)
{
	CalEventDraft draft;
	draft.start = start;
	draft.end = end;
	return draft;
}


// A file another program wrote: a VTIMEZONE, a calendar property, an
// event in a named zone with unknown properties and an attendee, and a
// second VEVENT (an override) that must come through unchanged.
const char* const kRichText =
	"BEGIN:VCALENDAR\r\n"
	"VERSION:2.0\r\n"
	"PRODID:-//EmTest//EN\r\n"
	"X-WR-CALNAME:Work\r\n"
	"BEGIN:VTIMEZONE\r\n"
	"TZID:Europe/Berlin\r\n"
	"BEGIN:STANDARD\r\n"
	"DTSTART:19701025T030000\r\n"
	"TZOFFSETFROM:+0200\r\n"
	"TZOFFSETTO:+0100\r\n"
	"END:STANDARD\r\n"
	"END:VTIMEZONE\r\n"
	"BEGIN:VEVENT\r\n"
	"UID:uid-rich\r\n"
	"DTSTAMP:20261110T110000Z\r\n"
	"DTSTART;TZID=Europe/Berlin:20261110T120000\r\n"
	"DTEND;TZID=Europe/Berlin:20261110T130000\r\n"
	"SUMMARY:Lunch\\, with Bob\r\n"
	"LOCATION:Canteen\r\n"
	"DESCRIPTION:Line one\\nLine two\r\n"
	"X-EM-TEST;X-P=1:keep me\r\n"
	"ATTENDEE;CN=Bob;ROLE=REQ-PARTICIPANT:mailto:bob@example.com\r\n"
	"END:VEVENT\r\n"
	"BEGIN:VEVENT\r\n"
	"UID:uid-rich\r\n"
	"RECURRENCE-ID:20261111T110000Z\r\n"
	"DTSTART:20261111T110000Z\r\n"
	"DTEND:20261111T120000Z\r\n"
	"SUMMARY:Other\r\n"
	"END:VEVENT\r\n"
	"END:VCALENDAR\r\n";

const char* const kOverride =
	"BEGIN:VEVENT\r\n"
	"UID:uid-rich\r\n"
	"RECURRENCE-ID:20261111T110000Z\r\n"
	"DTSTART:20261111T110000Z\r\n"
	"DTEND:20261111T120000Z\r\n"
	"SUMMARY:Other\r\n"
	"END:VEVENT\r\n";

const char* const kTimezone =
	"BEGIN:VTIMEZONE\r\n"
	"TZID:Europe/Berlin\r\n"
	"BEGIN:STANDARD\r\n"
	"DTSTART:19701025T030000\r\n"
	"TZOFFSETFROM:+0200\r\n"
	"TZOFFSETTO:+0100\r\n"
	"END:STANDARD\r\n"
	"END:VTIMEZONE\r\n";


bool
contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


std::string
replaced(std::string text, const char* from, const char* to)
{
	size_t at = text.find(from);
	if (at != std::string::npos)
		text.replace(at, strlen(from), to);
	return text;
}


// The one event of a written calendar parsed again.
bool
derive(const CalICalComponent& calendar, CalEventAttributes* derived)
{
	BString error;
	return CalEventAttributes::Derive(calendar, "", derived, &error) == B_OK;
}


}	// namespace


TEST(DraftValidationTable)
{
	struct Case {
		bool			allDay;
		CalDateTime		start;
		CalDateTime		end;
		int32			alert;
		CalDraftProblem	expected;
	};
	const Case cases[] = {
		{ false, wall(2026, 11, 10, 9), wall(2026, 11, 10, 10),
			kCalAlertNone, CAL_DRAFT_VALID },
		{ false, wall(2026, 11, 10, 9), wall(2026, 11, 10, 9),
			15, CAL_DRAFT_VALID },
		{ false, wall(2026, 11, 10, 23, 59), wall(2026, 11, 11, 0, 30),
			0, CAL_DRAFT_VALID },
		{ false, wall(2026, 11, 10, 10), wall(2026, 11, 10, 9, 59),
			kCalAlertNone, CAL_DRAFT_END_BEFORE_START },
		{ false, wall(2026, 11, 10, 24), wall(2026, 11, 11, 1),
			kCalAlertNone, CAL_DRAFT_BAD_START },
		{ false, wall(2026, 11, 10, 9, 60), wall(2026, 11, 10, 11),
			kCalAlertNone, CAL_DRAFT_BAD_START },
		{ false, wall(2026, 11, 10, 9), wall(2026, 11, 10, 10, 60),
			kCalAlertNone, CAL_DRAFT_BAD_END },
		{ false, wall(2026, 2, 30, 9), wall(2026, 3, 1, 10),
			kCalAlertNone, CAL_DRAFT_BAD_START },
		{ false, wall(2026, 11, 10, 9), wall(2026, 13, 1, 10),
			kCalAlertNone, CAL_DRAFT_BAD_END },
		{ true, wall(2026, 11, 10), wall(2026, 11, 10),
			kCalAlertNone, CAL_DRAFT_VALID },
		// The time fields of an all-day draft do not count.
		{ true, wall(2026, 11, 10, 99, 99), wall(2026, 11, 12, -1),
			kCalAlertNone, CAL_DRAFT_VALID },
		{ true, wall(2026, 11, 10), wall(2026, 11, 9),
			kCalAlertNone, CAL_DRAFT_LAST_DAY_BEFORE_FIRST },
		{ true, wall(2026, 2, 29), wall(2026, 3, 1),
			kCalAlertNone, CAL_DRAFT_BAD_START },
		{ true, wall(2026, 11, 10), wall(9999, 12, 31),
			kCalAlertNone, CAL_DRAFT_BAD_END },
		{ false, wall(2026, 11, 10, 9), wall(2026, 11, 10, 10),
			kCalAlertCustom, CAL_DRAFT_VALID },
		{ false, wall(2026, 11, 10, 9), wall(2026, 11, 10, 10),
			1440, CAL_DRAFT_VALID },
		{ false, wall(2026, 11, 10, 9), wall(2026, 11, 10, 10),
			-3, CAL_DRAFT_BAD_ALERT },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CalEventDraft draft = timed_draft(cases[i].start, cases[i].end);
		draft.allDay = cases[i].allDay;
		draft.alertMinutes = cases[i].alert;
		if (draft.Validate() != cases[i].expected)
			printf("    case %d\n", (int)i);
		CHECK_EQ((int32)draft.Validate(), (int32)cases[i].expected);
	}
	// An empty title is valid (the views draw "Untitled").
	CalEventDraft untitled = timed_draft(wall(2026, 11, 10, 9),
		wall(2026, 11, 10, 10));
	CHECK(untitled.title.IsEmpty());
	CHECK_EQ((int32)untitled.Validate(), (int32)CAL_DRAFT_VALID);
}


TEST(DraftUtf8Cuts)
{
	CHECK_STR_EQ(CalEventDraft::CutUtf8("abc", 5).String(), "abc");
	CHECK_STR_EQ(CalEventDraft::CutUtf8("abc", 3).String(), "abc");
	CHECK_STR_EQ(CalEventDraft::CutUtf8("abc", 2).String(), "ab");
	CHECK_STR_EQ(CalEventDraft::CutUtf8("abc", 0).String(), "");
	CHECK_STR_EQ(CalEventDraft::CutUtf8(NULL, 4).String(), "");
	// "h\xc3\xa9llo": the cut never splits the two bytes of the e acute.
	CHECK_STR_EQ(CalEventDraft::CutUtf8("h\xc3\xa9llo", 2).String(), "h");
	CHECK_STR_EQ(CalEventDraft::CutUtf8("h\xc3\xa9llo", 3).String(),
		"h\xc3\xa9");
	// Euro signs (three bytes each): 254 bytes hold 84 of them.
	BString euros;
	for (int i = 0; i < 300; i++)
		euros << "\xe2\x82\xac";
	BString cut = CalEventDraft::CutUtf8(euros.String(), kCalTitleLimit);
	CHECK_EQ(cut.Length(), (int32)252);
	// A four-byte sequence at the limit.
	CHECK_STR_EQ(CalEventDraft::CutUtf8("ab\xf0\x9f\x98\x80", 5).String(),
		"ab");

	// The cuts on write: title and location 254 bytes, notes 64 KiB.
	CalICalComponent calendar;
	CHECK(ed_parse(ed_event_text("Lunch"), &calendar));
	CalFixedZone zone(0);
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);
	draft.title = euros;
	draft.location = euros;
	draft.notes.SetTo('n', 70000);
	CHECK_STATUS(draft.ApplyTo(&calendar, zone), B_OK);
	CalICalComponent* event = &calendar.Components()[0];
	CHECK_EQ(event->Property("SUMMARY")->Text().Length(), (int32)252);
	CHECK_EQ(event->Property("LOCATION")->Text().Length(), (int32)252);
	CHECK_EQ(event->Property("DESCRIPTION")->Text().Length(),
		(int32)kCalNotesLimit);
	CHECK(!ed_written(calendar).empty());
}


TEST(DraftFromCalendar)
{
	CalICalComponent calendar;
	CHECK(ed_parse(kRichText, &calendar));
	// Berlin is UTC+1 in November: 12:00 there is 11:00Z, shown at 06:00 in
	// a zone five hours west of UTC.
	CalFixedZone zone(-5 * 3600);
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);
	CHECK_STR_EQ(draft.title.String(), "Lunch, with Bob");
	CHECK_STR_EQ(draft.location.String(), "Canteen");
	CHECK_STR_EQ(draft.notes.String(), "Line one\nLine two");
	CHECK(!draft.allDay);
	CHECK(draft.start == wall(2026, 11, 10, 6));
	CHECK(draft.end == wall(2026, 11, 10, 7));
	CHECK_EQ(draft.alertMinutes, kCalAlertNone);
	int64 start;
	int64 end;
	CHECK_STATUS(draft.GetTimes(zone, &start, &end), B_OK);
	CHECK_EQ(start, utc(2026, 11, 10, 11));
	CHECK_EQ(end, utc(2026, 11, 10, 12));

	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, NULL),
		B_BAD_VALUE);
	CalICalComponent notCalendar("VEVENT");
	CHECK_STATUS(CalEventDraft::FromCalendar(notCalendar, zone, &draft),
		B_BAD_VALUE);
	// No VEVENT: Derive's refusal.
	CalICalComponent empty;
	CalICalendar::InitCalendar(&empty);
	CHECK_STATUS(CalEventDraft::FromCalendar(empty, zone, &draft),
		B_BAD_DATA);
}


TEST(DraftUnchangedLeavesFileAsIs)
{
	CalICalComponent calendar;
	CHECK(ed_parse(kRichText, &calendar));
	std::string original = ed_written(calendar);
	CHECK(!original.empty());
	CalFixedZone zone(3600);
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);
	CHECK_STATUS(draft.ApplyTo(&calendar, zone), B_OK);
	// The zone-qualified times, the escaped title, everything.
	CHECK_EQ(ed_written(calendar), original);
}


TEST(DraftKeepsUnknownPropertiesAndComponents)
{
	CalICalComponent calendar;
	CHECK(ed_parse(kRichText, &calendar));
	std::string original = ed_written(calendar);
	CalFixedZone zone(3600);
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);

	// A title edit changes exactly that line.
	draft.title = "Lunch at one";
	CalICalComponent titled(calendar);
	CHECK_STATUS(draft.ApplyTo(&titled, zone), B_OK);
	CHECK_EQ(ed_written(titled), replaced(original,
		"SUMMARY:Lunch\\, with Bob\r\n", "SUMMARY:Lunch at one\r\n"));

	// A time edit rewrites DTSTART and DTEND in UTC; the VTIMEZONE, the
	// calendar property, the unknown property, the attendee and the
	// override come through byte for byte, and no LAST-MODIFIED appears.
	draft.start = wall(2026, 11, 10, 13);
	draft.end = wall(2026, 11, 10, 14, 30);
	CalICalComponent moved(calendar);
	CHECK_STATUS(draft.ApplyTo(&moved, zone), B_OK);
	std::string text = ed_written(moved);
	CHECK(contains(text, "DTSTART:20261110T120000Z\r\n"));
	CHECK(contains(text, "DTEND:20261110T133000Z\r\n"));
	CHECK(!contains(text, "TZID=Europe/Berlin:"));
	CHECK(contains(text, kTimezone));
	CHECK(contains(text, kOverride));
	CHECK(contains(text, "X-WR-CALNAME:Work\r\n"));
	CHECK(contains(text, "X-EM-TEST;X-P=1:keep me\r\n"));
	CHECK(contains(text,
		"ATTENDEE;CN=Bob;ROLE=REQ-PARTICIPANT:mailto:bob@example.com\r\n"));
	CHECK(contains(text, "DTSTAMP:20261110T110000Z\r\n"));
	CHECK(contains(text, "SUMMARY:Lunch at one\r\n"));
	CHECK(contains(text, "LOCATION:Canteen\r\n"));
	CHECK(contains(text, "DESCRIPTION:Line one\\nLine two\r\n"));
	CHECK(!contains(text, "LAST-MODIFIED"));
	CalEventAttributes derived;
	CHECK(derive(moved, &derived));
	CHECK_EQ(derived.start, utc(2026, 11, 10, 12));
	CHECK_EQ(derived.end, utc(2026, 11, 10, 13, 30));
	CHECK_STR_EQ(derived.uid.String(), "uid-rich");

	// Emptied fields are removed, not written empty.
	draft.location = "";
	draft.notes = "";
	CalICalComponent emptied(calendar);
	CHECK_STATUS(draft.ApplyTo(&emptied, zone), B_OK);
	text = ed_written(emptied);
	CHECK(!contains(text, "LOCATION"));
	CHECK(!contains(text, "DESCRIPTION"));
	draft.title = "";
	CHECK_STATUS(draft.ApplyTo(&emptied, zone), B_OK);
	// The override's own SUMMARY stays; the event's is gone.
	CHECK_STR_EQ(emptied.Components()[1].Name().String(), "VEVENT");
	CHECK(emptied.Components()[1].Property("SUMMARY") == NULL);
	CHECK(contains(ed_written(emptied), kOverride));

	// Refusals leave the calendar alone.
	CalEventDraft bad = draft;
	bad.end = wall(2026, 11, 10, 12);
	CalICalComponent untouched(calendar);
	CHECK_STATUS(bad.ApplyTo(&untouched, zone), B_BAD_VALUE);
	CHECK_EQ(ed_written(untouched), original);
	CHECK_STATUS(draft.ApplyTo(NULL, zone), B_BAD_VALUE);
	CalICalComponent noEvent;
	CalICalendar::InitCalendar(&noEvent);
	CHECK_STATUS(draft.ApplyTo(&noEvent, zone), B_BAD_DATA);
}


TEST(DraftAllDayAndTimedWriting)
{
	CalFixedZone west(-8 * 3600);
	CalICalComponent calendar;
	CHECK(ed_parse(ed_event_text("Trip", "DURATION:PT1H\r\n"), &calendar));
	// The test event has both DTEND and DURATION only here; drop DTEND so
	// that the file is a DURATION event.
	calendar.Components()[0].RemoveProperties("DTEND");
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, west, &draft), B_OK);

	// All-day, three days: VALUE=DATE, an exclusive end, DURATION gone.
	draft.allDay = true;
	draft.start = wall(2026, 11, 10);
	draft.end = wall(2026, 11, 12);
	CHECK_STATUS(draft.ApplyTo(&calendar, west), B_OK);
	std::string text = ed_written(calendar);
	CHECK(contains(text, "DTSTART;VALUE=DATE:20261110\r\n"));
	CHECK(contains(text, "DTEND;VALUE=DATE:20261113\r\n"));
	CHECK(!contains(text, "DURATION"));
	CalEventAttributes derived;
	CHECK(derive(calendar, &derived));
	CHECK(derived.allDay);
	CHECK_EQ(derived.start, utc(2026, 11, 10));
	CHECK_EQ(derived.end, utc(2026, 11, 13));
	// Read back west of UTC: the same civil days, no shift.
	CalEventDraft back;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, west, &back), B_OK);
	CHECK(back.allDay);
	CHECK(back.start.date == CalDate(2026, 11, 10));
	CHECK(back.end.date == CalDate(2026, 11, 12));

	// And timed again: local 09:00 to 10:00 eight hours west is 17:00Z.
	back.allDay = false;
	back.start = wall(2026, 11, 10, 9);
	back.end = wall(2026, 11, 10, 10);
	CHECK_STATUS(back.ApplyTo(&calendar, west), B_OK);
	text = ed_written(calendar);
	CHECK(contains(text, "DTSTART:20261110T170000Z\r\n"));
	CHECK(contains(text, "DTEND:20261110T180000Z\r\n"));
	CHECK(!contains(text, "VALUE=DATE"));
	CHECK(derive(calendar, &derived));
	CHECK(!derived.allDay);

	// SetTimes from UTC values (a drag) gives them back exactly.
	CalEventDraft dragged = back;
	dragged.SetTimes(utc(2026, 11, 12), utc(2026, 11, 14), true, west);
	CHECK(dragged.allDay);
	CHECK(dragged.start.date == CalDate(2026, 11, 12));
	CHECK(dragged.end.date == CalDate(2026, 11, 13));
	int64 start;
	int64 end;
	CHECK_STATUS(dragged.GetTimes(west, &start, &end), B_OK);
	CHECK_EQ(start, utc(2026, 11, 12));
	CHECK_EQ(end, utc(2026, 11, 14));
}


TEST(DraftAlarms)
{
	CalFixedZone zone(0);

	// Add: one DISPLAY alarm with a trigger before the start.
	CalICalComponent calendar;
	CHECK(ed_parse(ed_event_text("Lunch"), &calendar));
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);
	CHECK_EQ(draft.alertMinutes, kCalAlertNone);
	draft.alertMinutes = 15;
	CHECK_STATUS(draft.ApplyTo(&calendar, zone), B_OK);
	std::string text = ed_written(calendar);
	CHECK(contains(text, "BEGIN:VALARM\r\nACTION:DISPLAY\r\n"
		"TRIGGER:-PT15M\r\nDESCRIPTION:Lunch\r\nEND:VALARM\r\n"));
	int32 minutes = -1;
	CHECK_STATUS(CalICalendar::AlarmMinutesBefore(calendar.Components()[0],
		&minutes), B_OK);
	CHECK_EQ(minutes, (int32)15);
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);
	CHECK_EQ(draft.alertMinutes, (int32)15);

	// Change: only the trigger of the existing alarm, its other lines kept.
	CalICalComponent existing;
	CHECK(ed_parse(ed_event_text("Lunch", "BEGIN:VALARM\r\nACTION:DISPLAY\r\n"
		"DESCRIPTION:Mine\r\nTRIGGER:-PT10M\r\nX-ALARM:keep\r\n"
		"END:VALARM\r\n"), &existing));
	CHECK_STATUS(CalEventDraft::FromCalendar(existing, zone, &draft), B_OK);
	CHECK_EQ(draft.alertMinutes, (int32)10);
	draft.alertMinutes = 60;
	CHECK_STATUS(draft.ApplyTo(&existing, zone), B_OK);
	text = ed_written(existing);
	CHECK(contains(text, "BEGIN:VALARM\r\nACTION:DISPLAY\r\n"
		"DESCRIPTION:Mine\r\nTRIGGER:-PT1H\r\nX-ALARM:keep\r\nEND:VALARM\r\n"));
	CHECK_EQ(existing.Components()[0].ComponentsNamed("VALARM").size(),
		(size_t)1);

	// At the start.
	draft.alertMinutes = 0;
	CHECK_STATUS(draft.ApplyTo(&existing, zone), B_OK);
	CHECK(contains(ed_written(existing), "TRIGGER:PT0S\r\n"));

	// Remove.
	draft.alertMinutes = kCalAlertNone;
	CHECK_STATUS(draft.ApplyTo(&existing, zone), B_OK);
	text = ed_written(existing);
	CHECK(!contains(text, "VALARM"));
	CHECK(contains(text, "X-EM-TEST;X-P=1:keep me\r\n"));

	// Custom alarms (after the end; two alarms) are shown as custom and
	// left alone whatever the draft says.
	const char* const customs[] = {
		"BEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:x\r\n"
			"TRIGGER;RELATED=END:PT5M\r\nEND:VALARM\r\n",
		"BEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:x\r\n"
			"TRIGGER:-PT5M\r\nEND:VALARM\r\n"
			"BEGIN:VALARM\r\nACTION:AUDIO\r\n"
			"TRIGGER:-PT1M\r\nEND:VALARM\r\n",
		"BEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:x\r\n"
			"TRIGGER;VALUE=DATE-TIME:20261110T110000Z\r\nEND:VALARM\r\n",
	};
	for (size_t i = 0; i < sizeof(customs) / sizeof(customs[0]); i++) {
		CalICalComponent custom;
		CHECK(ed_parse(ed_event_text("Lunch", customs[i]), &custom));
		std::string before = ed_written(custom);
		CHECK_STATUS(CalEventDraft::FromCalendar(custom, zone, &draft), B_OK);
		CHECK_EQ(draft.alertMinutes, kCalAlertCustom);
		const int32 alerts[] = { kCalAlertCustom, kCalAlertNone, 15 };
		for (size_t j = 0; j < sizeof(alerts) / sizeof(alerts[0]); j++) {
			CalICalComponent copy(custom);
			draft.alertMinutes = alerts[j];
			CHECK_STATUS(draft.ApplyTo(&copy, zone), B_OK);
			CHECK_EQ(ed_written(copy), before);
		}
	}
}


// An event at 01:30 in the hour repeated when daylight time ends in Los
// Angeles (2026-11-01, the second 01:30 is 09:30Z): a title edit must not
// read 01:30 back as the first occurrence and move it an hour.
TEST(DraftRepeatedHourKeepsTime)
{
	CalKitZone zone("America/Los_Angeles");
	CHECK_STATUS(zone.InitCheck(), B_OK);
	CalICalComponent calendar;
	std::string text = replaced(replaced(ed_event_text("Late"),
		"DTSTART:20261110T120000Z", "DTSTART:20261101T093000Z"),
		"DTEND:20261110T130000Z", "DTEND:20261101T100000Z");
	CHECK(ed_parse(text, &calendar));
	CalEventDraft draft;
	CHECK_STATUS(CalEventDraft::FromCalendar(calendar, zone, &draft), B_OK);
	CHECK(draft.start == wall(2026, 11, 1, 1, 30));
	// The local time alone would read as the first 01:30 (08:30Z).
	CHECK_EQ(zone.ToUtc(draft.start), utc(2026, 11, 1, 8, 30));
	int64 start;
	int64 end;
	CHECK_STATUS(draft.GetTimes(zone, &start, &end), B_OK);
	CHECK_EQ(start, utc(2026, 11, 1, 9, 30));
	draft.title = "Later";
	CHECK_STATUS(draft.ApplyTo(&calendar, zone), B_OK);
	std::string written = ed_written(calendar);
	CHECK(contains(written, "DTSTART:20261101T093000Z\r\n"));
	CHECK(contains(written, "DTEND:20261101T100000Z\r\n"));

	// A changed time is converted: 03:00 local on that day is 11:00Z.
	draft.start = wall(2026, 11, 1, 3);
	draft.end = wall(2026, 11, 1, 4);
	CHECK_STATUS(draft.GetTimes(zone, &start, &end), B_OK);
	CHECK_EQ(start, utc(2026, 11, 1, 11));
	CHECK_EQ(end, utc(2026, 11, 1, 12));
}
