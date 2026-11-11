/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MiniMonthLayout.h"

#include <math.h>

#include <algorithm>

#include "CalGridLayout.h"
#include "MonthLayout.h"


namespace {


float
title_height(float fontHeight)
{
	return ceilf(fontHeight * 1.4f);
}


float
weekday_height(float fontHeight)
{
	return ceilf(fontHeight * 1.2f);
}


}	// namespace


float
CalMiniMonthPreferredWidth(float fontHeight)
{
	return 7 * ceilf(fontHeight * 1.8f);
}


float
CalMiniMonthPreferredHeight(float fontHeight)
{
	return title_height(fontHeight) + weekday_height(fontHeight)
		+ kCalMiniMonthWeeks * ceilf(fontHeight * 1.4f);
}


void
CalLayoutMiniMonth(const CalMiniMonthInput& input,
	CalMiniMonthLayout* layout)
{
	const BRect& frame = input.frame;
	float width = frame.Width() + 1;
	float height = frame.Height() + 1;
	float titleHeight = std::min(title_height(input.fontHeight), height);
	float weekdayHeight = std::min(weekday_height(input.fontHeight),
		height - titleHeight);

	layout->year = input.year;
	layout->month = input.month;
	layout->frame = frame;
	layout->titleFrame.Set(frame.left, frame.top, frame.right,
		frame.top + std::max(titleHeight, 1.0f) - 1);
	layout->previousFrame = BRect();
	layout->nextFrame = BRect();
	if (input.arrows) {
		float side = std::min(titleHeight, floorf(width / 3));
		layout->previousFrame.Set(frame.left, frame.top,
			frame.left + side - 1, frame.top + titleHeight - 1);
		layout->nextFrame.Set(frame.right - side + 1, frame.top, frame.right,
			frame.top + titleHeight - 1);
	}

	float weekdayTop = frame.top + titleHeight;
	float daysTop = weekdayTop + weekdayHeight;
	float daysHeight = std::max(frame.bottom + 1 - daysTop,
		(float)kCalMiniMonthWeeks);
	for (int32 column = 0; column < 7; column++) {
		float left, right;
		CalSplitEdges(frame.left, width, column, 7, &left, &right);
		layout->weekdays[column] = (input.firstWeekday + column) % 7;
		layout->weekdayFrames[column].Set(left, weekdayTop, right,
			weekdayTop + std::max(weekdayHeight, 1.0f) - 1);
	}

	CalDate first = CalMonthGridStart(input.year, input.month,
		input.firstWeekday);
	for (int32 week = 0; week < kCalMiniMonthWeeks; week++) {
		float top, bottom;
		CalSplitEdges(daysTop, daysHeight, week, kCalMiniMonthWeeks, &top,
			&bottom);
		for (int32 column = 0; column < 7; column++) {
			CalMiniMonthCell& cell = layout->cells[week * 7 + column];
			float left, right;
			CalSplitEdges(frame.left, width, column, 7, &left, &right);
			cell.date = first.AddDays(week * 7 + column);
			cell.inMonth = cell.date.year == input.year
				&& cell.date.month == input.month;
			cell.today = cell.date == input.today;
			cell.shaded = cell.date >= input.shadeFirst
				&& cell.date < input.shadeEnd;
			cell.hasEvents = input.eventDays != NULL
				&& input.eventDays->count(cell.date.DayNumber()) != 0;
			cell.frame.Set(left, top, right, bottom);
		}
	}
}
