/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_CLOCK_H
#define CAL_CLOCK_H


// The clock of the Calendar (section 3.5 of docs/design/calendar-app.md,
// package CA-1): "now" in UTC epoch seconds, injected everywhere so that
// tests and the dev option --now use a fixed time. Both clocks may be read
// from several threads.


#include <SupportDefs.h>


class CalClock {
public:
	virtual					~CalClock();

	virtual	int64			Now() const = 0;
};


// The system's real-time clock.
class CalSystemClock : public CalClock {
public:
	virtual	int64			Now() const;
};


// A clock that stands still until it is set or advanced (tests; --now). Set
// and Advance may be called while other threads read it.
class CalFixedClock : public CalClock {
public:
							CalFixedClock(int64 now);

	virtual	int64			Now() const;

			void			Set(int64 now);
			void			Advance(int64 seconds);

private:
	mutable	int64			fNow;
};


#endif	// CAL_CLOCK_H
