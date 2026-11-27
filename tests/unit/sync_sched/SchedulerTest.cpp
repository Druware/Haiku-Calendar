/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSyncScheduler (src/sync/Scheduler, standalone-calendar.md 6.4), area
// sync_sched, pure: the due time after a success and after a "not
// modified" (both failures 0), the failure back-off 10, 20, 40 minutes
// capped at the interval, retry_after, the start-up catch-up with its
// jitter bound, and the earliest due time the one timer is armed for.


#include <vector>

#include "UnitTest.h"

#include "../../../src/sync/Scheduler.h"


namespace {


const int64 kNow = 1794312000;
const int64 kHour = 3600;


CalSyncSchedule
schedule(const char* id, int32 interval, int64 attempt, int32 failures = 0,
	int32 retryAfter = 0)
{
	CalSyncSchedule result;
	result.id = id;
	result.interval = interval;
	result.attempt = attempt;
	result.failures = failures;
	result.retryAfter = retryAfter;
	return result;
}


}	// namespace


TEST(SchedulerSuccessWaitsTheInterval)
{
	// A success and a 304 both leave failures 0.
	CalSyncSchedule done = schedule("a", kHour, kNow);
	CHECK_EQ(CalSyncScheduler::Delay(done), kHour);
	CHECK_EQ(CalSyncScheduler::NextDue(done), kNow + kHour);

	std::vector<CalSyncSchedule> list(1, done);
	std::vector<BString> due;
	CalSyncScheduler::Due(list, kNow + kHour - 1, &due);
	CHECK(due.empty());
	CalSyncScheduler::Due(list, kNow + kHour, &due);
	CHECK_EQ(due.size(), (size_t)1);
	CHECK_STR_EQ(due[0].String(), "a");
}


TEST(SchedulerNeverAttemptedIsDue)
{
	std::vector<CalSyncSchedule> list(1, schedule("new", kHour, 0));
	std::vector<BString> due;
	CalSyncScheduler::Due(list, kNow, &due);
	CHECK_EQ(due.size(), (size_t)1);
}


TEST(SchedulerBackOffDoubles)
{
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 1)),
		(int64)600);
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 2)),
		(int64)1200);
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 3)),
		(int64)2400);
	// 80 minutes is longer than the interval of one hour.
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 4)), kHour);
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 100)), kHour);
	CHECK_EQ(CalSyncScheduler::NextDue(schedule("a", kHour, kNow, 2)),
		kNow + 1200);
}


TEST(SchedulerBackOffCappedAtTheInterval)
{
	// 15 minutes: the second retry (20 minutes) is already capped.
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", 900, kNow, 1)),
		(int64)600);
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", 900, kNow, 2)),
		(int64)900);
	// A day: the shift stops at 6 (10 minutes << 6 = 640 minutes).
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", 24 * kHour, kNow, 7)),
		(int64)600 << 6);
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", 24 * kHour, kNow, 50)),
		(int64)600 << 6);
}


TEST(SchedulerRetryAfter)
{
	// Longer than the back-off: used.
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", 24 * kHour, kNow, 1,
		7200)), (int64)7200);
	// Also beyond the interval (the server asked), but at most 24 hours.
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 1, 7200)),
		(int64)7200);
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 1,
		7 * 24 * 3600)), (int64)24 * 3600);
	// Shorter than the back-off: the back-off stays.
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 2, 5)),
		(int64)1200);
	// Only after a failure.
	CHECK_EQ(CalSyncScheduler::Delay(schedule("a", kHour, kNow, 0, 7200)),
		kHour);
}


TEST(SchedulerCatchUpJitter)
{
	std::vector<CalSyncSchedule> list;
	list.push_back(schedule("never", kHour, 0));
	list.push_back(schedule("late", kHour, kNow - 2 * kHour));
	list.push_back(schedule("fresh", kHour, kNow - 60));
	list.push_back(schedule("failed", kHour, kNow - 700, 1));
	for (uint32 seed = 0; seed < 200; seed++) {
		std::vector<CalSyncSchedule> copy = list;
		CalSyncScheduler::CatchUp(&copy, kNow, seed * 7919);
		for (size_t i = 0; i < copy.size(); i++) {
			if (copy[i].id == "fresh") {
				CHECK_EQ(copy[i].notBefore, (int64)0);
				CHECK_EQ(CalSyncScheduler::NextDue(copy[i]), kNow - 60 + kHour);
				continue;
			}
			CHECK(copy[i].notBefore >= kNow);
			CHECK(copy[i].notBefore
				<= kNow + CalSyncScheduler::kMaxJitter);
			CHECK_EQ(CalSyncScheduler::NextDue(copy[i]), copy[i].notBefore);
		}
	}
	// Not every subscription starts in the same second.
	std::vector<CalSyncSchedule> copy = list;
	CalSyncScheduler::CatchUp(&copy, kNow, 12345);
	CHECK(copy[0].notBefore != copy[1].notBefore
		|| copy[1].notBefore != copy[3].notBefore);
	// Due only once the jitter has passed.
	std::vector<BString> due;
	CalSyncScheduler::Due(copy, kNow + CalSyncScheduler::kMaxJitter, &due);
	CHECK_EQ(due.size(), (size_t)3);
}


TEST(SchedulerEarliest)
{
	std::vector<CalSyncSchedule> list;
	CHECK_EQ(CalSyncScheduler::Earliest(list), CalSyncScheduler::kNever);
	list.push_back(schedule("hour", kHour, kNow));
	list.push_back(schedule("failed", kHour, kNow, 1));
	list.push_back(schedule("day", 24 * kHour, kNow));
	CHECK_EQ(CalSyncScheduler::Earliest(list), kNow + 600);
	list[1].failures = 0;
	CHECK_EQ(CalSyncScheduler::Earliest(list), kNow + kHour);
	list.push_back(schedule("never", kHour, 0));
	CHECK(CalSyncScheduler::Earliest(list) <= kNow);
}
