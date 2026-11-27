/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The import window (ImportWindow, package CA-12, section 5.5): the
// read-only preview of a file's events, "Add to calendar" through the
// cal:io handler (creates on the undo stack, the messages
// to the application), the refusals and a failed add.


#include <stdio.h>

#include <algorithm>

#include <Node.h>

#include <HaikuCalendar/PimFiles.h>

#include "UnitTest.h"

#include "OpenSupport.h"


namespace {


// Lunch (timed), Trip (two days, all-day) and a weekly series.
std::string
invitation()
{
	return opn_calendar(
		opn_event("lunch@example.org", "Lunch", ":20261112T120000Z",
			":20261112T130000Z", "LOCATION:Canteen\n")
		+ opn_event("trip@example.org", "Trip", ";VALUE=DATE:20261120",
			";VALUE=DATE:20261122")
		+ opn_event("weekly@example.org", "Weekly", ":20261110T090000Z",
			":20261110T100000Z", "RRULE:FREQ=WEEKLY\n"));
}


bool
has(const std::vector<std::string>& rows, size_t index, const char* part)
{
	if (index >= rows.size())
		return false;
	if (rows[index].find(part) != std::string::npos)
		return true;
	fprintf(stderr, "row %d '%s' lacks '%s'\n", (int)index,
		rows[index].c_str(), part);
	return false;
}


}	// namespace


TEST(ImportWindowPreviewsAndAdds)
{
	OpnRig rig;
	CHECK(rig.SetUp("window"));
	std::string path = rig.downloads + "/invite.ics";
	CHECK(write_file(path, invitation()));

	ImportWindow* window = rig.Open(path);
	CHECK(opn_wait_settled(window));
	CHECK_EQ(opn_state(window), kImportWindowReady);
	CHECK_STR_EQ(window->Name(), kUiWindowImport);

	// The preview: one line per event, in the display zone (UTC+1) and the
	// locale's formats; the series says why it is left out.
	std::vector<std::string> rows = opn_rows(window);
	CHECK_EQ(rows.size(), 3u);
	CHECK(has(rows, 0, "Lunch, 12/11/2026 13:00 to 14:00"));
	CHECK(has(rows, 1, "Trip, 20/11/2026 to 21/11/2026, all day"));
	CHECK(has(rows, 2, "Weekly"));
	CHECK(has(rows, 2, "repeating events cannot be added yet"));
	CHECK(rows.size() > 0 && rows[0].find("cannot") == std::string::npos);
	CHECK(opn_text(window, kUiImportNote).FindFirst("Add to calendar")
		>= 0);
	CHECK_STR_EQ(opn_marked(window, kUiImportCalendar).String(),
		kOpnLocalName);
	CHECK(opn_enabled(window, kUiImportAdd));
	CHECK(!opn_visible(window, kUiImportError));

	// Into the synced calendar.
	BString synced = BString(kOpnAccountDir) << "/" << kOpnSyncedName;
	CHECK(opn_choose_calendar(window, synced.String()));
	CHECK(opn_click(window, kUiImportAdd));
	CHECK(opn_wait_closed(window));

	std::vector<std::string> files = opn_ics_files(rig.synced);
	CHECK_EQ(files.size(), 2u);
	CHECK_EQ(opn_ics_files(rig.local).size(), 0u);
	std::vector<std::string> summaries;
	for (size_t i = 0; i < files.size(); i++)
		summaries.push_back(ed_attr_text(files[i], "CAL:summary"));
	CHECK(std::find(summaries.begin(), summaries.end(), "Lunch")
		!= summaries.end());
	CHECK(std::find(summaries.begin(), summaries.end(), "Trip")
		!= summaries.end());
	// The file in the downloads is left alone.
	CHECK(ed_content(path) == invitation());

	// Two creates on the undo stack, and the application told.
	CHECK_EQ(rig.CountUndo(), 2);
	CHECK(wait_until([&]() {
		return rig.app->Count(kImportWindowMsgImported) == 1
			&& rig.app->Count(kEventWindowMsgCalendarUsed) == 1;
	}));
	std::vector<BMessage> messages = rig.app->Messages();
	for (size_t i = 0; i < messages.size(); i++) {
		if (messages[i].what == kImportWindowMsgImported) {
			CHECK_EQ(messages[i].GetInt32("count", 0), 2);
			CHECK_EQ(messages[i].GetInt64(kCalFieldStart, 0), 1794484800);
			CHECK(!messages[i].GetBool(kCalFieldAllDay, true));
			CHECK_STR_EQ(messages[i].GetString("calendar", ""),
				kOpnSyncedName);
		} else if (messages[i].what == kEventWindowMsgCalendarUsed)
			CHECK_STR_EQ(messages[i].GetString("key", ""), synced.String());
	}
}


// "Add to calendar" offers writable calendars only: a subscription's
// mirror is not listed, not even as the default calendar.
TEST(ImportWindowSkipsReadOnlyCalendars)
{
	OpnRig rig;
	CHECK(rig.SetUp("windowreadonly"));
	std::string mirror = rig.root + "/Subscriptions/Holidays";
	CHECK(ed_make_dir(rig.root + "/Subscriptions"));
	CHECK(ed_make_dir(mirror));
	BNode node(mirror.c_str());
	int32 marker = 1;
	CHECK_EQ(node.WriteAttr(CAL_ATTR_READONLY, B_INT32_TYPE, 0, &marker,
		sizeof(marker)), (ssize_t)sizeof(marker));
	CHECK_STATUS(rig.sources->Rescan(), B_OK);
	CHECK(rig.sources->FindSource("Subscriptions/Holidays", NULL));
	rig.defaultCalendar = "Subscriptions/Holidays";
	std::string path = rig.downloads + "/invite.ics";
	CHECK(write_file(path, invitation()));

	ImportWindow* window = rig.Open(path);
	CHECK(opn_wait_settled(window));
	CHECK(!opn_choose_calendar(window, "Subscriptions/Holidays"));
	CHECK_STR_EQ(opn_marked(window, kUiImportCalendar).String(),
		kOpnSyncedName);
	opn_close(window);
	CHECK_EQ(ed_entries(mirror).size(), 0u);
}


TEST(ImportWindowRefusals)
{
	OpnRig rig;
	CHECK(rig.SetUp("refusals"));

	std::string note = rig.downloads + "/note.ics";
	CHECK(write_file(note, "Just a note\r\n"));
	ImportWindow* window = rig.Open(note);
	CHECK(opn_wait_settled(window));
	CHECK_EQ(opn_state(window), kImportWindowFailed);
	CHECK(opn_text(window, kUiImportNote).FindFirst("not a calendar file")
		>= 0);
	CHECK(!opn_enabled(window, kUiImportAdd));
	CHECK(opn_rows(window).empty());
	opn_close(window);

	std::string series = rig.downloads + "/series.ics";
	CHECK(write_file(series, opn_calendar(opn_event("weekly@example.org",
		"Weekly", ":20261110T090000Z", ":20261110T100000Z",
		"RRULE:FREQ=WEEKLY\n"))));
	window = rig.Open(series);
	CHECK(opn_wait_settled(window));
	CHECK_EQ(opn_state(window), kImportWindowReady);
	CHECK(opn_text(window, kUiImportNote).FindFirst("None of the events")
		>= 0);
	CHECK_EQ(opn_rows(window).size(), 1u);
	CHECK(!opn_enabled(window, kUiImportAdd));
	CHECK(!opn_enabled(window, kUiImportCalendar));
	opn_close(window);

	std::string folder = rig.downloads;
	window = rig.Open(folder);
	CHECK(opn_wait_settled(window));
	CHECK_EQ(opn_state(window), kImportWindowFailed);
	CHECK(opn_text(window, kUiImportNote).FindFirst("not a file") >= 0);
	opn_close(window);

	std::string empty = rig.downloads + "/todo.ics";
	CHECK(write_file(empty, opn_calendar("BEGIN:VTODO\nUID:t@example.org\n"
		"END:VTODO\n")));
	window = rig.Open(empty);
	CHECK(opn_wait_settled(window));
	CHECK(opn_text(window, kUiImportNote).FindFirst("no events") >= 0);
	CHECK(!opn_enabled(window, kUiImportAdd));
	opn_close(window);

	CHECK_EQ(opn_ics_files(rig.local).size(), 0u);
	CHECK_EQ(rig.CountUndo(), 0);
	CHECK_EQ(rig.app->Count(kImportWindowMsgImported), 0);
}


TEST(ImportWindowFailedAddKeepsTheRest)
{
	OpnRig rig;
	CHECK(rig.SetUp("failed"));
	std::string path = rig.downloads + "/invite.ics";
	CHECK(write_file(path, invitation()));
	ImportWindow* window = rig.Open(path);
	CHECK(opn_wait_settled(window));
	CHECK(opn_enabled(window, kUiImportAdd));

	// The calendar's directory went away after the menu was built.
	std::string moved = rig.local + ".away";
	CHECK_EQ(rename(rig.local.c_str(), moved.c_str()), 0);
	CHECK(opn_click(window, kUiImportAdd));
	CHECK(wait_until([&]() { return opn_visible(window, kUiImportError); }));
	CHECK_EQ(opn_state(window), kImportWindowReady);
	CHECK(opn_text(window, kUiImportError).FindFirst("Not every event")
		>= 0);
	CHECK(opn_enabled(window, kUiImportAdd));
	CHECK_EQ(rig.CountUndo(), 0);
	CHECK_EQ(rig.app->Count(kImportWindowMsgImported), 0);
	with_lock(window, [&]() { CHECK_EQ(window->CountAdded(), 0); });

	// Back again: Add now adds both.
	CHECK_EQ(rename(moved.c_str(), rig.local.c_str()), 0);
	CHECK(opn_click(window, kUiImportAdd));
	CHECK(opn_wait_closed(window));
	CHECK_EQ(opn_ics_files(rig.local).size(), 2u);
	CHECK_EQ(rig.CountUndo(), 2);
}


TEST(ImportWindowDescribesItems)
{
	CalFixedZone zone(3600);
	FakeCalLocale locale = FakeCalLocale::GbLike();
	CalImportItem item;
	item.summary = "";
	item.hasTimes = true;
	item.start = 1794484800;			// 2026-11-12T12:00:00Z
	item.end = 1794484800 + 86400;		// the next day
	BString text = ImportWindow::DescribeItem(item, zone, locale);
	CHECK_STR_EQ(text.String(), "Untitled, 12/11/2026 13:00 to 13/11/2026 "
		"13:00");

	item.summary = "Day";
	item.allDay = true;
	item.start = 1795132800;			// 2026-11-20
	item.end = 1795132800 + 86400;
	text = ImportWindow::DescribeItem(item, zone, locale);
	CHECK_STR_EQ(text.String(), "Day, 20/11/2026, all day");

	item.hasTimes = false;
	item.problem = CAL_IMPORT_UNUSABLE;
	item.error = "no DTSTART";
	text = ImportWindow::DescribeItem(item, zone, locale);
	CHECK_STR_EQ(text.String(), "Day (cannot be added: no DTSTART)");
}
