/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalEventAttributes and CalEventZones (package P5-4b, sections 3.6 and 3.12
// of docs/design/phase5.md; the CAL:* list is docs/PLAN.md section 3.5).
// The zone expectations are UTC instants computed independently from the
// IANA rules of the same zones (fold 0: the first of a repeated hour, the
// offset before a skipped one, as RFC 5545 3.3.5 asks).


#include <HaikuCalendar/EventAttributes.h>

#include <stdio.h>
#include <string.h>

#include <string>

#include <Message.h>

#include <HaikuCalendar/ICalendar.h>

#include "UnitTest.h"


static status_t
derive(const std::string& text, CalEventAttributes* out,
	BString* error = NULL, const char* floatingZone = NULL,
	const char* calendarName = "Calendar")
{
	CalICalComponent calendar;
	BString parseError;
	status_t status = CalICalendar::Parse(text.data(), text.size(), &calendar,
		&parseError);
	if (status != B_OK) {
		printf("    parse failed: %s\n", parseError.String());
		return status;
	}
	BString ignored;
	return CalEventAttributes::Derive(calendar, calendarName, out,
		error != NULL ? error : &ignored, floatingZone);
}


static std::string
event(const std::string& lines)
{
	return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\n" + lines
		+ "END:VEVENT\r\nEND:VCALENDAR\r\n";
}


// #pragma mark - CalEventZones


TEST(EventZonesTable)
{
	struct Case {
		const char*	windowsName;
		const char*	ianaName;
		int32		year, month, day, hour, minute;
		int64		utc;
	} cases[] = {
		// US rules: 2026-03-08 and 2026-11-01.
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 1, 15, 12, 0,
			1768507200 },
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 7, 1, 12, 0,
			1782932400 },
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 3, 8, 1, 59,
			1772963940 },
		// 02:30 does not exist: the offset before the change.
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 3, 8, 2, 30,
			1772965800 },
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 3, 8, 3, 0,
			1772964000 },
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 11, 1, 0, 59,
			1793519940 },
		// 01:30 happens twice: the first one (daylight time).
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 11, 1, 1, 30,
			1793521800 },
		{ "Pacific Standard Time", "America/Los_Angeles", 2026, 11, 1, 2, 0,
			1793527200 },
		{ "Mountain Standard Time", "America/Denver", 2026, 7, 1, 12, 0,
			1782928800 },
		{ "Central Standard Time", "America/Chicago", 2026, 7, 1, 12, 0,
			1782925200 },
		{ "Eastern Standard Time", "America/New_York", 2026, 7, 1, 12, 0,
			1782921600 },
		{ "Eastern Standard Time", "America/New_York", 2026, 12, 31, 23, 30,
			1798777800 },
		{ "Eastern Standard Time", "America/New_York", 2007, 3, 11, 3, 0,
			1173596400 },
		{ "Eastern Standard Time", "America/New_York", 2030, 3, 10, 2, 15,
			1899357300 },
		// EU rules: 2026-03-29 and 2026-10-25 at 01:00 UTC.
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 1, 15, 12, 0,
			1768474800 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 7, 1, 12, 0,
			1782900000 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 3, 29, 1, 59,
			1774745940 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 3, 29, 2, 30,
			1774747800 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 3, 29, 3, 0,
			1774746000 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 10, 25, 2, 30,
			1792888200 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2026, 10, 25, 3, 0,
			1792893600 },
		{ "W. Europe Standard Time", "Europe/Berlin", 2027, 3, 28, 2, 0,
			1806195600 },
		{ "Central Europe Standard Time", "Europe/Budapest", 2026, 7, 1, 12, 0,
			1782900000 },
		{ "GMT Standard Time", "Europe/London", 2026, 1, 15, 12, 0,
			1768478400 },
		{ "GMT Standard Time", "Europe/London", 2026, 7, 1, 12, 0,
			1782903600 },
		{ "GMT Standard Time", "Europe/London", 2026, 3, 29, 1, 30,
			1774747800 },
		{ "GMT Standard Time", "Europe/London", 2026, 10, 25, 1, 30,
			1792888200 },
		{ "GMT Standard Time", "Europe/London", 1996, 6, 1, 0, 0,
			833583600 },
		{ "UTC", "Etc/UTC", 2026, 7, 1, 12, 0, 1782907200 },
		{ "UTC", "Etc/UTC", 1900, 1, 1, 0, 0, -2208988800LL },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CalICalDateTime local;
		local.year = cases[i].year;
		local.month = cases[i].month;
		local.day = cases[i].day;
		local.hour = cases[i].hour;
		local.minute = cases[i].minute;
		const char* names[] = { cases[i].windowsName, cases[i].ianaName };
		for (int k = 0; k < 2; k++) {
			int64 utc = 0;
			status_t status = CalEventZones::ToUtc(names[k], local, &utc);
			if (status != B_OK || utc != cases[i].utc) {
				printf("    %s %04d-%02d-%02d %02d:%02d: status %d, %lld, "
					"expected %lld\n", names[k], (int)local.year,
					(int)local.month, (int)local.day, (int)local.hour,
					(int)local.minute, (int)status, (long long)utc,
					(long long)cases[i].utc);
				CHECK(false);
			}
		}
	}
}


TEST(EventZonesNamesAndLimits)
{
	CHECK(CalEventZones::IsKnown("Pacific Standard Time"));
	CHECK(CalEventZones::IsKnown("pacific standard time"));
	CHECK(CalEventZones::IsKnown("europe/london"));
	CHECK(CalEventZones::IsKnown("UTC"));
	CHECK(!CalEventZones::IsKnown("Tokyo Standard Time"));
	CHECK(!CalEventZones::IsKnown("US Mountain Standard Time"));
	CHECK(!CalEventZones::IsKnown(""));
	CHECK(!CalEventZones::IsKnown(NULL));

	CalICalDateTime local;
	local.year = 2026;
	local.month = 7;
	local.day = 1;
	int64 utc;
	CHECK_STATUS(CalEventZones::ToUtc("Tokyo Standard Time", local, &utc),
		B_NAME_NOT_FOUND);
	CHECK_STATUS(CalEventZones::ToUtc(NULL, local, &utc), B_NAME_NOT_FOUND);
	CHECK_STATUS(CalEventZones::ToUtc("UTC", local, NULL), B_BAD_VALUE);
	local.year = 2006;
	CHECK_STATUS(CalEventZones::ToUtc("Eastern Standard Time", local, &utc),
		B_NOT_SUPPORTED);
	local.year = 1995;
	CHECK_STATUS(CalEventZones::ToUtc("GMT Standard Time", local, &utc),
		B_NOT_SUPPORTED);
	local.year = 2026;
	local.day = 31;
	local.month = 6;
	CHECK_STATUS(CalEventZones::ToUtc("UTC", local, &utc), B_BAD_VALUE);

	// The flags of the value do not matter: the fields are wall-clock time.
	local.month = 7;
	local.day = 1;
	local.hour = 12;
	local.utc = true;
	local.tzid = "Something else";
	CHECK_STATUS(CalEventZones::ToUtc("Europe/Berlin", local, &utc), B_OK);
	CHECK_EQ(utc, (int64)1782900000);
}


// #pragma mark - CalEventAttributes


TEST(EventAttributesSingleUtcEvent)
{
	std::string text = event(
		"UID:040000008200E00074C5B7101A82E00800000000\r\n"
		"DTSTAMP:20261110T120000Z\r\n"
		"DTSTART:20261112T150000Z\r\n"
		"DTEND:20261112T163000Z\r\n"
		"SUMMARY:Planning\\, Q1\r\n"
		"LOCATION:Room 4\\; east wing\r\n"
		"DESCRIPTION:Line one\\nLine two\r\n"
		"X-EM-TZID:Pacific Standard Time\r\n"
		"STATUS:confirmed\r\n"
		"ORGANIZER;CN=Boss:MAILTO:boss@example.com\r\n"
		"ATTENDEE;CN=A;PARTSTAT=ACCEPTED:mailto:a@example.com\r\n"
		"ATTENDEE;CN=B:mailto:b@example.com\r\n"
		"ATTENDEE:urn:uuid:room-4\r\n"
		"CATEGORIES:Work,Planning\r\n"
		"CATEGORIES:Blue\r\n"
		"LAST-MODIFIED:20261110T093000Z\r\n");
	CalEventAttributes attributes;
	BString error;
	CHECK_STATUS(derive(text, &attributes, &error, NULL, "Work calendar"),
		B_OK);
	CHECK_STR_EQ(attributes.uid.String(),
		"040000008200E00074C5B7101A82E00800000000");
	CHECK_STR_EQ(attributes.summary.String(), "Planning, Q1");
	CHECK_STR_EQ(attributes.location.String(), "Room 4; east wing");
	CHECK_STR_EQ(attributes.description.String(), "Line one\nLine two");
	CHECK(attributes.hasStart);
	CHECK_EQ(attributes.start, (int64)1794495600);
	CHECK_EQ(attributes.end, (int64)1794501000);
	CHECK(!attributes.allDay);
	CHECK_STR_EQ(attributes.tz.String(), "Pacific Standard Time");
	CHECK_STR_EQ(attributes.rrule.String(), "");
	CHECK(!attributes.hasRecurrenceId);
	CHECK_STR_EQ(attributes.status.String(), "CONFIRMED");
	CHECK_STR_EQ(attributes.organizer.String(), "boss@example.com");
	CHECK_STR_EQ(attributes.attendees.String(),
		"a@example.com, b@example.com, urn:uuid:room-4");
	CHECK_STR_EQ(attributes.categories.String(), "Work, Planning, Blue");
	CHECK_STR_EQ(attributes.calendar.String(), "Work calendar");
	CHECK_STR_EQ(attributes.type.String(), "event");
	CHECK(attributes.hasLastModified);
	CHECK_EQ(attributes.lastModified, (int64)1794303000);
}


TEST(EventAttributesAllDay)
{
	CalEventAttributes attributes;
	// VALUE=DATE with an exclusive end, as Graph and RFC 5545 both do.
	CHECK_STATUS(derive(event("DTSTART;VALUE=DATE:20261110\r\n"
		"DTEND;VALUE=DATE:20261112\r\n"), &attributes), B_OK);
	CHECK(attributes.allDay);
	CHECK_EQ(attributes.start, (int64)1794268800);
	CHECK_EQ(attributes.end, (int64)1794268800 + 2 * 86400);

	// A DATE without VALUE=DATE, and no end: one day.
	CHECK_STATUS(derive(event("DTSTART:20261110\r\n"), &attributes), B_OK);
	CHECK(attributes.allDay);
	CHECK_EQ(attributes.end - attributes.start, (int64)86400);

	// A DATE in a floating zone is that zone's midnight.
	CHECK_STATUS(derive(event("DTSTART;VALUE=DATE:20261110\r\n"), &attributes,
		NULL, "W. Europe Standard Time"), B_OK);
	CHECK_EQ(attributes.start, (int64)1794268800 - 3600);
	CHECK_STR_EQ(attributes.tz.String(), "");

	BMessage message;
	CHECK_STATUS(attributes.ToMessage(&message), B_OK);
	bool allDay = false;
	CHECK_STATUS(message.FindBool("CAL:allday", &allDay), B_OK);
	CHECK(allDay);
}


TEST(EventAttributesFloatingAndTzid)
{
	CalEventAttributes attributes;
	BString error;
	// Floating: UTC unless a floating zone is given.
	CHECK_STATUS(derive(event("DTSTART:20260701T120000\r\n"
		"DTEND:20260701T130000\r\n"), &attributes), B_OK);
	CHECK_EQ(attributes.start, (int64)1782907200);
	CHECK_STATUS(derive(event("DTSTART:20260701T120000\r\n"
		"DTEND:20260701T130000\r\n"), &attributes, NULL,
		"Eastern Standard Time"), B_OK);
	CHECK_EQ(attributes.start, (int64)1782921600);
	CHECK_EQ(attributes.end, (int64)1782921600 + 3600);
	CHECK_STATUS(derive(event("DTSTART:20260701T120000\r\n"), &attributes,
		&error, "Tokyo Standard Time"), B_NOT_SUPPORTED);
	CHECK(error.FindFirst("Tokyo Standard Time") >= 0);

	// TZID with a known zone, Windows or IANA name; CAL:tz is the TZID.
	CHECK_STATUS(derive(event(
		"DTSTART;TZID=Pacific Standard Time:20261101T013000\r\n"
		"DTEND;TZID=America/Los_Angeles:20261101T020000\r\n"
		"X-EM-TZID:Ignored when DTSTART has a TZID\r\n"), &attributes), B_OK);
	CHECK_EQ(attributes.start, (int64)1793521800);
	CHECK_EQ(attributes.end, (int64)1793527200);
	CHECK_STR_EQ(attributes.tz.String(), "Pacific Standard Time");

	// A floating zone does not apply to TZID or UTC values.
	CHECK_STATUS(derive(event(
		"DTSTART;TZID=Europe/Berlin:20260701T120000\r\n"
		"DTEND:20260701T110000Z\r\n"), &attributes, NULL,
		"Pacific Standard Time"), B_OK);
	CHECK_EQ(attributes.start, (int64)1782900000);
	CHECK_EQ(attributes.end, (int64)1782903600);

	// An unknown TZID is never guessed.
	error = "";
	CHECK_STATUS(derive(event(
		"DTSTART;TZID=Asia/Tokyo:20260701T120000\r\n"), &attributes, &error),
		B_NOT_SUPPORTED);
	CHECK(error.FindFirst("Asia/Tokyo") >= 0);
	CHECK(error.FindFirst("DTSTART") >= 0);
	CHECK_STATUS(derive(event(
		"DTSTART;TZID=Eastern Standard Time:20050701T120000\r\n"),
		&attributes, &error), B_NOT_SUPPORTED);
}


TEST(EventAttributesEndRules)
{
	CalEventAttributes attributes;
	BString error;
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"DURATION:PT1H30M\r\n"), &attributes), B_OK);
	CHECK_EQ(attributes.end - attributes.start, (int64)5400);
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"), &attributes),
		B_OK);
	CHECK_EQ(attributes.end, attributes.start);
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"DTEND:20261112T140000Z\r\n"), &attributes, &error), B_BAD_DATA);
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"DURATION:-PT1H\r\n"), &attributes, &error), B_BAD_DATA);
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"DURATION:soon\r\n"), &attributes, &error), B_BAD_DATA);
	CHECK(error.FindFirst("DURATION") >= 0);
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"DTEND:tomorrow\r\n"), &attributes, &error), B_BAD_DATA);
	CHECK(error.FindFirst("DTEND") >= 0);
	CHECK_STATUS(derive(event("SUMMARY:No start\r\n"), &attributes, &error),
		B_BAD_DATA);
	CHECK(error.FindFirst("DTSTART") >= 0);
	CHECK_STATUS(derive(event("DTSTART:2026-11-12\r\n"), &attributes,
		&error), B_BAD_DATA);
}


TEST(EventAttributesSeriesAndOverrides)
{
	std::string series =
		"BEGIN:VCALENDAR\r\n"
		"BEGIN:VEVENT\r\n"
		"UID:series-1\r\n"
		"DTSTART:20261119T160000Z\r\n"
		"RECURRENCE-ID:20261118T150000Z\r\n"
		"SUMMARY:Moved occurrence\r\n"
		"END:VEVENT\r\n"
		"BEGIN:VEVENT\r\n"
		"UID:series-1\r\n"
		"DTSTART:20261111T150000Z\r\n"
		"DTEND:20261111T160000Z\r\n"
		"RRULE:FREQ=WEEKLY;BYDAY=WE;COUNT=10\r\n"
		"EXDATE:20261125T150000Z\r\n"
		"SUMMARY:Weekly\r\n"
		"END:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CalEventAttributes attributes;
	CHECK_STATUS(derive(series, &attributes), B_OK);
	CHECK_STR_EQ(attributes.summary.String(), "Weekly");
	CHECK_STR_EQ(attributes.rrule.String(), "FREQ=WEEKLY;BYDAY=WE;COUNT=10");
	CHECK(!attributes.hasRecurrenceId);

	// An override stored alone: the first VEVENT, with CAL:recurrence_id.
	std::string alone =
		"BEGIN:VCALENDAR\r\n"
		"BEGIN:VEVENT\r\n"
		"UID:series-1\r\n"
		"DTSTART:20261119T160000Z\r\n"
		"RECURRENCE-ID:20261118T150000Z\r\n"
		"SUMMARY:Moved occurrence\r\n"
		"END:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CHECK_STATUS(derive(alone, &attributes), B_OK);
	CHECK(attributes.hasRecurrenceId);
	CHECK_STR_EQ(attributes.summary.String(), "Moved occurrence");
	CalICalDateTime value;
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20261118T150000Z", &value),
		B_OK);
	int64 expected;
	CHECK_STATUS(CalICalendar::ToEpoch(value, &expected), B_OK);
	CHECK_EQ(attributes.recurrenceId, expected);

	BMessage message;
	CHECK_STATUS(attributes.ToMessage(&message), B_OK);
	int64 recurrence = 0;
	CHECK_STATUS(message.FindInt64("CAL:recurrence_id", &recurrence), B_OK);
	CHECK_EQ(recurrence, expected);
}


TEST(EventAttributesDescriptionCut)
{
	CalEventAttributes attributes;
	// Exactly 1024 bytes stays whole.
	std::string exact(1024, 'd');
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\nDESCRIPTION:"
		+ exact + "\r\n"), &attributes), B_OK);
	CHECK_EQ((size_t)attributes.description.Length(), (size_t)1024);

	// ASCII over the limit: cut at 1024.
	std::string longText(5000, 'e');
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\nDESCRIPTION:"
		+ longText + "\r\n"), &attributes), B_OK);
	CHECK_EQ((size_t)attributes.description.Length(),
		CalEventAttributes::kDescriptionLimit);

	// A two-octet character across byte 1024 is dropped whole.
	std::string two = std::string(1023, 'f') + "\xc3\xa9" + "tail";
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\nDESCRIPTION:"
		+ two + "\r\n"), &attributes), B_OK);
	CHECK_EQ((size_t)attributes.description.Length(), (size_t)1023);

	// Four-octet characters: the cut lands on a boundary.
	std::string four = "ab";
	for (int i = 0; i < 300; i++)
		four += "\xf0\x9f\x98\x80";
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\nDESCRIPTION:"
		+ four + "\r\n"), &attributes), B_OK);
	CHECK_EQ((size_t)attributes.description.Length(), (size_t)(2 + 255 * 4));
	unsigned char last = (unsigned char)attributes.description.String()[
		attributes.description.Length() - 1];
	CHECK_EQ(last, (unsigned char)0x80);

	// The cut applies to the unescaped text: 1024 escaped commas are 1024
	// characters, not 2048.
	std::string commas;
	for (int i = 0; i < 1100; i++)
		commas += "\\,";
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\nDESCRIPTION:"
		+ commas + "\r\n"), &attributes), B_OK);
	CHECK_EQ((size_t)attributes.description.Length(), (size_t)1024);
	CHECK_EQ(attributes.description.String()[1023], ',');
}


TEST(EventAttributesToMessage)
{
	std::string text = event(
		"UID:u-1\r\n"
		"DTSTART:20261112T150000Z\r\n"
		"DTEND:20261112T160000Z\r\n"
		"SUMMARY:S\r\n"
		"RRULE:FREQ=DAILY\r\n"
		"CATEGORIES:A\r\n"
		"LAST-MODIFIED:20261110T093000Z\r\n");
	CalEventAttributes attributes;
	CHECK_STATUS(derive(text, &attributes, NULL, NULL, "Personal"), B_OK);
	BMessage message;
	message.AddString("CAL:summary", "stale");
	message.AddString("META:other", "kept");
	CHECK_STATUS(attributes.ToMessage(&message), B_OK);

	BString string;
	CHECK_STATUS(message.FindString("CAL:summary", &string), B_OK);
	CHECK_STR_EQ(string.String(), "S");
	CHECK_STATUS(message.FindString("META:other", &string), B_OK);
	CHECK_STATUS(message.FindString("CAL:uid", &string), B_OK);
	CHECK_STR_EQ(string.String(), "u-1");
	CHECK_STATUS(message.FindString("CAL:rrule", &string), B_OK);
	CHECK_STR_EQ(string.String(), "FREQ=DAILY");
	CHECK_STATUS(message.FindString("CAL:calendar", &string), B_OK);
	CHECK_STR_EQ(string.String(), "Personal");
	CHECK_STATUS(message.FindString("CAL:type", &string), B_OK);
	CHECK_STR_EQ(string.String(), "event");
	CHECK_STATUS(message.FindString("CAL:categories", &string), B_OK);
	int64 number;
	CHECK_STATUS(message.FindInt64("CAL:start", &number), B_OK);
	CHECK_EQ(number, (int64)1794495600);
	CHECK_STATUS(message.FindInt64("CAL:end", &number), B_OK);
	CHECK_EQ(number, (int64)1794499200);
	CHECK_STATUS(message.FindInt64("CAL:last_modified", &number), B_OK);
	CHECK_EQ(number, (int64)1794303000);
	bool flag = true;
	CHECK_STATUS(message.FindBool("CAL:allday", &flag), B_OK);
	CHECK(!flag);

	// Absent values give absent fields.
	CHECK(message.FindString("CAL:location", &string) != B_OK);
	CHECK(message.FindString("CAL:description", &string) != B_OK);
	CHECK(message.FindString("CAL:tz", &string) != B_OK);
	CHECK(message.FindString("CAL:status", &string) != B_OK);
	CHECK(message.FindString("CAL:organizer", &string) != B_OK);
	CHECK(message.FindString("CAL:attendees", &string) != B_OK);
	CHECK(message.FindInt64("CAL:recurrence_id", &number) != B_OK);

	// Every field written is in Names(), and Names() is CAL:* only.
	const char* const* names = CalEventAttributes::Names();
	int count = 0;
	for (; names[count] != NULL; count++)
		CHECK(strncmp(names[count], "CAL:", 4) == 0);
	CHECK_EQ(count, 17);
	const char* written[] = { "CAL:uid", "CAL:summary", "CAL:start",
		"CAL:end", "CAL:allday", "CAL:rrule", "CAL:categories",
		"CAL:calendar", "CAL:type", "CAL:last_modified" };
	for (size_t i = 0; i < sizeof(written) / sizeof(written[0]); i++) {
		bool found = false;
		for (int k = 0; k < count; k++)
			found = found || strcmp(names[k], written[i]) == 0;
		CHECK(found);
	}
	CHECK_STATUS(attributes.ToMessage(NULL), B_BAD_VALUE);
}


TEST(EventAttributesGraphShapedRoundTrip)
{
	// The file the Graph mapper writes (section 3.6), built with the writer,
	// read back and derived.
	CalICalComponent calendar;
	CalICalendar::InitCalendar(&calendar);
	CalICalComponent vevent("VEVENT");
	CalICalProperty uid("UID", "");
	uid.SetText("040000008200E00074C5B7101A82E008");
	vevent.AddProperty(uid);
	CalICalProperty summary("SUMMARY", "");
	summary.SetText("Dentist, follow-up; bring card");
	vevent.AddProperty(summary);
	CalICalDateTime start;
	CHECK_STATUS(CalICalendar::FromEpoch(1794495600, &start), B_OK);
	vevent.AddProperty(CalICalendar::DateTimeProperty("DTSTART", start));
	CalICalDateTime end;
	CHECK_STATUS(CalICalendar::FromEpoch(1794495600 + 2700, &end), B_OK);
	vevent.AddProperty(CalICalendar::DateTimeProperty("DTEND", end));
	CalICalProperty zone("X-EM-TZID", "");
	zone.SetText("W. Europe Standard Time");
	vevent.AddProperty(zone);
	CalICalProperty location("LOCATION", "");
	location.SetText("Main St. 1, 2nd floor");
	vevent.AddProperty(location);
	std::vector<BString> categories;
	categories.push_back("Health");
	CalICalProperty categoryProperty("CATEGORIES", "");
	categoryProperty.SetTextList(categories);
	vevent.AddProperty(categoryProperty);
	vevent.AddProperty(CalICalProperty("TRANSP", "OPAQUE"));
	vevent.AddProperty(CalICalProperty("X-MICROSOFT-CDO-BUSYSTATUS", "BUSY"));
	CalICalComponent alarm("VALARM");
	alarm.AddProperty(CalICalProperty("ACTION", "DISPLAY"));
	alarm.AddProperty(CalICalProperty("TRIGGER",
		CalICalendar::FormatDuration(-15 * 60).String()));
	vevent.AddComponent(alarm);
	calendar.AddComponent(vevent);

	BString text;
	CHECK_STATUS(CalICalendar::Write(calendar, &text), B_OK);
	CalEventAttributes attributes;
	CHECK_STATUS(derive(std::string(text.String(), text.Length()),
		&attributes), B_OK);
	CHECK_STR_EQ(attributes.summary.String(),
		"Dentist, follow-up; bring card");
	CHECK_STR_EQ(attributes.location.String(), "Main St. 1, 2nd floor");
	CHECK_EQ(attributes.start, (int64)1794495600);
	CHECK_EQ(attributes.end, (int64)1794498300);
	CHECK_STR_EQ(attributes.tz.String(), "W. Europe Standard Time");
	CHECK_STR_EQ(attributes.categories.String(), "Health");
	CHECK_STR_EQ(attributes.uid.String(), "040000008200E00074C5B7101A82E008");

	CalICalComponent back;
	BString error;
	CHECK_STATUS(CalICalendar::Parse(text.String(), text.Length(), &back,
		&error), B_OK);
	int32 minutes;
	CHECK_STATUS(CalICalendar::AlarmMinutesBefore(back.Components()[0],
		&minutes), B_OK);
	CHECK_EQ(minutes, (int32)15);
}


TEST(EventAttributesBadInput)
{
	CalEventAttributes attributes;
	attributes.summary = "stale";
	BString error;
	CalICalComponent calendar("VCALENDAR");
	CHECK_STATUS(CalEventAttributes::Derive(calendar, "C", &attributes,
		&error), B_BAD_DATA);
	CHECK(error.FindFirst("VEVENT") >= 0);
	CHECK_STR_EQ(attributes.summary.String(), "");

	CalICalComponent notCalendar("VEVENT");
	CHECK_STATUS(CalEventAttributes::Derive(notCalendar, "C", &attributes,
		&error), B_BAD_VALUE);
	CHECK_STATUS(CalEventAttributes::Derive(calendar, "C", NULL, &error),
		B_BAD_VALUE);
	CHECK_STATUS(CalEventAttributes::Derive(calendar, "C", &attributes, NULL),
		B_BAD_VALUE);

	// Only a VTODO: not derived in this phase.
	CHECK_STATUS(derive("BEGIN:VCALENDAR\r\nBEGIN:VTODO\r\n"
		"DTSTART:20261112T150000Z\r\nEND:VTODO\r\nEND:VCALENDAR\r\n",
		&attributes, &error), B_BAD_DATA);

	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"RECURRENCE-ID:never\r\n"), &attributes, &error), B_BAD_DATA);
	CHECK(error.FindFirst("RECURRENCE-ID") >= 0);
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"
		"LAST-MODIFIED:x\r\n"), &attributes, &error), B_BAD_DATA);

	// A null calendar name gives no CAL:calendar.
	CHECK_STATUS(derive(event("DTSTART:20261112T150000Z\r\n"), &attributes,
		&error, NULL, NULL), B_OK);
	CHECK_STR_EQ(attributes.calendar.String(), "");
	// Messages carry property names, never the content.
	CHECK_STATUS(derive(event("SUMMARY:Secret plans\r\n"
		"DTSTART:20261112T150000Z\r\nDTEND:20261111T150000Z\r\n"),
		&attributes, &error), B_BAD_DATA);
	CHECK(error.FindFirst("Secret") < 0);
}
