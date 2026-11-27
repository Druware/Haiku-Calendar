/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalImport (package CA-12, section 5.5): the items of a calendar file,
// the refusals (series, unusable events), floating times, the event Add
// writes through CalPimStore::CreateLocalEvent, the file reader's limits
// and the calendar root test.


#include <unistd.h>

#include <File.h>
#include <Node.h>

#include <HaikuCalendar/EventAttributes.h>
#include <HaikuCalendar/PimFiles.h>

#include "UnitTest.h"

#include "OpenSupport.h"


namespace {


// Three events: timed (UTC), all-day over two days, and one in a TZID
// zone with its VTIMEZONE; a second VTIMEZONE nobody names and a VTODO.
std::string
three_events()
{
	std::string body
		= "BEGIN:VTIMEZONE\nTZID:Europe/Berlin\n"
			"BEGIN:STANDARD\nDTSTART:19701025T030000\nTZOFFSETFROM:+0200\n"
			"TZOFFSETTO:+0100\nEND:STANDARD\nEND:VTIMEZONE\n"
		"BEGIN:VTIMEZONE\nTZID:America/New_York\n"
			"BEGIN:STANDARD\nDTSTART:19701101T020000\nTZOFFSETFROM:-0400\n"
			"TZOFFSETTO:-0500\nEND:STANDARD\nEND:VTIMEZONE\n"
		+ opn_event("lunch@example.org", "Lunch", ":20261112T120000Z",
			":20261112T130000Z",
			"LOCATION:Canteen\nDESCRIPTION:Bring a badge\n"
			"ORGANIZER:mailto:ann@example.org\n"
			"ATTENDEE;CN=Bob:mailto:bob@example.org\n"
			"X-EXAMPLE-FLAG;X-P=1:keep me\n"
			"BEGIN:VALARM\nACTION:DISPLAY\nDESCRIPTION:Lunch\n"
			"TRIGGER:-PT15M\nEND:VALARM\n")
		+ opn_event("trip@example.org", "Trip", ";VALUE=DATE:20261120",
			";VALUE=DATE:20261122")
		+ opn_event("call@example.org", "Call",
			";TZID=Europe/Berlin:20261113T090000",
			";TZID=Europe/Berlin:20261113T093000")
		+ "BEGIN:VTODO\nUID:todo@example.org\nSUMMARY:Not an event\n"
			"END:VTODO\n";
	return opn_calendar(body);
}


status_t
parse(const std::string& text, std::vector<CalImportItem>* items,
	BString* error = NULL)
{
	CalFixedZone zone(3600);
	BString localError;
	return CalImport::Parse(text.c_str(), text.size(), zone, items,
		error != NULL ? error : &localError);
}


std::string
written(const CalICalComponent& calendar)
{
	BString text;
	if (CalICalendar::Write(calendar, &text) != B_OK)
		return std::string();
	return text.String();
}


bool
contains(const std::string& text, const char* part)
{
	return text.find(part) != std::string::npos;
}


}	// namespace


TEST(ImportItemsOfEachEvent)
{
	std::vector<CalImportItem> items;
	CHECK_STATUS(parse(three_events(), &items), B_OK);
	CHECK_EQ(items.size(), 3u);
	CHECK_EQ(CalImport::CountAddable(items), 3);

	CHECK_EQ(items[0].index, 0);
	CHECK_EQ(items[0].problem, CAL_IMPORT_OK);
	CHECK_STR_EQ(items[0].summary.String(), "Lunch");
	CHECK_STR_EQ(items[0].location.String(), "Canteen");
	CHECK(items[0].hasTimes);
	CHECK(!items[0].allDay);
	CHECK_EQ(items[0].start, 1794484800);		// 2026-11-12T12:00:00Z
	CHECK_EQ(items[0].end, 1794484800 + 3600);

	CHECK_EQ(items[1].index, 1);
	CHECK(items[1].allDay);
	CHECK_EQ(items[1].start, 1795132800);		// 2026-11-20T00:00:00Z
	CHECK_EQ(items[1].end, 1795132800 + 2 * 86400);

	// 09:00 in Berlin (UTC+1 in November) is 08:00 UTC.
	CHECK_EQ(items[2].index, 2);
	CHECK_EQ(items[2].problem, CAL_IMPORT_OK);
	CHECK_EQ(items[2].start, 1794556800);		// 2026-11-13T08:00:00Z
	CHECK_EQ(items[2].end, 1794556800 + 1800);

	// Each item is a calendar of its own: one VEVENT, and only the zones
	// it names; the VTODO is not an item.
	std::string lunch = written(items[0].calendar);
	CHECK(contains(lunch, "UID:lunch@example.org"));
	CHECK(!contains(lunch, "VTIMEZONE"));
	CHECK(!contains(lunch, "trip@example.org"));
	CHECK(!contains(lunch, "METHOD"));
	std::string call = written(items[2].calendar);
	CHECK(contains(call, "TZID:Europe/Berlin"));
	CHECK(!contains(call, "America/New_York"));
	CHECK_EQ(items[2].calendar.ComponentsNamed("VEVENT").size(), 1u);
	CHECK_EQ(items[2].calendar.ComponentsNamed("VTIMEZONE").size(), 1u);
	for (size_t i = 0; i < items.size(); i++)
		CHECK(!contains(written(items[i].calendar), "VTODO"));
}


TEST(ImportRefusesSeriesAndUnusableEvents)
{
	std::string body
		= opn_event("weekly@example.org", "Weekly", ":20261110T090000Z",
			":20261110T100000Z", "RRULE:FREQ=WEEKLY;COUNT=4\n")
		+ opn_event("dates@example.org", "Dates", ":20261110T090000Z",
			":20261110T100000Z", "RDATE:20261117T090000Z\n")
		+ opn_event("weekly@example.org", "Moved one", ":20261118T090000Z",
			":20261118T100000Z", "RECURRENCE-ID:20261117T090000Z\n")
		+ opn_event("mars@example.org", "Mars", ";TZID=Mars/Olympus:"
			"20261110T090000", ";TZID=Mars/Olympus:20261110T100000")
		+ opn_event("nostart@example.org", "No start", "", "")
		+ opn_event("backwards@example.org", "Backwards",
			":20261110T100000Z", ":20261110T090000Z")
		+ opn_event("fine@example.org", "Fine", ":20261110T090000Z",
			":20261110T100000Z");
	std::vector<CalImportItem> items;
	CHECK_STATUS(parse(opn_calendar(body), &items), B_OK);
	CHECK_EQ(items.size(), 7u);
	CHECK_EQ(items[0].problem, CAL_IMPORT_REPEATING);
	CHECK_EQ(items[1].problem, CAL_IMPORT_REPEATING);
	CHECK_EQ(items[2].problem, CAL_IMPORT_REPEATING);
	// A series still shows its first instance in the preview.
	CHECK(items[0].hasTimes);
	CHECK_EQ(items[3].problem, CAL_IMPORT_UNUSABLE);
	CHECK(!items[3].error.IsEmpty());
	CHECK_EQ(items[4].problem, CAL_IMPORT_UNUSABLE);
	CHECK(!items[4].hasTimes);
	CHECK_EQ(items[5].problem, CAL_IMPORT_UNUSABLE);
	CHECK_EQ(items[6].problem, CAL_IMPORT_OK);
	CHECK_EQ(CalImport::CountAddable(items), 1);

	// Refused items are never written.
	OpnRig rig;
	CHECK(rig.SetUp("refused"));
	CalSource calendar = ed_source(rig.local, kOpnLocalName);
	for (size_t i = 0; i < 6; i++) {
		CalICalComponent event;
		CHECK_STATUS(CalImport::MakeEvent(items[i], kOpnNow, &event),
			B_NOT_ALLOWED);
		CalWriteResult result;
		CHECK_STATUS(CalImport::Add(items[i], calendar, kOpnNow, &result),
			B_NOT_ALLOWED);
	}
	CHECK_EQ(opn_ics_files(rig.local).size(), 0u);
}


TEST(ImportReadsFloatingTimesInTheDisplayZone)
{
	std::string body = opn_event("float@example.org", "Floating",
		":20261110T090000", ":20261110T103000");
	std::vector<CalImportItem> items;
	CHECK_STATUS(parse(opn_calendar(body), &items), B_OK);
	CHECK_EQ(items.size(), 1u);
	CHECK_EQ(items[0].problem, CAL_IMPORT_OK);
	// 09:00 at UTC+1 is 08:00 UTC; the copy says so in UTC.
	CHECK_EQ(items[0].start, 1794297600);		// 2026-11-10T08:00:00Z
	CHECK_EQ(items[0].end, 1794297600 + 5400);
	std::string text = written(items[0].calendar);
	CHECK(contains(text, "DTSTART:20261110T080000Z"));
	CHECK(contains(text, "DTEND:20261110T093000Z"));
}


TEST(ImportParseRefusals)
{
	std::vector<CalImportItem> items;
	BString error;
	std::string notCalendar("This is a note, not a calendar.\r\n");
	CHECK_STATUS(parse(notCalendar, &items, &error), B_BAD_DATA);
	CHECK(!error.IsEmpty());
	CHECK(items.empty());

	// No VEVENT: no items, and no error.
	std::string todos = opn_calendar("BEGIN:VTODO\nUID:t@example.org\n"
		"END:VTODO\n");
	CHECK_STATUS(parse(todos, &items, &error), B_OK);
	CHECK(items.empty());
	CHECK_EQ(CalImport::CountAddable(items), 0);
}


TEST(ImportAddWritesANewLocalEvent)
{
	OpnRig rig;
	CHECK(rig.SetUp("add"));
	std::vector<CalImportItem> items;
	CHECK_STATUS(parse(three_events(), &items), B_OK);
	CHECK_EQ(items.size(), 3u);

	CalSource home = ed_source(rig.local, kOpnLocalName);
	CalWriteResult result;
	CHECK_STATUS(CalImport::Add(items[0], home, kOpnNow, &result), B_OK);
	CHECK_EQ(result.kind, CAL_WRITE_CREATE);
	CHECK(result.ref == result.previousRef);
	std::vector<std::string> files = opn_ics_files(rig.local);
	CHECK_EQ(files.size(), 1u);
	CHECK(path_of(result.ref) == files[0]);

	// The VEVENT is the file's own but for the UID and DTSTAMP.
	std::string content = ed_content(files[0]);
	CHECK(!contains(content, "lunch@example.org"));
	CHECK(contains(content, "DTSTAMP:20261110T120000Z"));
	CHECK(!contains(content, "DTSTAMP:20261101T080000Z"));
	CHECK(contains(content, "DESCRIPTION:Bring a badge"));
	CHECK(contains(content, "ATTENDEE;CN=Bob:mailto:bob@example.org"));
	CHECK(contains(content, "X-EXAMPLE-FLAG;X-P=1:keep me"));
	CHECK(contains(content, "TRIGGER:-PT15M"));
	CHECK(!contains(content, "METHOD"));
	CalICalComponent parsed;
	CHECK(ed_parse(content, &parsed));
	const CalICalComponent* event = parsed.Component("VEVENT");
	CHECK(event != NULL);
	BString uid = event->Property("UID")->Text();
	CHECK(uid.Length() >= 32);

	// The attributes of a create: CAL:* derived, no PIM:* identity.
	CHECK_STR_EQ(ed_attr_text(files[0], "BEOS:TYPE").c_str(),
		CAL_EVENT_TYPE);
	CHECK_STR_EQ(ed_attr_text(files[0], "CAL:summary").c_str(), "Lunch");
	CHECK_STR_EQ(ed_attr_text(files[0], "CAL:calendar").c_str(),
		kOpnLocalName);
	CHECK_STR_EQ(ed_attr_text(files[0], "CAL:uid").c_str(), uid.String());
	CHECK_EQ(ed_attr_number(files[0], "CAL:start"), 1794484800);
	CHECK_EQ(ed_count_pim(files[0]), 0);
	CHECK(result.version.href.IsEmpty());
	CHECK(result.version.node.node >= 0);

	// The same item again is another event with another UID; the file of
	// a synced calendar gets no identity either (the scan uploads it).
	CalWriteResult second;
	CHECK_STATUS(CalImport::Add(items[0], home, kOpnNow, &second), B_OK);
	files = opn_ics_files(rig.local);
	CHECK_EQ(files.size(), 2u);
	CHECK(second.ref != result.ref);
	CHECK(ed_attr_text(path_of(second.ref), "CAL:uid") != uid.String());

	CalSource team = ed_source(rig.synced, kOpnSyncedName);
	CalWriteResult synced;
	CHECK_STATUS(CalImport::Add(items[2], team, kOpnNow, &synced), B_OK);
	std::string path = path_of(synced.ref);
	CHECK(!ed_has_attr(path, "PIM:href"));
	CHECK(!ed_has_attr(path, "PIM:hash"));
	CHECK(contains(ed_content(path), "TZID:Europe/Berlin"));
	CHECK_EQ(ed_attr_number(path, "CAL:start"), 1794556800);

	// The all-day event keeps its dates.
	CalWriteResult trip;
	CHECK_STATUS(CalImport::Add(items[1], home, kOpnNow, &trip), B_OK);
	CHECK(contains(ed_content(path_of(trip.ref)),
		"DTSTART;VALUE=DATE:20261120"));
}


TEST(ImportAddFailsWithoutWriting)
{
	OpnRig rig;
	CHECK(rig.SetUp("addfail"));
	std::vector<CalImportItem> items;
	CHECK_STATUS(parse(three_events(), &items), B_OK);

	CalSource gone = ed_source(rig.local, kOpnLocalName);
	gone.path = BString(rig.root.c_str()) << "/Work/Gone";
	CalWriteResult result;
	CHECK(CalImport::Add(items[0], gone, kOpnNow, &result) != B_OK);
	CalSource none;
	CHECK_STATUS(CalImport::Add(items[0], none, kOpnNow, &result),
		B_BAD_VALUE);
	CHECK_STATUS(CalImport::Add(items[0], gone, kOpnNow, NULL), B_BAD_VALUE);
	CHECK_EQ(opn_ics_files(rig.local).size(), 0u);
}


// A subscription's mirror (a calendar directory with CAL:readonly,
// standalone-calendar.md 5.5) is never written: refused, nothing written.
TEST(ImportAddRefusesAReadOnlyCalendar)
{
	OpnRig rig;
	CHECK(rig.SetUp("addreadonly"));
	std::string mirror = rig.root + "/Subscriptions/Holidays";
	CHECK(ed_make_dir(rig.root + "/Subscriptions"));
	CHECK(ed_make_dir(mirror));
	BNode node(mirror.c_str());
	int32 marker = 1;
	CHECK_EQ(node.WriteAttr(CAL_ATTR_READONLY, B_INT32_TYPE, 0, &marker,
		sizeof(marker)), (ssize_t)sizeof(marker));
	std::vector<CalImportItem> items;
	CHECK_STATUS(parse(three_events(), &items), B_OK);
	CalWriteResult result;
	CHECK_STATUS(CalImport::Add(items[0], ed_source(mirror, "Holidays"),
		kOpnNow, &result), B_NOT_ALLOWED);
	CHECK_EQ(ed_entries(mirror).size(), 0u);
}


TEST(ImportReadFileLimits)
{
	OpnRig rig;
	CHECK(rig.SetUp("read"));
	std::string text = three_events();
	std::string path = rig.downloads + "/invite.ics";
	CHECK(write_file(path, text));
	BString read;
	CHECK_STATUS(CalImport::ReadFile(ed_ref(path), &read), B_OK);
	CHECK(read == text.c_str());

	// A link is followed.
	std::string link = rig.downloads + "/link.ics";
	CHECK_EQ(symlink(path.c_str(), link.c_str()), 0);
	CHECK_STATUS(CalImport::ReadFile(ed_ref(link), &read), B_OK);
	CHECK(read == text.c_str());

	CHECK_STATUS(CalImport::ReadFile(ed_ref(rig.downloads), &read),
		B_BAD_VALUE);
	entry_ref missing;
	CHECK_STATUS(get_ref_for_path((rig.downloads + "/missing.ics").c_str(),
		&missing), B_OK);
	CHECK_STATUS(CalImport::ReadFile(missing, &read), B_ENTRY_NOT_FOUND);

	std::string large = rig.downloads + "/large.ics";
	CHECK(write_file(large, std::string(CalImport::kMaxFileBytes + 1, 'x')));
	read = "unchanged";
	CHECK_STATUS(CalImport::ReadFile(ed_ref(large), &read),
		B_BUFFER_OVERFLOW);
	CHECK(read == "unchanged");

	std::string empty = rig.downloads + "/empty.ics";
	CHECK(write_file(empty, std::string()));
	CHECK_STATUS(CalImport::ReadFile(ed_ref(empty), &read), B_OK);
	CHECK(read.IsEmpty());
}


TEST(ImportIsBelowTheRoot)
{
	CHECK(CalImport::IsBelow("/x/calendar", "/x/calendar/Work/Team/a.ics"));
	CHECK(CalImport::IsBelow("/x/calendar/", "/x/calendar/a.ics"));
	CHECK(!CalImport::IsBelow("/x/calendar", "/x/calendar"));
	CHECK(!CalImport::IsBelow("/x/calendar", "/x/calendar-dev/a.ics"));
	CHECK(!CalImport::IsBelow("/x/calendar", "/x/a.ics"));
	CHECK(!CalImport::IsBelow("", "/x/a.ics"));
	CHECK(!CalImport::IsBelow("/x/calendar", ""));
	CHECK(!CalImport::IsBelow(NULL, "/x/a.ics"));

	// Real directories are normalised: ".." leaves the root.
	OpnRig rig;
	CHECK(rig.SetUp("below"));
	std::string inside = rig.local + "/a.ics";
	CHECK(write_file(inside, "x"));
	CHECK(CalImport::IsBelow(rig.root.c_str(), inside.c_str()));
	std::string outside = rig.root + "/../downloads";
	CHECK(!CalImport::IsBelow(rig.root.c_str(), outside.c_str()));
}
