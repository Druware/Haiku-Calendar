/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MonthLayout.h"

#include <math.h>

#include <algorithm>

#include "CalGridLayout.h"


CalDate
CalMonthGridStart(int32 year, int32 month, int32 firstWeekday)
{
	CalDate first(year, month, 1);
	CalDate start = CalWeekStart(first, firstWeekday);
	if (start == first)
		start = first.AddDays(-7);
	return start;
}


int32
CalMonthGridWeeks(int32 year, int32 month, int32 firstWeekday)
{
	CalDate first(year, month, 1);
	int64 days = CalDate::DaysBetween(
		CalMonthGridStart(year, month, firstWeekday), first)
		+ CalDate::DaysInMonth(year, month);
	return (int32)((days + 6) / 7);
}


int32
CalMonthLayout::CellIndex(const CalDate& date) const
{
	int64 index = CalDate::DaysBetween(firstDay, date);
	if (index < 0 || index >= (int64)cells.size())
		return -1;
	return (int32)index;
}


namespace {


struct EventDays {
	CalDate		first;
	CalDate		last;
	bool		spanning;
};


struct BarEntry {
	int32		event;
	int32		first;
	int32		last;
	int32		lane;
	const CalKey* key;
};


bool
bar_order(const BarEntry& a, const BarEntry& b)
{
	if (a.first != b.first)
		return a.first < b.first;
	if (a.last - a.first != b.last - b.first)
		return a.last - a.first > b.last - b.first;
	int order = CalLayoutKeyCompare(*a.key, *b.key);
	if (order != 0)
		return order < 0;
	return a.event < b.event;
}


struct TimedEntry {
	int32		event;
	int64		start;
	const CalKey* key;
};


bool
timed_order(const TimedEntry& a, const TimedEntry& b)
{
	if (a.start != b.start)
		return a.start < b.start;
	int order = CalLayoutKeyCompare(*a.key, *b.key);
	if (order != 0)
		return order < 0;
	return a.event < b.event;
}


BRect
slot_frame(const CalMonthInput& input, const CalMonthCell& firstCell,
	const CalMonthCell& lastCell, int32 slot)
{
	float base = firstCell.frame.top + input.numberHeight;
	float top = floorf(base + slot * input.rowHeight);
	float bottom = floorf(base + (slot + 1) * input.rowHeight) - 2;
	if (bottom < top)
		bottom = top;
	return BRect(firstCell.frame.left + 1, top, lastCell.frame.right - 1,
		bottom);
}


}	// namespace


void
CalLayoutMonth(const CalMonthInput& input, const CalZone& zone,
	const std::vector<CalLayoutEvent>& events, CalMonthLayout* layout)
{
	layout->firstDay = CalMonthGridStart(input.year, input.month,
		input.firstWeekday);
	layout->weeks = CalMonthGridWeeks(input.year, input.month,
		input.firstWeekday);
	layout->numberHeight = input.numberHeight;
	layout->rowHeight = input.rowHeight;
	layout->cells.clear();
	layout->items.clear();

	float width = input.frame.Width() + 1;
	float height = input.frame.Height() + 1;
	for (int32 week = 0; week < layout->weeks; week++) {
		float top, bottom;
		CalSplitEdges(input.frame.top, height, week, layout->weeks, &top,
			&bottom);
		for (int32 column = 0; column < 7; column++) {
			CalMonthCell cell;
			cell.date = layout->firstDay.AddDays(week * 7 + column);
			cell.inMonth = cell.date.month == input.month
				&& cell.date.year == input.year;
			cell.week = week;
			cell.column = column;
			float left, right;
			CalSplitEdges(input.frame.left, width, column, 7, &left, &right);
			cell.frame.Set(left, top, right, bottom);
			cell.capacity = 0;
			if (input.rowHeight > 0) {
				cell.capacity = (int32)floorf((bottom - top + 1
					- input.numberHeight) / input.rowHeight);
				cell.capacity = std::max((int32)0, cell.capacity);
			}
			cell.hidden = 0;
			cell.hasMore = false;
			layout->cells.push_back(cell);
		}
	}

	std::vector<EventDays> eventDays(events.size());
	for (size_t i = 0; i < events.size(); i++) {
		CalEventDays(zone, events[i].start, events[i].end, events[i].allDay,
			&eventDays[i].first, &eventDays[i].last);
		eventDays[i].spanning = CalIsSpanningEvent(events[i]);
	}

	for (int32 week = 0; week < layout->weeks; week++) {
		CalDate rowFirst = layout->firstDay.AddDays(week * 7);
		CalDate rowLast = rowFirst.AddDays(6);
		std::vector<BarEntry> bars;
		std::vector<std::vector<TimedEntry> > timed(7);
		for (size_t i = 0; i < events.size(); i++) {
			const EventDays& days = eventDays[i];
			if (days.last < rowFirst || days.first > rowLast)
				continue;
			int32 first = (int32)std::max((int64)0,
				CalDate::DaysBetween(rowFirst, days.first));
			int32 last = (int32)std::min((int64)6,
				CalDate::DaysBetween(rowFirst, days.last));
			if (days.spanning) {
				BarEntry bar = { (int32)i, first, last, 0, &events[i].key };
				bars.push_back(bar);
				continue;
			}
			for (int32 column = first; column <= last; column++) {
				TimedEntry entry = { (int32)i, events[i].start,
					&events[i].key };
				timed[column].push_back(entry);
			}
		}

		std::sort(bars.begin(), bars.end(), bar_order);
		std::vector<int32> laneEnds;
		int32 barTop[7] = { 0, 0, 0, 0, 0, 0, 0 };
		for (size_t i = 0; i < bars.size(); i++) {
			size_t lane = 0;
			while (lane < laneEnds.size() && laneEnds[lane] >= bars[i].first)
				lane++;
			if (lane == laneEnds.size())
				laneEnds.push_back(bars[i].last);
			else
				laneEnds[lane] = bars[i].last;
			bars[i].lane = (int32)lane;
			for (int32 column = bars[i].first; column <= bars[i].last;
					column++) {
				barTop[column] = std::max(barTop[column], (int32)lane + 1);
			}
		}

		// The rows shown in each day: all of them when they fit, else
		// capacity - 1 and the "N more" row.
		int32 limit[7];
		for (int32 column = 0; column < 7; column++) {
			std::sort(timed[column].begin(), timed[column].end(),
				timed_order);
			CalMonthCell& cell = layout->cells[week * 7 + column];
			int32 used = barTop[column] + (int32)timed[column].size();
			limit[column] = used > cell.capacity
				? std::max((int32)0, cell.capacity - 1) : cell.capacity;
		}
		for (size_t i = 0; i < bars.size(); i++) {
			for (int32 column = bars[i].first; column <= bars[i].last;
					column++) {
				if (bars[i].lane >= limit[column])
					layout->cells[week * 7 + column].hidden++;
			}
		}
		for (int32 column = 0; column < 7; column++) {
			CalMonthCell& cell = layout->cells[week * 7 + column];
			for (size_t i = 0; i < timed[column].size(); i++) {
				if (barTop[column] + (int32)i >= limit[column])
					cell.hidden++;
			}
			if (cell.hidden > 0 && cell.capacity >= 1) {
				cell.hasMore = true;
				cell.moreFrame = slot_frame(input, cell, cell,
					cell.capacity - 1);
			}
		}

		// The bars, cut into the runs of days on which their lane shows.
		for (size_t i = 0; i < bars.size(); i++) {
			const BarEntry& bar = bars[i];
			const EventDays& days = eventDays[bar.event];
			int32 column = bar.first;
			while (column <= bar.last) {
				if (bar.lane >= limit[column]) {
					column++;
					continue;
				}
				int32 runEnd = column;
				while (runEnd + 1 <= bar.last && bar.lane < limit[runEnd + 1])
					runEnd++;
				CalMonthItem item;
				item.kind = CAL_MONTH_BAR;
				item.event = bar.event;
				item.week = week;
				item.firstColumn = column;
				item.lastColumn = runEnd;
				item.slot = bar.lane;
				item.startsBefore = days.first < rowFirst.AddDays(column);
				item.endsAfter = days.last > rowFirst.AddDays(runEnd);
				item.frame = slot_frame(input,
					layout->cells[week * 7 + column],
					layout->cells[week * 7 + runEnd], bar.lane);
				layout->items.push_back(item);
				column = runEnd + 1;
			}
		}

		for (int32 column = 0; column < 7; column++) {
			const CalMonthCell& cell = layout->cells[week * 7 + column];
			CalDate date = rowFirst.AddDays(column);
			for (size_t i = 0; i < timed[column].size(); i++) {
				int32 slot = barTop[column] + (int32)i;
				if (slot >= limit[column])
					break;
				const EventDays& days = eventDays[timed[column][i].event];
				CalMonthItem item;
				item.kind = CAL_MONTH_TIMED;
				item.event = timed[column][i].event;
				item.week = week;
				item.firstColumn = column;
				item.lastColumn = column;
				item.slot = slot;
				item.startsBefore = days.first < date;
				item.endsAfter = days.last > date;
				item.frame = slot_frame(input, cell, cell, slot);
				layout->items.push_back(item);
			}
		}
	}
}
