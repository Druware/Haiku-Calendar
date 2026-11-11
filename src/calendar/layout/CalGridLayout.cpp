/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalGridLayout.h"

#include <math.h>

#include <algorithm>


CalGridMetrics
CalGridMetricsFor(float fontHeight)
{
	CalGridMetrics metrics;
	metrics.hourHeight = std::max(40.0f, ceilf(3 * fontHeight));
	metrics.laneHeight = ceilf(fontHeight) + 4;
	metrics.minimumChipHeight
		= metrics.hourHeight * kCalChipMinimumMinutes / 60;
	metrics.gridHeight = 24 * metrics.hourHeight;
	return metrics;
}


void
CalSplitEdges(float origin, float length, int32 index, int32 count,
	float* first, float* last)
{
	if (count < 1)
		count = 1;
	*first = origin + floorf(length * index / count);
	*last = origin + floorf(length * (index + 1) / count) - 1;
	if (*last < *first)
		*last = *first;
}


bool
CalFrameContains(const BRect& frame, BPoint where)
{
	return where.x >= frame.left && where.x < frame.right + 1
		&& where.y >= frame.top && where.y < frame.bottom + 1;
}


float
CalGridLayout::YForMinute(float minute) const
{
	return minute * metrics.hourHeight / 60;
}


float
CalGridLayout::MinuteForY(float y) const
{
	return y * 60 / metrics.hourHeight;
}


int32
CalGridLayout::ColumnAt(float x) const
{
	for (size_t i = 0; i < columns.size(); i++) {
		if (x >= columns[i].left && x < columns[i].right + 1)
			return (int32)i;
	}
	return -1;
}


namespace {


int32
minute_of_day(const CalDateTime& local)
{
	return local.hour * 60 + local.minute;
}


struct DaySegment {
	int32		event;
	int32		start;
	int32		end;
	int32		packedStart;
	int32		packedEnd;
	bool		before;
	bool		after;
	const CalKey* key;
};


bool
segment_order(const DaySegment& a, const DaySegment& b)
{
	if (a.packedStart != b.packedStart)
		return a.packedStart < b.packedStart;
	if (a.packedEnd != b.packedEnd)
		return a.packedEnd > b.packedEnd;
	int order = CalLayoutKeyCompare(*a.key, *b.key);
	if (order != 0)
		return order < 0;
	return a.event < b.event;
}


struct BandEntry {
	int32		event;
	int32		first;
	int32		last;
	bool		before;
	bool		after;
	const CalKey* key;
};


bool
band_order(const BandEntry& a, const BandEntry& b)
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


void
layout_chips(const CalGridColumn& column, int32 columnIndex,
	std::vector<DaySegment>& segments, CalGridLayout* layout)
{
	std::sort(segments.begin(), segments.end(), segment_order);
	std::vector<CalPackInput> inputs(segments.size());
	for (size_t i = 0; i < segments.size(); i++) {
		inputs[i].startMinute = segments[i].start;
		inputs[i].endMinute = segments[i].end;
		inputs[i].key = *segments[i].key;
	}
	std::vector<CalPackSlot> slots = CalPackEvents(inputs);

	float width = column.right - column.left + 1;
	for (size_t i = 0; i < segments.size(); i++) {
		const CalPackSlot& slot = slots[i];
		CalGridChip chip;
		chip.event = segments[i].event;
		chip.column = columnIndex;
		chip.startMinute = segments[i].start;
		chip.endMinute = segments[i].end;
		chip.continuesBefore = segments[i].before;
		chip.continuesAfter = segments[i].after;
		chip.slot = slot;

		float left = column.left + floorf(width * slot.column / slot.columns);
		float right = column.left
			+ floorf(width * (slot.column + slot.span) / slot.columns) - 1
			- kCalChipGap;
		if (right < left)
			right = left;

		int32 drawStart = slot.startMinute;
		int32 drawEnd = std::max(slot.endMinute,
			drawStart + kCalChipMinimumMinutes);
		if (drawEnd > kCalMinutesPerDay) {
			drawEnd = kCalMinutesPerDay;
			drawStart = kCalMinutesPerDay - kCalChipMinimumMinutes;
		}
		float top = floorf(layout->YForMinute(drawStart));
		float bottom = floorf(layout->YForMinute(drawEnd)) - 1;
		chip.frame.Set(left, top, right, bottom);
		layout->chips.push_back(chip);
	}
}


}	// namespace


void
CalLayoutGrid(const CalGridInput& input, const CalZone& zone,
	const std::vector<CalLayoutEvent>& events, CalGridLayout* layout)
{
	int32 days = std::max((int32)1, input.days);
	CalDate lastDay = input.firstDay.AddDays(days - 1);

	layout->metrics = CalGridMetricsFor(input.fontHeight);
	layout->gutterWidth = input.gutterWidth;
	layout->columns.clear();
	layout->chips.clear();
	layout->bars.clear();

	float available = std::max(input.width - input.gutterWidth, (float)days);
	for (int32 i = 0; i < days; i++) {
		CalGridColumn column;
		column.date = input.firstDay.AddDays(i);
		CalSplitEdges(input.gutterWidth, available, i, days, &column.left,
			&column.right);
		layout->columns.push_back(column);
	}

	std::vector<std::vector<DaySegment> > perDay(days);
	std::vector<BandEntry> band;
	for (size_t i = 0; i < events.size(); i++) {
		const CalLayoutEvent& event = events[i];
		CalDate first, last;
		CalEventDays(zone, event.start, event.end, event.allDay, &first,
			&last);
		if (last < input.firstDay || first > lastDay)
			continue;

		if (CalIsSpanningEvent(event)) {
			BandEntry entry;
			entry.event = (int32)i;
			entry.first = (int32)std::max((int64)0,
				CalDate::DaysBetween(input.firstDay, first));
			entry.last = (int32)std::min((int64)days - 1,
				CalDate::DaysBetween(input.firstDay, last));
			entry.before = first < input.firstDay;
			entry.after = last > lastDay;
			entry.key = &event.key;
			band.push_back(entry);
			continue;
		}

		CalDateTime localStart = zone.ToLocal(event.start);
		CalDateTime localEnd = zone.ToLocal(event.end);
		CalDate day = first < input.firstDay ? input.firstDay : first;
		CalDate end = last > lastDay ? lastDay : last;
		for (; day <= end; day = day.AddDays(1)) {
			DaySegment segment;
			segment.event = (int32)i;
			segment.start = day == first ? minute_of_day(localStart) : 0;
			segment.end = day == last && localEnd.date == day
				? minute_of_day(localEnd) : kCalMinutesPerDay;
			if (segment.end < segment.start)
				segment.end = segment.start;
			CalPackInterval(segment.start, segment.end, &segment.packedStart,
				&segment.packedEnd);
			segment.before = day > first;
			segment.after = day < last;
			segment.key = &event.key;
			perDay[CalDate::DaysBetween(input.firstDay, day)].push_back(
				segment);
		}
	}

	for (int32 i = 0; i < days; i++)
		layout_chips(layout->columns[i], i, perDay[i], layout);

	std::sort(band.begin(), band.end(), band_order);
	std::vector<int32> laneEnds;
	layout->hiddenBars = 0;
	float laneHeight = layout->metrics.laneHeight;
	for (size_t i = 0; i < band.size(); i++) {
		const BandEntry& entry = band[i];
		size_t lane = 0;
		while (lane < laneEnds.size() && laneEnds[lane] >= entry.first)
			lane++;
		if (lane == laneEnds.size())
			laneEnds.push_back(entry.last);
		else
			laneEnds[lane] = entry.last;

		CalBandBar bar;
		bar.event = entry.event;
		bar.firstColumn = entry.first;
		bar.lastColumn = entry.last;
		bar.lane = (int32)lane;
		bar.startsBefore = entry.before;
		bar.endsAfter = entry.after;
		float top = lane * laneHeight;
		bar.frame.Set(layout->columns[entry.first].left + 1, top + 1,
			layout->columns[entry.last].right - 1, top + laneHeight - 1);
		layout->bars.push_back(bar);
		if (bar.lane >= kCalBandVisibleLanes)
			layout->hiddenBars++;
	}
	layout->lanes = (int32)laneEnds.size();
	layout->visibleLanes = std::max((int32)1,
		std::min(layout->lanes, kCalBandVisibleLanes));
	layout->bandHeight = layout->visibleLanes * laneHeight;
	layout->bandContentHeight = std::max((int32)1, layout->lanes)
		* laneHeight;
}
