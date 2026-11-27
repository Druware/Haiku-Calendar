/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "Scheduler.h"

#include <algorithm>


/*static*/ int64
CalSyncScheduler::Delay(const CalSyncSchedule& schedule)
{
	int64 interval = std::max<int32>(schedule.interval, 1);
	if (schedule.failures <= 0)
		return interval;
	int32 shift = std::min(schedule.failures - 1, kMaxRetryShift);
	int64 delay = std::min<int64>(interval, (int64)kFirstRetry << shift);
	if (schedule.retryAfter > 0) {
		delay = std::max<int64>(delay,
			std::min(schedule.retryAfter, kMaxRetryAfter));
	}
	return delay;
}


/*static*/ int64
CalSyncScheduler::NextDue(const CalSyncSchedule& schedule)
{
	int64 due = schedule.attempt <= 0 ? 0 : schedule.attempt + Delay(schedule);
	return std::max(due, schedule.notBefore);
}


/*static*/ void
CalSyncScheduler::Due(const std::vector<CalSyncSchedule>& list, int64 now,
	std::vector<BString>* ids)
{
	for (size_t i = 0; i < list.size(); i++) {
		if (now >= NextDue(list[i]))
			ids->push_back(list[i].id);
	}
}


/*static*/ int64
CalSyncScheduler::Earliest(const std::vector<CalSyncSchedule>& list)
{
	int64 earliest = kNever;
	for (size_t i = 0; i < list.size(); i++)
		earliest = std::min(earliest, NextDue(list[i]));
	return earliest;
}


/*static*/ void
CalSyncScheduler::CatchUp(std::vector<CalSyncSchedule>* list, int64 now,
	uint32 seed)
{
	for (size_t i = 0; i < list->size(); i++) {
		CalSyncSchedule& schedule = (*list)[i];
		if (now < NextDue(schedule))
			continue;
		// A linear congruential step (Numerical Recipes); spread, not secret.
		seed = seed * 1664525u + 1013904223u;
		schedule.notBefore = now + (seed >> 16) % (kMaxJitter + 1);
	}
}
