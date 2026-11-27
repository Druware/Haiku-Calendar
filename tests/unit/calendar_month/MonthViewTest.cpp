/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The month view (sections 2.3, 4.6 and 6.3 of docs/design/calendar-app.md,
// area calendar_month): what DescribeForTest reports matches CalLayoutMonth
// for a canned set (a bar over a week boundary, a cancelled, a dirty and a
// view-only event, a series master that is never drawn, a long timed
// event); the "N more" row and its click; click, double click and the
// cursor; drag by whole days (across a daylight change, and an all-day bar
// across a week boundary); view-only events refusing to lift; Escape
// cancelling a drag; the keyboard; the visible range and the all-day rule
// west of UTC; today following the clock; a live update keeping the
// selection; font sizes 9 and 20.


#include <stdio.h>
#include <stdlib.h>

#include <set>
#include <string>
#include <vector>

#include <Entry.h>
#include <InterfaceDefs.h>
#include <Node.h>

#include "UnitTest.h"

#include "MonthTestSupport.h"
#include "../../support/ScratchUtil.h"
#include "../../../src/calendar/layout/HitTest.h"
#include "../../../src/calendar/ui/MonthView.h"


namespace {


const int64 kNow = 1794312000;		// 2026-11-10T12:00:00Z


template<typename Condition>
bool
wait_until(Condition condition, bigtime_t timeout = 5000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


bool
contains(const BString& text, const char* part)
{
	return text.FindFirst(part) >= 0;
}


// The first nine words of an event row as the view writes them for item
// of layout: "event <uid> <start> <end> x y w h <bar|timed>".
std::string
expected_row(const CalZone& zone, const CalMonthItem& item,
	const CalEvent& event)
{
	BString row;
	row << "event " << event.uid << " "
		<< mo_time(zone, event.start, event.allDay) << " "
		<< mo_time(zone, event.end, event.allDay) << " ";
	BString frame;
	frame.SetToFormat("%d %d %d %d", (int)item.frame.left,
		(int)item.frame.top, (int)(item.frame.Width() + 1),
		(int)(item.frame.Height() + 1));
	row << frame << (item.kind == CAL_MONTH_BAR ? " bar" : " timed");
	return row.String();
}


std::string
first_words(const std::string& row, size_t count)
{
	std::vector<std::string> words = mo_words(row);
	std::string text;
	for (size_t i = 0; i < words.size() && i < count; i++) {
		if (i > 0)
			text += " ";
		text += words[i];
	}
	return text;
}


// The row of uid (the index-th), "" when there is none.
std::string
event_row(const BString& description, const char* uid, int32 index = 0)
{
	std::vector<std::string> rows = mo_rows(description, "event ");
	for (size_t i = 0; i < rows.size(); i++) {
		std::vector<std::string> words = mo_words(rows[i]);
		if (words.size() > 1 && words[1] == uid && index-- == 0)
			return rows[i];
	}
	return "";
}


bool
has_flag(const std::string& row, const char* flag)
{
	std::vector<std::string> words = mo_words(row);
	for (size_t i = 8; i < words.size(); i++) {
		if (words[i] == flag)
			return true;
	}
	return false;
}


int32
count_rows(const BString& description, const char* uid)
{
	int32 count = 0;
	std::vector<std::string> rows = mo_rows(description, "event ");
	for (size_t i = 0; i < rows.size(); i++) {
		std::vector<std::string> words = mo_words(rows[i]);
		if (words.size() > 1 && words[1] == uid)
			count++;
	}
	return count;
}


// The canned set of November 2026 (UTC; the grid of a Sunday-first locale
// is 25 October to 5 December, six weeks).
void
put_canned(ViewRig& rig)
{
	rig.source->Put(rig.Event("alpha", mo_utc(2026, 11, 10, 9),
		mo_utc(2026, 11, 10, 10)));
	// All-day 13 to 17 November: Friday and Saturday in one week row,
	// Sunday to Tuesday in the next.
	rig.source->Put(rig.Event("beta", mo_utc(2026, 11, 13),
		mo_utc(2026, 11, 18), true));
	CalEvent gamma = rig.Event("gamma", mo_utc(2026, 11, 11, 14),
		mo_utc(2026, 11, 11, 15));
	gamma.status = "CANCELLED";
	rig.source->Put(gamma);
	CalEvent delta = rig.Event("delta", mo_utc(2026, 11, 11, 16),
		mo_utc(2026, 11, 11, 17));
	delta.dirty = true;
	delta.error = "push failed";
	rig.source->Put(delta);
	// A series master (never drawn) and one of its occurrences
	// (view-only).
	CalEvent master = rig.Event("series", mo_utc(2026, 11, 12, 10),
		mo_utc(2026, 11, 12, 11));
	master.readonly = true;
	master.hasRrule = true;
	rig.source->Put(master);
	CalEvent occurrence = rig.Event("series", mo_utc(2026, 11, 12, 10),
		mo_utc(2026, 11, 12, 11));
	occurrence.ref = rig.Event("series-1", 0, 0).ref;
	occurrence.readonly = true;
	occurrence.hasRecurrenceId = true;
	occurrence.recurrenceId = mo_utc(2026, 11, 12, 10);
	rig.source->Put(occurrence);
	// In the grid but in October.
	rig.source->Put(rig.Event("eta", mo_utc(2026, 10, 30, 8),
		mo_utc(2026, 10, 30, 9)));
	// Timed, 26 hours: a bar.
	rig.source->Put(rig.Event("theta", mo_utc(2026, 11, 19, 20),
		mo_utc(2026, 11, 20, 22)));
	// Outside the grid.
	rig.source->Put(rig.Event("iota", mo_utc(2026, 12, 20, 9),
		mo_utc(2026, 12, 20, 10)));
}


BPoint
event_point(ViewRig& rig, const char* uid, int32 index = 0)
{
	BRect frame;
	if (!mo_event_frame(rig.Describe(), uid, &frame, index))
		return BPoint(-100, -100);
	return mo_centre(frame);
}


}	// namespace


TEST(MonthDescribeMatchesLayout)
{
	CalFixedZone utc(0);
	ViewRig rig("describe", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	put_canned(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	BString description = rig.Describe();
	CHECK(contains(description, "month 2026-11 weeks 6 first 2026-10-25 "
		"cursor 2026-11-10 today 2026-11-10\n"));

	CalMonthLayout layout;
	std::vector<CalEvent> events;
	CHECK(mo_reference_layout(rig, &layout, &events));
	std::vector<std::string> rows = mo_rows(description, "event ");
	CHECK_EQ(rows.size(), layout.items.size());
	CHECK_EQ(rows.size(), (size_t)8);
	for (size_t i = 0; i < rows.size(); i++) {
		const CalMonthItem& item = layout.items[i];
		CHECK_STR_EQ(first_words(rows[i], 9).c_str(),
			expected_row(utc, item, events[item.event]).c_str());
	}

	// The bar over the week boundary: two parts, flat at the cut.
	CHECK_EQ(count_rows(description, "beta"), (int32)2);
	std::string first = event_row(description, "beta", 0);
	std::string second = event_row(description, "beta", 1);
	CHECK(has_flag(first, "bar") && has_flag(first, "after")
		&& !has_flag(first, "before"));
	CHECK(has_flag(second, "bar") && has_flag(second, "before")
		&& !has_flag(second, "after"));
	CHECK(first.find("2026-11-13 2026-11-18") != std::string::npos);

	std::string gamma = event_row(description, "gamma");
	CHECK(has_flag(gamma, "timed") && has_flag(gamma, "cancelled"));
	std::string delta = event_row(description, "delta");
	CHECK(has_flag(delta, "dirty") && has_flag(delta, "error"));
	CHECK(!has_flag(delta, "viewonly"));

	// The master is never drawn; the occurrence is, view-only.
	CHECK_EQ(count_rows(description, "series"), (int32)1);
	std::string occurrence = event_row(description, "series");
	CHECK(has_flag(occurrence, "viewonly") && has_flag(occurrence, "repeat"));
	BString rid;
	rid << "rid=" << mo_utc(2026, 11, 12, 10);
	CHECK(has_flag(occurrence, rid.String()));

	CHECK(has_flag(event_row(description, "eta"), "timed"));
	CHECK(has_flag(event_row(description, "theta"), "bar"));
	CHECK_EQ(count_rows(description, "iota"), (int32)0);
	CHECK(mo_rows(description, "more ").empty());
	CHECK(mo_rows(description, "selected ").empty());
}


TEST(MonthOverflowMoreRow)
{
	CalFixedZone utc(0);
	ViewRig rig("more", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	for (int32 hour = 8; hour < 16; hour++) {
		BString uid;
		uid << "busy" << hour;
		rig.source->Put(rig.Event(uid.String(), mo_utc(2026, 11, 18, hour),
			mo_utc(2026, 11, 18, hour) + 1800));
	}
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	CalMonthLayout layout;
	std::vector<CalEvent> events;
	CHECK(mo_reference_layout(rig, &layout, &events));
	const CalMonthCell& cell
		= layout.cells[layout.CellIndex(CalDate(2026, 11, 18))];
	CHECK(cell.capacity >= 2 && cell.capacity < 8);
	CHECK(cell.hasMore);
	CHECK_EQ(cell.hidden, 8 - (cell.capacity - 1));

	BString description = rig.Describe();
	std::vector<std::string> more = mo_rows(description, "more ");
	CHECK_EQ(more.size(), (size_t)1);
	std::vector<std::string> words = mo_words(more[0]);
	CHECK_STR_EQ(words[1].c_str(), "2026-11-18");
	CHECK_EQ(atoi(words[2].c_str()), cell.hidden);
	CHECK_EQ(mo_rows(description, "event ").size(),
		(size_t)(cell.capacity - 1));

	// A click on it shows that day in the day view.
	BRect frame(atof(words[3].c_str()), atof(words[4].c_str()), 0, 0);
	frame.right = frame.left + atof(words[5].c_str()) - 1;
	frame.bottom = frame.top + atof(words[6].c_str()) - 1;
	rig.Click(mo_centre(frame));
	std::vector<BMessage> shows = rig.window->Requests(kCalMsgShowDate);
	CHECK_EQ(shows.size(), (size_t)1);
	CHECK(mo_message_date(shows[0]) == CalDate(2026, 11, 18));
	CHECK_EQ(shows[0].GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_DAY);
	CHECK(contains(rig.Describe(), "cursor 2026-11-18"));
	CHECK(rig.window->Requests(kCalMsgSelection).empty());
}


TEST(MonthClickSelectsAndMovesCursor)
{
	CalFixedZone utc(0);
	ViewRig rig("click", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	put_canned(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	rig.Click(event_point(rig, "alpha"));
	std::vector<BMessage> selections = rig.window->Requests(kCalMsgSelection);
	CHECK_EQ(selections.size(), (size_t)1);
	CHECK_STR_EQ(mo_uid(selections[0]).String(), "alpha");
	CHECK(!selections[0].HasInt64(kCalFieldRecurrenceId));
	BString description = rig.Describe();
	CHECK(contains(description, "selected alpha\n"));
	CHECK(has_flag(event_row(description, "alpha"), "selected"));
	CHECK(rig.window->Requests(kCalMsgMoveEvent).empty());

	// The occurrence's key carries its recurrence id.
	rig.window->ClearRequests();
	rig.Click(event_point(rig, "series"));
	selections = rig.window->Requests(kCalMsgSelection);
	CHECK_EQ(selections.size(), (size_t)1);
	CHECK_EQ(selections[0].GetInt64(kCalFieldRecurrenceId, 0),
		mo_utc(2026, 11, 12, 10));

	// Empty space clears the selection and moves the cursor.
	rig.window->ClearRequests();
	BPoint empty;
	CHECK(mo_cell_point(rig, CalDate(2026, 11, 20), &empty));
	rig.Click(empty);
	selections = rig.window->Requests(kCalMsgSelection);
	CHECK_EQ(selections.size(), (size_t)1);
	CHECK(!selections[0].HasString(kCalFieldUid));
	std::vector<BMessage> shows = rig.window->Requests(kCalMsgShowDate);
	CHECK_EQ(shows.size(), (size_t)1);
	CHECK(mo_message_date(shows[0]) == CalDate(2026, 11, 20));
	CHECK_EQ(shows[0].GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_MONTH);
	description = rig.Describe();
	CHECK(contains(description, "cursor 2026-11-20"));
	CHECK(mo_rows(description, "selected ").empty());

	// A dimmed day of the next month moves the cursor, and the grid, there.
	rig.window->ClearRequests();
	CHECK(mo_cell_point(rig, CalDate(2026, 12, 2), &empty));
	rig.Click(empty);
	CHECK(contains(rig.Describe(), "month 2026-12 "));
	CHECK(rig.window->Requests(kCalMsgSelection).empty());
}


TEST(MonthDoubleClicks)
{
	CalFixedZone utc(0);
	ViewRig rig("double", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	put_canned(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	rig.DoubleClick(event_point(rig, "alpha"));
	std::vector<BMessage> opens = rig.window->Requests(kCalMsgOpenEvent);
	CHECK_EQ(opens.size(), (size_t)1);
	CHECK_STR_EQ(mo_uid(opens[0]).String(), "alpha");
	CHECK(rig.window->Requests(kCalMsgNewEvent).empty());

	// On empty space: a new all-day event on that day (UTC midnights).
	BPoint empty;
	CHECK(mo_cell_point(rig, CalDate(2026, 11, 20), &empty));
	rig.DoubleClick(empty);
	std::vector<BMessage> news = rig.window->Requests(kCalMsgNewEvent);
	CHECK_EQ(news.size(), (size_t)1);
	CHECK_EQ(news[0].GetInt64(kCalFieldStart, 0), mo_utc(2026, 11, 20));
	CHECK_EQ(news[0].GetInt64(kCalFieldEnd, 0), mo_utc(2026, 11, 21));
	CHECK(news[0].GetBool(kCalFieldAllDay, false));

	// On a day of the next month: the first click moved the grid to
	// December, the second still names the day clicked.
	rig.window->ClearRequests();
	CHECK(mo_cell_point(rig, CalDate(2026, 12, 3), &empty));
	rig.DoubleClick(empty);
	news = rig.window->Requests(kCalMsgNewEvent);
	CHECK_EQ(news.size(), (size_t)1);
	CHECK_EQ(news[0].GetInt64(kCalFieldStart, 0), mo_utc(2026, 12, 3));
	CHECK(contains(rig.Describe(), "month 2026-12 "));
}


TEST(MonthDragKeepsLocalTimeAcrossDaylightChange)
{
	// Europe/Berlin leaves daylight time on 25 October 2026: 09:00 is
	// 07:00 UTC before and 08:00 UTC after.
	CalKitZone berlin("Europe/Berlin");
	CHECK_STATUS(berlin.InitCheck(), B_OK);
	ViewRig rig("drag_dst", new MonthView("month"), &berlin,
		FakeCalLocale::GbLike(), kNow);
	rig.source->Put(rig.Event("move", mo_utc(2026, 10, 23, 7),
		mo_utc(2026, 10, 23, 8)));
	rig.SetCursor(CalDate(2026, 10, 15));
	CHECK(rig.Load());
	CHECK(contains(rig.Describe(), "month 2026-10 weeks 5 first 2026-09-28 "));
	std::string row = event_row(rig.Describe(), "move");
	CHECK(row.find("2026-10-23T09:00 2026-10-23T10:00") != std::string::npos);

	BPoint press = event_point(rig, "move");
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 10, 27), &target));
	rig.MouseDown(press);
	CHECK_EQ(rig.window->Requests(kCalMsgSelection).size(), (size_t)1);

	// Within the threshold: nothing yet.
	rig.MouseMoved(BPoint(press.x + 3, press.y));
	CHECK(rig.window->Requests(kCalMsgMoveEvent).empty());
	// Over the threshold, same day: the ghost at the original times.
	rig.MouseMoved(BPoint(press.x + 10, press.y));
	std::vector<BMessage> moves = rig.window->Requests(kCalMsgMoveEvent);
	CHECK_EQ(moves.size(), (size_t)1);
	CHECK(!moves[0].GetBool(kCalFieldCommit, true));
	CHECK_EQ(moves[0].GetInt64(kCalFieldStart, 0), mo_utc(2026, 10, 23, 7));

	rig.MouseMoved(target);
	moves = rig.window->Requests(kCalMsgMoveEvent);
	CHECK_EQ(moves.size(), (size_t)2);
	CHECK(!moves[1].GetBool(kCalFieldCommit, true));
	CHECK_STR_EQ(mo_uid(moves[1]).String(), "move");
	CHECK_EQ(moves[1].GetInt64(kCalFieldStart, 0), mo_utc(2026, 10, 27, 8));
	CHECK_EQ(moves[1].GetInt64(kCalFieldEnd, 0), mo_utc(2026, 10, 27, 9));
	CHECK(!moves[1].GetBool(kCalFieldAllDay, true));
	CHECK(contains(rig.Describe(), "ghost move 2026-10-27T09:00 "
		"2026-10-27T10:00 2026-10-27 2026-10-27\n"));

	rig.MouseUp(target);
	moves = rig.window->Requests(kCalMsgMoveEvent);
	CHECK_EQ(moves.size(), (size_t)3);
	CHECK(moves[2].GetBool(kCalFieldCommit, false));
	CHECK_EQ(moves[2].GetInt64(kCalFieldStart, 0), mo_utc(2026, 10, 27, 8));
	CHECK_EQ(moves[2].GetInt64(kCalFieldEnd, 0), mo_utc(2026, 10, 27, 9));
	CHECK(mo_rows(rig.Describe(), "ghost ").empty());
	// The view writes nothing: the event stays until the store says
	// otherwise.
	CHECK(event_row(rig.Describe(), "move").find("2026-10-23T09:00")
		!= std::string::npos);
}


TEST(MonthDragAllDayBarAcrossWeek)
{
	CalFixedZone utc(0);
	ViewRig rig("drag_allday", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	rig.source->Put(rig.Event("trip", mo_utc(2026, 11, 13),
		mo_utc(2026, 11, 15), true));
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	CalMonthLayout layout;
	std::vector<CalEvent> events;
	CHECK(mo_reference_layout(rig, &layout, &events));
	BPoint press = event_point(rig, "trip");
	CalMonthHit hit = CalHitTestMonth(layout, press);
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_ITEM);
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 17), &target));
	int64 days = CalDate::DaysBetween(hit.date, CalDate(2026, 11, 17));

	rig.MouseDown(press);
	rig.MouseMoved(target);
	rig.MouseUp(target);
	std::vector<BMessage> moves = rig.window->Requests(kCalMsgMoveEvent);
	CHECK(!moves.empty());
	const BMessage& commit = moves.back();
	CHECK(commit.GetBool(kCalFieldCommit, false));
	CHECK(commit.GetBool(kCalFieldAllDay, false));
	CHECK_EQ(commit.GetInt64(kCalFieldStart, 0),
		mo_utc(2026, 11, 13) + days * kMoDay);
	CHECK_EQ(commit.GetInt64(kCalFieldEnd, 0),
		mo_utc(2026, 11, 15) + days * kMoDay);
	int32 commits = 0;
	for (size_t i = 0; i < moves.size(); i++) {
		if (moves[i].GetBool(kCalFieldCommit, false))
			commits++;
	}
	CHECK_EQ(commits, (int32)1);
}


TEST(MonthViewOnlyEventRefusesToLift)
{
	CalFixedZone utc(0);
	ViewRig rig("viewonly", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	put_canned(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	BPoint press = event_point(rig, "series");
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 26), &target));
	rig.MouseDown(press);
	rig.MouseMoved(BPoint(press.x + 40, press.y));
	rig.MouseMoved(target);
	rig.MouseUp(target);
	CHECK(rig.window->Requests(kCalMsgMoveEvent).empty());
	std::vector<BMessage> notes
		= rig.window->Requests(kCalMsgStatusNote);
	CHECK_EQ(notes.size(), (size_t)1);
	CHECK_STR_EQ(notes[0].GetString(kCalFieldNote, ""),
		"Repeating events cannot be changed yet");
	CHECK(mo_rows(rig.Describe(), "ghost ").empty());
}


// A single event of a subscription's mirror (CalEvent::sourceReadOnly,
// standalone-calendar.md 5.5) is drawn, not hidden as a series master, and
// is view-only: no drag, no delete.
TEST(MonthMirroredEventIsDrawnButNotChanged)
{
	CalFixedZone utc(0);
	ViewRig rig("mirror", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	CalEvent mirrored = rig.Event("holiday", mo_utc(2026, 11, 10, 9),
		mo_utc(2026, 11, 10, 10));
	mirrored.sourceReadOnly = true;
	rig.source->Put(mirrored);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());
	BString description = rig.Describe();
	std::vector<std::string> rows = mo_rows(description, "event holiday ");
	CHECK_EQ(rows.size(), (size_t)1);
	CHECK(!rows.empty() && rows[0].find(" viewonly") != std::string::npos);

	BPoint press = event_point(rig, "holiday");
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 26), &target));
	rig.MouseDown(press);
	rig.MouseMoved(BPoint(press.x + 40, press.y));
	rig.MouseMoved(target);
	rig.MouseUp(target);
	CHECK(rig.window->Requests(kCalMsgMoveEvent).empty());
	std::vector<BMessage> notes = rig.window->Requests(kCalMsgStatusNote);
	CHECK_EQ(notes.size(), (size_t)1);
	CHECK(!notes.empty() && BString(notes[0].GetString(kCalFieldNote, ""))
		== "This event is part of a read-only subscription");
	CHECK(mo_rows(rig.Describe(), "ghost ").empty());
	CHECK(contains(rig.Describe(), "selected holiday\n"));

	rig.window->ClearRequests();
	rig.Key(B_DELETE);
	CHECK(rig.window->Requests(kCalMsgDeleteEvent).empty());
	notes = rig.window->Requests(kCalMsgStatusNote);
	CHECK_EQ(notes.size(), (size_t)1);
	CHECK(!notes.empty() && BString(notes[0].GetString(kCalFieldNote, ""))
		== "This event is part of a read-only subscription");
}


// A subscription's series as the mirror writes it (phase 10, 5.6; the
// fixture tests/support/series), read from its files: the three
// occurrences are drawn, the master is not, and every one is view-only.
TEST(MonthMirroredSeriesDrawsOccurrencesOnly)
{
	CalFixedZone utc(0);
	ViewRig rig("series", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	std::string dir = copy_series(rig.root);
	CHECK(!dir.empty());
	std::vector<std::string> names(kSeriesOccurrences,
		kSeriesOccurrences + 3);
	names.push_back(kSeriesMaster);
	for (size_t i = 0; i < names.size(); i++) {
		std::string path = dir + "/" + names[i];
		entry_ref ref;
		node_ref node;
		CHECK_STATUS(get_ref_for_path(path.c_str(), &ref), B_OK);
		CHECK_STATUS(BNode(path.c_str()).GetNodeRef(&node), B_OK);
		int64 start = kSeriesStarts[i < 3 ? i : 0];
		rig.source->PutFile(ref, node, start, start + kMoHour);
	}
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());
	std::vector<std::string> rows = mo_rows(rig.Describe(),
		(std::string("event ") + kSeriesUid + " ").c_str());
	CHECK_EQ(rows.size(), (size_t)3);
	for (size_t i = 0; i < rows.size(); i++) {
		CHECK(rows[i].find(" viewonly") != std::string::npos);
		CHECK(rows[i].find(" rid=" + std::to_string(kSeriesStarts[i]))
			!= std::string::npos);
	}

	BPoint press = event_point(rig, kSeriesUid, 1);
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 26), &target));
	rig.MouseDown(press);
	rig.MouseMoved(BPoint(press.x + 40, press.y));
	rig.MouseMoved(target);
	rig.MouseUp(target);
	CHECK(rig.window->Requests(kCalMsgMoveEvent).empty());
	CHECK_EQ(rig.window->Requests(kCalMsgStatusNote).size(), (size_t)1);
	CHECK(mo_rows(rig.Describe(), "ghost ").empty());
	rig.window->ClearRequests();
	rig.Key(B_DELETE);
	CHECK(rig.window->Requests(kCalMsgDeleteEvent).empty());
}


TEST(MonthEscapeCancelsDrag)
{
	CalFixedZone utc(0);
	ViewRig rig("escape", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	put_canned(rig);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	BPoint press = event_point(rig, "alpha");
	BPoint target;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 26), &target));
	rig.MouseDown(press);
	rig.MouseMoved(target);
	CHECK(!mo_rows(rig.Describe(), "ghost ").empty());
	rig.Key(B_ESCAPE);
	std::vector<BMessage> moves = rig.window->Requests(kCalMsgMoveEvent);
	CHECK_EQ(moves.size(), (size_t)2);
	CHECK(!moves[1].GetBool(kCalFieldCommit, true));
	CHECK_EQ(moves[1].GetInt64(kCalFieldStart, 0), mo_utc(2026, 11, 10, 9));
	CHECK(mo_rows(rig.Describe(), "ghost ").empty());

	BPoint later;
	CHECK(mo_cell_centre(rig, CalDate(2026, 11, 27), &later));
	rig.MouseMoved(later);
	rig.MouseUp(later);
	CHECK_EQ(rig.window->Requests(kCalMsgMoveEvent).size(), (size_t)2);
	// The selection made by the press is kept.
	CHECK(contains(rig.Describe(), "selected alpha\n"));
}


TEST(MonthKeyboard)
{
	CalFixedZone utc(0);
	ViewRig rig("keyboard", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	rig.source->Put(rig.Event("alpha", mo_utc(2026, 11, 10, 9),
		mo_utc(2026, 11, 10, 10)));
	rig.source->Put(rig.Event("gamma", mo_utc(2026, 11, 11, 14),
		mo_utc(2026, 11, 11, 15)));
	CalEvent occurrence = rig.Event("zeta", mo_utc(2026, 11, 12, 10),
		mo_utc(2026, 11, 12, 11));
	occurrence.readonly = true;
	occurrence.hasRecurrenceId = true;
	occurrence.recurrenceId = mo_utc(2026, 11, 12, 10);
	rig.source->Put(occurrence);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	struct {
		char	key;
		int32	year, month, day;
	} steps[] = {
		{ B_RIGHT_ARROW, 2026, 11, 11 },
		{ B_DOWN_ARROW, 2026, 11, 18 },
		{ B_UP_ARROW, 2026, 11, 11 },
		{ B_LEFT_ARROW, 2026, 11, 10 }
	};
	for (size_t i = 0; i < sizeof(steps) / sizeof(steps[0]); i++) {
		rig.window->ClearRequests();
		rig.Key(steps[i].key);
		std::vector<BMessage> shows = rig.window->Requests(kCalMsgShowDate);
		CHECK_EQ(shows.size(), (size_t)1);
		CalDate expected(steps[i].year, steps[i].month, steps[i].day);
		CHECK(mo_message_date(shows[0]) == expected);
		CHECK_EQ(shows[0].GetInt32(kCalFieldView, -1),
			(int32)CAL_VIEW_MONTH);
		BString cursor("cursor ");
		cursor << mo_date(expected);
		CHECK(contains(rig.Describe(), cursor.String()));
	}

	// Tab and Shift+Tab walk the events in time order.
	const char* order[] = { "alpha", "gamma", "alpha" };
	int32 modifiers[] = { 0, 0, B_SHIFT_KEY };
	for (int32 i = 0; i < 3; i++) {
		rig.window->ClearRequests();
		rig.Key(B_TAB, modifiers[i]);
		std::vector<BMessage> selections
			= rig.window->Requests(kCalMsgSelection);
		CHECK_EQ(selections.size(), (size_t)1);
		CHECK_STR_EQ(mo_uid(selections[0]).String(), order[i]);
	}

	rig.window->ClearRequests();
	rig.Key(B_ENTER);
	std::vector<BMessage> opens = rig.window->Requests(kCalMsgOpenEvent);
	CHECK_EQ(opens.size(), (size_t)1);
	CHECK_STR_EQ(mo_uid(opens[0]).String(), "alpha");

	rig.Key(B_DELETE);
	std::vector<BMessage> deletes
		= rig.window->Requests(kCalMsgDeleteEvent);
	CHECK_EQ(deletes.size(), (size_t)1);
	CHECK_STR_EQ(mo_uid(deletes[0]).String(), "alpha");

	// The view-only occurrence is not deleted.
	rig.Key(B_TAB);
	rig.Key(B_TAB);
	CHECK(contains(rig.Describe(), "selected zeta\n"));
	rig.window->ClearRequests();
	rig.Key(B_DELETE);
	CHECK(rig.window->Requests(kCalMsgDeleteEvent).empty());
	CHECK_EQ(rig.window->Requests(kCalMsgStatusNote).size(),
		(size_t)1);

	// Tab wraps to the first event; Escape clears the selection.
	rig.window->ClearRequests();
	rig.Key(B_TAB);
	std::vector<BMessage> selections = rig.window->Requests(kCalMsgSelection);
	CHECK_EQ(selections.size(), (size_t)1);
	CHECK_STR_EQ(mo_uid(selections[0]).String(), "alpha");
	rig.window->ClearRequests();
	rig.Key(B_ESCAPE);
	selections = rig.window->Requests(kCalMsgSelection);
	CHECK_EQ(selections.size(), (size_t)1);
	CHECK(!selections[0].HasString(kCalFieldUid));
	CHECK(mo_rows(rig.Describe(), "selected ").empty());

	// Down from the last week reaches the next month.
	rig.SetCursor(CalDate(2026, 11, 30));
	rig.Key(B_DOWN_ARROW);
	CHECK(contains(rig.Describe(), "month 2026-12 "));
	CHECK(contains(rig.Describe(), "cursor 2026-12-07"));
}


TEST(MonthVisibleRangeAndAllDayWestOfUtc)
{
	CalFixedZone west(-8 * 3600);
	MonthView* view = new MonthView("month");
	ViewRig rig("range", view, &west, FakeCalLocale::UsLike(), kNow);
	// All-day 12 November: drawn on the 12th, never shifted by the zone.
	rig.source->Put(rig.Event("holiday", mo_utc(2026, 11, 12),
		mo_utc(2026, 11, 13), true));
	rig.SetCursor(CalDate(2026, 11, 15));
	CHECK(rig.Load());

	int64 from = 0;
	int64 to = 0;
	CHECK(rig.window->Lock());
	view->GetVisibleRange(&from, &to);
	rig.window->Unlock();
	CHECK_EQ(from, mo_utc(2026, 10, 25, 8));
	CHECK_EQ(to, mo_utc(2026, 12, 6, 8));

	CalMonthLayout layout;
	std::vector<CalEvent> events;
	CHECK(mo_reference_layout(rig, &layout, &events));
	BRect frame;
	CHECK(mo_event_frame(rig.Describe(), "holiday", &frame));
	const CalMonthCell& cell
		= layout.cells[layout.CellIndex(CalDate(2026, 11, 12))];
	CHECK_EQ(frame.left, cell.frame.left + 1);
	CHECK_EQ(frame.right, cell.frame.right - 1);
	CHECK(event_row(rig.Describe(), "holiday").find("2026-11-12 2026-11-13")
		!= std::string::npos);

	// February 2026 starts on a Sunday: a row of January first, five
	// weeks.
	rig.SetCursor(CalDate(2026, 2, 10));
	CHECK(contains(rig.Describe(), "month 2026-02 weeks 5 first 2026-01-25 "));
	CHECK(rig.window->Lock());
	view->GetVisibleRange(&from, &to);
	rig.window->Unlock();
	CHECK_EQ(from, mo_utc(2026, 1, 25, 8));
	CHECK_EQ(to, mo_utc(2026, 3, 1, 8));
}


TEST(MonthVisibleRangeMondayFirst)
{
	CalFixedZone utc(0);
	MonthView* view = new MonthView("month");
	ViewRig rig("monday", view, &utc, FakeCalLocale::GbLike(), kNow);
	rig.SetCursor(CalDate(2026, 11, 15));
	int64 from = 0;
	int64 to = 0;
	CHECK(rig.window->Lock());
	view->GetVisibleRange(&from, &to);
	rig.window->Unlock();
	CHECK_EQ(from, mo_utc(2026, 10, 26));
	CHECK_EQ(to, mo_utc(2026, 12, 7));
	CHECK(contains(rig.Describe(), "month 2026-11 weeks 6 first 2026-10-26 "));
}


TEST(MonthTodayFollowsClock)
{
	CalFixedZone utc(0);
	ViewRig rig("today", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(contains(rig.Describe(), " today 2026-11-10\n"));
	rig.clock.Set(mo_utc(2026, 11, 11) + 30);
	CHECK(contains(rig.Describe(), " today 2026-11-11\n"));
	// The cursor does not follow the clock.
	CHECK(contains(rig.Describe(), "cursor 2026-11-10 "));
}


TEST(MonthLiveUpdateKeepsSelection)
{
	CalFixedZone utc(0);
	ViewRig rig("live", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	CalEvent alpha = rig.Event("alpha", mo_utc(2026, 11, 10, 9),
		mo_utc(2026, 11, 10, 10));
	rig.source->Put(alpha);
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());
	rig.Click(event_point(rig, "alpha"));
	CHECK(contains(rig.Describe(), "selected alpha\n"));

	// The daemon moved it to the 12th: the store's live batch reaches the
	// view, which keeps the selection by key.
	alpha.start = mo_utc(2026, 11, 12, 9);
	alpha.end = mo_utc(2026, 11, 12, 10);
	rig.source->Change(alpha);
	CHECK(rig.source->SendAttrChanged(alpha.node));
	CHECK(wait_until([&]() {
		return event_row(rig.Describe(), "alpha").find("2026-11-12T09:00")
			!= std::string::npos;
	}));
	std::string row = event_row(rig.Describe(), "alpha");
	CHECK(has_flag(row, "selected"));
}


TEST(MonthLaysOutAtFontSizes)
{
	CalFixedZone utc(0);
	ViewRig rig("fonts", new MonthView("month"), &utc,
		FakeCalLocale::UsLike(), kNow);
	put_canned(rig);
	for (int32 hour = 8; hour < 14; hour++) {
		BString uid;
		uid << "busy" << hour;
		rig.source->Put(rig.Event(uid.String(), mo_utc(2026, 11, 24, hour),
			mo_utc(2026, 11, 24, hour) + 1800));
	}
	rig.SetCursor(CalDate(2026, 11, 10));
	CHECK(rig.Load());

	int32 capacities[2];
	float sizes[2] = { 9, 20 };
	for (int32 s = 0; s < 2; s++) {
		rig.SetFontSize(sizes[s]);
		BString description = rig.Describe();
		CalMonthLayout layout;
		std::vector<CalEvent> events;
		CHECK(mo_reference_layout(rig, &layout, &events));
		std::vector<std::string> rows = mo_rows(description, "event ");
		CHECK_EQ(rows.size(), layout.items.size());
		BRect grid = layout.cells.front().frame | layout.cells.back().frame;
		CHECK(grid.top > 0 && grid.bottom <= 599 && grid.right <= 699);
		for (size_t i = 0; i < rows.size(); i++) {
			const CalMonthItem& item = layout.items[i];
			CHECK_STR_EQ(first_words(rows[i], 9).c_str(),
				expected_row(utc, item, events[item.event]).c_str());
			const CalMonthCell& firstCell
				= layout.cells[item.week * 7 + item.firstColumn];
			const CalMonthCell& lastCell
				= layout.cells[item.week * 7 + item.lastColumn];
			CHECK(item.frame.Height() >= 0);
			CHECK(item.frame.left >= firstCell.frame.left
				&& item.frame.right <= lastCell.frame.right
				&& item.frame.top >= firstCell.frame.top
				&& item.frame.bottom <= firstCell.frame.bottom);
		}
		const CalMonthCell& busy
			= layout.cells[layout.CellIndex(CalDate(2026, 11, 24))];
		capacities[s] = busy.capacity;
		CHECK(busy.capacity >= 1);
	}
	CHECK(capacities[1] < capacities[0]);
}
