/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_CLOCK_H
#define CAL_CLOCK_H


// The injected clock (section 3.5).
// Stub of package CA-0: CA-1 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <SupportDefs.h>


class CalClock {
public:
	virtual						~CalClock();

	virtual	int64				Now() const = 0;	// UTC epoch seconds
};


#endif	// CAL_CLOCK_H
