/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalEventAttributes::Read, the reader of the CAL:* attributes (package
// CA-0, section 9 G1 of docs/design/calendar-app.md). Files are written in
// a scratch directory of the build tree, never under ~/calendar.


#include <HaikuCalendar/EventAttributes.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <string>

#include <Directory.h>
#include <File.h>
#include <Node.h>
#include <TypeConstants.h>

#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimFiles.h>

#include "UnitTest.h"


static const std::string kScratch = std::string(EM_TEST_FIXTURE_DIR)
	+ "/scratch/event-attributes-read";


// An empty regular file at kScratch/name, replacing an old one.
static std::string
fresh_file(const char* name)
{
	create_directory(kScratch.c_str(), 0755);
	std::string path = kScratch + "/" + name;
	if (unlink(path.c_str()) != 0 && errno != ENOENT)
		printf("    cannot remove %s\n", path.c_str());
	BFile file(path.c_str(), B_READ_WRITE | B_CREATE_FILE | B_ERASE_FILE);
	if (file.InitCheck() != B_OK)
		printf("    cannot create %s\n", path.c_str());
	return path;
}


static void
remove_file(const std::string& path)
{
	unlink(path.c_str());
}


static status_t
write_string(BNode& node, const char* name, const char* value,
	bool withNul = true)
{
	size_t length = strlen(value) + (withNul ? 1 : 0);
	ssize_t bytes = node.WriteAttr(name, B_STRING_TYPE, 0, value, length);
	return bytes < 0 ? (status_t)bytes : B_OK;
}


static status_t
write_int64(BNode& node, const char* name, int64 value)
{
	ssize_t bytes = node.WriteAttr(name, B_INT64_TYPE, 0, &value,
		sizeof(value));
	return bytes < 0 ? (status_t)bytes : B_OK;
}


static status_t
write_bool(BNode& node, const char* name, bool value)
{
	char byte = value ? 1 : 0;
	ssize_t bytes = node.WriteAttr(name, B_BOOL_TYPE, 0, &byte, 1);
	return bytes < 0 ? (status_t)bytes : B_OK;
}


static status_t
parse(const std::string& text, CalICalComponent* calendar)
{
	BString error;
	status_t status = CalICalendar::Parse(text.data(), text.size(), calendar,
		&error);
	if (status != B_OK)
		printf("    parse failed: %s\n", error.String());
	return status;
}


static std::string
calendar_text(const std::string& events)
{
	return "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Druware//Test//EN\r\n"
		+ events + "END:VCALENDAR\r\n";
}


// Every field of read equals the one of expected.
static void
check_equal(const CalEventAttributes& read, const CalEventAttributes& expected)
{
	CHECK_STR_EQ(read.uid.String(), expected.uid.String());
	CHECK_STR_EQ(read.summary.String(), expected.summary.String());
	CHECK_STR_EQ(read.location.String(), expected.location.String());
	CHECK_STR_EQ(read.description.String(), expected.description.String());
	CHECK_EQ(read.hasStart, expected.hasStart);
	CHECK_EQ(read.start, expected.start);
	CHECK_EQ(read.end, expected.end);
	CHECK_EQ(read.allDay, expected.allDay);
	CHECK_STR_EQ(read.tz.String(), expected.tz.String());
	CHECK_STR_EQ(read.rrule.String(), expected.rrule.String());
	CHECK_EQ(read.hasRecurrenceId, expected.hasRecurrenceId);
	CHECK_EQ(read.recurrenceId, expected.recurrenceId);
	CHECK_STR_EQ(read.status.String(), expected.status.String());
	CHECK_STR_EQ(read.organizer.String(), expected.organizer.String());
	CHECK_STR_EQ(read.attendees.String(), expected.attendees.String());
	CHECK_STR_EQ(read.categories.String(), expected.categories.String());
	CHECK_STR_EQ(read.calendar.String(), expected.calendar.String());
	CHECK_STR_EQ(read.type.String(), expected.type.String());
	CHECK_EQ(read.hasLastModified, expected.hasLastModified);
	CHECK_EQ(read.lastModified, expected.lastModified);
}


// Writes text with CalPimStore::WriteEvent (the daemon's writer) and reads
// the node back; the result must equal what Derive gives.
static void
check_round_trip(const char* name, const std::string& text)
{
	CalICalComponent calendar;
	CHECK_STATUS(parse(text, &calendar), B_OK);
	CalEventAttributes derived;
	BString error;
	CHECK_STATUS(CalEventAttributes::Derive(calendar, "Work", &derived,
		&error), B_OK);

	std::string path = kScratch + "/" + name;
	create_directory(kScratch.c_str(), 0755);
	remove_file(path);
	// WriteFile names its temporary after the account id, so it needs one.
	CalPimSyncAttributes sync;
	sync.account = "7";
	CalPimWritten written;
	CHECK_STATUS(CalPimStore::WriteEvent(kScratch.c_str(), name, false,
		calendar, "Work", sync, &written, &error), B_OK);

	BNode node(&written.ref);
	CHECK_STATUS(node.InitCheck(), B_OK);
	CalEventAttributes read;
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	check_equal(read, derived);
	remove_file(path);
}


TEST(EventAttributesReadTimedRoundTrip)
{
	check_round_trip("timed.ics", calendar_text(
		"BEGIN:VEVENT\r\n"
		"UID:read-timed-1\r\n"
		"DTSTAMP:20261110T080000Z\r\n"
		"DTSTART:20261112T090000Z\r\n"
		"DTEND:20261112T103000Z\r\n"
		"SUMMARY:Planning\\, round two\r\n"
		"LOCATION:Room 4\r\n"
		"DESCRIPTION:First line\\nsecond line\r\n"
		"X-EM-TZID:Pacific Standard Time\r\n"
		"RRULE:FREQ=WEEKLY;BYDAY=TH\r\n"
		"STATUS:confirmed\r\n"
		"ORGANIZER:mailto:boss@example.com\r\n"
		"ATTENDEE;CN=A:mailto:a@example.com\r\n"
		"ATTENDEE;CN=B:MAILTO:b@example.com\r\n"
		"CATEGORIES:Blue,Green\r\n"
		"LAST-MODIFIED:20261109T120000Z\r\n"
		"END:VEVENT\r\n"));
}


TEST(EventAttributesReadAllDayRoundTrip)
{
	check_round_trip("allday.ics", calendar_text(
		"BEGIN:VEVENT\r\n"
		"UID:read-allday-1\r\n"
		"DTSTAMP:20261110T080000Z\r\n"
		"DTSTART;VALUE=DATE:20261124\r\n"
		"DTEND;VALUE=DATE:20261126\r\n"
		"SUMMARY:Holiday\r\n"
		"END:VEVENT\r\n"));

	// The values themselves: UTC midnights, end exclusive, CAL:allday true.
	std::string path = fresh_file("allday-values");
	BNode node(path.c_str());
	CHECK_STATUS(write_int64(node, "CAL:start", 1795478400), B_OK);
	CHECK_STATUS(write_int64(node, "CAL:end", 1795651200), B_OK);
	CHECK_STATUS(write_bool(node, "CAL:allday", true), B_OK);
	CalEventAttributes read;
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	CHECK(read.hasStart);
	CHECK_EQ(read.start, (int64)1795478400);
	CHECK_EQ(read.end, (int64)1795651200);
	CHECK(read.allDay);
	remove_file(path);
}


TEST(EventAttributesReadOccurrenceRoundTrip)
{
	// An occurrence file as the Graph mapper writes it: RECURRENCE-ID, no
	// RRULE.
	check_round_trip("occurrence.ics", calendar_text(
		"BEGIN:VEVENT\r\n"
		"UID:read-series-1\r\n"
		"DTSTAMP:20261110T080000Z\r\n"
		"RECURRENCE-ID:20261119T090000Z\r\n"
		"DTSTART:20261119T100000Z\r\n"
		"DTEND:20261119T110000Z\r\n"
		"SUMMARY:Moved occurrence\r\n"
		"STATUS:CANCELLED\r\n"
		"END:VEVENT\r\n"));
}


TEST(EventAttributesReadAbsent)
{
	std::string path = fresh_file("absent");
	BNode node(path.c_str());
	CHECK_STATUS(node.InitCheck(), B_OK);

	// Every field is reset, not left from before.
	CalEventAttributes read;
	read.uid = "stale";
	read.hasStart = true;
	read.start = 5;
	read.end = 6;
	read.allDay = true;
	read.hasRecurrenceId = true;
	read.hasLastModified = true;
	read.type = "stale";
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	check_equal(read, CalEventAttributes());

	// An unrelated attribute does not matter.
	CHECK_STATUS(write_string(node, "META:x", "y"), B_OK);
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	check_equal(read, CalEventAttributes());
	remove_file(path);
}


// The test's own table of every CAL:* name and its stored type; it must
// cover Names() exactly, so that a name added there without a reader fails
// here.
struct NameType {
	const char*	name;
	type_code	type;
};

static const NameType kNameTypes[] = {
	{ "CAL:uid", B_STRING_TYPE },
	{ "CAL:summary", B_STRING_TYPE },
	{ "CAL:location", B_STRING_TYPE },
	{ "CAL:description", B_STRING_TYPE },
	{ "CAL:start", B_INT64_TYPE },
	{ "CAL:end", B_INT64_TYPE },
	{ "CAL:allday", B_BOOL_TYPE },
	{ "CAL:tz", B_STRING_TYPE },
	{ "CAL:rrule", B_STRING_TYPE },
	{ "CAL:recurrence_id", B_INT64_TYPE },
	{ "CAL:status", B_STRING_TYPE },
	{ "CAL:organizer", B_STRING_TYPE },
	{ "CAL:attendees", B_STRING_TYPE },
	{ "CAL:categories", B_STRING_TYPE },
	{ "CAL:calendar", B_STRING_TYPE },
	{ "CAL:type", B_STRING_TYPE },
	{ "CAL:last_modified", B_INT64_TYPE },
};
static const size_t kNameTypeCount = sizeof(kNameTypes) / sizeof(kNameTypes[0]);


static const NameType*
find_name_type(const char* name)
{
	for (size_t i = 0; i < kNameTypeCount; i++) {
		if (strcmp(kNameTypes[i].name, name) == 0)
			return &kNameTypes[i];
	}
	return NULL;
}


TEST(EventAttributesReadEveryName)
{
	const char* const* names = CalEventAttributes::Names();
	size_t count = 0;
	for (; names[count] != NULL; count++)
		CHECK(find_name_type(names[count]) != NULL);
	CHECK_EQ(count, kNameTypeCount);

	// Each name alone, written with a distinct value, is read into its
	// field (start and end only together).
	std::string path = fresh_file("every-name");
	BNode node(path.c_str());
	for (size_t i = 0; i < kNameTypeCount; i++) {
		const NameType& entry = kNameTypes[i];
		if (entry.type == B_STRING_TYPE)
			CHECK_STATUS(write_string(node, entry.name, entry.name), B_OK);
		else if (entry.type == B_INT64_TYPE)
			CHECK_STATUS(write_int64(node, entry.name, 1000 + (int64)i), B_OK);
		else
			CHECK_STATUS(write_bool(node, entry.name, true), B_OK);
	}
	CalEventAttributes read;
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	CHECK_STR_EQ(read.uid.String(), "CAL:uid");
	CHECK_STR_EQ(read.summary.String(), "CAL:summary");
	CHECK_STR_EQ(read.location.String(), "CAL:location");
	CHECK_STR_EQ(read.description.String(), "CAL:description");
	CHECK(read.hasStart);
	CHECK_EQ(read.start, (int64)1004);
	CHECK_EQ(read.end, (int64)1005);
	CHECK(read.allDay);
	CHECK_STR_EQ(read.tz.String(), "CAL:tz");
	CHECK_STR_EQ(read.rrule.String(), "CAL:rrule");
	CHECK(read.hasRecurrenceId);
	CHECK_EQ(read.recurrenceId, (int64)1009);
	CHECK_STR_EQ(read.status.String(), "CAL:status");
	CHECK_STR_EQ(read.organizer.String(), "CAL:organizer");
	CHECK_STR_EQ(read.attendees.String(), "CAL:attendees");
	CHECK_STR_EQ(read.categories.String(), "CAL:categories");
	CHECK_STR_EQ(read.calendar.String(), "CAL:calendar");
	CHECK_STR_EQ(read.type.String(), "CAL:type");
	CHECK(read.hasLastModified);
	CHECK_EQ(read.lastModified, (int64)1016);
	remove_file(path);
}


TEST(EventAttributesReadStartNeedsEnd)
{
	std::string path = fresh_file("start-only");
	BNode node(path.c_str());
	CHECK_STATUS(write_int64(node, "CAL:start", 1795478400), B_OK);
	CHECK_STATUS(write_bool(node, "CAL:allday", true), B_OK);
	CalEventAttributes read;
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	CHECK(!read.hasStart);
	CHECK_EQ(read.start, (int64)0);
	CHECK_EQ(read.end, (int64)0);
	CHECK(read.allDay);
	remove_file(path);

	path = fresh_file("end-only");
	BNode endOnly(path.c_str());
	CHECK_STATUS(write_int64(endOnly, "CAL:end", 1795478400), B_OK);
	CHECK_STATUS(CalEventAttributes::Read(endOnly, &read), B_OK);
	CHECK(!read.hasStart);
	CHECK_EQ(read.end, (int64)0);
	CHECK(!read.allDay);
	remove_file(path);
}


TEST(EventAttributesReadWrongType)
{
	struct Case {
		const char*	name;
		type_code	type;
		size_t		size;
	} cases[] = {
		// No indexed attribute (CAL:start, CAL:end, CAL:summary, CAL:uid,
		// CAL:calendar): BFS indexes a wrong-sized value without checking
		// and corrupts the index tree of the whole volume (RenkuOS
		// bug-bfs-vnode-already-exists). The reader's checks are the same
		// for every attribute, so the unindexed ones cover them.
		{ "CAL:allday", B_INT32_TYPE, 4 },
		{ "CAL:allday", B_BOOL_TYPE, 2 },		// wrong size
		{ "CAL:recurrence_id", B_INT32_TYPE, 4 },
		{ "CAL:last_modified", B_STRING_TYPE, 6 },
		{ "CAL:description", B_RAW_TYPE, 6 },
	};
	const char data[8] = { '1', '2', '3', '4', '5', 0, 0, 0 };
	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		std::string path = fresh_file("wrong-type");
		BNode node(path.c_str());
		CHECK_STATUS(write_string(node, "CAL:uid", "kept"), B_OK);
		ssize_t bytes = node.WriteAttr(cases[i].name, cases[i].type, 0, data,
			cases[i].size);
		CHECK(bytes == (ssize_t)cases[i].size);

		// *out is left alone on an error.
		CalEventAttributes read;
		read.uid = "untouched";
		status_t status = CalEventAttributes::Read(node, &read);
		if (status != B_BAD_TYPE)
			printf("    case %zu (%s)\n", i, cases[i].name);
		CHECK_STATUS(status, B_BAD_TYPE);
		CHECK_STR_EQ(read.uid.String(), "untouched");
		remove_file(path);
	}
}


TEST(EventAttributesReadStrings)
{
	std::string path = fresh_file("strings");
	BNode node(path.c_str());

	// Without the trailing NUL, empty, and UTF-8.
	CHECK_STATUS(write_string(node, "CAL:summary", "No NUL", false), B_OK);
	CHECK_STATUS(write_string(node, "CAL:location", ""), B_OK);
	CHECK_STATUS(write_string(node, "CAL:tz", "", false), B_OK);
	CHECK_STATUS(write_string(node, "CAL:categories",
		"Gr\xc3\xbcn, \xe6\x97\xa5\xe6\x9c\xac"), B_OK);
	CalEventAttributes read;
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	CHECK_STR_EQ(read.summary.String(), "No NUL");
	CHECK_STR_EQ(read.location.String(), "");
	CHECK_STR_EQ(read.tz.String(), "");
	CHECK_STR_EQ(read.categories.String(),
		"Gr\xc3\xbcn, \xe6\x97\xa5\xe6\x9c\xac");

	// Exactly at the limit is read; one byte over is B_BAD_DATA.
	std::string text(CalEventAttributes::kReadStringLimit, 'x');
	CHECK_STATUS(write_string(node, "CAL:attendees", text.c_str()), B_OK);
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_OK);
	CHECK_EQ((size_t)read.attendees.Length(),
		CalEventAttributes::kReadStringLimit);
	text += 'x';
	CHECK_STATUS(write_string(node, "CAL:attendees", text.c_str()), B_OK);
	read.uid = "untouched";
	CHECK_STATUS(CalEventAttributes::Read(node, &read), B_BAD_DATA);
	CHECK_STR_EQ(read.uid.String(), "untouched");
	remove_file(path);
}


TEST(EventAttributesReadBadArguments)
{
	std::string path = fresh_file("arguments");
	BNode node(path.c_str());
	CHECK_STATUS(CalEventAttributes::Read(node, NULL), B_BAD_VALUE);

	BNode unset;
	CalEventAttributes read;
	CHECK_STATUS(CalEventAttributes::Read(unset, &read), B_BAD_VALUE);

	BNode missing((kScratch + "/no-such-file").c_str());
	CHECK_STATUS(CalEventAttributes::Read(missing, &read), B_BAD_VALUE);
	remove_file(path);
}
