/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_SCHEDULER_H
#define CAL_SYNC_SCHEDULER_H


// When the sync server refreshes a subscription (standalone-calendar.md
// 6.4). Pure: every time is epoch seconds passed in by the caller.
//
// A subscription is due when now >= NextDue: its last attempt plus the
// delay, and not before notBefore. The delay is the interval after a
// success or a "not modified" (failures 0), and after a failure
// min(interval, 600 s << min(failures - 1, 6)): 10 minutes, then doubling,
// never longer than the interval. A retry_after hint of the add-on (HTTP
// Retry-After) lengthens that delay up to 24 hours; it never shortens it.
// attempt 0 is "never": due at once.


#include <stdint.h>

#include <vector>

#include <String.h>
#include <SupportDefs.h>


struct CalSyncSchedule {
			BString			id;
			int32			interval = 3600;	// seconds, the add-on's minimum applied
			int64			attempt = 0;		// CAL:sub_attempt, 0 = never
			int32			failures = 0;		// CAL:sub_failures
			int32			retryAfter = 0;		// the last failure's hint, seconds
			int64			notBefore = 0;		// the start-up jitter
};


class CalSyncScheduler {
public:
	static constexpr int32	kFirstRetry = 600;			// 10 minutes
	static constexpr int32	kMaxRetryShift = 6;
	static constexpr int32	kMaxRetryAfter = 24 * 3600;
	static constexpr int32	kMaxJitter = 30;			// seconds
	static constexpr int64	kNever = INT64_MAX;

	static	int64			Delay(const CalSyncSchedule& schedule);
	static	int64			NextDue(const CalSyncSchedule& schedule);
	// The ids of the due subscriptions, in list order.
	static	void			Due(const std::vector<CalSyncSchedule>& list,
								int64 now, std::vector<BString>* ids);
	// The earliest NextDue of the list, kNever when it is empty; the one
	// timer of the server is armed for it.
	static	int64			Earliest(
								const std::vector<CalSyncSchedule>& list);
	// The start-up catch-up: every subscription due at now gets notBefore
	// now + 0 .. kMaxJitter seconds (from seed), so several do not fetch
	// in the same second; the others are left as they are.
	static	void			CatchUp(std::vector<CalSyncSchedule>* list,
								int64 now, uint32 seed);
};


#endif	// CAL_SYNC_SCHEDULER_H
