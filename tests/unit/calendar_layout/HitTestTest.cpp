/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// Hit-testing (section 6.5 of docs/design/calendar-app.md, area
// calendar_layout): every zone and the boundaries between them.


#include "UnitTest.h"

#include "../../../src/calendar/layout/HitTest.h"
#include "LayoutTestSupport.h"


namespace {


// The week of Monday 9 November 2026 at font height 11: a 50 pixel
// gutter, columns of 100, 40 pixels per hour, band lanes of 15.
CalGridInput
week_input()
{
	CalGridInput input;
	input.firstDay = CalDate(2026, 11, 9);
	input.days = 7;
	input.width = 750;
	input.gutterWidth = 50;
	input.fontHeight = 11;
	return input;
}


// Tuesday: a 09:00-10:00 (x 150..197, y 360..399), b 09:30-10:30 (x
// 200..247, y 380..419); overnight from Tuesday 22:00 (y 880..959) to
// Wednesday 02:00 (x 250..347, y 0..79).
void
grid_layout(CalGridLayout* layout)
{
	CalFixedZone utc(0);
	CalDate tuesday(2026, 11, 10);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("a", utc, tuesday, 9, 0, 10, 0));
	events.push_back(timed_event("b", utc, tuesday, 9, 30, 10, 30));
	events.push_back(timed_event("overnight", utc, tuesday, 22, 0,
		tuesday.AddDays(1), 2, 0));
	CalLayoutGrid(week_input(), utc, events, layout);
}


}	// namespace


TEST(HitGridOutside)
{
	CalGridLayout layout;
	grid_layout(&layout);
	CalGridHit hit = CalHitTestGrid(layout, BPoint(40, 100));
	CHECK_EQ(hit.kind, CAL_GRID_HIT_NONE);
	CHECK_EQ(hit.column, -1);
	CHECK_EQ(hit.chip, -1);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(49.9f, 100)).kind,
		CAL_GRID_HIT_NONE);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(750, 100)).kind,
		CAL_GRID_HIT_NONE);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, -1)).kind,
		CAL_GRID_HIT_NONE);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 960)).kind,
		CAL_GRID_HIT_NONE);
}


TEST(HitGridSlotSnapping)
{
	CalGridLayout layout;
	grid_layout(&layout);
	CalGridHit hit = CalHitTestGrid(layout, BPoint(50, 0));
	CHECK_EQ(hit.kind, CAL_GRID_HIT_SLOT);
	CHECK_EQ(hit.column, 0);
	CHECK(hit.date == CalDate(2026, 11, 9));
	CHECK_EQ(hit.minute, 0);
	CHECK_EQ(hit.event, -1);

	// 40 pixels per hour: 15 minutes are 10 pixels.
	CHECK_EQ(CalHitTestGrid(layout, BPoint(60, 9.9f)).minute, 0);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(60, 10)).minute, 15);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(60, 404.7f)).minute, 600);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(60, 959.9f)).minute, 1425);

	// Column boundaries: x 149 is Monday, 150 Tuesday.
	CHECK_EQ(CalHitTestGrid(layout, BPoint(149, 500)).column, 0);
	hit = CalHitTestGrid(layout, BPoint(150, 500));
	CHECK_EQ(hit.column, 1);
	CHECK(hit.date == CalDate(2026, 11, 10));
	CHECK_EQ(CalHitTestGrid(layout, BPoint(749, 500)).column, 6);

	// The gap between the chips of a and b is empty space.
	hit = CalHitTestGrid(layout, BPoint(198, 390));
	CHECK_EQ(hit.kind, CAL_GRID_HIT_SLOT);
	CHECK_EQ(hit.minute, 585);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(199.9f, 390)).kind,
		CAL_GRID_HIT_SLOT);
}


TEST(HitGridChipZones)
{
	CalGridLayout layout;
	grid_layout(&layout);
	CalGridHit hit = CalHitTestGrid(layout, BPoint(160, 370));
	CHECK_EQ(hit.kind, CAL_GRID_HIT_EVENT);
	CHECK_EQ(hit.event, 0);
	CHECK_EQ(hit.chip, 0);
	CHECK_EQ(hit.column, 1);
	CHECK_EQ(hit.minute, 555);

	// The top six pixel rows 360..365 resize the start.
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 360)).kind,
		CAL_GRID_HIT_EVENT_TOP);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 365.9f)).kind,
		CAL_GRID_HIT_EVENT_TOP);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 366)).kind,
		CAL_GRID_HIT_EVENT);
	// The bottom six 394..399 the end.
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 393.9f)).kind,
		CAL_GRID_HIT_EVENT);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 394)).kind,
		CAL_GRID_HIT_EVENT_BOTTOM);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 399.9f)).kind,
		CAL_GRID_HIT_EVENT_BOTTOM);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 400)).kind,
		CAL_GRID_HIT_SLOT);
	// Left and right edges of the chip.
	CHECK_EQ(CalHitTestGrid(layout, BPoint(150, 380)).event, 0);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(197.9f, 380)).event, 0);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(200, 380)).event, 1);

	// An end where the event continues into another day does not resize.
	hit = CalHitTestGrid(layout, BPoint(160, 959));
	CHECK_EQ(hit.kind, CAL_GRID_HIT_EVENT);
	CHECK_EQ(hit.event, 2);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 880)).kind,
		CAL_GRID_HIT_EVENT_TOP);
	hit = CalHitTestGrid(layout, BPoint(260, 0));
	CHECK_EQ(hit.kind, CAL_GRID_HIT_EVENT);
	CHECK_EQ(hit.event, 2);
	CHECK(hit.date == CalDate(2026, 11, 11));
	CHECK_EQ(CalHitTestGrid(layout, BPoint(260, 79)).kind,
		CAL_GRID_HIT_EVENT_BOTTOM);
}


TEST(HitGridSmallChipMovesOnly)
{
	// A layout built by hand: chips of 15, 19 and 20 pixels.
	CalGridLayout layout;
	layout.metrics = CalGridMetricsFor(11);
	layout.gutterWidth = 0;
	CalGridColumn column;
	column.date = CalDate(2026, 11, 10);
	column.left = 0;
	column.right = 99;
	layout.columns.push_back(column);
	CalGridChip chip;
	chip.event = 0;
	chip.column = 0;
	chip.startMinute = 150;
	chip.endMinute = 172;
	chip.continuesBefore = false;
	chip.continuesAfter = false;
	chip.slot = CalPackSlot();
	chip.frame.Set(0, 100, 97, 114);
	layout.chips.push_back(chip);
	chip.event = 1;
	chip.frame.Set(0, 200, 97, 218);
	layout.chips.push_back(chip);
	chip.event = 2;
	chip.frame.Set(0, 300, 97, 319);
	layout.chips.push_back(chip);

	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 100)).kind,
		CAL_GRID_HIT_EVENT);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 114)).kind,
		CAL_GRID_HIT_EVENT);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 200)).kind,
		CAL_GRID_HIT_EVENT);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 218)).kind,
		CAL_GRID_HIT_EVENT);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 300)).kind,
		CAL_GRID_HIT_EVENT_TOP);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 306)).kind,
		CAL_GRID_HIT_EVENT);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(10, 319)).kind,
		CAL_GRID_HIT_EVENT_BOTTOM);
}


TEST(HitGridLaterChipOnTop)
{
	// Two short events of one column in separate clusters overlap where
	// they are drawn 30 minutes high: the later one wins.
	CalFixedZone utc(0);
	CalDate tuesday(2026, 11, 10);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("first", utc, tuesday, 10, 0, 10, 5));
	events.push_back(timed_event("second", utc, tuesday, 10, 15, 10, 20));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)2);
	CHECK(layout.chips[0].frame == BRect(150, 400, 247, 419));
	CHECK(layout.chips[1].frame == BRect(150, 410, 247, 429));
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 405)).event, 0);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 412)).event, 1);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 419)).event, 1);
	CHECK_EQ(CalHitTestGrid(layout, BPoint(160, 425)).event, 1);
}


TEST(HitBand)
{
	// Monday to Wednesday in lane 0 (x 51..348, y 1..14), Tuesday in lane
	// 1 (x 151..248, y 16..29).
	CalFixedZone utc(0);
	CalDate monday(2026, 11, 9);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("mon-wed", monday, 3));
	events.push_back(all_day_event("tue", monday.AddDays(1), 1));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK(layout.bars[1].frame == BRect(151, 16, 248, 29));

	CalBandHit hit = CalHitTestBand(layout, BPoint(60, 5));
	CHECK_EQ(hit.kind, CAL_BAND_HIT_BAR);
	CHECK_EQ(hit.event, 0);
	CHECK_EQ(hit.bar, 0);
	CHECK_EQ(hit.lane, 0);
	CHECK_EQ(hit.column, 0);
	CHECK(hit.date == CalDate(2026, 11, 9));

	hit = CalHitTestBand(layout, BPoint(60, 0));
	CHECK_EQ(hit.kind, CAL_BAND_HIT_DAY);
	CHECK_EQ(hit.lane, 0);
	CHECK_EQ(CalHitTestBand(layout, BPoint(50, 5)).kind, CAL_BAND_HIT_DAY);
	CHECK_EQ(CalHitTestBand(layout, BPoint(348.9f, 5)).kind,
		CAL_BAND_HIT_BAR);
	CHECK_EQ(CalHitTestBand(layout, BPoint(349, 5)).kind, CAL_BAND_HIT_DAY);

	hit = CalHitTestBand(layout, BPoint(160, 20));
	CHECK_EQ(hit.kind, CAL_BAND_HIT_BAR);
	CHECK_EQ(hit.event, 1);
	CHECK_EQ(hit.lane, 1);
	CHECK_EQ(hit.column, 1);

	hit = CalHitTestBand(layout, BPoint(60, 20));
	CHECK_EQ(hit.kind, CAL_BAND_HIT_DAY);
	CHECK_EQ(hit.lane, 1);
	CHECK_EQ(hit.event, -1);

	CHECK_EQ(CalHitTestBand(layout, BPoint(60, 29.9f)).kind,
		CAL_BAND_HIT_DAY);
	CHECK_EQ(CalHitTestBand(layout, BPoint(60, 30)).kind, CAL_BAND_HIT_NONE);
	CHECK_EQ(CalHitTestBand(layout, BPoint(60, -1)).kind, CAL_BAND_HIT_NONE);
	CHECK_EQ(CalHitTestBand(layout, BPoint(40, 5)).kind, CAL_BAND_HIT_NONE);
}


TEST(HitMonth)
{
	// February 2026, Sunday first, cells of 100 x 120, capacity 5. Seven
	// timed events on Wednesday 11 (cell x 300..399, y 240..359): four
	// rows and "3 more" (y 340..358); a bar over 3 to 5 February (x
	// 201..498, y 140..158).
	CalFixedZone utc(0);
	CalDate busy(2026, 2, 11);
	std::vector<CalLayoutEvent> events;
	for (int32 i = 0; i < 7; i++) {
		BString uid;
		uid.SetToFormat("busy%d", (int)i);
		events.push_back(timed_event(uid.String(), utc, busy, 8 + i, 0,
			8 + i, 30));
	}
	events.push_back(all_day_event("bar", CalDate(2026, 2, 3), 3));
	CalMonthInput input;
	input.year = 2026;
	input.month = 2;
	input.firstWeekday = 0;
	input.frame.Set(0, 0, 699, 599);
	input.numberHeight = 20;
	input.rowHeight = 20;
	CalMonthLayout layout;
	CalLayoutMonth(input, utc, events, &layout);

	CalMonthHit hit = CalHitTestMonth(layout, BPoint(350, 345));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_MORE);
	CHECK(hit.date == busy);
	CHECK_EQ(hit.slot, 4);
	CHECK_EQ(hit.event, -1);

	hit = CalHitTestMonth(layout, BPoint(350, 265));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_ITEM);
	CHECK_EQ(hit.event, 0);
	CHECK_EQ(hit.slot, 0);
	CHECK_EQ(hit.cell, layout.CellIndex(busy));
	hit = CalHitTestMonth(layout, BPoint(350, 335));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_ITEM);
	CHECK_EQ(hit.event, 3);

	// The number line, and the one pixel row between two event rows.
	hit = CalHitTestMonth(layout, BPoint(350, 245));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_CELL);
	CHECK_EQ(hit.slot, -1);
	hit = CalHitTestMonth(layout, BPoint(350, 279));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_CELL);
	CHECK_EQ(hit.slot, 0);
	CHECK(hit.date == busy);

	// The bar over three cells, hit in its middle cell; the first pixel
	// column of its first cell, left of the bar.
	hit = CalHitTestMonth(layout, BPoint(350, 150));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_ITEM);
	CHECK_EQ(hit.event, 7);
	CHECK(hit.date == CalDate(2026, 2, 4));
	hit = CalHitTestMonth(layout, BPoint(200, 150));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_CELL);
	CHECK(hit.date == CalDate(2026, 2, 3));
	CHECK_EQ(hit.slot, 0);

	// An empty cell.
	hit = CalHitTestMonth(layout, BPoint(150, 200));
	CHECK_EQ(hit.kind, CAL_MONTH_HIT_CELL);
	CHECK(hit.date == CalDate(2026, 2, 2));
	CHECK_EQ(hit.slot, 3);
	CHECK_EQ(hit.item, -1);

	// Cell boundaries and outside.
	CHECK(CalHitTestMonth(layout, BPoint(99.9f, 10)).date
		== CalDate(2026, 1, 25));
	CHECK(CalHitTestMonth(layout, BPoint(100, 10)).date
		== CalDate(2026, 1, 26));
	CHECK(CalHitTestMonth(layout, BPoint(10, 119.9f)).date
		== CalDate(2026, 1, 25));
	CHECK(CalHitTestMonth(layout, BPoint(10, 120)).date
		== CalDate(2026, 2, 1));
	CHECK(CalHitTestMonth(layout, BPoint(699, 599)).date
		== CalDate(2026, 2, 28));
	CHECK_EQ(CalHitTestMonth(layout, BPoint(700, 10)).kind,
		CAL_MONTH_HIT_NONE);
	CHECK_EQ(CalHitTestMonth(layout, BPoint(-1, 10)).kind,
		CAL_MONTH_HIT_NONE);
	CHECK_EQ(CalHitTestMonth(layout, BPoint(10, 600)).kind,
		CAL_MONTH_HIT_NONE);
	CHECK_EQ(CalHitTestMonth(layout, BPoint(10, 600)).cell, -1);
}


TEST(HitMiniMonth)
{
	// November 2026, Monday first, in x 10..149, y 20..145: arrows 16
	// pixels wide in the title row (y 20..35), weekdays y 36..49, days
	// from y 50 in rows of 16 and columns of 20.
	CalMiniMonthInput input;
	input.year = 2026;
	input.month = 11;
	input.firstWeekday = 1;
	input.frame.Set(10, 20, 149, 145);
	input.fontHeight = 11;
	input.arrows = true;
	input.today = CalDate(2026, 11, 11);
	input.shadeFirst = input.shadeEnd = input.today;
	input.eventDays = NULL;
	CalMiniMonthLayout layout;
	CalLayoutMiniMonth(input, &layout);

	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(10, 20)).kind,
		CAL_MINI_HIT_PREVIOUS);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(25.9f, 35.9f)).kind,
		CAL_MINI_HIT_PREVIOUS);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(26, 25)).kind,
		CAL_MINI_HIT_TITLE);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(133.9f, 25)).kind,
		CAL_MINI_HIT_TITLE);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(134, 25)).kind,
		CAL_MINI_HIT_NEXT);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(149, 35)).kind,
		CAL_MINI_HIT_NEXT);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(80, 40)).kind,
		CAL_MINI_HIT_NONE);

	CalMiniHit hit = CalHitTestMiniMonth(layout, BPoint(15, 55));
	CHECK_EQ(hit.kind, CAL_MINI_HIT_DAY);
	CHECK_EQ(hit.cell, 0);
	CHECK(hit.date == CalDate(2026, 10, 26));
	CHECK(!hit.inMonth);
	hit = CalHitTestMiniMonth(layout, BPoint(130, 50));
	CHECK(hit.date == CalDate(2026, 11, 1));
	CHECK(hit.inMonth);
	hit = CalHitTestMiniMonth(layout, BPoint(129.9f, 65.9f));
	CHECK(hit.date == CalDate(2026, 10, 31));
	hit = CalHitTestMiniMonth(layout, BPoint(149, 145));
	CHECK_EQ(hit.cell, 41);
	CHECK(hit.date == CalDate(2026, 12, 6));
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(150, 145)).kind,
		CAL_MINI_HIT_NONE);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(149, 146)).kind,
		CAL_MINI_HIT_NONE);

	// Without arrows the whole title row is the title.
	input.arrows = false;
	CalLayoutMiniMonth(input, &layout);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(10, 20)).kind,
		CAL_MINI_HIT_TITLE);
	CHECK_EQ(CalHitTestMiniMonth(layout, BPoint(149, 35)).kind,
		CAL_MINI_HIT_TITLE);
}


TEST(HitYear)
{
	// 2026, Monday first, four columns: January in x 11..150, y 11..136
	// (title y 11..26, weekdays 27..40, days from 41), February from x
	// 162.
	CalYearInput input;
	input.year = 2026;
	input.firstWeekday = 1;
	input.width = 615;
	input.fontHeight = 11;
	input.today = CalDate(2026, 11, 11);
	input.eventDays = NULL;
	CalYearLayout layout;
	CalLayoutYear(input, &layout);

	CalYearHit hit = CalHitTestYear(layout, BPoint(20, 15));
	CHECK_EQ(hit.kind, CAL_MINI_HIT_TITLE);
	CHECK_EQ(hit.month, 1);

	// 1 January 2026 is a Thursday: column 3, x 71..90.
	hit = CalHitTestYear(layout, BPoint(75, 45));
	CHECK_EQ(hit.kind, CAL_MINI_HIT_DAY);
	CHECK_EQ(hit.month, 1);
	CHECK(hit.date == CalDate(2026, 1, 1));
	// 29 December 2025 in January's grid is not a hit.
	hit = CalHitTestYear(layout, BPoint(15, 45));
	CHECK_EQ(hit.kind, CAL_MINI_HIT_NONE);
	CHECK_EQ(hit.month, 0);
	// The weekday row and the gaps.
	CHECK_EQ(CalHitTestYear(layout, BPoint(75, 30)).kind, CAL_MINI_HIT_NONE);
	CHECK_EQ(CalHitTestYear(layout, BPoint(5, 5)).kind, CAL_MINI_HIT_NONE);
	CHECK_EQ(CalHitTestYear(layout, BPoint(155, 50)).kind,
		CAL_MINI_HIT_NONE);

	// February: 1 February 2026 is a Sunday, the last column of the first
	// row (x 282..301).
	hit = CalHitTestYear(layout, BPoint(290, 45));
	CHECK_EQ(hit.kind, CAL_MINI_HIT_DAY);
	CHECK_EQ(hit.month, 2);
	CHECK(hit.date == CalDate(2026, 2, 1));

	// December, the last month (x 464..603, y 285..410).
	hit = CalHitTestYear(layout, BPoint(470, 290));
	CHECK_EQ(hit.kind, CAL_MINI_HIT_TITLE);
	CHECK_EQ(hit.month, 12);
}
