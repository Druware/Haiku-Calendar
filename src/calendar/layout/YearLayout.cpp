/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "YearLayout.h"

#include <math.h>

#include <algorithm>


void
CalLayoutYear(const CalYearInput& input, CalYearLayout* layout)
{
	float gap = ceilf(input.fontHeight);
	float minimumWidth = CalMiniMonthPreferredWidth(input.fontHeight);
	float monthHeight = CalMiniMonthPreferredHeight(input.fontHeight);

	int32 columns = kCalYearMaxColumns;
	while (columns > 1
		&& columns * minimumWidth + (columns + 1) * gap > input.width) {
		columns--;
	}
	int32 rows = (12 + columns - 1) / columns;
	float monthWidth = std::max(minimumWidth,
		floorf((input.width - (columns + 1) * gap) / columns));

	layout->year = input.year;
	layout->columns = columns;
	layout->rows = rows;
	layout->gap = gap;
	layout->height = rows * (monthHeight + gap) + gap;

	for (int32 month = 1; month <= 12; month++) {
		int32 row = (month - 1) / columns;
		int32 column = (month - 1) % columns;
		float left = gap + column * (monthWidth + gap);
		float top = gap + row * (monthHeight + gap);

		CalMiniMonthInput mini;
		mini.year = input.year;
		mini.month = month;
		mini.firstWeekday = input.firstWeekday;
		mini.frame.Set(left, top, left + monthWidth - 1,
			top + monthHeight - 1);
		mini.fontHeight = input.fontHeight;
		mini.arrows = false;
		mini.today = input.today;
		mini.shadeFirst = mini.shadeEnd = input.today;
		mini.eventDays = input.eventDays;
		CalLayoutMiniMonth(mini, &layout->months[month - 1]);
	}
}
