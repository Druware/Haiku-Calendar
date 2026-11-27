/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The day and week view (TimeGridView, package CA-7; sections 2.2, 4.6
// and 6 of docs/design/calendar-app.md), hosted alone in a window that is
// never shown, over a store with an in-memory query source: the chips and
// bars it describes are CA-3's layout of the events (a five-way overlap,
// an all-day span past the end of the week, a cancelled, a dirty, a
// tentative, an erroneous event, a repeat member and one crossing
// midnight; no series master); clicks, double clicks, a rubber band and
// drags post the right requests with the right times (move, both resizes,
// Shift, into and out of the all-day band, auto-scroll near the edge,
// Escape); a view-only event refuses to lift; the keyboard; the now line
// follows the injected clock; the band scrolls past four lanes and is
// hit-tested with its scroll offset; the colours of section 2.7.


#include <algorithm>

#include <Bitmap.h>
#include <InterfaceDefs.h>

#include "GridTestSupport.h"
#include "UnitTest.h"

#include "../../../src/calendar/layout/EventPacking.h"
#include "../../../src/calendar/model/CalSettings.h"
#include "../../support/ScratchUtil.h"


EM_TEST_APP("application/x-vnd.Druware-EmTest-calendar_grid");


namespace {


// Past the shown weeks: the grid opens at 07:00.
const int64 kLater = 1795176000;	// 2026-11-20T12:00:00Z
const CalDate kTuesday(2026, 11, 10);


float
plain_font_height()
{
	font_height height;
	be_plain_font->GetHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


bool
frame_matches(const std::vector<std::string>& row, const BRect& frame)
{
	if (row.size() < 8)
		return false;
	return atoi(row[4].c_str()) == (int32)frame.left
		&& atoi(row[5].c_str()) == (int32)frame.top
		&& atoi(row[6].c_str()) == (int32)(frame.Width() + 1)
		&& atoi(row[7].c_str()) == (int32)(frame.Height() + 1);
}


// The last kCalMsgMoveEvent and whether it is a commit.
bool
last_move(GridRig& rig, BMessage* message)
{
	return rig.recorder->Last(kCalMsgMoveEvent, message);
}


// Removes and deletes view and its children, the deepest first (the
// caller holds the window's or bitmap's lock).
void
remove_views_bottom_up(BView* view)
{
	while (BView* child = view->ChildAt(0))
		remove_views_bottom_up(child);
	view->RemoveSelf();
	delete view;
}


}	// namespace


TEST(GridColoursFollowTheFormula)
{
	// hsv(0, 0.55, 0.85) and hsv(0, 0.70, 0.60).
	rgb_color fill = CalCalendarFillColour(0);
	CHECK_EQ((int32)fill.red, (int32)217);
	CHECK_EQ((int32)fill.green, (int32)98);
	CHECK_EQ((int32)fill.blue, (int32)98);
	rgb_color stripe = CalCalendarStripeColour(0);
	CHECK_EQ((int32)stripe.red, (int32)153);
	CHECK_EQ((int32)stripe.green, (int32)46);
	CHECK_EQ((int32)stripe.blue, (int32)46);
	// A third of the way round: green.
	int32 third = CalSettings::kColourCount / 3;
	rgb_color green = CalCalendarFillColour(third);
	CHECK_EQ((int32)green.red, (int32)98);
	CHECK_EQ((int32)green.green, (int32)217);
	CHECK_EQ((int32)green.blue, (int32)98);
	// Indices wrap.
	rgb_color wrapped = CalCalendarFillColour(CalSettings::kColourCount);
	CHECK(wrapped == fill);
	rgb_color before = CalCalendarFillColour(-1);
	CHECK(before == CalCalendarFillColour(CalSettings::kColourCount - 1));

	// A light tint on a light panel, a darker one on a dark panel.
	rgb_color light = make_color(216, 216, 216);
	rgb_color dark = make_color(40, 40, 40);
	rgb_color onLight = CalChipFillColour(fill, light);
	rgb_color onDark = CalChipFillColour(fill, dark);
	CHECK(onLight.red >= fill.red && onLight.green > fill.green);
	CHECK(onDark.red < fill.red && onDark.green < fill.green);

	// The document text when it stands out, else the extreme tint.
	rgb_color black = make_color(0, 0, 0);
	rgb_color white = make_color(255, 255, 255);
	CHECK(CalChipTextColour(onLight, black) == black);
	rgb_color forced = CalChipTextColour(onLight, white);
	CHECK(forced.red < 40 && forced.green < 40 && forced.blue < 40);
	CHECK(CalChipTextColour(onDark, white) == white);
	rgb_color lifted = CalChipTextColour(onDark, black);
	CHECK(lifted.red > 215 && lifted.green > 215 && lifted.blue > 215);
}


TEST(GridDescribesTheLayoutOfCA3)
{
	GridRig rig("layout", CAL_VIEW_WEEK, kTuesday, kLater);
	CalDate monday = kGridSunday.AddDays(1);
	CalDate wednesday = kGridSunday.AddDays(3);
	CalDate thursday = kGridSunday.AddDays(4);
	CalDate friday = kGridSunday.AddDays(5);
	CalDate saturday = kGridSunday.AddDays(6);
	rig.AddTimed("o1", kTuesday, 9, 0, 10, 0);
	rig.AddTimed("o2", kTuesday, 9, 0, 11, 0);
	rig.AddTimed("o3", kTuesday, 9, 15, 10, 0);
	rig.AddTimed("o4", kTuesday, 9, 30, 10, 30);
	rig.AddTimed("o5", kTuesday, 9, 45, 12, 0);
	rig.AddAllDay("span", saturday, 3);
	rig.AddTimed("cancel", wednesday, 14, 0, 15, 0).status = "CANCELLED";
	rig.AddTimed("dirty", thursday, 8, 0, 8, 20).dirty = true;
	rig.AddTimed("night", friday, 23, 0, 1, 0, &saturday);
	CalEvent& series = rig.AddTimed("series1", monday, 12, 0, 13, 0);
	series.readonly = true;
	series.hasRecurrenceId = true;
	series.recurrenceId = grid_utc(monday, 12);
	rig.AddTimed("master", monday, 15, 0, 16, 0).readonly = true;
	rig.AddTimed("tent", thursday, 13, 0, 14, 0).status = "TENTATIVE";
	rig.AddTimed("err", wednesday, 10, 0, 11, 0).error = "boom";
	CHECK(rig.Start(13));

	BString text = rig.Describe();
	std::vector<std::vector<std::string> > view = grid_rows(text, "view");
	CHECK_EQ(view.size(), (size_t)1);
	CHECK_EQ(view[0][1], std::string("week"));
	CHECK_EQ(view[0][2], std::string("2026-11-08"));
	CHECK_EQ(view[0][3], std::string("7"));
	std::vector<std::vector<std::string> > columns = grid_rows(text,
		"column");
	CHECK_EQ(columns.size(), (size_t)7);
	CHECK_EQ(columns[0][1], std::string("2026-11-08"));
	CHECK(grid_has_flag(columns[2], "cursor"));
	CHECK(rig.EventRow("master").empty());

	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	float fontHeight = plain_font_height();
	CHECK_EQ(geometry.hourHeight, CalGridMetricsFor(fontHeight).hourHeight);
	// The grid opens at 07:00 (today is not shown).
	CHECK_EQ(geometry.scroll, floorf(7 * geometry.hourHeight));

	// CA-3's layout of the same events in the same space.
	const char* uids[] = { "o1", "o2", "o3", "o4", "o5", "span", "cancel",
		"dirty", "night", "series1", "tent", "err" };
	std::vector<CalLayoutEvent> events;
	std::vector<CalEvent> all;
	for (size_t i = 0; i < sizeof(uids) / sizeof(uids[0]); i++) {
		std::vector<std::string> row = rig.EventRow(uids[i]);
		CHECK(!row.empty());
	}
	CHECK(rig.Locked([&]() {
		int64 from;
		int64 to;
		rig.view->GetVisibleRange(&from, &to);
		rig.store->GetEvents(from, to, &all);
	}));
	for (size_t i = 0; i < all.size(); i++) {
		CalLayoutEvent event;
		event.start = all[i].start;
		event.end = all[i].end;
		event.allDay = all[i].allDay;
		event.key = all[i].Key();
		events.push_back(event);
	}
	CalGridInput input;
	input.firstDay = kGridSunday;
	input.days = 7;
	input.width = geometry.layoutWidth;
	input.gutterWidth = geometry.gutter;
	input.fontHeight = fontHeight;
	CalGridLayout layout;
	CalLayoutGrid(input, rig.zone, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)12);
	CHECK_EQ(layout.bars.size(), (size_t)1);

	std::vector<std::vector<std::string> > rows = grid_rows(text, "event");
	CHECK_EQ(rows.size(), (size_t)13);
	for (size_t i = 0; i < layout.chips.size(); i++) {
		const CalGridChip& chip = layout.chips[i];
		BRect frame = chip.frame.OffsetByCopy(0,
			geometry.gridTop - geometry.scroll);
		CHECK_EQ(rows[i][1], std::string(all[chip.event].uid.String()));
		CHECK_EQ(rows[i][8], std::string("grid"));
		if (!frame_matches(rows[i], frame)) {
			printf("    %s: expected %.0f %.0f %.0f %.0f\n", rows[i][1].c_str(),
				frame.left, frame.top, frame.Width() + 1, frame.Height() + 1);
			CHECK(false);
		}
	}
	const CalBandBar& bar = layout.bars[0];
	BRect barFrame = bar.frame.OffsetByCopy(0, geometry.bandTop);
	std::vector<std::string> span = rig.EventRow("span");
	CHECK(frame_matches(span, barFrame));
	CHECK_EQ(span[8], std::string("band"));
	CHECK(grid_has_flag(span, "after"));
	CHECK(!grid_has_flag(span, "before"));
	CHECK_EQ(span[2], std::string("2026-11-14"));
	CHECK_EQ(span[3], std::string("2026-11-17"));

	// The five-way overlap (all five at 09:45) uses five columns.
	for (int32 a = 1; a <= 5; a++) {
		for (int32 b = a + 1; b <= 5; b++) {
			BString first("o");
			first << a;
			BString second("o");
			second << b;
			std::vector<std::string> rowA = rig.EventRow(first.String());
			std::vector<std::string> rowB = rig.EventRow(second.String());
			CHECK(rowA[4] != rowB[4]);
		}
	}

	// The flags.
	CHECK(grid_has_flag(rig.EventRow("cancel"), "cancelled"));
	CHECK(grid_has_flag(rig.EventRow("dirty"), "dirty"));
	CHECK(grid_has_flag(rig.EventRow("tent"), "tentative"));
	CHECK(grid_has_flag(rig.EventRow("err"), "error"));
	std::vector<std::string> member = rig.EventRow("series1");
	CHECK(grid_has_flag(member, "viewonly"));
	CHECK(grid_has_flag(member, "repeat"));
	CHECK(!grid_has_flag(rig.EventRow("o1"), "viewonly"));
	// The midnight split: two pieces, continuing into and from each other.
	std::vector<std::string> late = rig.EventRow("night", 0);
	std::vector<std::string> early = rig.EventRow("night", 1);
	CHECK(grid_has_flag(late, "after"));
	CHECK(!grid_has_flag(late, "before"));
	CHECK(grid_has_flag(early, "before"));
	CHECK_EQ(late[2], std::string("2026-11-13T23:00"));
	CHECK_EQ(late[3], std::string("2026-11-14T01:00"));
	// The short event is drawn 30 minutes high.
	std::vector<std::string> dirty = rig.EventRow("dirty");
	CHECK_EQ(atoi(dirty[7].c_str()),
		(int32)(floorf(geometry.hourHeight * 8.5f)
			- floorf(geometry.hourHeight * 8)));
}


TEST(GridDayViewShowsOneDay)
{
	GridRig rig("day", CAL_VIEW_DAY, kTuesday, kLater, 3600);
	rig.locale = FakeCalLocale::GbLike();
	rig.AddTimed("tue", kTuesday, 9, 0, 10, 0);
	rig.AddTimed("wed", kTuesday.AddDays(1), 9, 0, 10, 0);
	CHECK(rig.Start(1));
	std::vector<std::vector<std::string> > view = rig.Rows("view");
	CHECK_EQ(view[0][1], std::string("day"));
	CHECK_EQ(view[0][2], std::string("2026-11-10"));
	CHECK_EQ(rig.Rows("column").size(), (size_t)1);
	std::vector<std::string> tue = rig.EventRow("tue");
	CHECK(!tue.empty());
	CHECK_EQ(tue[2], std::string("2026-11-10T09:00"));
	int64 from = 0;
	int64 to = 0;
	CHECK(rig.Locked([&]() { rig.view->GetVisibleRange(&from, &to); }));
	CHECK_EQ(from, grid_utc(kTuesday, 0) - 3600);
	CHECK_EQ(to, grid_utc(kTuesday.AddDays(1), 0) - 3600);

	// The week of a Monday-first locale.
	CHECK(rig.Locked([&]() {
		rig.view->SetKind(CAL_VIEW_WEEK);
		rig.view->GetVisibleRange(&from, &to);
		rig.store->SetVisibleRange(from, to);
	}));
	CHECK(grid_wait([&]() { return rig.Rows("event").size() == 2; }));
	view = rig.Rows("view");
	CHECK_EQ(view[0][1], std::string("week"));
	CHECK_EQ(view[0][2], std::string("2026-11-09"));
	CHECK_EQ(rig.Rows("column").size(), (size_t)7);
}


TEST(GridClickSelectsAndDoubleClickOpens)
{
	GridRig rig("click", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));
	BPoint chip = GridRig::Middle(rig.EventRow("a"));

	rig.Down(chip);
	rig.Up(chip);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("a"));
	CHECK(grid_has_flag(rig.EventRow("a"), "selected"));
	CHECK_EQ(rig.recorder->Count(kCalMsgMoveEvent), (int32)0);

	rig.Down(chip, 2);
	rig.Up(chip);
	CHECK(rig.recorder->WaitFor(kCalMsgOpenEvent, 1));
	CHECK(rig.recorder->Last(kCalMsgOpenEvent, &message));
	CHECK_EQ(grid_uid(message), BString("a"));
	// Selecting the selected event again sends nothing new.
	CHECK_EQ(rig.recorder->Count(kCalMsgSelection), (int32)1);

	// A click on empty space clears the selection and moves the cursor.
	BPoint empty = rig.GridPoint(3, 12 * 60);
	rig.Down(empty);
	rig.Up(empty);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 2));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK(!message.HasString(kCalFieldUid));
	CHECK(rig.recorder->WaitFor(kCalMsgShowDate, 1));
	CHECK(rig.recorder->Last(kCalMsgShowDate, &message));
	CHECK(grid_date(message) == CalDate(2026, 11, 11));
	CHECK_EQ(message.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_WEEK);
	CHECK(!grid_has_flag(rig.EventRow("a"), "selected"));
	CHECK_EQ(rig.recorder->Count(kCalMsgNewEvent), (int32)0);

	// A double click on a date in the header shows that day.
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	BPoint date(geometry.columnLeft[4] + 5, geometry.bandTop / 2);
	rig.Down(date, 2);
	rig.Up(date);
	CHECK(rig.recorder->WaitFor(kCalMsgShowDate, 2));
	CHECK(rig.recorder->Last(kCalMsgShowDate, &message));
	CHECK(grid_date(message) == CalDate(2026, 11, 12));
	CHECK_EQ(message.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_DAY);
}


TEST(GridDoubleClickOnEmptySpaceCreates)
{
	// One hour east of UTC.
	GridRig rig("create", CAL_VIEW_WEEK, kTuesday, kLater, 3600);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));

	BPoint slot = rig.GridPoint(4, 15 * 60 + 20);
	rig.Down(slot, 2);
	rig.Up(slot);
	CHECK(rig.recorder->WaitFor(kCalMsgNewEvent, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgNewEvent, &message));
	CHECK_EQ(grid_start(message), grid_utc(CalDate(2026, 11, 12), 14));
	CHECK_EQ(grid_end(message), grid_utc(CalDate(2026, 11, 12), 15));
	CHECK(!message.GetBool(kCalFieldAllDay, true));

	// In the all-day band: an all-day event of that date, never converted.
	BPoint band = rig.BandPoint(1, 0);
	rig.Down(band, 2);
	rig.Up(band);
	CHECK(rig.recorder->WaitFor(kCalMsgNewEvent, 2));
	CHECK(rig.recorder->Last(kCalMsgNewEvent, &message));
	CHECK_EQ(grid_start(message), grid_utc(CalDate(2026, 11, 9), 0));
	CHECK_EQ(grid_end(message), grid_utc(CalDate(2026, 11, 10), 0));
	CHECK(message.GetBool(kCalFieldAllDay, false));
}


TEST(GridRubberBandAsksForANewEvent)
{
	GridRig rig("range", CAL_VIEW_WEEK, kTuesday, kLater);
	CHECK(rig.Start(0));
	CalDate thursday(2026, 11, 12);

	// Under the threshold it is a click, not a range.
	BPoint press = rig.GridPoint(4, 10 * 60 + 5);
	rig.Down(press);
	rig.Move(BPoint(press.x + 2, press.y + 2));
	rig.Up(BPoint(press.x + 2, press.y + 2));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgNewEvent), (int32)0);

	rig.Down(press);
	BPoint to = rig.GridPoint(4, 11 * 60 + 20);
	rig.Move(to);
	std::vector<std::vector<std::string> > range = rig.Rows("range");
	CHECK_EQ(range.size(), (size_t)1);
	CHECK_EQ(range[0][1], std::string("2026-11-12T10:00"));
	CHECK_EQ(range[0][2], std::string("2026-11-12T11:30"));
	rig.Up(to);
	CHECK(rig.recorder->WaitFor(kCalMsgNewEvent, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgNewEvent, &message));
	CHECK_EQ(grid_start(message), grid_utc(thursday, 10));
	CHECK_EQ(grid_end(message), grid_utc(thursday, 11, 30));
	CHECK(!message.GetBool(kCalFieldAllDay, true));
	CHECK(rig.Rows("range").empty());

	// Upwards works the same way.
	rig.Down(rig.GridPoint(4, 14 * 60 + 50));
	rig.Move(rig.GridPoint(4, 13 * 60 + 40));
	rig.Up(rig.GridPoint(4, 13 * 60 + 40));
	CHECK(rig.recorder->WaitFor(kCalMsgNewEvent, 2));
	CHECK(rig.recorder->Last(kCalMsgNewEvent, &message));
	CHECK_EQ(grid_start(message), grid_utc(thursday, 13, 30));
	CHECK_EQ(grid_end(message), grid_utc(thursday, 15));
}


TEST(GridDragMovesAnEvent)
{
	GridRig rig("move", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));
	CalDate wednesday(2026, 11, 11);

	rig.Down(rig.GridPoint(2, 9 * 60 + 20));
	// 09:20 snaps to 09:15, 10:50 to 10:45: a day and 90 minutes later.
	BPoint to = rig.GridPoint(3, 10 * 60 + 50);
	rig.Move(to);
	CHECK(rig.recorder->WaitFor(kCalMsgMoveEvent, 1));
	BMessage message;
	CHECK(last_move(rig, &message));
	CHECK_EQ(grid_uid(message), BString("a"));
	CHECK(!message.GetBool(kCalFieldCommit, true));
	CHECK_EQ(grid_start(message), grid_utc(wednesday, 10, 30));
	CHECK_EQ(grid_end(message), grid_utc(wednesday, 11, 30));

	std::vector<std::vector<std::string> > ghost = rig.Rows("ghost");
	CHECK_EQ(ghost.size(), (size_t)1);
	CHECK_EQ(ghost[0][1], std::string("a"));
	CHECK_EQ(ghost[0][2], std::string("2026-11-11T10:30"));
	CHECK_EQ(ghost[0][3], std::string("2026-11-11T11:30"));
	CHECK_EQ(ghost[0][4], std::string("timed"));
	CHECK_EQ(ghost[0][9], std::string("grid"));
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(atof(ghost[0][5].c_str()), geometry.columnLeft[3]);

	int32 live = rig.recorder->Count(kCalMsgMoveEvent);
	rig.Up(to);
	CHECK(rig.recorder->WaitFor(kCalMsgMoveEvent, live + 1));
	CHECK(last_move(rig, &message));
	CHECK(message.GetBool(kCalFieldCommit, false));
	CHECK_EQ(grid_start(message), grid_utc(wednesday, 10, 30));
	CHECK_EQ(grid_end(message), grid_utc(wednesday, 11, 30));
	CHECK(!message.GetBool(kCalFieldAllDay, true));
	CHECK(!message.HasBool(kCalFieldCancelled));
	// The committed ghost stays until the store reports the write.
	CHECK_EQ(rig.Rows("ghost").size(), (size_t)1);

	// Back where it started: no commit.
	rig.Down(rig.GridPoint(2, 9 * 60 + 20));
	rig.Move(rig.GridPoint(3, 9 * 60 + 20));
	rig.Move(rig.GridPoint(2, 9 * 60 + 20));
	// The ghost went there and back: two live moves, the last one with the
	// original times.
	CHECK(rig.recorder->WaitFor(kCalMsgMoveEvent, live + 3));
	CHECK(last_move(rig, &message));
	CHECK(!message.GetBool(kCalFieldCommit, true));
	CHECK_EQ(grid_start(message), grid_utc(kTuesday, 9));
	rig.Up(rig.GridPoint(2, 9 * 60 + 20));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgMoveEvent), live + 3);
	CHECK_EQ(rig.recorder->CountCommits(), (int32)1);
	CHECK(rig.Rows("ghost").empty());
}


TEST(GridDragResizesEitherEnd)
{
	GridRig rig("resize", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 11, 0);
	CHECK(rig.Start(1));
	std::vector<std::string> row = rig.EventRow("a");
	float left = atof(row[4].c_str()) + 10;
	float top = atof(row[5].c_str());
	float bottom = top + atof(row[7].c_str()) - 1;

	// The bottom edge: the end follows the pointer, snapped.
	rig.Down(BPoint(left, bottom - 2));
	BPoint to = rig.GridPoint(2, 12 * 60 + 10);
	rig.Move(to);
	rig.Up(to);
	BMessage message;
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK_EQ(grid_start(message), grid_utc(kTuesday, 9));
	CHECK_EQ(grid_end(message), grid_utc(kTuesday, 12, 15));

	// The top edge.
	rig.recorder->Clear();
	rig.Down(BPoint(left, top + 2));
	to = rig.GridPoint(2, 8 * 60 + 50);
	rig.Move(to);
	rig.Up(to);
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK_EQ(grid_start(message), grid_utc(kTuesday, 8, 45));
	CHECK_EQ(grid_end(message), grid_utc(kTuesday, 11));

	// The end dragged above the start keeps 15 minutes.
	rig.recorder->Clear();
	rig.Down(BPoint(left, bottom - 2));
	to = rig.GridPoint(2, 8 * 60 + 40);
	rig.Move(to);
	rig.Up(to);
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK_EQ(grid_start(message), grid_utc(kTuesday, 9));
	CHECK_EQ(grid_end(message), grid_utc(kTuesday, 9, 15));
}


TEST(GridShiftTurnsSnappingOff)
{
	GridRig rig("shift", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));
	rig.Down(rig.GridPoint(2, 9 * 60 + 20), 1, B_SHIFT_KEY);
	BPoint to = rig.GridPoint(2, 10 * 60 + 47);
	rig.Move(to, B_SHIFT_KEY);
	rig.Up(to, B_SHIFT_KEY);
	BMessage message;
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK_EQ(grid_start(message), grid_utc(kTuesday, 10, 27));
	CHECK_EQ(grid_end(message), grid_utc(kTuesday, 11, 27));
}


TEST(GridDropInTheBandMakesAnAllDayEvent)
{
	GridRig rig("toband", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));
	rig.Down(rig.GridPoint(2, 9 * 60 + 20));
	BPoint to = rig.BandPoint(4, 0);
	rig.Move(to);
	std::vector<std::vector<std::string> > ghost = rig.Rows("ghost");
	CHECK_EQ(ghost.size(), (size_t)1);
	CHECK_EQ(ghost[0][2], std::string("2026-11-12"));
	CHECK_EQ(ghost[0][3], std::string("2026-11-13"));
	CHECK_EQ(ghost[0][4], std::string("allday"));
	CHECK_EQ(ghost[0][9], std::string("band"));
	rig.Up(to);
	BMessage message;
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK(message.GetBool(kCalFieldAllDay, false));
	CHECK_EQ(grid_start(message), grid_utc(CalDate(2026, 11, 12), 0));
	CHECK_EQ(grid_end(message), grid_utc(CalDate(2026, 11, 13), 0));
}


TEST(GridDropOfAnAllDayEventKeepsOneHour)
{
	GridRig rig("togrid", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddAllDay("d", CalDate(2026, 11, 11), 1);
	CHECK(rig.Start(1));
	std::vector<std::string> bar = rig.EventRow("d");
	CHECK_EQ(bar[8], std::string("band"));
	rig.Down(GridRig::Middle(bar));
	// 14:10 snaps to 14:15 on Friday.
	BPoint to = rig.GridPoint(5, 14 * 60 + 10);
	rig.Move(to);
	rig.Up(to);
	BMessage message;
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK(!message.GetBool(kCalFieldAllDay, true));
	CHECK_EQ(grid_start(message), grid_utc(CalDate(2026, 11, 13), 14, 15));
	CHECK_EQ(grid_end(message), grid_utc(CalDate(2026, 11, 13), 15, 15));

	// Moved along the band it stays all-day.
	rig.recorder->Clear();
	rig.Down(GridRig::Middle(rig.EventRow("d")));
	to = rig.BandPoint(1, 0);
	rig.Move(to);
	rig.Up(to);
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK(message.GetBool(kCalFieldAllDay, false));
	CHECK_EQ(grid_start(message), grid_utc(CalDate(2026, 11, 9), 0));
	CHECK_EQ(grid_end(message), grid_utc(CalDate(2026, 11, 10), 0));
}


TEST(GridViewOnlyEventsRefuseToLift)
{
	GridRig rig("viewonly", CAL_VIEW_WEEK, kTuesday, kLater);
	CalEvent& event = rig.AddTimed("s", kTuesday, 9, 0, 10, 0);
	event.readonly = true;
	event.hasRecurrenceId = true;
	event.recurrenceId = grid_utc(kTuesday, 9);
	CHECK(rig.Start(1));

	BPoint chip = GridRig::Middle(rig.EventRow("s"));
	rig.Down(chip);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("s"));
	CHECK_EQ(message.GetInt64(kCalFieldRecurrenceId, 0),
		grid_utc(kTuesday, 9));
	BPoint to = rig.GridPoint(3, 12 * 60);
	rig.Move(to);
	rig.Move(rig.GridPoint(4, 13 * 60));
	rig.Up(to);
	CHECK(rig.recorder->WaitFor(kCalMsgStatusNote, 1));
	CHECK(rig.recorder->Last(kCalMsgStatusNote, &message));
	CHECK_EQ(BString(message.GetString(kCalFieldNote, "")),
		BString("Repeating events cannot be changed yet"));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgStatusNote), (int32)1);
	CHECK_EQ(rig.recorder->Count(kCalMsgMoveEvent), (int32)0);
	CHECK(rig.Rows("ghost").empty());

	// Delete is refused the same way; it is still selected.
	rig.Key(B_DELETE);
	CHECK(rig.recorder->WaitFor(kCalMsgStatusNote, 2));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgDeleteEvent), (int32)0);
	// It still opens (view-only in the event window).
	rig.Key(B_RETURN);
	CHECK(rig.recorder->WaitFor(kCalMsgOpenEvent, 1));
}


// A single event of a subscription's mirror (CalEvent::sourceReadOnly,
// standalone-calendar.md 5.5) is drawn, not hidden as a series master, and
// is view-only: no drag, no delete, still opens.
TEST(GridMirroredEventIsDrawnButNotChanged)
{
	GridRig rig("mirror", CAL_VIEW_WEEK, kTuesday, kLater);
	CalEvent& event = rig.AddTimed("m", kTuesday, 9, 0, 10, 0);
	event.sourceReadOnly = true;
	CHECK(rig.Start(1));
	std::vector<std::string> row = rig.EventRow("m");
	CHECK(!row.empty());
	CHECK(std::find(row.begin(), row.end(), "viewonly") != row.end());

	BPoint chip = GridRig::Middle(row);
	rig.Down(chip);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 1));
	BPoint to = rig.GridPoint(3, 12 * 60);
	rig.Move(to);
	rig.Move(rig.GridPoint(4, 13 * 60));
	rig.Up(to);
	CHECK(rig.recorder->WaitFor(kCalMsgStatusNote, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgStatusNote, &message));
	CHECK_EQ(BString(message.GetString(kCalFieldNote, "")),
		BString("This event is part of a read-only subscription"));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgMoveEvent), (int32)0);
	CHECK(rig.Rows("ghost").empty());

	rig.Key(B_DELETE);
	CHECK(rig.recorder->WaitFor(kCalMsgStatusNote, 2));
	CHECK(rig.recorder->Last(kCalMsgStatusNote, &message));
	CHECK_EQ(BString(message.GetString(kCalFieldNote, "")),
		BString("This event is part of a read-only subscription"));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgDeleteEvent), (int32)0);
	rig.Key(B_RETURN);
	CHECK(rig.recorder->WaitFor(kCalMsgOpenEvent, 1));
}


// A subscription's series as the mirror writes it (phase 10, 5.6; the
// fixture tests/support/series): the three occurrences are drawn, the
// master is not, and every one is view-only.
TEST(GridMirroredSeriesDrawsOccurrencesOnly)
{
	GridRig rig("series", CAL_VIEW_WEEK, kTuesday, kLater);
	std::string dir = copy_series(rig.root);
	CHECK(!dir.empty());
	CHECK(rig.AddFile(dir + "/" + kSeriesMaster));
	for (size_t i = 0; i < 3; i++)
		CHECK(rig.AddFile(dir + "/" + kSeriesOccurrences[i]));
	CHECK(rig.Start(3));
	rig.Settle();
	std::vector<std::vector<std::string> > rows = rig.Rows("event");
	CHECK_EQ(rows.size(), (size_t)3);
	for (int32 i = 0; i < 3; i++) {
		std::vector<std::string> row = rig.EventRow(kSeriesUid, i);
		CHECK(!row.empty());
		CHECK(std::find(row.begin(), row.end(), "viewonly") != row.end());
	}

	// No drag, no delete; it still opens.
	rig.Down(GridRig::Middle(rig.EventRow(kSeriesUid, 1)));
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(message.GetInt64(kCalFieldRecurrenceId, 0), kSeriesStarts[1]);
	BPoint to = rig.GridPoint(5, 12 * 60);
	rig.Move(to);
	rig.Move(rig.GridPoint(6, 13 * 60));
	rig.Up(to);
	CHECK(rig.recorder->WaitFor(kCalMsgStatusNote, 1));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgMoveEvent), (int32)0);
	CHECK(rig.Rows("ghost").empty());
	rig.Key(B_DELETE);
	CHECK(rig.recorder->WaitFor(kCalMsgStatusNote, 2));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgDeleteEvent), (int32)0);
	rig.Key(B_RETURN);
	CHECK(rig.recorder->WaitFor(kCalMsgOpenEvent, 1));
}


TEST(GridEscapeCancelsADrag)
{
	GridRig rig("escape", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));
	rig.Down(rig.GridPoint(2, 9 * 60 + 20));
	BPoint to = rig.GridPoint(3, 10 * 60 + 50);
	rig.Move(to);
	CHECK(rig.recorder->WaitFor(kCalMsgMoveEvent, 1));
	CHECK_EQ(rig.Rows("ghost").size(), (size_t)1);
	rig.Key(B_ESCAPE);
	CHECK(rig.recorder->WaitFor(kCalMsgMoveEvent, 2));
	BMessage message;
	CHECK(last_move(rig, &message));
	CHECK(message.GetBool(kCalFieldCancelled, false));
	CHECK(!message.GetBool(kCalFieldCommit, true));
	CHECK_EQ(grid_start(message), grid_utc(kTuesday, 9));
	CHECK_EQ(grid_end(message), grid_utc(kTuesday, 10));
	CHECK(rig.Rows("ghost").empty());
	// The release after it commits nothing.
	rig.Move(rig.GridPoint(4, 11 * 60));
	rig.Up(rig.GridPoint(4, 11 * 60));
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgMoveEvent), (int32)2);
	CHECK_EQ(rig.recorder->CountCommits(), (int32)0);

	// Escape with no drag clears the selection.
	int32 selections = rig.recorder->Count(kCalMsgSelection);
	rig.Key(B_ESCAPE);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, selections + 1));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK(!message.HasString(kCalFieldUid));
}


TEST(GridKeyboard)
{
	GridRig rig("keys", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("k1", CalDate(2026, 11, 9), 9, 0, 10, 0);
	rig.AddTimed("k2", kTuesday, 11, 0, 12, 0);
	rig.AddTimed("k3", CalDate(2026, 11, 11), 8, 30, 9, 0);
	CHECK(rig.Start(3));
	BMessage message;

	rig.Key(B_LEFT_ARROW);
	CHECK(rig.recorder->WaitFor(kCalMsgShowDate, 1));
	CHECK(rig.recorder->Last(kCalMsgShowDate, &message));
	CHECK(grid_date(message) == CalDate(2026, 11, 9));
	CHECK_EQ(message.GetInt32(kCalFieldView, -1), (int32)CAL_VIEW_WEEK);
	rig.Key(B_RIGHT_ARROW);
	CHECK(rig.recorder->WaitFor(kCalMsgShowDate, 2));
	CHECK(rig.recorder->Last(kCalMsgShowDate, &message));
	CHECK(grid_date(message) == CalDate(2026, 11, 11));
	rig.Key(B_PAGE_DOWN);
	CHECK(rig.recorder->WaitFor(kCalMsgShowDate, 3));
	CHECK(rig.recorder->Last(kCalMsgShowDate, &message));
	CHECK(grid_date(message) == CalDate(2026, 11, 17));
	rig.Key(B_PAGE_UP);
	CHECK(rig.recorder->WaitFor(kCalMsgShowDate, 4));
	CHECK(rig.recorder->Last(kCalMsgShowDate, &message));
	CHECK(grid_date(message) == CalDate(2026, 11, 3));

	// Tab walks the events in time order; Shift+Tab back.
	rig.Key(B_TAB);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 1));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("k1"));
	rig.Key(B_TAB);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 2));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("k2"));
	rig.Key(B_TAB, B_SHIFT_KEY);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 3));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("k1"));
	rig.Key(B_TAB, B_SHIFT_KEY);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 4));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("k3"));
	CHECK(grid_has_flag(rig.EventRow("k3"), "selected"));

	rig.Key(B_RETURN);
	CHECK(rig.recorder->WaitFor(kCalMsgOpenEvent, 1));
	CHECK(rig.recorder->Last(kCalMsgOpenEvent, &message));
	CHECK_EQ(grid_uid(message), BString("k3"));
	rig.Key(B_DELETE);
	CHECK(rig.recorder->WaitFor(kCalMsgDeleteEvent, 1));
	CHECK(rig.recorder->Last(kCalMsgDeleteEvent, &message));
	CHECK_EQ(grid_uid(message), BString("k3"));
	rig.Key(B_ESCAPE);
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 5));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK(!message.HasString(kCalFieldUid));
	// With nothing selected Return and Delete do nothing.
	rig.Key(B_RETURN);
	rig.Key(B_DELETE);
	rig.Settle();
	CHECK_EQ(rig.recorder->Count(kCalMsgOpenEvent), (int32)1);
	CHECK_EQ(rig.recorder->Count(kCalMsgDeleteEvent), (int32)1);

	// Up and Down scroll the hour grid by an hour.
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	float top = geometry.scroll;
	rig.Key(B_DOWN_ARROW);
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(geometry.scroll, top + geometry.hourHeight);
	rig.Key(B_UP_ARROW);
	rig.Key(B_UP_ARROW);
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(geometry.scroll, top - geometry.hourHeight);
}


TEST(GridNowLineFollowsTheClock)
{
	CalDate tuesday = kTuesday;
	GridRig rig("now", CAL_VIEW_WEEK, tuesday, grid_utc(tuesday, 10, 30));
	CHECK(rig.Start(0));
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	// Opened at the current hour minus two.
	CHECK_EQ(geometry.scroll, floorf(8 * geometry.hourHeight));
	std::vector<std::vector<std::string> > now = rig.Rows("now");
	CHECK_EQ(now.size(), (size_t)1);
	CHECK_EQ(now[0][1], std::string("2026-11-10"));
	CHECK_EQ(now[0][2], std::string("10:30"));
	CHECK_EQ(atof(now[0][3].c_str()), geometry.columnLeft[2]);
	float y = geometry.gridTop - geometry.scroll
		+ floorf(geometry.hourHeight * 630 / 60);
	CHECK_EQ(atof(now[0][4].c_str()), y);
	CHECK(grid_has_flag(rig.Rows("column")[2], "today"));

	rig.clock.Advance(65 * 60);
	CHECK(rig.Locked([&]() { rig.view->ClockChanged(); }));
	now = rig.Rows("now");
	CHECK_EQ(now[0][2], std::string("11:35"));
	CHECK_EQ(atof(now[0][4].c_str()), geometry.gridTop - geometry.scroll
		+ floorf(geometry.hourHeight * 695 / 60));

	// Past midnight: Wednesday is today.
	rig.clock.Set(grid_utc(CalDate(2026, 11, 11), 9));
	CHECK(rig.Locked([&]() { rig.view->ClockChanged(); }));
	std::vector<std::vector<std::string> > columns = rig.Rows("column");
	CHECK(!grid_has_flag(columns[2], "today"));
	CHECK(grid_has_flag(columns[3], "today"));
	now = rig.Rows("now");
	CHECK_EQ(now[0][1], std::string("2026-11-11"));
	CHECK(rig.Locked([&]() { rig.view->ScrollToNow(); }));
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(geometry.scroll, floorf(7 * geometry.hourHeight));

	// Another week: no now line.
	rig.clock.Set(grid_utc(CalDate(2026, 11, 16), 9));
	CHECK(rig.Locked([&]() { rig.view->ClockChanged(); }));
	CHECK(rig.Rows("now").empty());
}


TEST(GridBandScrollsPastFourLanes)
{
	GridRig rig("band", CAL_VIEW_WEEK, kTuesday, kLater);
	const char* uids[] = { "b1", "b2", "b3", "b4", "b5", "b6" };
	for (int32 i = 0; i < 6; i++)
		rig.AddAllDay(uids[i], kTuesday, 1);
	CHECK(rig.Start(6));
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(geometry.lanes, (int32)6);
	CHECK_EQ(geometry.visibleLanes, (int32)kCalBandVisibleLanes);
	std::vector<std::vector<std::string> > more = rig.Rows("more");
	CHECK_EQ(more.size(), (size_t)1);
	CHECK_EQ(more[0][1], std::string("2"));
	CHECK(!grid_has_flag(rig.EventRow("b4"), "hidden"));
	CHECK(grid_has_flag(rig.EventRow("b5"), "hidden"));
	CHECK(grid_has_flag(rig.EventRow("b6"), "hidden"));

	rig.Down(rig.BandPoint(2, 3));
	rig.Up(rig.BandPoint(2, 3));
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 1));
	BMessage message;
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("b4"));

	// The wheel scrolls the band by lanes.
	CHECK(rig.Locked([&]() {
		BView* header = rig.view->FindView("timegrid.header");
		if (header == NULL)
			return;
		BMessage wheel(B_MOUSE_WHEEL_CHANGED);
		wheel.AddFloat("be:wheel_delta_x", 0);
		wheel.AddFloat("be:wheel_delta_y", 5);
		header->MessageReceived(&wheel);
	}));
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(geometry.bandScroll, 2 * geometry.laneHeight);
	CHECK(grid_has_flag(rig.EventRow("b1"), "hidden"));
	CHECK(!grid_has_flag(rig.EventRow("b6"), "hidden"));
	more = rig.Rows("more");
	CHECK_EQ(more[0][1], std::string("2"));

	// Points map to the band's content with the scroll offset.
	rig.Down(rig.BandPoint(2, 5));
	rig.Up(rig.BandPoint(2, 5));
	CHECK(rig.recorder->WaitFor(kCalMsgSelection, 2));
	CHECK(rig.recorder->Last(kCalMsgSelection, &message));
	CHECK_EQ(grid_uid(message), BString("b6"));
	std::vector<std::string> row = rig.EventRow("b6");
	CHECK_EQ(atof(row[5].c_str()), geometry.bandTop + 1
		+ 3 * geometry.laneHeight);
}


TEST(GridAutoScrollsNearTheEdge)
{
	GridRig rig("autoscroll", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	CHECK(rig.Start(1));
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	float top = geometry.scroll;

	rig.Down(rig.GridPoint(2, 9 * 60 + 20));
	// In the middle nothing scrolls.
	rig.Move(rig.GridPoint(2, 11 * 60));
	snooze(200000);
	CHECK(rig.Geometry(&geometry));
	CHECK_EQ(geometry.scroll, top);
	// Within an hour of the bottom it does.
	BPoint edge(geometry.columnLeft[2] + 10,
		geometry.gridTop + geometry.visibleHeight - 5);
	rig.Move(edge);
	CHECK(grid_wait([&]() {
		GridGeometry now;
		return rig.Geometry(&now) && now.scroll >= top
			+ geometry.hourHeight;
	}));
	rig.Up(edge);
	BMessage message;
	CHECK(grid_wait([&]() {
		return last_move(rig, &message)
			&& message.GetBool(kCalFieldCommit, false);
	}));
	CHECK(rig.Geometry(&geometry));
	// The drop is at the minute under the pointer after the scroll.
	int32 minute = (int32)floorf((edge.y - geometry.gridTop
		+ geometry.scroll) * 60 / geometry.hourHeight);
	int32 snapped = CalMove::Snap(minute, kCalMoveSnapMinutes);
	int64 expected = grid_utc(kTuesday, 9)
		+ (snapped - CalMove::Snap(9 * 60 + 20, kCalMoveSnapMinutes)) * 60;
	CHECK_EQ(grid_start(message), expected);
	// After the release the scrolling stops.
	snooze(200000);
	GridGeometry after;
	CHECK(rig.Geometry(&after));
	CHECK_EQ(after.scroll, geometry.scroll);
}


TEST(GridDrawsChipsInTheCalendarColour)
{
	GridRig rig("draw", CAL_VIEW_WEEK, kTuesday, kLater);
	rig.AddTimed("a", kTuesday, 9, 0, 10, 0);
	rig.AddAllDay("d", CalDate(2026, 11, 11), 1);
	CHECK(rig.Start(2));
	std::vector<std::string> chip = rig.EventRow("a");
	std::vector<std::string> bar = rig.EventRow("d");

	// The same view, drawn into a bitmap.
	BBitmap bitmap(BRect(0, 0, 799, 599), B_RGB32, true);
	CHECK(bitmap.InitCheck() == B_OK);
	TimeGridView* view = new TimeGridView("drawn", CAL_VIEW_WEEK);
	view->ResizeTo(799, 599);
	view->SetContext(&rig.context);
	view->SetCursor(kTuesday);
	CHECK(bitmap.Lock());
	bitmap.AddChild(view);
	view->Reload();
	BString drawn = view->DescribeForTest();
	for (int32 i = 0; i < view->CountChildren(); i++) {
		BView* child = view->ChildAt(i);
		child->Draw(child->Bounds());
		child->Sync();
	}
	// Workaround for the app_server bug of RenkuOS/Source#704: a view
	// bitmap deleted while it holds a BScrollBar leaves a dangling event
	// target. app_server drops a listener only on the delete of the view
	// that set the event mask (the scroll bars, not TimeGridView), so each
	// view is deleted on its own, children first.
	remove_views_bottom_up(view);
	bitmap.Unlock();
	// Laid out exactly as the window's view.
	CHECK_EQ(grid_rows(drawn, "event").size(), (size_t)2);
	CHECK(grid_rows(drawn, "event")[0] == chip
		|| grid_rows(drawn, "event")[1] == chip);

	int32 colour = CalSettings::DefaultColourIndex("acct/cal");
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color fill = CalChipFillColour(
		CalCalendarFillColour(colour), panel);
	rgb_color stripe = CalCalendarStripeColour(colour);
	auto pixel = [&](int32 x, int32 y) {
		const uint8* bits = (const uint8*)bitmap.Bits()
			+ y * bitmap.BytesPerRow() + x * 4;
		return make_color(bits[2], bits[1], bits[0]);
	};
	int32 x = atoi(chip[4].c_str());
	int32 y = atoi(chip[5].c_str());
	int32 w = atoi(chip[6].c_str());
	int32 h = atoi(chip[7].c_str());
	rgb_color inside = pixel(x + w - 5, y + h - 5);
	if (!(inside == fill)) {
		printf("    chip pixel %d,%d,%d, fill %d,%d,%d\n", inside.red,
			inside.green, inside.blue, fill.red, fill.green, fill.blue);
		CHECK(false);
	}
	CHECK(pixel(x + 1, y + h / 2) == stripe);
	x = atoi(bar[4].c_str());
	y = atoi(bar[5].c_str());
	w = atoi(bar[6].c_str());
	h = atoi(bar[7].c_str());
	CHECK(pixel(x + w - 5, y + h / 2) == fill);
	// Outside the chips: the document background.
	GridGeometry geometry;
	CHECK(rig.Geometry(&geometry));
	CHECK(pixel((int32)geometry.columnLeft[6] + 10,
		(int32)(geometry.gridTop + 5)) == ui_color(
			B_DOCUMENT_BACKGROUND_COLOR));
}
