/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalClock: the fixed clock and the system clock (section 7 of
// docs/design/calendar-app.md, area calendar_time).


#include <time.h>

#include <OS.h>

#include "UnitTest.h"

#include "../../../src/calendar/model/CalClock.h"


namespace {


const int32 kAdvances = 20000;


status_t
advance_clock(void* data)
{
	CalFixedClock* clock = (CalFixedClock*)data;
	for (int32 i = 0; i < kAdvances; i++)
		clock->Advance(1);
	return B_OK;
}


}	// namespace


TEST(CalFixedClockStandsStill)
{
	CalFixedClock clock(1794367696);
	CHECK_EQ(clock.Now(), (int64)1794367696);
	CHECK_EQ(clock.Now(), (int64)1794367696);
	clock.Advance(60);
	CHECK_EQ(clock.Now(), (int64)1794367756);
	clock.Advance(-3600);
	CHECK_EQ(clock.Now(), (int64)1794364156);
	clock.Set(0);
	CHECK_EQ(clock.Now(), (int64)0);
	const CalClock& base = clock;
	clock.Set(-86400);
	CHECK_EQ(base.Now(), (int64)-86400);
}


TEST(CalFixedClockAdvancedFromTwoThreads)
{
	CalFixedClock clock(1000);
	thread_id thread = spawn_thread(advance_clock, "cal clock test",
		B_NORMAL_PRIORITY, &clock);
	CHECK(thread >= B_OK);
	CHECK_STATUS(resume_thread(thread), B_OK);
	for (int32 i = 0; i < kAdvances; i++)
		clock.Advance(1);
	status_t result;
	CHECK_STATUS(wait_for_thread(thread, &result), B_OK);
	CHECK_EQ(clock.Now(), (int64)(1000 + 2 * kAdvances));
}


TEST(CalSystemClockIsTheRealTime)
{
	CalSystemClock clock;
	int64 before = (int64)time(NULL);
	int64 now = clock.Now();
	int64 after = (int64)time(NULL);
	CHECK(now >= before && now <= after);
	// After 2026-01-01: the box's clock is set.
	CHECK(now > (int64)1767225600);
}
