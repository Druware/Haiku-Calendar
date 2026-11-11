/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The day and week geometry (sections 2.2, 3.5 and 6.2 of
// docs/design/calendar-app.md, area calendar_layout).


#include "UnitTest.h"

#include <math.h>

#include "../../../src/calendar/layout/CalGridLayout.h"
#include "LayoutTestSupport.h"


namespace {


// The plain font height (ascent + descent + leading) the views measure is
// close to 1.2 times the point size for Haiku's default font; the metrics
// only depend on the height they are given.
float
font_height(float size)
{
	return ceilf(size * 1.2f);
}


// A week from Monday 9 November 2026: a 50 pixel gutter and seven 100
// pixel columns, font size 9 (hour height 40, lane height 15).
CalGridInput
week_input()
{
	CalGridInput input;
	input.firstDay = CalDate(2026, 11, 9);
	input.days = 7;
	input.width = 750;
	input.gutterWidth = 50;
	input.fontHeight = font_height(9);
	return input;
}


CalGridInput
day_input(const CalDate& day)
{
	CalGridInput input = week_input();
	input.firstDay = day;
	input.days = 1;
	input.width = 250;
	return input;
}


int32
count_chips_of(const CalGridLayout& layout, int32 event)
{
	int32 count = 0;
	for (size_t i = 0; i < layout.chips.size(); i++) {
		if (layout.chips[i].event == event)
			count++;
	}
	return count;
}


const CalGridChip*
chip_of(const CalGridLayout& layout, int32 event, int32 column)
{
	for (size_t i = 0; i < layout.chips.size(); i++) {
		if (layout.chips[i].event == event
			&& layout.chips[i].column == column) {
			return &layout.chips[i];
		}
	}
	return NULL;
}


const CalBandBar*
bar_of(const CalGridLayout& layout, int32 event)
{
	for (size_t i = 0; i < layout.bars.size(); i++) {
		if (layout.bars[i].event == event)
			return &layout.bars[i];
	}
	return NULL;
}


}	// namespace


TEST(GridMetricsAtFontSizes)
{
	CalGridMetrics small = CalGridMetricsFor(font_height(9));
	CHECK_EQ(font_height(9), 11.0f);
	CHECK_EQ(small.hourHeight, 40.0f);		// 3 x 11 = 33, at least 40
	CHECK_EQ(small.laneHeight, 15.0f);
	CHECK_EQ(small.minimumChipHeight, 20.0f);
	CHECK_EQ(small.gridHeight, 960.0f);

	CalGridMetrics large = CalGridMetricsFor(font_height(24));
	CHECK_EQ(font_height(24), 29.0f);
	CHECK_EQ(large.hourHeight, 87.0f);		// 3 x 29
	CHECK_EQ(large.laneHeight, 33.0f);
	CHECK_EQ(large.minimumChipHeight, 43.5f);
	CHECK_EQ(large.gridHeight, 24 * 87.0f);

	// A fractional font height rounds up to whole pixels.
	CalGridMetrics fractional = CalGridMetricsFor(14.2f);
	CHECK_EQ(fractional.hourHeight, 43.0f);
	CHECK_EQ(fractional.laneHeight, 19.0f);
}


TEST(GridColumnsTileTheWidth)
{
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> none;
	CalGridLayout layout;
	CalGridInput input = week_input();
	CalLayoutGrid(input, utc, none, &layout);
	CHECK_EQ(layout.columns.size(), (size_t)7);
	for (int32 i = 0; i < 7; i++) {
		CHECK(layout.columns[i].date == CalDate(2026, 11, 9 + i));
		CHECK_EQ(layout.columns[i].left, 50.0f + 100 * i);
		CHECK_EQ(layout.columns[i].right, 149.0f + 100 * i);
	}

	// An odd width: no gap, no overlap, from the gutter to the last pixel.
	input.width = 50 + 703;
	CalLayoutGrid(input, utc, none, &layout);
	CHECK_EQ(layout.columns[0].left, 50.0f);
	for (int32 i = 1; i < 7; i++)
		CHECK_EQ(layout.columns[i].left, layout.columns[i - 1].right + 1);
	CHECK_EQ(layout.columns[6].right, 752.0f);

	// Narrower than the columns: each still one pixel wide.
	input.width = 10;
	CalLayoutGrid(input, utc, none, &layout);
	for (int32 i = 0; i < 7; i++)
		CHECK(layout.columns[i].right >= layout.columns[i].left);

	// The day view: one column.
	CalLayoutGrid(day_input(CalDate(2026, 11, 10)), utc, none, &layout);
	CHECK_EQ(layout.columns.size(), (size_t)1);
	CHECK_EQ(layout.columns[0].left, 50.0f);
	CHECK_EQ(layout.columns[0].right, 249.0f);
}


TEST(GridCoordinateHelpers)
{
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> none;
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, none, &layout);
	CHECK_EQ(layout.YForMinute(0), 0.0f);
	CHECK_EQ(layout.YForMinute(90), 60.0f);
	CHECK_EQ(layout.MinuteForY(60), 90.0f);
	CHECK_EQ(layout.YForMinute(kCalMinutesPerDay), layout.metrics.gridHeight);
	CHECK_EQ(layout.ColumnAt(49), -1);
	CHECK_EQ(layout.ColumnAt(49.5f), -1);
	CHECK_EQ(layout.ColumnAt(50), 0);
	CHECK_EQ(layout.ColumnAt(149), 0);
	CHECK_EQ(layout.ColumnAt(149.5f), 0);
	CHECK_EQ(layout.ColumnAt(150), 1);
	CHECK_EQ(layout.ColumnAt(749), 6);
	CHECK_EQ(layout.ColumnAt(750), -1);
}


TEST(GridChipFrames)
{
	CalFixedZone utc(0);
	CalDate tuesday(2026, 11, 10);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("a", utc, tuesday, 9, 0, 10, 0));
	events.push_back(timed_event("b", utc, tuesday, 9, 30, 10, 30));
	events.push_back(timed_event("alone", utc, tuesday, 14, 0, 15, 0));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)3);

	// Column 1 is x 150 .. 249. a and b share it, each half minus the
	// 2 pixel gap; alone has the whole width.
	const CalGridChip* a = chip_of(layout, 0, 1);
	const CalGridChip* b = chip_of(layout, 1, 1);
	const CalGridChip* alone = chip_of(layout, 2, 1);
	CHECK(a != NULL && b != NULL && alone != NULL);
	CHECK(a->frame == BRect(150, 360, 197, 399));
	CHECK(b->frame == BRect(200, 380, 247, 419));
	CHECK(alone->frame == BRect(150, 560, 247, 599));
	CHECK_EQ(a->slot.columns, 2);
	CHECK_EQ(alone->slot.columns, 1);
	CHECK_EQ(a->startMinute, 540);
	CHECK_EQ(a->endMinute, 600);
	CHECK(!a->continuesBefore && !a->continuesAfter);

	// Drawing order: by column, then start.
	CHECK_EQ(layout.chips[0].event, 0);
	CHECK_EQ(layout.chips[1].event, 1);
	CHECK_EQ(layout.chips[2].event, 2);
}


TEST(GridChipOrderAcrossColumns)
{
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("late", utc, CalDate(2026, 11, 12), 8, 0,
		9, 0));
	events.push_back(timed_event("early", utc, CalDate(2026, 11, 9), 16, 0,
		17, 0));
	events.push_back(timed_event("mid", utc, CalDate(2026, 11, 12), 7, 0,
		8, 0));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)3);
	CHECK_EQ(layout.chips[0].event, 1);
	CHECK_EQ(layout.chips[1].event, 2);
	CHECK_EQ(layout.chips[2].event, 0);
	CHECK_EQ(layout.chips[0].column, 0);
	CHECK_EQ(layout.chips[2].column, 3);
}


TEST(GridMinimumChipHeight)
{
	CalFixedZone utc(0);
	CalDate tuesday(2026, 11, 10);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("short", utc, tuesday, 10, 0, 10, 10));
	events.push_back(timed_event("zero", utc, tuesday, 12, 0, 12, 0));
	events.push_back(timed_event("night", utc, tuesday, 23, 50, 23, 55));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);

	// Drawn 30 minutes high (20 pixels at 40 per hour), packed as at least
	// 15 minutes.
	const CalGridChip* shortChip = chip_of(layout, 0, 1);
	CHECK(shortChip != NULL);
	CHECK(shortChip->frame == BRect(150, 400, 247, 419));
	CHECK_EQ(shortChip->slot.endMinute, 615);
	CHECK_EQ(shortChip->endMinute, 610);

	const CalGridChip* zero = chip_of(layout, 1, 1);
	CHECK(zero != NULL);
	CHECK_EQ(zero->frame.Height() + 1, layout.metrics.minimumChipHeight);

	// At the end of the day the chip moves up to stay 30 minutes high.
	const CalGridChip* night = chip_of(layout, 2, 1);
	CHECK(night != NULL);
	CHECK(night->frame == BRect(150, 940, 247, 959));

	// The same at font size 24 (hour height 87).
	CalGridInput large = week_input();
	large.fontHeight = font_height(24);
	CalLayoutGrid(large, utc, events, &layout);
	shortChip = chip_of(layout, 0, 1);
	CHECK(shortChip != NULL);
	CHECK_EQ(shortChip->frame.top, 870.0f);
	CHECK_EQ(shortChip->frame.bottom, floorf(10.5f * 87) - 1);
}


TEST(GridMidnightSplit)
{
	CalFixedZone utc(0);
	CalDate tuesday(2026, 11, 10);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("overnight", utc, tuesday, 22, 0,
		tuesday.AddDays(1), 2, 0));
	events.push_back(timed_event("to-midnight", utc, tuesday.AddDays(2), 22,
		0, tuesday.AddDays(3), 0, 0));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);

	CHECK_EQ(count_chips_of(layout, 0), 2);
	const CalGridChip* evening = chip_of(layout, 0, 1);
	const CalGridChip* morning = chip_of(layout, 0, 2);
	CHECK(evening != NULL && morning != NULL);
	CHECK_EQ(evening->startMinute, 22 * 60);
	CHECK_EQ(evening->endMinute, kCalMinutesPerDay);
	CHECK(!evening->continuesBefore && evening->continuesAfter);
	CHECK(evening->frame == BRect(150, 880, 247, 959));
	CHECK_EQ(morning->startMinute, 0);
	CHECK_EQ(morning->endMinute, 120);
	CHECK(morning->continuesBefore && !morning->continuesAfter);
	CHECK(morning->frame == BRect(250, 0, 347, 79));

	// Ending exactly at midnight is one chip that does not continue.
	CHECK_EQ(count_chips_of(layout, 1), 1);
	const CalGridChip* toMidnight = chip_of(layout, 1, 3);
	CHECK(toMidnight != NULL);
	CHECK_EQ(toMidnight->endMinute, kCalMinutesPerDay);
	CHECK(!toMidnight->continuesAfter);

	// The day view of Wednesday holds only the morning part.
	CalLayoutGrid(day_input(tuesday.AddDays(1)), utc, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)1);
	CHECK_EQ(layout.chips[0].event, 0);
	CHECK(layout.chips[0].continuesBefore);
	CHECK_EQ(layout.chips[0].column, 0);
}


TEST(GridEventsOutsideTheDays)
{
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("before", utc, CalDate(2026, 11, 8), 9, 0,
		10, 0));
	events.push_back(timed_event("after", utc, CalDate(2026, 11, 16), 0, 0,
		1, 0));
	events.push_back(all_day_event("old", CalDate(2026, 11, 1), 8));
	events.push_back(timed_event("sunday-night", utc, CalDate(2026, 11, 8),
		23, 0, CalDate(2026, 11, 9), 0, 0));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)0);
	CHECK_EQ(layout.bars.size(), (size_t)0);
	CHECK_EQ(layout.lanes, 0);
	CHECK_EQ(layout.visibleLanes, 1);
	CHECK_EQ(layout.hiddenBars, 0);
	CHECK_EQ(layout.bandHeight, 15.0f);
	CHECK_EQ(layout.bandContentHeight, 15.0f);
}


TEST(GridAllDayBandLanes)
{
	CalFixedZone utc(0);
	CalDate monday(2026, 11, 9);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("mon-wed", monday, 3));			// 0
	events.push_back(all_day_event("prev", monday.AddDays(-3), 4));	// 1
	events.push_back(all_day_event("tue", monday.AddDays(1), 1));		// 2
	events.push_back(timed_event("long-timed", utc, monday.AddDays(2), 8, 0,
		monday.AddDays(3), 9, 0));										// 3
	events.push_back(all_day_event("thu-sun", monday.AddDays(3), 4));	// 4
	events.push_back(all_day_event("sat-on", monday.AddDays(5), 4));	// 5
	events.push_back(timed_event("timed", utc, monday, 9, 0, 10, 0));	// 6
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);

	CHECK_EQ(layout.bars.size(), (size_t)6);
	CHECK_EQ(layout.chips.size(), (size_t)1);
	CHECK_EQ(layout.chips[0].event, 6);
	CHECK_EQ(layout.lanes, 2);
	CHECK_EQ(layout.visibleLanes, 2);
	CHECK_EQ(layout.hiddenBars, 0);
	CHECK_EQ(layout.bandHeight, 30.0f);

	// Sorted by first day, longer first, then key; first fit.
	CHECK_EQ(layout.bars[0].event, 0);
	CHECK_EQ(layout.bars[1].event, 1);

	const CalBandBar* monWed = bar_of(layout, 0);
	CHECK_EQ(monWed->lane, 0);
	CHECK_EQ(monWed->firstColumn, 0);
	CHECK_EQ(monWed->lastColumn, 2);
	CHECK(!monWed->startsBefore && !monWed->endsAfter);
	CHECK(monWed->frame == BRect(51, 1, 348, 14));

	const CalBandBar* previous = bar_of(layout, 1);
	CHECK_EQ(previous->lane, 1);
	CHECK_EQ(previous->firstColumn, 0);
	CHECK_EQ(previous->lastColumn, 0);
	CHECK(previous->startsBefore && !previous->endsAfter);
	CHECK(previous->frame == BRect(51, 16, 148, 29));

	CHECK_EQ(bar_of(layout, 2)->lane, 1);
	const CalBandBar* longTimed = bar_of(layout, 3);
	CHECK_EQ(longTimed->lane, 1);
	CHECK_EQ(longTimed->firstColumn, 2);
	CHECK_EQ(longTimed->lastColumn, 3);
	CHECK_EQ(bar_of(layout, 4)->lane, 0);
	CHECK_EQ(bar_of(layout, 4)->lastColumn, 6);
	CHECK(!bar_of(layout, 4)->endsAfter);
	const CalBandBar* saturday = bar_of(layout, 5);
	CHECK_EQ(saturday->lane, 1);
	CHECK_EQ(saturday->firstColumn, 5);
	CHECK_EQ(saturday->lastColumn, 6);
	CHECK(!saturday->startsBefore && saturday->endsAfter);
}


TEST(GridAllDayBandOverflow)
{
	CalFixedZone utc(0);
	CalDate wednesday(2026, 11, 11);
	std::vector<CalLayoutEvent> events;
	const char* uids[] = { "a", "b", "c", "d", "e", "f" };
	for (int32 i = 0; i < 6; i++)
		events.push_back(all_day_event(uids[i], wednesday, 1));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.lanes, 6);
	CHECK_EQ(layout.visibleLanes, kCalBandVisibleLanes);
	CHECK_EQ(layout.hiddenBars, 2);
	CHECK_EQ(layout.bandHeight, 4 * 15.0f);
	CHECK_EQ(layout.bandContentHeight, 6 * 15.0f);
	for (int32 i = 0; i < 6; i++) {
		CHECK_EQ(layout.bars[i].lane, i);
		CHECK_EQ(layout.bars[i].event, i);
	}

	// Exactly four lanes: nothing hidden.
	events.resize(4);
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.visibleLanes, 4);
	CHECK_EQ(layout.hiddenBars, 0);
}


TEST(GridAllDayIsNeverConverted)
{
	// The UTC fields give the day in every zone (section 3.5).
	CalDate tuesday(2026, 11, 10);
	std::vector<CalLayoutEvent> events;
	events.push_back(all_day_event("holiday", tuesday, 1));
	CalFixedZone west(-8 * 3600);
	CalFixedZone east(9 * 3600);
	CalGridLayout layout;
	CalLayoutGrid(week_input(), west, events, &layout);
	CHECK_EQ(layout.bars.size(), (size_t)1);
	CHECK_EQ(layout.bars[0].firstColumn, 1);
	CHECK_EQ(layout.bars[0].lastColumn, 1);
	CalLayoutGrid(week_input(), east, events, &layout);
	CHECK_EQ(layout.bars[0].firstColumn, 1);
	CHECK_EQ(layout.bars[0].lastColumn, 1);

	// A timed event is converted: 23:00 on Tuesday in UTC-8 is Wednesday
	// 07:00 UTC and is drawn on Tuesday at 23:00.
	events.clear();
	events.push_back(timed_event("late", west, tuesday, 23, 0, 23, 30));
	CalLayoutGrid(week_input(), west, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)1);
	CHECK_EQ(layout.chips[0].column, 1);
	CHECK_EQ(layout.chips[0].startMinute, 23 * 60);
}


TEST(GridDaylightSavingDays)
{
	CalKitZone zone("America/Los_Angeles");
	CHECK_EQ(zone.InitCheck(), B_OK);

	// 1 November 2026 has 25 hours; the grid is still 24 rows by wall
	// clock and an event is placed by its local times.
	CalDate fallBack(2026, 11, 1);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("nine", zone, fallBack, 9, 0, 10, 0));
	events.push_back(timed_event("over-change", zone, fallBack, 0, 30, 3,
		0));
	CalGridLayout layout;
	CalLayoutGrid(day_input(fallBack), zone, events, &layout);
	CHECK_EQ(layout.metrics.gridHeight, 960.0f);
	CHECK_EQ(events[1].end - events[1].start, (int64)(3 * 3600 + 1800));
	const CalGridChip* nine = chip_of(layout, 0, 0);
	const CalGridChip* over = chip_of(layout, 1, 0);
	CHECK(nine != NULL && over != NULL);
	CHECK_EQ(nine->startMinute, 9 * 60);
	CHECK_EQ(nine->frame.top, 360.0f);
	CHECK_EQ(over->startMinute, 30);
	CHECK_EQ(over->endMinute, 180);

	// 8 March 2026 skips 02:00-03:00: an event "at 02:30" reads with the
	// offset before the change and is drawn at 03:30.
	CalDate springForward(2026, 3, 8);
	events.clear();
	events.push_back(timed_event("skipped", zone, springForward, 2, 30, 4,
		0));
	CalLayoutGrid(day_input(springForward), zone, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)1);
	CHECK_EQ(layout.chips[0].startMinute, 3 * 60 + 30);
	CHECK_EQ(layout.chips[0].endMinute, 4 * 60);
}


TEST(GridLayoutIsRepeatable)
{
	// A layout object is reused across calls: nothing is left over.
	CalFixedZone utc(0);
	std::vector<CalLayoutEvent> events;
	events.push_back(timed_event("a", utc, CalDate(2026, 11, 10), 9, 0, 10,
		0));
	events.push_back(all_day_event("b", CalDate(2026, 11, 10), 1));
	CalGridLayout layout;
	CalLayoutGrid(week_input(), utc, events, &layout);
	CalLayoutGrid(week_input(), utc, events, &layout);
	CHECK_EQ(layout.chips.size(), (size_t)1);
	CHECK_EQ(layout.bars.size(), (size_t)1);
	CHECK_EQ(layout.columns.size(), (size_t)7);
}
