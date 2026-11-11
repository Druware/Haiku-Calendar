/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalClock.h"

#include <time.h>


CalClock::~CalClock()
{
}


// #pragma mark - CalSystemClock


int64
CalSystemClock::Now() const
{
	return (int64)time(NULL);
}


// #pragma mark - CalFixedClock


CalFixedClock::CalFixedClock(int64 now)
	:
	fNow(now)
{
}


int64
CalFixedClock::Now() const
{
	return atomic_get64(&fNow);
}


void
CalFixedClock::Set(int64 now)
{
	atomic_set64(&fNow, now);
}


void
CalFixedClock::Advance(int64 seconds)
{
	atomic_add64(&fNow, seconds);
}
