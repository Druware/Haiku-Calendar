/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The mini month and the year view geometry (sections 2.4, 2.5 and 6.4 of
// docs/design/calendar-app.md, area calendar_layout).


#include "UnitTest.h"

#include "../../../src/calendar/layout/MonthLayout.h"
#include "../../../src/calendar/layout/YearLayout.h"


namespace {


// Font height 11: a preferred size of 140 x 126 (cells of 20 x 16, a
// title row of 16 and a weekday row of 14).
CalMiniMonthInput
mini_input(int32 year, int32 month, int32 firstWeekday,
	const CalDaySet* eventDays = NULL)
{
	CalMiniMonthInput input;
	input.year = year;
	input.month = month;
	input.firstWeekday = firstWeekday;
	input.frame.Set(10, 20, 149, 145);
	input.fontHeight = 11;
	input.arrows = true;
	input.today = CalDate(2026, 11, 11);
	input.shadeFirst = CalDate(2026, 11, 9);
	input.shadeEnd = CalDate(2026, 11, 16);
	input.eventDays = eventDays;
	return input;
}


bool
frames_intersect(const BRect& a, const BRect& b)
{
	return a.left <= b.right && b.left <= a.right && a.top <= b.bottom
		&& b.top <= a.bottom;
}


}	// namespace


TEST(MiniMonthPreferredSize)
{
	CHECK_EQ(CalMiniMonthPreferredWidth(11), 140.0f);
	CHECK_EQ(CalMiniMonthPreferredHeight(11), 126.0f);
	CHECK_EQ(CalMiniMonthPreferredWidth(29), 7 * 53.0f);
	CHECK_EQ(CalMiniMonthPreferredHeight(29), 41.0f + 35 + 6 * 41);
}


TEST(MiniMonthAlwaysSixRows)
{
	// February 2026 needs five rows in the month view; the mini month
	// still has six, from the same first day.
	CalMiniMonthLayout layout;
	CalLayoutMiniMonth(mini_input(2026, 2, 0), &layout);
	CHECK(layout.cells[0].date == CalMonthGridStart(2026, 2, 0));
	CHECK(layout.cells[41].date == CalDate(2026, 3, 7));
	int32 inMonth = 0;
	for (int32 i = 0; i < 42; i++) {
		if (layout.cells[i].inMonth)
			inMonth++;
		if (i > 0) {
			CHECK_EQ(CalDate::DaysBetween(layout.cells[i - 1].date,
				layout.cells[i].date), (int64)1);
		}
	}
	CHECK_EQ(inMonth, 28);

	// Every month of 2026 for both first weekdays: six rows, the month's
	// days all inside.
	for (int32 firstWeekday = 0; firstWeekday <= 1; firstWeekday++) {
		for (int32 month = 1; month <= 12; month++) {
			CalLayoutMiniMonth(mini_input(2026, month, firstWeekday),
				&layout);
			inMonth = 0;
			for (int32 i = 0; i < 42; i++)
				inMonth += layout.cells[i].inMonth ? 1 : 0;
			CHECK_EQ(inMonth, CalDate::DaysInMonth(2026, month));
			CHECK_EQ(layout.cells[0].date.Weekday(), firstWeekday);
			CHECK_EQ(layout.weekdays[0], firstWeekday);
		}
	}
}


TEST(MiniMonthFramesAndFlags)
{
	CalDaySet eventDays;
	eventDays.insert(CalDate(2026, 11, 3).DayNumber());
	eventDays.insert(CalDate(2026, 10, 30).DayNumber());
	eventDays.insert(CalDate(2026, 12, 1).DayNumber());
	CalMiniMonthLayout layout;
	CalLayoutMiniMonth(mini_input(2026, 11, 1, &eventDays), &layout);
	CHECK_EQ(layout.year, 2026);
	CHECK_EQ(layout.month, 11);

	CHECK(layout.titleFrame == BRect(10, 20, 149, 35));
	CHECK(layout.previousFrame == BRect(10, 20, 25, 35));
	CHECK(layout.nextFrame == BRect(134, 20, 149, 35));
	CHECK(layout.weekdayFrames[0] == BRect(10, 36, 29, 49));
	CHECK(layout.weekdayFrames[6] == BRect(130, 36, 149, 49));
	const int32 kMondayFirst[7] = { 1, 2, 3, 4, 5, 6, 0 };
	for (int32 i = 0; i < 7; i++)
		CHECK_EQ(layout.weekdays[i], kMondayFirst[i]);

	CHECK(layout.cells[0].frame == BRect(10, 50, 29, 65));
	CHECK(layout.cells[41].frame == BRect(130, 130, 149, 145));
	for (int32 week = 0; week < 6; week++) {
		for (int32 column = 1; column < 7; column++) {
			CHECK_EQ(layout.cells[week * 7 + column].frame.left,
				layout.cells[week * 7 + column - 1].frame.right + 1);
		}
	}

	// Monday first: 26 October to 6 December.
	CHECK(layout.cells[0].date == CalDate(2026, 10, 26));
	CHECK(!layout.cells[0].inMonth);
	CHECK(layout.cells[6].date == CalDate(2026, 11, 1));
	CHECK(layout.cells[6].inMonth);
	CHECK(layout.cells[41].date == CalDate(2026, 12, 6));

	for (int32 i = 0; i < 42; i++) {
		const CalMiniMonthCell& cell = layout.cells[i];
		CHECK_EQ(cell.today, cell.date == CalDate(2026, 11, 11));
		CHECK_EQ(cell.shaded, i >= 14 && i <= 20);
		bool marked = cell.date == CalDate(2026, 11, 3)
			|| cell.date == CalDate(2026, 10, 30)
			|| cell.date == CalDate(2026, 12, 1);
		CHECK_EQ(cell.hasEvents, marked);
	}

	// No arrows, no shading, no event days.
	CalMiniMonthInput plain = mini_input(2026, 11, 1);
	plain.arrows = false;
	plain.shadeEnd = plain.shadeFirst;
	CalLayoutMiniMonth(plain, &layout);
	CHECK(!layout.previousFrame.IsValid());
	CHECK(!layout.nextFrame.IsValid());
	for (int32 i = 0; i < 42; i++) {
		CHECK(!layout.cells[i].shaded);
		CHECK(!layout.cells[i].hasEvents);
	}
}


TEST(YearColumnsFollowTheWidth)
{
	CalYearInput input;
	input.year = 2026;
	input.firstWeekday = 1;
	input.fontHeight = 11;
	input.today = CalDate(2026, 11, 11);
	input.eventDays = NULL;
	CalYearLayout layout;

	// Four months of 140 and five gaps of 11 need 615 pixels.
	input.width = 615;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.columns, 4);
	CHECK_EQ(layout.rows, 3);
	CHECK_EQ(layout.gap, 11.0f);
	CHECK_EQ(layout.height, 3 * (126.0f + 11) + 11);
	CHECK(layout.months[0].frame == BRect(11, 11, 150, 136));
	CHECK(layout.months[1].frame == BRect(162, 11, 301, 136));
	CHECK(layout.months[4].frame == BRect(11, 148, 150, 273));
	CHECK(layout.months[11].frame == BRect(464, 285, 603, 410));

	input.width = 614;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.columns, 3);
	CHECK_EQ(layout.rows, 4);
	CHECK_EQ(layout.months[0].frame.Width() + 1, 190.0f);

	input.width = 313;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.columns, 2);
	CHECK_EQ(layout.rows, 6);

	input.width = 300;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.columns, 1);
	CHECK_EQ(layout.rows, 12);
	CHECK_EQ(layout.height, 12 * (126.0f + 11) + 11);

	// Narrower than one month: one column at the preferred width.
	input.width = 100;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.columns, 1);
	CHECK_EQ(layout.months[0].frame.Width() + 1, 140.0f);

	// Wide: still four columns, the months share the width.
	input.width = 2000;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.columns, kCalYearMaxColumns);
	CHECK_EQ(layout.months[0].frame.Width() + 1, 486.0f);
}


TEST(YearMonthsInOrderWithoutOverlap)
{
	CalDaySet eventDays;
	eventDays.insert(CalDate(2026, 7, 4).DayNumber());
	CalYearInput input;
	input.year = 2026;
	input.firstWeekday = 0;
	input.width = 900;
	input.fontHeight = 11;
	input.today = CalDate(2026, 11, 11);
	input.eventDays = &eventDays;
	CalYearLayout layout;
	CalLayoutYear(input, &layout);
	CHECK_EQ(layout.year, 2026);
	for (int32 i = 0; i < 12; i++) {
		const CalMiniMonthLayout& month = layout.months[i];
		CHECK_EQ(month.year, 2026);
		CHECK_EQ(month.month, i + 1);
		CHECK(!month.previousFrame.IsValid());
		CHECK(!month.nextFrame.IsValid());
		CHECK(month.cells[0].date == CalMonthGridStart(2026, i + 1, 0));
		for (int32 j = i + 1; j < 12; j++)
			CHECK(!frames_intersect(month.frame, layout.months[j].frame));
		CHECK(month.frame.bottom < layout.height);
	}

	// The day dot and today in their months.
	const CalMiniMonthLayout& july = layout.months[6];
	int32 dots = 0;
	for (int32 i = 0; i < 42; i++) {
		if (july.cells[i].hasEvents) {
			CHECK(july.cells[i].date == CalDate(2026, 7, 4));
			dots++;
		}
	}
	CHECK_EQ(dots, 1);
	const CalMiniMonthLayout& november = layout.months[10];
	int32 todays = 0;
	for (int32 i = 0; i < 42; i++) {
		if (november.cells[i].today) {
			CHECK(november.cells[i].inMonth);
			todays++;
		}
		CHECK(!november.cells[i].shaded);
	}
	CHECK_EQ(todays, 1);
}
