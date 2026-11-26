/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalICalendar (package P5-4b, sections 3.6 and 3.12 of
// docs/design/phase5.md). Expected behaviour from RFC 5545: content lines
// and folding (3.1), parameters (3.2), DATE, DATE-TIME, DURATION and TEXT
// (3.3), the component structure (3.4, 3.6).


#include <HaikuCalendar/ICalendar.h>

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "UnitTest.h"


static status_t
parse(const std::string& text, CalICalComponent* calendar,
	BString* error = NULL)
{
	BString ignored;
	return CalICalendar::Parse(text.data(), text.size(), calendar,
		error != NULL ? error : &ignored);
}


static std::string
write(const CalICalComponent& calendar)
{
	BString out;
	BString error;
	if (CalICalendar::Write(calendar, &out, &error) != B_OK) {
		printf("    write failed: %s\n", error.String());
		return "";
	}
	return std::string(out.String(), out.Length());
}


// Every physical line ends in CRLF and has at most 75 octets before it.
static bool
lines_folded(const std::string& text)
{
	size_t start = 0;
	while (start < text.size()) {
		size_t end = text.find("\r\n", start);
		if (end == std::string::npos) {
			printf("    no CRLF after byte %zu\n", start);
			return false;
		}
		if (end - start > 75) {
			printf("    line of %zu octets\n", end - start);
			return false;
		}
		if (text.find('\n', start) < end) {
			printf("    bare LF\n");
			return false;
		}
		start = end + 2;
	}
	return true;
}


// The text with every fold (CRLF and one space) removed.
static std::string
unfolded(std::string text)
{
	for (size_t at; (at = text.find("\r\n ")) != std::string::npos;)
		text.erase(at, 3);
	return text;
}


static const char kNulLine[] = "BEGIN:VCALENDAR\r\nX-A:a\0b\r\nEND:VCALENDAR\r\n";


static const char* kSimple =
	"BEGIN:VCALENDAR\r\n"
	"VERSION:2.0\r\n"
	"PRODID:-//Example//Test//EN\r\n"
	"BEGIN:VEVENT\r\n"
	"UID:abc-123@example.com\r\n"
	"DTSTAMP:20261110T120000Z\r\n"
	"DTSTART:20261112T150000Z\r\n"
	"DTEND:20261112T160000Z\r\n"
	"SUMMARY:Team meeting\\, weekly\r\n"
	"X-UNKNOWN;X-PARAM=\"a:b\";OTHER=1,2:keep me ;exactly\r\n"
	"END:VEVENT\r\n"
	"END:VCALENDAR\r\n";


TEST(ICalParseStructure)
{
	CalICalComponent calendar;
	BString error;
	CHECK_STATUS(parse(kSimple, &calendar, &error), B_OK);
	CHECK_STR_EQ(calendar.Name().String(), "VCALENDAR");
	CHECK_EQ(calendar.Properties().size(), (size_t)2);
	CHECK_EQ(calendar.Components().size(), (size_t)1);
	const CalICalComponent* event = calendar.Component("vevent");
	CHECK(event != NULL);
	CHECK(!event->IsRaw());
	CHECK_STR_EQ(event->Property("uid")->Value().String(),
		"abc-123@example.com");
	CHECK_STR_EQ(event->Property("SUMMARY")->Value().String(),
		"Team meeting\\, weekly");
	CHECK_STR_EQ(event->Property("SUMMARY")->Text().String(),
		"Team meeting, weekly");

	const CalICalProperty* unknown = event->Property("X-UNKNOWN");
	CHECK(unknown != NULL);
	CHECK_EQ(unknown->CountParameters(), (int32)2);
	CHECK_STR_EQ(unknown->ParameterNameAt(0).String(), "X-PARAM");
	CHECK_STR_EQ(unknown->Parameter("x-param"), "a:b");
	CHECK_EQ(unknown->ParameterValuesAt(1).size(), (size_t)2);
	CHECK_STR_EQ(unknown->ParameterValuesAt(1)[1].String(), "2");
	CHECK_STR_EQ(unknown->Value().String(), "keep me ;exactly");
	CHECK(unknown->Parameter("MISSING") == NULL);
}


TEST(ICalRoundTripKeepsUnknownLines)
{
	CalICalComponent calendar;
	CHECK_STATUS(parse(kSimple, &calendar), B_OK);
	CHECK_STR_EQ(write(calendar).c_str(), kSimple);

	// The same object with LF line ends and lower-case names reads the
	// same and writes the source lines back as they were.
	std::string lf = kSimple;
	for (size_t at; (at = lf.find("\r\n")) != std::string::npos;)
		lf.replace(at, 2, "\n");
	lf.replace(lf.find("BEGIN:VEVENT"), 12, "begin:vevent");
	lf.replace(lf.find("END:VEVENT"), 10, "End:VEvent");
	CalICalComponent again;
	CHECK_STATUS(parse(lf, &again), B_OK);
	CHECK_STR_EQ(again.Components()[0].Name().String(), "VEVENT");
	std::string written = write(again);
	CHECK_STR_EQ(written.c_str(), kSimple);
}


TEST(ICalUnfolding)
{
	std::string text =
		"BEGIN:VCALENDAR\r\n"
		"BEGIN:VEVENT\r\n"
		"DESCRIPTION:This is a lo\r\n"
		" ng description\r\n"
		"\tthat goes on\r\n"
		"DTSTART:20261112T150000Z\r\n"
		"END:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CalICalComponent calendar;
	CHECK_STATUS(parse(text, &calendar), B_OK);
	CHECK_STR_EQ(calendar.Components()[0].Property("DESCRIPTION")
		->Value().String(), "This is a long descriptionthat goes on");

	// A long property written unfolded by another program is accepted.
	std::string longValue(300, 'x');
	text = "BEGIN:VCALENDAR\nBEGIN:VEVENT\nSUMMARY:" + longValue
		+ "\nDTSTART:20261112T150000Z\nEND:VEVENT\nEND:VCALENDAR\n";
	CHECK_STATUS(parse(text, &calendar), B_OK);
	CHECK_EQ((size_t)calendar.Components()[0].Property("SUMMARY")
		->Value().Length(), longValue.size());
}


TEST(ICalFoldingAt75Octets)
{
	CalICalComponent calendar;
	CalICalendar::InitCalendar(&calendar);
	CalICalComponent event("VEVENT");
	std::string ascii(200, 'a');
	CalICalProperty summary("SUMMARY", "");
	summary.SetText(ascii.c_str());
	event.AddProperty(summary);
	// 100 two-octet and 40 four-octet characters: no fold may split one.
	std::string utf8;
	for (int i = 0; i < 100; i++)
		utf8 += "\xc3\xa9";
	for (int i = 0; i < 40; i++)
		utf8 += "\xf0\x9f\x98\x80";
	CalICalProperty description("DESCRIPTION", "");
	description.SetText(utf8.c_str());
	event.AddProperty(description);
	calendar.AddComponent(event);

	std::string text = write(calendar);
	CHECK(text.size() > 0);
	CHECK(lines_folded(text));
	// No physical line starts with a UTF-8 continuation byte after the
	// folding space.
	for (size_t at = text.find("\r\n "); at != std::string::npos;
			at = text.find("\r\n ", at + 1)) {
		CHECK(((unsigned char)text[at + 3] & 0xc0) != 0x80);
	}
	// The first line of SUMMARY is exactly 75 octets.
	size_t start = text.find("SUMMARY:");
	CHECK_EQ(text.find("\r\n", start) - start, (size_t)75);

	CalICalComponent back;
	CHECK_STATUS(parse(text, &back), B_OK);
	const CalICalComponent& read = back.Components()[0];
	CHECK_STR_EQ(read.Property("SUMMARY")->Text().String(), ascii.c_str());
	CHECK_STR_EQ(read.Property("DESCRIPTION")->Text().String(),
		utf8.c_str());
	CHECK_STR_EQ(back.Property("PRODID")->Value().String(),
		"-//Druware//HaikuCalendar//EN");
	CHECK_STR_EQ(back.Property("VERSION")->Value().String(), "2.0");
}


TEST(ICalTextEscaping)
{
	CHECK_STR_EQ(CalICalendar::EscapeText("a\\b;c,d\ne\r\nf\rg").String(),
		"a\\\\b\\;c\\,d\\ne\\nf\\ng");
	CHECK_STR_EQ(CalICalendar::EscapeText("tab\there: colon").String(),
		"tab\there: colon");
	CHECK_STR_EQ(CalICalendar::EscapeText("bell\x07" "del\x7f").String(),
		"belldel");
	CHECK_STR_EQ(CalICalendar::EscapeText(NULL).String(), "");

	CHECK_STR_EQ(CalICalendar::UnescapeText("a\\\\b\\;c\\,d\\ne\\Nf").String(),
		"a\\b;c,d\ne\nf");
	CHECK_STR_EQ(CalICalendar::UnescapeText("odd\\:x").String(), "odd:x");
	CHECK_STR_EQ(CalICalendar::UnescapeText("end\\").String(), "end\\");

	// Round trip of every special character.
	const char* text = "x\\y;z,w\nv";
	CHECK_STR_EQ(CalICalendar::UnescapeText(
		CalICalendar::EscapeText(text).String()).String(), text);
}


TEST(ICalTextList)
{
	CalICalProperty categories("CATEGORIES", "Work,Team\\, core,,Home");
	std::vector<BString> items = categories.TextList();
	CHECK_EQ(items.size(), (size_t)4);
	CHECK_STR_EQ(items[0].String(), "Work");
	CHECK_STR_EQ(items[1].String(), "Team, core");
	CHECK_STR_EQ(items[2].String(), "");
	CHECK_STR_EQ(items[3].String(), "Home");

	std::vector<BString> written;
	written.push_back("A,B");
	written.push_back("C");
	categories.SetTextList(written);
	CHECK_STR_EQ(categories.Value().String(), "A\\,B,C");
	CHECK_EQ(CalICalProperty("CATEGORIES", "").TextList().size(), (size_t)0);
}


TEST(ICalParameterQuotingOnWrite)
{
	CalICalProperty attendee("ATTENDEE", "mailto:jane@example.com");
	attendee.SetParameter("CN", "Doe, Jane");
	attendee.SetParameter("PARTSTAT", "ACCEPTED");
	attendee.SetParameter("cn", "Doe; Jane: the second");
	std::vector<BString> members;
	members.push_back("mailto:a@example.com");
	members.push_back("mailto:b@example.com");
	attendee.AddParameter("MEMBER", members);
	CHECK(attendee.SourceLine().Length() == 0);
	CalICalComponent calendar("VCALENDAR");
	CalICalComponent event("VEVENT");
	event.AddProperty(attendee);
	calendar.AddComponent(event);
	std::string text = write(calendar);
	CHECK(lines_folded(text));
	CHECK(unfolded(text).find("\r\nATTENDEE;CN=\"Doe; Jane: the second\";"
		"PARTSTAT=ACCEPTED;MEMBER=\"mailto:a@example.com\","
		"\"mailto:b@example.com\":mailto:jane@example.com\r\n")
		!= std::string::npos);

	CalICalComponent back;
	CHECK_STATUS(parse(text, &back), B_OK);
	const CalICalProperty* read = back.Components()[0].Property("ATTENDEE");
	CHECK_STR_EQ(read->Parameter("CN"), "Doe; Jane: the second");
	CHECK_EQ(read->ParameterValuesAt(2).size(), (size_t)2);
	CHECK_STR_EQ(read->Value().String(), "mailto:jane@example.com");

	attendee.SetParameter("CN", NULL);
	CHECK(attendee.Parameter("CN") == NULL);
	CHECK_EQ(attendee.CountParameters(), (int32)2);
}


TEST(ICalWriterRefusesUnrepresentable)
{
	BString out = "untouched";
	BString error;

	CalICalComponent calendar("VCALENDAR");
	CalICalComponent event("VEVENT");
	event.AddProperty(CalICalProperty("SUMMARY", "line\r\nINJECTED:1"));
	calendar.AddComponent(event);
	CHECK_STATUS(CalICalendar::Write(calendar, &out, &error), B_BAD_VALUE);
	CHECK_STR_EQ(out.String(), "untouched");
	CHECK(error.FindFirst("SUMMARY") >= 0);

	CalICalComponent badParameter("VCALENDAR");
	CalICalProperty property("X-A", "v");
	property.SetParameter("CN", "say \"hi\"");
	badParameter.AddProperty(property);
	CHECK_STATUS(CalICalendar::Write(badParameter, &out, &error),
		B_BAD_VALUE);

	CalICalComponent badName("VCALENDAR");
	badName.AddProperty(CalICalProperty("BAD NAME", "v"));
	CHECK_STATUS(CalICalendar::Write(badName, &out, &error), B_BAD_VALUE);
	CalICalComponent beginName("VCALENDAR");
	beginName.AddProperty(CalICalProperty("BEGIN", "VEVENT"));
	CHECK_STATUS(CalICalendar::Write(beginName, &out, &error), B_BAD_VALUE);
	CalICalComponent noName("");
	CHECK_STATUS(CalICalendar::Write(noName, &out, &error), B_BAD_VALUE);
	CHECK_STATUS(CalICalendar::Write(calendar, NULL, &error), B_BAD_VALUE);
	CHECK_STR_EQ(out.String(), "untouched");
}


TEST(ICalRawComponentsKept)
{
	std::string text =
		"BEGIN:VCALENDAR\r\n"
		"VERSION:2.0\r\n"
		"BEGIN:VTIMEZONE\r\n"
		"TZID:Europe/Berlin\r\n"
		"BEGIN:DAYLIGHT\r\n"
		"TZOFFSETFROM:+0100\r\n"
		"TZOFFSETTO:+0200\r\n"
		"DTSTART:19700329T020000\r\n"
		"RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\r\n"
		"END:DAYLIGHT\r\n"
		"BEGIN:STANDARD\r\n"
		"TZOFFSETFROM:+0200\r\n"
		"TZOFFSETTO:+0100\r\n"
		"DTSTART:19701025T030000\r\n"
		"END:STANDARD\r\n"
		"END:VTIMEZONE\r\n"
		"BEGIN:VTODO\r\n"
		"UID:todo-1\r\n"
		"BEGIN:VALARM\r\n"
		"TRIGGER:-PT5M\r\n"
		"END:VALARM\r\n"
		"END:VTODO\r\n"
		"BEGIN:VEVENT\r\n"
		"DTSTART;TZID=Europe/Berlin:20261112T150000\r\n"
		"BEGIN:X-VENDOR-THING\r\n"
		"X-A:1\r\n"
		"END:X-VENDOR-THING\r\n"
		"END:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CalICalComponent calendar;
	BString error;
	CHECK_STATUS(parse(text, &calendar, &error), B_OK);
	CHECK_EQ(calendar.Components().size(), (size_t)3);
	const CalICalComponent* zone = calendar.Component("VTIMEZONE");
	CHECK(zone != NULL && zone->IsRaw());
	CHECK_EQ(zone->RawLines().size(), (size_t)12);
	CHECK_STR_EQ(zone->RawLines()[0].String(), "TZID:Europe/Berlin");
	CHECK_STR_EQ(zone->RawLines()[1].String(), "BEGIN:DAYLIGHT");
	CHECK(zone->Properties().empty() && zone->Components().empty());
	const CalICalComponent* todo = calendar.Component("VTODO");
	CHECK(todo != NULL && todo->IsRaw());
	CHECK_EQ(todo->RawLines().size(), (size_t)4);
	const CalICalComponent* event = calendar.Component("VEVENT");
	CHECK(event->Component("X-VENDOR-THING")->IsRaw());
	CHECK_STR_EQ(write(calendar).c_str(), text.c_str());

	// A raw component built in code writes its lines.
	CalICalComponent built("VCALENDAR");
	CalICalComponent rawZone("VTIMEZONE");
	std::vector<BString> lines;
	lines.push_back("TZID:X");
	rawZone.SetRawLines(lines);
	built.AddComponent(rawZone);
	CHECK_STR_EQ(write(built).c_str(),
		"BEGIN:VCALENDAR\r\nBEGIN:VTIMEZONE\r\nTZID:X\r\nEND:VTIMEZONE\r\n"
		"END:VCALENDAR\r\n");
}


TEST(ICalBomBlankLinesAndCase)
{
	std::string text = "\xef\xbb\xbf" "BEGIN:VCALENDAR\r\n\r\n"
		"version:2.0\r\nBEGIN:VEVENT\r\nDTSTART:20261112\r\nEND:VEVENT\r\n"
		"END:VCALENDAR\r\n\r\n\r\n";
	CalICalComponent calendar;
	CHECK_STATUS(parse(text, &calendar), B_OK);
	CHECK(calendar.Property("VERSION") != NULL);
	CHECK_STR_EQ(calendar.Properties()[0].Name().String(), "VERSION");
}


TEST(ICalPropertyEditing)
{
	CalICalComponent event("vevent");
	CHECK_STR_EQ(event.Name().String(), "VEVENT");
	event.AddProperty(CalICalProperty("categories", "A"));
	event.AddProperty(CalICalProperty("SUMMARY", "x"));
	event.AddProperty(CalICalProperty("CATEGORIES", "B"));
	CHECK_EQ(event.PropertiesNamed("Categories").size(), (size_t)2);
	CalICalProperty& set = event.SetProperty(CalICalProperty("CATEGORIES", "C"));
	CHECK_STR_EQ(set.Value().String(), "C");
	CHECK_EQ(event.PropertiesNamed("CATEGORIES").size(), (size_t)1);
	CHECK_STR_EQ(event.Properties()[0].Value().String(), "C");
	event.SetProperty(CalICalProperty("LOCATION", "here"));
	CHECK_EQ(event.Properties().size(), (size_t)3);
	CHECK_EQ(event.RemoveProperties("summary"), (int32)1);
	CHECK(event.Property("SUMMARY") == NULL);

	// A parsed property loses its source line once changed.
	CalICalComponent calendar;
	CHECK_STATUS(parse(kSimple, &calendar), B_OK);
	CalICalProperty* summary = calendar.Components()[0].Property("SUMMARY");
	CHECK(summary->SourceLine().Length() > 0);
	summary->SetText("New title");
	CHECK(summary->SourceLine().Length() == 0);
	CHECK(write(calendar).find("\r\nSUMMARY:New title\r\n")
		!= std::string::npos);
}


// #pragma mark - dates, times and durations


TEST(ICalDateTimeForms)
{
	CalICalDateTime value;
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20261112T153045Z", &value),
		B_OK);
	CHECK(value.utc && !value.dateOnly && !value.IsFloating());
	CHECK_EQ(value.year, (int32)2026);
	CHECK_EQ(value.month, (int32)11);
	CHECK_EQ(value.day, (int32)12);
	CHECK_EQ(value.hour, (int32)15);
	CHECK_EQ(value.minute, (int32)30);
	CHECK_EQ(value.second, (int32)45);

	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20261112T153045", &value),
		B_OK);
	CHECK(value.IsFloating());
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20261112", &value), B_OK);
	CHECK(value.dateOnly && !value.IsFloating());

	CalICalProperty allDay("DTSTART", "20261112");
	allDay.SetParameter("VALUE", "DATE");
	CHECK_STATUS(CalICalendar::ParseDateTime(allDay, &value), B_OK);
	CHECK(value.dateOnly);
	CalICalProperty wrongDate("DTSTART", "20261112T100000");
	wrongDate.SetParameter("VALUE", "DATE");
	CHECK_STATUS(CalICalendar::ParseDateTime(wrongDate, &value), B_BAD_DATA);
	CalICalProperty wrongTime("DTSTART", "20261112");
	wrongTime.SetParameter("VALUE", "DATE-TIME");
	CHECK_STATUS(CalICalendar::ParseDateTime(wrongTime, &value), B_BAD_DATA);
	CalICalProperty period("DTSTART", "20261112T100000Z");
	period.SetParameter("VALUE", "PERIOD");
	CHECK_STATUS(CalICalendar::ParseDateTime(period, &value), B_BAD_DATA);

	CalICalProperty zoned("DTSTART", "20261112T100000");
	zoned.SetParameter("TZID", "Europe/Berlin");
	CHECK_STATUS(CalICalendar::ParseDateTime(zoned, &value), B_OK);
	CHECK_STR_EQ(value.tzid.String(), "Europe/Berlin");
	CHECK(!value.IsFloating());
	CalICalProperty zonedUtc("DTSTART", "20261112T100000Z");
	zonedUtc.SetParameter("TZID", "Europe/Berlin");
	CHECK_STATUS(CalICalendar::ParseDateTime(zonedUtc, &value), B_OK);
	CHECK(value.utc && value.tzid.Length() == 0);

	const char* bad[] = { "", "2026111", "20261312", "20260230",
		"20261112T240000", "20261112T106000", "20261112T100061",
		"20261112X100000", "20261112T100000ZZ", "2026-11-12", "2026111aT1",
		"20261112T10000Z", NULL };
	for (int i = 0; bad[i] != NULL; i++) {
		if (CalICalendar::ParseDateTimeValue(bad[i], &value) != B_BAD_DATA) {
			printf("    accepted '%s'\n", bad[i]);
			CHECK(false);
		}
	}
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20240229", &value), B_OK);
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("21000229", &value),
		B_BAD_DATA);
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20001231T235960Z", &value),
		B_OK);
}


TEST(ICalDateTimeWriting)
{
	CalICalDateTime value;
	value.year = 2026;
	value.month = 3;
	value.day = 9;
	value.hour = 7;
	value.minute = 5;
	value.second = 1;
	value.utc = true;
	CHECK_STR_EQ(CalICalendar::FormatDateTime(value).String(),
		"20260309T070501Z");
	CalICalProperty property = CalICalendar::DateTimeProperty("DTSTART", value);
	CHECK_EQ(property.CountParameters(), (int32)0);

	value.utc = false;
	value.tzid = "Pacific Standard Time";
	property = CalICalendar::DateTimeProperty("DTSTART", value);
	CHECK_STR_EQ(property.Value().String(), "20260309T070501");
	CHECK_STR_EQ(property.Parameter("TZID"), "Pacific Standard Time");

	CalICalDateTime date;
	date.year = 2026;
	date.month = 12;
	date.day = 24;
	date.dateOnly = true;
	property = CalICalendar::DateTimeProperty("DTSTART", date);
	CHECK_STR_EQ(property.Value().String(), "20261224");
	CHECK_STR_EQ(property.Parameter("VALUE"), "DATE");

	CalICalComponent calendar("VCALENDAR");
	CalICalComponent event("VEVENT");
	event.AddProperty(property);
	calendar.AddComponent(event);
	CHECK(write(calendar).find("DTSTART;VALUE=DATE:20261224\r\n")
		!= std::string::npos);
}


TEST(ICalExdateLists)
{
	CalICalProperty exdate("EXDATE", "20261112T150000Z,20261119T150000Z");
	std::vector<CalICalDateTime> values;
	CHECK_STATUS(CalICalendar::ParseDateTimeList(exdate, &values), B_OK);
	CHECK_EQ(values.size(), (size_t)2);
	CHECK(values[1].utc);
	CHECK_EQ(values[1].day, (int32)19);

	CalICalProperty dates("EXDATE", "20261112,20261119");
	dates.SetParameter("VALUE", "DATE");
	CHECK_STATUS(CalICalendar::ParseDateTimeList(dates, &values), B_OK);
	CHECK(values[0].dateOnly && values[1].dateOnly);

	CalICalProperty zoned("EXDATE", "20261112T150000,20261119T150000");
	zoned.SetParameter("TZID", "Eastern Standard Time");
	CHECK_STATUS(CalICalendar::ParseDateTimeList(zoned, &values), B_OK);
	CHECK_STR_EQ(values[1].tzid.String(), "Eastern Standard Time");

	CalICalProperty broken("EXDATE", "20261112T150000Z,");
	CHECK_STATUS(CalICalendar::ParseDateTimeList(broken, &values), B_BAD_DATA);
	CalICalProperty periods("RDATE",
		"19960403T020000Z/19960403T040000Z");
	CHECK_STATUS(CalICalendar::ParseDateTimeList(periods, &values),
		B_BAD_DATA);

	// Writing: one form only.
	std::vector<CalICalDateTime> written;
	CalICalDateTime a;
	a.year = 2026;
	a.month = 11;
	a.day = 12;
	a.hour = 15;
	a.utc = true;
	CalICalDateTime b = a;
	b.day = 19;
	written.push_back(a);
	written.push_back(b);
	CalICalProperty out;
	CHECK_STATUS(CalICalendar::DateTimeListProperty("EXDATE", written, &out),
		B_OK);
	CHECK_STR_EQ(out.Value().String(), "20261112T150000Z,20261119T150000Z");
	CHECK_STR_EQ(out.Name().String(), "EXDATE");
	written[1].utc = false;
	CHECK_STATUS(CalICalendar::DateTimeListProperty("EXDATE", written, &out),
		B_BAD_VALUE);
	written.clear();
	CHECK_STATUS(CalICalendar::DateTimeListProperty("EXDATE", written, &out),
		B_BAD_VALUE);
}


TEST(ICalEpochConversions)
{
	CalICalDateTime value;
	int64 seconds = -1;
	value.year = 1970;
	CHECK_STATUS(CalICalendar::ToEpoch(value, &seconds), B_OK);
	CHECK_EQ(seconds, (int64)0);

	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20261110T093000Z", &value),
		B_OK);
	CHECK_STATUS(CalICalendar::ToEpoch(value, &seconds), B_OK);
	CHECK_EQ(seconds, (int64)1794303000);
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20000229T000000Z", &value),
		B_OK);
	CHECK_STATUS(CalICalendar::ToEpoch(value, &seconds), B_OK);
	CHECK_EQ(seconds, (int64)951782400);
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("19691231T235959Z", &value),
		B_OK);
	CHECK_STATUS(CalICalendar::ToEpoch(value, &seconds), B_OK);
	CHECK_EQ(seconds, (int64)-1);
	// A DATE is its midnight.
	CHECK_STATUS(CalICalendar::ParseDateTimeValue("20261110", &value), B_OK);
	CHECK_STATUS(CalICalendar::ToEpoch(value, &seconds), B_OK);
	CHECK_EQ(seconds, (int64)1794268800);

	// FromEpoch inverts ToEpoch over a wide range, leap days included.
	const int64 samples[] = { 0, -1, 951782400, 951868799, 1794303000,
		-62167219200LL, 253402300799LL, 4102444800LL, -2208988800LL };
	for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
		CalICalDateTime back;
		CHECK_STATUS(CalICalendar::FromEpoch(samples[i], &back), B_OK);
		CHECK(back.utc);
		int64 again;
		CHECK_STATUS(CalICalendar::ToEpoch(back, &again), B_OK);
		CHECK_EQ(again, samples[i]);
	}
	for (int64 day = -719000; day < 2932000; day += 997) {
		CalICalDateTime back;
		CHECK_STATUS(CalICalendar::FromEpoch(day * 86400 + 4321, &back), B_OK);
		int64 again;
		CHECK_STATUS(CalICalendar::ToEpoch(back, &again), B_OK);
		CHECK_EQ(again, day * 86400 + 4321);
	}
	CalICalDateTime back;
	CHECK_STATUS(CalICalendar::FromEpoch(-62167219201LL, &back), B_BAD_VALUE);
	CHECK_STATUS(CalICalendar::FromEpoch(253402300800LL, &back), B_BAD_VALUE);
	CHECK_STATUS(CalICalendar::FromEpoch(951782400, &back), B_OK);
	CHECK_STR_EQ(CalICalendar::FormatDateTime(back).String(),
		"20000229T000000Z");
	value.month = 13;
	CHECK_STATUS(CalICalendar::ToEpoch(value, &seconds), B_BAD_VALUE);
}


TEST(ICalDurations)
{
	struct Case {
		const char*	text;
		int64		seconds;
	} cases[] = {
		{ "PT15M", 900 }, { "-PT15M", -900 }, { "+PT1H", 3600 },
		{ "P1D", 86400 }, { "P2W", 1209600 }, { "P1DT2H3M4S", 93784 },
		{ "PT1H30M", 5400 }, { "PT1H4S", 3604 }, { "PT0S", 0 },
		{ "-P0D", 0 }, { "pt5m", 300 }, { "P15DT5H0M20S", 1314020 },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		int64 seconds = 12345;
		if (CalICalendar::ParseDuration(cases[i].text, &seconds) != B_OK
			|| seconds != cases[i].seconds) {
			printf("    '%s' gave %lld\n", cases[i].text, (long long)seconds);
			CHECK(false);
		}
	}
	const char* bad[] = { "", "P", "PT", "15M", "P1H", "PT1D", "P1W2D",
		"P1DT", "PT1M1H", "PT1H1H", "P-1D", "PT1.5H", "P1D ", "--PT1M",
		"P99999999999999D", "PT1000000000001S", NULL };
	for (int i = 0; bad[i] != NULL; i++) {
		int64 seconds;
		if (CalICalendar::ParseDuration(bad[i], &seconds) != B_BAD_DATA) {
			printf("    accepted '%s'\n", bad[i]);
			CHECK(false);
		}
	}
	CHECK_STR_EQ(CalICalendar::FormatDuration(-900).String(), "-PT15M");
	CHECK_STR_EQ(CalICalendar::FormatDuration(0).String(), "PT0S");
	CHECK_STR_EQ(CalICalendar::FormatDuration(172800).String(), "P2D");
	CHECK_STR_EQ(CalICalendar::FormatDuration(93784).String(), "P1DT2H3M4S");
	CHECK_STR_EQ(CalICalendar::FormatDuration(5400).String(), "PT1H30M");
	for (int64 s = -200000; s <= 200000; s += 3517) {
		int64 back;
		CHECK_STATUS(CalICalendar::ParseDuration(
			CalICalendar::FormatDuration(s).String(), &back), B_OK);
		CHECK_EQ(back, s);
	}
}


TEST(ICalAlarms)
{
	std::string text =
		"BEGIN:VCALENDAR\r\n"
		"BEGIN:VEVENT\r\n"
		"DTSTART:20261112T150000Z\r\n"
		"BEGIN:VALARM\r\n"
		"ACTION:DISPLAY\r\n"
		"TRIGGER;VALUE=DATE-TIME:20261112T140000Z\r\n"
		"END:VALARM\r\n"
		"BEGIN:VALARM\r\n"
		"ACTION:DISPLAY\r\n"
		"TRIGGER;RELATED=END:-PT5M\r\n"
		"END:VALARM\r\n"
		"BEGIN:VALARM\r\n"
		"ACTION:DISPLAY\r\n"
		"TRIGGER:PT10M\r\n"
		"END:VALARM\r\n"
		"BEGIN:VALARM\r\n"
		"ACTION:DISPLAY\r\n"
		"DESCRIPTION:Reminder\r\n"
		"TRIGGER:-PT15M\r\n"
		"END:VALARM\r\n"
		"END:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CalICalComponent calendar;
	CHECK_STATUS(parse(text, &calendar), B_OK);
	const CalICalComponent& event = calendar.Components()[0];
	CHECK_EQ(event.ComponentsNamed("VALARM").size(), (size_t)4);
	CHECK(!event.Components()[0].IsRaw());
	int32 minutes = -1;
	CHECK_STATUS(CalICalendar::AlarmMinutesBefore(event, &minutes), B_OK);
	CHECK_EQ(minutes, (int32)15);
	CHECK_STR_EQ(write(calendar).c_str(), text.c_str());

	CalICalComponent none("VEVENT");
	CHECK_STATUS(CalICalendar::AlarmMinutesBefore(none, &minutes),
		B_NAME_NOT_FOUND);

	// An alarm built the way the Graph mapper builds one.
	CalICalComponent alarm("VALARM");
	alarm.AddProperty(CalICalProperty("ACTION", "DISPLAY"));
	alarm.AddProperty(CalICalProperty("TRIGGER",
		CalICalendar::FormatDuration(-30 * 60).String()));
	none.AddComponent(alarm);
	CHECK_STATUS(CalICalendar::AlarmMinutesBefore(none, &minutes), B_OK);
	CHECK_EQ(minutes, (int32)30);
}


TEST(ICalRruleKeptAsText)
{
	std::string text =
		"BEGIN:VCALENDAR\r\n"
		"BEGIN:VEVENT\r\n"
		"DTSTART:20261112T150000Z\r\n"
		"RRULE:FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE;UNTIL=20270101T000000Z\r\n"
		"EXDATE:20261116T150000Z\r\n"
		"END:VEVENT\r\n"
		"BEGIN:VEVENT\r\n"
		"DTSTART:20261119T160000Z\r\n"
		"RECURRENCE-ID:20261118T150000Z\r\n"
		"END:VEVENT\r\n"
		"END:VCALENDAR\r\n";
	CalICalComponent calendar;
	CHECK_STATUS(parse(text, &calendar), B_OK);
	CHECK_EQ(calendar.ComponentsNamed("VEVENT").size(), (size_t)2);
	CHECK_STR_EQ(calendar.Components()[0].Property("RRULE")->Value().String(),
		"FREQ=WEEKLY;INTERVAL=2;BYDAY=MO,WE;UNTIL=20270101T000000Z");
	CHECK(calendar.Components()[1].Property("RECURRENCE-ID") != NULL);
	CHECK_STR_EQ(write(calendar).c_str(), text.c_str());
}


// #pragma mark - hostile input


TEST(ICalHostileInputTable)
{
	const std::string event = "BEGIN:VEVENT\r\nDTSTART:20261112T150000Z\r\n"
		"END:VEVENT\r\n";
	struct Case {
		const char*	what;
		std::string	text;
	} cases[] = {
		{ "empty", "" },
		{ "only blank lines", "\r\n\r\n" },
		{ "no VCALENDAR", "BEGIN:VEVENT\r\nEND:VEVENT\r\n" },
		{ "property first", "VERSION:2.0\r\nBEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n" },
		{ "missing END", "BEGIN:VCALENDAR\r\n" + event },
		{ "mismatched END", "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nEND:VALARM\r\n"
			"END:VCALENDAR\r\n" },
		{ "END without BEGIN", "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"
			"END:VCALENDAR\r\n" },
		{ "content after END", "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"
			"X-A:1\r\n" },
		{ "second VCALENDAR", "BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n"
			"BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n" },
		{ "nested VCALENDAR", "BEGIN:VCALENDAR\r\nBEGIN:VCALENDAR\r\n"
			"END:VCALENDAR\r\nEND:VCALENDAR\r\n" },
		{ "VEVENT in VEVENT", "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\n"
			"BEGIN:VEVENT\r\nEND:VEVENT\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n" },
		{ "VALARM in VCALENDAR", "BEGIN:VCALENDAR\r\nBEGIN:VALARM\r\n"
			"END:VALARM\r\nEND:VCALENDAR\r\n" },
		{ "raw END mismatch", "BEGIN:VCALENDAR\r\nBEGIN:VTIMEZONE\r\n"
			"BEGIN:STANDARD\r\nEND:DAYLIGHT\r\nEND:VTIMEZONE\r\n"
			"END:VCALENDAR\r\n" },
		{ "raw missing END", "BEGIN:VCALENDAR\r\nBEGIN:VTIMEZONE\r\n"
			"END:VCALENDAR\r\n" },
		{ "no colon", "BEGIN:VCALENDAR\r\nVERSION 2.0\r\nEND:VCALENDAR\r\n" },
		{ "no name", "BEGIN:VCALENDAR\r\n:value\r\nEND:VCALENDAR\r\n" },
		{ "bad name char", "BEGIN:VCALENDAR\r\nX_A:1\r\nEND:VCALENDAR\r\n" },
		{ "parameter without =", "BEGIN:VCALENDAR\r\nX-A;B:1\r\n"
			"END:VCALENDAR\r\n" },
		{ "parameter without name", "BEGIN:VCALENDAR\r\nX-A;=B:1\r\n"
			"END:VCALENDAR\r\n" },
		{ "unterminated quote", "BEGIN:VCALENDAR\r\nX-A;B=\"x:1\r\n"
			"END:VCALENDAR\r\n" },
		{ "quote inside value", "BEGIN:VCALENDAR\r\nX-A;B=x\"y\":1\r\n"
			"END:VCALENDAR\r\n" },
		{ "bad component name", "BEGIN:VCALENDAR\r\nBEGIN:V EVENT\r\n"
			"END:V EVENT\r\nEND:VCALENDAR\r\n" },
		{ "empty component name", "BEGIN:VCALENDAR\r\nBEGIN:\r\n"
			"END:\r\nEND:VCALENDAR\r\n" },
		{ "NUL byte", std::string(kNulLine, sizeof(kNulLine) - 1) },
		{ "lone CR", "BEGIN:VCALENDAR\r\nX-A:a\rb\r\nEND:VCALENDAR\r\n" },
		{ "escape character", "BEGIN:VCALENDAR\r\nX-A:\x1b[31m\r\n"
			"END:VCALENDAR\r\n" },
		{ "DEL", "BEGIN:VCALENDAR\r\nX-A:\x7f\r\nEND:VCALENDAR\r\n" },
		{ "continuation first", " BEGIN:VCALENDAR\r\nEND:VCALENDAR\r\n" },
		{ "continuation after blank", "BEGIN:VCALENDAR\r\n\r\n x\r\n"
			"END:VCALENDAR\r\n" },
		{ "invalid UTF-8", "BEGIN:VCALENDAR\r\nX-A:\xff\xfe\r\n"
			"END:VCALENDAR\r\n" },
		{ "truncated UTF-8", "BEGIN:VCALENDAR\r\nX-A:\xc3\r\n"
			"END:VCALENDAR\r\n" },
		{ "overlong UTF-8", "BEGIN:VCALENDAR\r\nX-A:\xc0\xaf\r\n"
			"END:VCALENDAR\r\n" },
		{ "UTF-8 surrogate", "BEGIN:VCALENDAR\r\nX-A:\xed\xa0\x80\r\n"
			"END:VCALENDAR\r\n" },
		{ "above U+10FFFF", "BEGIN:VCALENDAR\r\nX-A:\xf4\x90\x80\x80\r\n"
			"END:VCALENDAR\r\n" },
	};
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		CalICalComponent calendar;
		calendar.AddProperty(CalICalProperty("X-STALE", "1"));
		BString error;
		status_t status = parse(cases[i].text, &calendar, &error);
		if (status != B_BAD_DATA) {
			printf("    accepted: %s\n", cases[i].what);
			CHECK(false);
		}
		if (error.Length() == 0 || !calendar.Properties().empty()
			|| calendar.Name() != "VCALENDAR") {
			printf("    no message or stale result: %s\n", cases[i].what);
			CHECK(false);
		}
	}

	// Line numbers in messages are physical lines.
	CalICalComponent calendar;
	BString error;
	CHECK_STATUS(parse("BEGIN:VCALENDAR\r\nX-A:1\r\n x\r\nBAD\r\n"
		"END:VCALENDAR\r\n", &calendar, &error), B_BAD_DATA);
	CHECK(error.FindFirst("at line 4") >= 0);

	// NULL arguments.
	CHECK_STATUS(CalICalendar::Parse(NULL, 0, &calendar, &error), B_BAD_DATA);
	CHECK_STATUS(CalICalendar::Parse(NULL, 5, &calendar, &error), B_BAD_VALUE);
	CHECK_STATUS(CalICalendar::Parse("x", 1, NULL, &error), B_BAD_VALUE);
	CHECK_STATUS(CalICalendar::Parse("x", 1, &calendar, NULL), B_BAD_VALUE);
}


TEST(ICalLimits)
{
	CalICalComponent calendar;
	BString error;

	// Depth: VCALENDAR, VEVENT, VALARM and raw nesting up to 8.
	std::string deep = "BEGIN:VCALENDAR\r\nBEGIN:VTODO\r\n";
	for (int i = 0; i < 6; i++)
		deep += "BEGIN:X-L\r\n";
	std::string closing;
	for (int i = 0; i < 6; i++)
		closing += "END:X-L\r\n";
	closing += "END:VTODO\r\nEND:VCALENDAR\r\n";
	CHECK_STATUS(parse(deep + closing, &calendar, &error), B_OK);
	CHECK_STATUS(parse(deep + "BEGIN:X-L\r\nEND:X-L\r\n" + closing,
		&calendar, &error), B_BAD_DATA);
	CHECK(error.FindFirst("deep") >= 0);

	// More than 20000 content lines.
	std::string many = "BEGIN:VCALENDAR\r\n";
	for (int i = 0; i < 20000; i++)
		many += "X-A:1\r\n";
	many += "END:VCALENDAR\r\n";
	CHECK_STATUS(parse(many, &calendar, &error), B_BAD_DATA);

	// A line over 1 MiB, built from folded pieces.
	std::string folded = "BEGIN:VCALENDAR\r\nX-A:";
	std::string piece(1000, 'y');
	for (int i = 0; i < 1050; i++)
		folded += piece + "\r\n ";
	folded += "z\r\nEND:VCALENDAR\r\n";
	CHECK_STATUS(parse(folded, &calendar, &error), B_BAD_DATA);
	CHECK(error.FindFirst("1 MiB") >= 0);

	// Input over 4 MiB.
	std::string big(4 * 1024 * 1024 + 1, ' ');
	CHECK_STATUS(parse(big, &calendar, &error), B_BAD_DATA);

	// Just under the line limit is fine.
	std::string fine = "BEGIN:VCALENDAR\r\nX-A:" + std::string(500000, 'q')
		+ "\r\nEND:VCALENDAR\r\n";
	CHECK_STATUS(parse(fine, &calendar, &error), B_OK);
}
