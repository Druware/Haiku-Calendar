/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef LAYOUT_TEST_SUPPORT_H
#define LAYOUT_TEST_SUPPORT_H


// Event builders shared by the calendar_layout tests. Header only.


#include <vector>

#include "../../../src/calendar/layout/EventPacking.h"
#include "../../../src/calendar/model/CalTime.h"


static inline CalKey
layout_key(const char* uid)
{
	CalKey key;
	key.uid = uid;
	key.hasRecurrenceId = false;
	key.recurrenceId = 0;
	return key;
}


// A timed event from local wall-clock times in the zone.
static inline CalLayoutEvent
timed_event(const char* uid, const CalZone& zone, const CalDate& startDay,
	int32 startHour, int32 startMinute, const CalDate& endDay, int32 endHour,
	int32 endMinute)
{
	CalLayoutEvent event;
	event.start = zone.ToUtc(CalDateTime(startDay, startHour, startMinute));
	event.end = zone.ToUtc(CalDateTime(endDay, endHour, endMinute));
	event.allDay = false;
	event.key = layout_key(uid);
	return event;
}


static inline CalLayoutEvent
timed_event(const char* uid, const CalZone& zone, const CalDate& day,
	int32 startHour, int32 startMinute, int32 endHour, int32 endMinute)
{
	return timed_event(uid, zone, day, startHour, startMinute, day, endHour,
		endMinute);
}


// An all-day event: the UTC midnights of its first day and of the day
// after its last (section 3.5).
static inline CalLayoutEvent
all_day_event(const char* uid, const CalDate& first, int32 days)
{
	CalLayoutEvent event;
	event.start = CalUtcSeconds(CalDateTime(first));
	event.end = CalUtcSeconds(CalDateTime(first.AddDays(days)));
	event.allDay = true;
	event.key = layout_key(uid);
	return event;
}


static inline CalPackInput
pack_input(const char* uid, int32 startMinute, int32 endMinute)
{
	CalPackInput input;
	input.startMinute = startMinute;
	input.endMinute = endMinute;
	input.key = layout_key(uid);
	return input;
}


// A small deterministic generator for the shuffles and random sets.
class LayoutRandom {
public:
	LayoutRandom(uint32 seed)
		:
		fState(seed)
	{
	}

	uint32 Next(uint32 bound)
	{
		fState = fState * 1103515245u + 12345u;
		return (fState >> 8) % bound;
	}

private:
	uint32 fState;
};


template<typename T>
static inline void
layout_shuffle(std::vector<T>& items, LayoutRandom& random)
{
	for (size_t i = items.size(); i > 1; i--) {
		size_t j = random.Next((uint32)i);
		T swap = items[i - 1];
		items[i - 1] = items[j];
		items[j] = swap;
	}
}


#endif	// LAYOUT_TEST_SUPPORT_H
