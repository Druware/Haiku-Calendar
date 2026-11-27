/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// What the mirror engine needs from libcal (standalone-calendar.md 5.2,
// 5.7): Parse with raised CalICalLimits, CalICalendar::SplitEvent (moved
// out of the Calendar's CalImport, whose tests in calendar_open still
// cover it through CalImport::Parse) and the CalZoneResolver hook of
// CalEventAttributes::Derive.


#include <string.h>

#include <string>
#include <vector>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/ICalendar.h>

#include "UnitTest.h"


namespace {


std::string
lines_calendar(int count)
{
	std::string text = "BEGIN:VCALENDAR\r\n";
	for (int i = 0; i < count; i++)
		text += "X-A:1\r\n";
	return text + "END:VCALENDAR\r\n";
}


status_t
parse(const std::string& text, CalICalComponent* calendar, BString* error,
	const CalICalLimits& limits = CalICalLimits())
{
	return CalICalendar::Parse(text.data(), text.size(), calendar, error,
		limits);
}


const CalICalLimits kFeed = { 16 * 1024 * 1024, 400000 };


// Answers one zone with a fixed offset and counts the questions.
class FakeResolver : public CalZoneResolver {
public:
	FakeResolver() : asked(0) {}

	virtual status_t ToUtc(const char* zone, const CalICalDateTime& local,
		int64* utcSeconds) const
	{
		asked++;
		lastZone = zone;
		if (BString(zone) != "Asia/Tokyo")
			return B_NAME_NOT_FOUND;
		CalICalDateTime fields(local);
		fields.tzid = "";
		status_t status = CalICalendar::ToEpoch(fields, utcSeconds);
		*utcSeconds -= 9 * 3600;
		return status;
	}

	mutable int		asked;
	mutable BString	lastZone;
};


CalICalComponent
one_event(const char* dtstart)
{
	std::string text = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:z\r\n";
	text += dtstart;
	text += "\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
	CalICalComponent calendar;
	BString error;
	CalICalendar::Parse(text.data(), text.size(), &calendar, &error);
	return calendar;
}


}	// namespace


TEST(ICalLimitsDefaultsAndRaised)
{
	CalICalComponent calendar;
	BString error;
	CalICalLimits defaults;
	CHECK_EQ(defaults.maxInput, (size_t)4 * 1024 * 1024);
	CHECK_EQ(defaults.maxLines, (size_t)20000);

	// 20000 content lines in all is the default limit; a feed may have more.
	CHECK_STATUS(parse(lines_calendar(19998), &calendar, &error), B_OK);
	CHECK_STATUS(parse(lines_calendar(19999), &calendar, &error),
		B_BAD_DATA);
	CHECK(error.FindFirst("more than 20000 lines") == 0);
	CHECK_STATUS(parse(lines_calendar(30000), &calendar, &error, kFeed),
		B_OK);
	CHECK_EQ(calendar.Properties().size(), (size_t)30000);
	CHECK_STATUS(parse(lines_calendar(399999), &calendar, &error, kFeed),
		B_BAD_DATA);
	CHECK(error.FindFirst("more than 400000 lines") == 0);

	// Input: 4 MiB by default, 16 MiB for a feed.
	std::string big = "BEGIN:VCALENDAR\r\n";
	std::string value(1000, 'v');
	while (big.size() < 5 * 1024 * 1024)
		big += "X-A:" + value + "\r\n";
	big += "END:VCALENDAR\r\n";
	CHECK_STATUS(parse(big, &calendar, &error), B_BAD_DATA);
	CHECK_STR_EQ(error.String(), "input larger than 4 MiB");
	CHECK_STATUS(parse(big, &calendar, &error, kFeed), B_OK);
	std::string huge(16 * 1024 * 1024 + 1, ' ');
	CHECK_STATUS(parse(huge, &calendar, &error, kFeed), B_BAD_DATA);
	CHECK_STR_EQ(error.String(), "input larger than 16 MiB");
}


TEST(ICalSplitEventTakesTheNamedZones)
{
	const char* text
		= "BEGIN:VCALENDAR\r\nPRODID:-//Feed//EN\r\nVERSION:2.0\r\n"
		"BEGIN:VTIMEZONE\r\nTZID:Europe/Paris\r\nEND:VTIMEZONE\r\n"
		"BEGIN:VTIMEZONE\r\nTZID;X-P=1:Asia/Tokyo\r\nEND:VTIMEZONE\r\n"
		"BEGIN:VTIMEZONE\r\nTZID:America/Lima\r\nEND:VTIMEZONE\r\n"
		"BEGIN:VEVENT\r\nUID:a\r\n"
		"DTSTART;TZID=Asia/Tokyo:20261110T090000\r\n"
		"DTEND;TZID=Europe/Paris:20261110T100000\r\n"
		"EXDATE;TZID=Asia/Tokyo:20261111T090000\r\nEND:VEVENT\r\n"
		"BEGIN:VEVENT\r\nUID:b\r\nDTSTART:20261110T090000Z\r\nEND:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CalICalComponent root;
	BString error;
	CHECK_STATUS(CalICalendar::Parse(text, strlen(text), &root, &error), B_OK);
	std::vector<const CalICalComponent*> events
		= root.ComponentsNamed("VEVENT");
	CHECK_EQ(events.size(), (size_t)2);

	CalICalComponent first;
	CalICalendar::InitCalendar(&first);
	CalICalendar::SplitEvent(root, *events[0], &first);
	const std::vector<CalICalComponent>& parts = first.Components();
	CHECK_EQ(parts.size(), (size_t)3);
	// Source order, each once, then the event.
	CHECK_STR_EQ(parts[0].RawLines()[0].String(), "TZID:Europe/Paris");
	CHECK_STR_EQ(parts[1].RawLines()[0].String(), "TZID;X-P=1:Asia/Tokyo");
	CHECK_STR_EQ(parts[2].Name().String(), "VEVENT");
	CHECK_STR_EQ(parts[2].Property("UID")->Text().String(), "a");

	CalICalComponent second;
	CalICalendar::InitCalendar(&second);
	CalICalendar::SplitEvent(root, *events[1], &second);
	CHECK_EQ(second.Components().size(), (size_t)1);
	CHECK_STR_EQ(second.Components()[0].Property("UID")->Text().String(),
		"b");

	CalICalendar::SplitEvent(root, *events[1], NULL);
}


TEST(DeriveAsksTheResolverOnlyForUnknownZones)
{
	CalEventAttributes attributes;
	BString error;
	FakeResolver resolver;

	// Known to CalEventZones: the resolver is not asked.
	CHECK_STATUS(CalEventAttributes::Derive(
		one_event("DTSTART;TZID=Europe/Berlin:20260701T120000"), "C",
		&attributes, &error, NULL, &resolver), B_OK);
	CHECK_EQ(resolver.asked, 0);
	CHECK_EQ(attributes.start, (int64)1782900000);	// 10:00 UTC

	// Unknown: asked, and its answer used.
	CHECK_STATUS(CalEventAttributes::Derive(
		one_event("DTSTART;TZID=Asia/Tokyo:20260701T120000"), "C",
		&attributes, &error, NULL, &resolver), B_OK);
	CHECK_EQ(resolver.asked, 1);
	CHECK_STR_EQ(resolver.lastZone.String(), "Asia/Tokyo");
	CHECK_EQ(attributes.start, (int64)1782874800);	// 03:00 UTC
	CHECK_STR_EQ(attributes.tz.String(), "Asia/Tokyo");

	// Unknown to both: refused as without a resolver.
	CHECK_STATUS(CalEventAttributes::Derive(
		one_event("DTSTART;TZID=Mars/Olympus:20260701T120000"), "C",
		&attributes, &error, NULL, &resolver), B_NOT_SUPPORTED);
	CHECK(error.FindFirst("Mars/Olympus") >= 0);
	BString without;
	CHECK_STATUS(CalEventAttributes::Derive(
		one_event("DTSTART;TZID=Asia/Tokyo:20260701T120000"), "C",
		&attributes, &without), B_NOT_SUPPORTED);
	CHECK_STR_EQ(error.String(), BString(without).ReplaceAll("Asia/Tokyo",
		"Mars/Olympus").String());

	// UTC and floating values never ask.
	resolver.asked = 0;
	CHECK_STATUS(CalEventAttributes::Derive(
		one_event("DTSTART:20260701T120000Z"), "C", &attributes, &error, NULL,
		&resolver), B_OK);
	CHECK_STATUS(CalEventAttributes::Derive(
		one_event("DTSTART:20260701T120000"), "C", &attributes, &error, NULL,
		&resolver), B_OK);
	CHECK_EQ(resolver.asked, 0);
}
