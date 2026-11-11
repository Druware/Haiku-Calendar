/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "EventPacking.h"

#include <string.h>

#include <algorithm>


bool
CalIsSpanningEvent(const CalLayoutEvent& event)
{
	return event.allDay || event.end - event.start >= kCalSecondsPerDay;
}


int
CalLayoutKeyCompare(const CalKey& a, const CalKey& b)
{
	int order = strcmp(a.uid.String(), b.uid.String());
	if (order != 0)
		return order;
	if (a.hasRecurrenceId != b.hasRecurrenceId)
		return a.hasRecurrenceId ? 1 : -1;
	if (!a.hasRecurrenceId || a.recurrenceId == b.recurrenceId)
		return 0;
	return a.recurrenceId < b.recurrenceId ? -1 : 1;
}


void
CalPackInterval(int32 start, int32 end, int32* packedStart,
	int32* packedEnd)
{
	start = std::max((int32)0, std::min(start, kCalMinutesPerDay));
	end = std::max((int32)0, std::min(end, kCalMinutesPerDay));
	if (end - start < kCalPackMinimumMinutes) {
		end = start + kCalPackMinimumMinutes;
		if (end > kCalMinutesPerDay) {
			end = kCalMinutesPerDay;
			start = kCalMinutesPerDay - kCalPackMinimumMinutes;
		}
	}
	*packedStart = start;
	*packedEnd = end;
}


namespace {


struct PackEntry {
	int32		index;
	int32		start;
	int32		end;
	const CalKey* key;
};


bool
pack_order(const PackEntry& a, const PackEntry& b)
{
	if (a.start != b.start)
		return a.start < b.start;
	if (a.end != b.end)
		return a.end > b.end;
	int order = CalLayoutKeyCompare(*a.key, *b.key);
	if (order != 0)
		return order < 0;
	return a.index < b.index;
}


bool
overlaps(const PackEntry& a, const PackEntry& b)
{
	return a.start < b.end && b.start < a.end;
}


// Columns, then spans, for the entries [first, end) of one cluster.
void
pack_cluster(const std::vector<PackEntry>& entries, size_t first, size_t end,
	int32 cluster, std::vector<CalPackSlot>& slots)
{
	std::vector<int32> columnEnds;
	std::vector<std::vector<size_t> > columnEntries;
	for (size_t i = first; i < end; i++) {
		const PackEntry& entry = entries[i];
		size_t column = 0;
		while (column < columnEnds.size()
			&& columnEnds[column] > entry.start) {
			column++;
		}
		if (column == columnEnds.size()) {
			columnEnds.push_back(entry.end);
			columnEntries.push_back(std::vector<size_t>());
		} else
			columnEnds[column] = entry.end;
		columnEntries[column].push_back(i);

		CalPackSlot& slot = slots[entry.index];
		slot.column = (int32)column;
		slot.cluster = cluster;
		slot.startMinute = entry.start;
		slot.endMinute = entry.end;
	}

	int32 columns = (int32)columnEnds.size();
	for (size_t i = first; i < end; i++) {
		const PackEntry& entry = entries[i];
		CalPackSlot& slot = slots[entry.index];
		slot.columns = columns;
		slot.span = 1;
		for (int32 column = slot.column + 1; column < columns; column++) {
			bool blocked = false;
			const std::vector<size_t>& held = columnEntries[column];
			for (size_t k = 0; k < held.size() && !blocked; k++)
				blocked = overlaps(entries[held[k]], entry);
			if (blocked)
				break;
			slot.span++;
		}
	}
}


}	// namespace


std::vector<CalPackSlot>
CalPackEvents(const std::vector<CalPackInput>& events)
{
	std::vector<PackEntry> entries(events.size());
	for (size_t i = 0; i < events.size(); i++) {
		entries[i].index = (int32)i;
		entries[i].key = &events[i].key;
		CalPackInterval(events[i].startMinute, events[i].endMinute,
			&entries[i].start, &entries[i].end);
	}
	std::sort(entries.begin(), entries.end(), pack_order);

	std::vector<CalPackSlot> slots(events.size());
	int32 cluster = 0;
	size_t first = 0;
	int32 clusterEnd = 0;
	for (size_t i = 0; i < entries.size(); i++) {
		if (i > first && entries[i].start >= clusterEnd) {
			pack_cluster(entries, first, i, cluster++, slots);
			first = i;
		}
		if (i == first)
			clusterEnd = entries[i].end;
		else
			clusterEnd = std::max(clusterEnd, entries[i].end);
	}
	if (first < entries.size())
		pack_cluster(entries, first, entries.size(), cluster, slots);
	return slots;
}
