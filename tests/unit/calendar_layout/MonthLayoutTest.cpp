/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The month view geometry (sections 2.3 and 6.3 of
// docs/design/calendar-app.md, area calendar_layout).


#include "UnitTest.h"

#include <string.h>

#include <set>

#include "../../../src/calendar/layout/MonthLayout.h"
#include "LayoutTestSupport.h"


namespace {


// 700 x 600 pixels of cells: 100 pixel columns, rows of 120 (five weeks)
// or 100 (six weeks); a 20 pixel number line and 20 pixel event rows.
CalMonthInput
month_input(int32 year, int32 month, int32 firstWeekday,
	float height = 600)
{
	CalMonthInput input;
	input.year = year;
	input.month = month;
	input.firstWeekday = firstWeekday;
	input.frame.Set(0, 0, 699, height - 1);
	input.numberHeight = 20;
	input.rowHeight = 20;
	return input;
}


std::vector<const CalMonthItem*>
items_of(const CalMonthLayout& layout, int32 event)
{
	std::vector<const CalMonthItem*> found;
	for (size_t i = 0; i < layout.items.size(); i++) {
		if (layout.items[i].event == event)
			found.push_back(&layout.items[i]);
	}
	return found;
}


// A copy, not a reference: callers pass temporaries for the date, and
// gcc 13 flags a reference returned from such a call (-Wdangling-reference).
CalMonthCell
cell_of(const CalMonthLayout& layout, const CalDate& date)
{
	return layout.cells[layout.CellIndex(date)];
}


}	// namespace


TEST(MonthGridEveryShape)
{
	// Months of 28 to 31 days starting on every weekday, for a Sunday and
	// a Monday first weekday: the grid starts on the first weekday before
	// the first of the month (a whole week before when the month starts on
	// it) and has the 5 or 6 rows the month needs.
	for (int32 firstWeekday = 0; firstWeekday <= 1; firstWeekday++) {
		std::set<int32> shapes;
		std::set<int32> rows;
		for (int32 year = 1990; year <= 2040; year++) {
			for (int32 month = 1; month <= 12; month++) {
				CalDate first(year, month, 1);
				int32 days = CalDate::DaysInMonth(year, month);
				CalDate start = CalMonthGridStart(year, month, firstWeekday);
				int64 offset = CalDate::DaysBetween(start, first);
				int32 weeks = CalMonthGridWeeks(year, month, firstWeekday);
				CHECK_EQ(start.Weekday(), firstWeekday);
				CHECK(offset >= 1 && offset <= 7);
				CHECK(weeks == 5 || weeks == 6);
				CHECK(weeks * 7 >= offset + days);
				CHECK((weeks - 1) * 7 < offset + days);
				shapes.insert(days * 10 + first.Weekday());
				rows.insert(weeks);
			}
		}
		CHECK_EQ(shapes.size(), (size_t)28);
		CHECK_EQ(rows.size(), (size_t)2);
	}

	// Every month of 2026 laid out: the cells hold the month's days after
	// the offset, the rest dimmed.
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> none;
	for (int32 firstWeekday = 0; firstWeekday <= 1; firstWeekday++) {
		for (int32 month = 1; month <= 12; month++) {
			CalMonthLayout layout;
			CalLayoutMonth(month_input(2026, month, firstWeekday), utc, none,
				&layout);
			CHECK_EQ(layout.cells.size(), (size_t)(layout.weeks * 7));
			int32 inMonth = 0;
			for (size_t i = 0; i < layout.cells.size(); i++) {
				if (layout.cells[i].inMonth) {
					CHECK(layout.cells[i].date.month == month);
					inMonth++;
				}
			}
			CHECK_EQ(inMonth, CalDate::DaysInMonth(2026, month));
			CHECK(!layout.cells[0].inMonth);
			CHECK_EQ(layout.CellIndex(CalDate(2026, month, 1)),
				(int32)CalDate::DaysBetween(layout.firstDay,
					CalDate(2026, month, 1)));
		}
	}
}


TEST(MonthGridKnownMonths)
{
	// February 2026 starts on a Sunday.
	CHECK(CalMonthGridStart(2026, 2, 0) == CalDate(2026, 1, 25));
	CHECK_EQ(CalMonthGridWeeks(2026, 2, 0), 5);
	CHECK(CalMonthGridStart(2026, 2, 1) == CalDate(2026, 1, 26));
	CHECK_EQ(CalMonthGridWeeks(2026, 2, 1), 5);
	// November 2026 also starts on a Sunday and needs six rows.
	CHECK(CalMonthGridStart(2026, 11, 0) == CalDate(2026, 10, 25));
	CHECK_EQ(CalMonthGridWeeks(2026, 11, 0), 6);
	CHECK(CalMonthGridStart(2026, 11, 1) == CalDate(2026, 10, 26));
	CHECK_EQ(CalMonthGridWeeks(2026, 11, 1), 6);
	// June 2026 starts on a Monday.
	CHECK(CalMonthGridStart(2026, 6, 1) == CalDate(2026, 5, 25));
	CHECK_EQ(CalMonthGridWeeks(2026, 6, 1), 6);
	CHECK(CalMonthGridStart(2026, 6, 0) == CalDate(2026, 5, 31));
	CHECK_EQ(CalMonthGridWeeks(2026, 6, 0), 5);
}


TEST(MonthCellsTileTheFrame)
{
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> none;
	CalMonthLayout layout;
	CalLayoutMonth(month_input(2026, 2, 0), utc, none, &layout);
	CHECK_EQ(layout.weeks, 5);
	CHECK(layout.cells[0].frame == BRect(0, 0, 99, 119));
	CHECK(layout.cells[8].frame == BRect(100, 120, 199, 239));
	CHECK(layout.cells[34].frame == BRect(600, 480, 699, 599));
	CHECK_EQ(layout.cells[0].capacity, 5);
	CHECK_EQ(layout.cells[8].week, 1);
	CHECK_EQ(layout.cells[8].column, 1);
	CHECK_EQ(layout.CellIndex(CalDate(2026, 1, 25)), 0);
	CHECK_EQ(layout.CellIndex(CalDate(2026, 2, 28)), 34);
	CHECK_EQ(layout.CellIndex(CalDate(2026, 3, 1)), -1);
	CHECK_EQ(layout.CellIndex(CalDate(2026, 1, 24)), -1);

	// An odd size: rows and columns tile without gap or overlap.
	CalMonthInput input = month_input(2026, 11, 1, 487);
	input.frame.right = 702;
	CalLayoutMonth(input, utc, none, &layout);
	CHECK_EQ(layout.weeks, 6);
	for (int32 week = 0; week < 6; week++) {
		for (int32 column = 0; column < 7; column++) {
			const BRect& frame = layout.cells[week * 7 + column].frame;
			if (column > 0) {
				CHECK_EQ(frame.left,
					layout.cells[week * 7 + column - 1].frame.right + 1);
			}
			if (week > 0) {
				CHECK_EQ(frame.top,
					layout.cells[(week - 1) * 7 + column].frame.bottom + 1);
			}
		}
	}
	CHECK_EQ(layout.cells[41].frame.right, 702.0f);
	CHECK_EQ(layout.cells[41].frame.bottom, 486.0f);
}


TEST(MonthBarAcrossWeekBoundary)
{
	// November 2026, Sunday first: Saturday 7 to Tuesday 10 is the last
	// cell of one row and three cells of the next.
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("trip", CalDate(2026, 11, 7), 4));
	CalMonthLayout layout;
	CalLayoutMonth(month_input(2026, 11, 0), utc, events, &layout);
	std::vector<const CalMonthItem*> parts = items_of(layout, 0);
	CHECK_EQ(parts.size(), (size_t)2);
	CHECK_EQ(parts[0]->kind, CAL_MONTH_BAR);
	CHECK_EQ(parts[0]->week, 1);
	CHECK_EQ(parts[0]->firstColumn, 6);
	CHECK_EQ(parts[0]->lastColumn, 6);
	CHECK(!parts[0]->startsBefore && parts[0]->endsAfter);
	CHECK(parts[0]->frame == BRect(601, 120, 698, 138));
	CHECK_EQ(parts[1]->week, 2);
	CHECK_EQ(parts[1]->firstColumn, 0);
	CHECK_EQ(parts[1]->lastColumn, 2);
	CHECK(parts[1]->startsBefore && !parts[1]->endsAfter);
	CHECK(parts[1]->frame == BRect(1, 220, 298, 238));

	// With Monday first the same event is in one row (Monday 2 to Sunday
	// 8 holds Saturday and Sunday, the next row Monday and Tuesday).
	CalLayoutMonth(month_input(2026, 11, 1), utc, events, &layout);
	parts = items_of(layout, 0);
	CHECK_EQ(parts.size(), (size_t)2);
	CHECK_EQ(parts[0]->firstColumn, 5);
	CHECK_EQ(parts[0]->lastColumn, 6);
	CHECK_EQ(parts[1]->firstColumn, 0);
	CHECK_EQ(parts[1]->lastColumn, 1);
}


TEST(MonthLanesAndTimedRows)
{
	// November 2026, Sunday first, the row of 8 to 14 November (cells of
	// 100 x 100, capacity 4).
	CalFixedZone utc(0);
	CalDate monday(2026, 11, 9);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("a", monday, 3));				// 0
	events.push_back(all_day_event("b", monday, 1));				// 1
	events.push_back(all_day_event("c", monday.AddDays(3), 2));		// 2
	events.push_back(timed_event("t1", utc, monday, 10, 0, 11, 0));	// 3
	events.push_back(timed_event("t2", utc, monday, 8, 0, 9, 0));	// 4
	events.push_back(timed_event("t3", utc, monday.AddDays(3), 9, 0, 9,
		30));															// 5
	events.push_back(timed_event("t4", utc, monday.AddDays(5), 9, 0, 9,
		30));															// 6
	events.push_back(timed_event("day-long", utc, monday.AddDays(4), 12, 0,
		monday.AddDays(5), 12, 0));										// 7
	CalMonthLayout layout;
	CalLayoutMonth(month_input(2026, 11, 0), utc, events, &layout);
	CHECK_EQ(cell_of(layout, monday).capacity, 4);

	CHECK_EQ(items_of(layout, 0)[0]->slot, 0);
	CHECK_EQ(items_of(layout, 1)[0]->slot, 1);
	CHECK_EQ(items_of(layout, 2)[0]->slot, 0);
	// A timed event of a day or more is a bar too: Friday and Saturday,
	// below c on Friday.
	std::vector<const CalMonthItem*> dayLong = items_of(layout, 7);
	CHECK_EQ(dayLong.size(), (size_t)1);
	CHECK_EQ(dayLong[0]->kind, CAL_MONTH_BAR);
	CHECK_EQ(dayLong[0]->slot, 1);
	CHECK_EQ(dayLong[0]->firstColumn, 5);
	CHECK_EQ(dayLong[0]->lastColumn, 6);

	// Timed rows under the bars of their own day, in start order.
	const CalMonthItem* t1 = items_of(layout, 3)[0];
	const CalMonthItem* t2 = items_of(layout, 4)[0];
	CHECK_EQ(t2->kind, CAL_MONTH_TIMED);
	CHECK_EQ(t2->slot, 2);
	CHECK_EQ(t1->slot, 3);
	CHECK_EQ(t1->firstColumn, 1);
	CHECK(t1->frame == BRect(101, 280, 198, 298));
	CHECK_EQ(items_of(layout, 5)[0]->slot, 1);
	CHECK_EQ(items_of(layout, 6)[0]->slot, 2);
	CHECK(!cell_of(layout, monday).hasMore);
	CHECK_EQ(cell_of(layout, monday).hidden, 0);

	// Items are listed by week, the bars before the timed rows.
	bool seenTimed = false;
	for (size_t i = 0; i < layout.items.size(); i++) {
		if (layout.items[i].kind == CAL_MONTH_TIMED)
			seenTimed = true;
		else
			CHECK(!seenTimed);
	}
}


TEST(MonthCapacityAndOverflow)
{
	// February 2026, five rows of 120: capacity floor((120 - 20) / 20) = 5.
	CalFixedZone utc(0);
	CalDate busy(2026, 2, 11);
	CalDate full(2026, 2, 12);
	std::vector<CalLayoutEvent> events;
	for (int32 i = 0; i < 7; i++) {
		BString uid;
		uid.SetToFormat("busy%d", (int)i);
		events.push_back(timed_event(uid.String(), utc, busy, 8 + i, 0,
			8 + i, 30));
	}
	for (int32 i = 0; i < 5; i++) {
		BString uid;
		uid.SetToFormat("full%d", (int)i);
		events.push_back(timed_event(uid.String(), utc, full, 8 + i, 0,
			8 + i, 30));
	}
	CalMonthLayout layout;
	CalLayoutMonth(month_input(2026, 2, 0), utc, events, &layout);

	const CalMonthCell busyCell = cell_of(layout, busy);
	CHECK_EQ(busyCell.capacity, 5);
	CHECK(busyCell.hasMore);
	CHECK_EQ(busyCell.hidden, 3);
	CHECK(busyCell.frame == BRect(300, 240, 399, 359));
	CHECK(busyCell.moreFrame == BRect(301, 340, 398, 358));
	for (int32 i = 0; i < 7; i++)
		CHECK_EQ(items_of(layout, i).size(), (size_t)(i < 4 ? 1 : 0));
	CHECK_EQ(items_of(layout, 3)[0]->slot, 3);

	const CalMonthCell fullCell = cell_of(layout, full);
	CHECK(!fullCell.hasMore);
	CHECK_EQ(fullCell.hidden, 0);
	for (int32 i = 7; i < 12; i++)
		CHECK_EQ(items_of(layout, i).size(), (size_t)1);
}


TEST(MonthHiddenBarCountsOnEachDay)
{
	// Cells of 60 pixels: capacity 2. Two bars over Monday to Wednesday
	// and a timed event on Tuesday: Tuesday needs three rows, shows one
	// and "2 more"; the second bar is cut into Monday and Wednesday.
	CalFixedZone utc(0);
	CalDate monday(2026, 2, 9);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("a", monday, 3));
	events.push_back(all_day_event("b", monday, 3));
	events.push_back(timed_event("t", utc, monday.AddDays(1), 9, 0, 10, 0));
	CalMonthLayout layout;
	CalLayoutMonth(month_input(2026, 2, 0, 300), utc, events, &layout);
	CHECK_EQ(cell_of(layout, monday).capacity, 2);

	std::vector<const CalMonthItem*> a = items_of(layout, 0);
	CHECK_EQ(a.size(), (size_t)1);
	CHECK_EQ(a[0]->firstColumn, 1);
	CHECK_EQ(a[0]->lastColumn, 3);
	CHECK(!a[0]->startsBefore && !a[0]->endsAfter);

	std::vector<const CalMonthItem*> b = items_of(layout, 1);
	CHECK_EQ(b.size(), (size_t)2);
	CHECK_EQ(b[0]->firstColumn, 1);
	CHECK_EQ(b[0]->lastColumn, 1);
	CHECK(!b[0]->startsBefore && b[0]->endsAfter);
	CHECK_EQ(b[1]->firstColumn, 3);
	CHECK_EQ(b[1]->lastColumn, 3);
	CHECK(b[1]->startsBefore && !b[1]->endsAfter);
	CHECK_EQ(items_of(layout, 2).size(), (size_t)0);

	const CalMonthCell tuesday = cell_of(layout, monday.AddDays(1));
	CHECK(tuesday.hasMore);
	CHECK_EQ(tuesday.hidden, 2);
	CHECK_EQ(cell_of(layout, monday).hidden, 0);
	CHECK_EQ(cell_of(layout, monday.AddDays(2)).hidden, 0);

	// Capacity 1: both bars are hidden on all three days, and each day
	// counts both.
	CalLayoutMonth(month_input(2026, 2, 0, 200), utc, events, &layout);
	CHECK_EQ(cell_of(layout, monday).capacity, 1);
	CHECK_EQ(items_of(layout, 0).size(), (size_t)0);
	CHECK_EQ(items_of(layout, 1).size(), (size_t)0);
	CHECK_EQ(cell_of(layout, monday).hidden, 2);
	CHECK_EQ(cell_of(layout, monday.AddDays(1)).hidden, 3);
	CHECK_EQ(cell_of(layout, monday.AddDays(2)).hidden, 2);
	CHECK(cell_of(layout, monday.AddDays(2)).hasMore);

	// Capacity 0: nothing fits, not even the "N more" row.
	CalLayoutMonth(month_input(2026, 2, 0, 150), utc, events, &layout);
	CHECK_EQ(cell_of(layout, monday).capacity, 0);
	CHECK_EQ(layout.items.size(), (size_t)0);
	CHECK_EQ(cell_of(layout, monday).hidden, 2);
	CHECK(!cell_of(layout, monday).hasMore);
}


TEST(MonthZonesAndMidnight)
{
	// An all-day event keeps its date west of UTC; a timed event crossing
	// midnight is a row on both days.
	CalFixedZone west(-8 * 3600);
	CalDate wednesday(2026, 2, 11);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("holiday", wednesday, 1));
	events.push_back(timed_event("night", west, wednesday, 22, 0,
		wednesday.AddDays(1), 1, 0));
	CalMonthLayout layout;
	CalLayoutMonth(month_input(2026, 2, 0), west, events, &layout);

	std::vector<const CalMonthItem*> holiday = items_of(layout, 0);
	CHECK_EQ(holiday.size(), (size_t)1);
	CHECK_EQ(holiday[0]->firstColumn, 3);
	CHECK_EQ(holiday[0]->lastColumn, 3);

	std::vector<const CalMonthItem*> night = items_of(layout, 1);
	CHECK_EQ(night.size(), (size_t)2);
	CHECK_EQ(night[0]->kind, CAL_MONTH_TIMED);
	CHECK_EQ(night[0]->firstColumn, 3);
	CHECK_EQ(night[0]->slot, 1);
	CHECK(!night[0]->startsBefore && night[0]->endsAfter);
	CHECK_EQ(night[1]->firstColumn, 4);
	CHECK_EQ(night[1]->slot, 0);
	CHECK(night[1]->startsBefore && !night[1]->endsAfter);
	CHECK(night[1]->frame == BRect(401, 260, 498, 278));

	// Events outside the grid are ignored.
	events.clear();
	events.push_back(all_day_event("march", CalDate(2026, 3, 1), 1));
	events.push_back(timed_event("january", west, CalDate(2026, 1, 24), 9,
		0, 10, 0));
	CalLayoutMonth(month_input(2026, 2, 0), west, events, &layout);
	CHECK_EQ(layout.items.size(), (size_t)0);
}


TEST(MonthOrderIndependent)
{
	CalFixedZone utc(0);
	CalDate monday(2026, 2, 9);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("a", monday, 3));
	events.push_back(all_day_event("b", monday, 3));
	events.push_back(all_day_event("c", monday.AddDays(-2), 4));
	events.push_back(all_day_event("d", monday.AddDays(4), 5));
	events.push_back(timed_event("e", utc, monday.AddDays(1), 9, 0, 10, 0));
	events.push_back(timed_event("f", utc, monday.AddDays(1), 9, 0, 9, 30));
	events.push_back(timed_event("g", utc, monday.AddDays(2), 7, 0, 8, 0));
	CalMonthLayout reference;
	CalLayoutMonth(month_input(2026, 2, 0, 300), utc, events, &reference);

	std::set<BString> referenceItems;
	for (size_t i = 0; i < reference.items.size(); i++) {
		const CalMonthItem& item = reference.items[i];
		BString text;
		text.SetToFormat("%s %d %d-%d %d", events[item.event].key.uid.String(),
			(int)item.week, (int)item.firstColumn, (int)item.lastColumn,
			(int)item.slot);
		referenceItems.insert(text);
	}

	LayoutRandom random(7);
	for (int32 round = 0; round < 30; round++) {
		std::vector<CalLayoutEvent> shuffled = events;
		layout_shuffle(shuffled, random);
		CalMonthLayout layout;
		CalLayoutMonth(month_input(2026, 2, 0, 300), utc, shuffled, &layout);
		std::set<BString> items;
		for (size_t i = 0; i < layout.items.size(); i++) {
			const CalMonthItem& item = layout.items[i];
			BString text;
			text.SetToFormat("%s %d %d-%d %d",
				shuffled[item.event].key.uid.String(), (int)item.week,
				(int)item.firstColumn, (int)item.lastColumn, (int)item.slot);
			items.insert(text);
		}
		CHECK(items == referenceItems);
		for (size_t i = 0; i < layout.cells.size(); i++)
			CHECK_EQ(layout.cells[i].hidden, reference.cells[i].hidden);
	}
}
