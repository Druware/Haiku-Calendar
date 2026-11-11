/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_QUERY_H
#define CAL_QUERY_H


// The range and live queries behind an interface the store uses
// (section 3.3): CalQuerySource (Fetch(from, to, results),
// StartLive(target)), CalBQuerySource over BQuery and a fake in the tests.
// CA-2 fixes the result type.
// Stub of package CA-0: CA-2 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


class CalQuerySource {
public:
	virtual						~CalQuerySource();
};


class CalBQuerySource;


#endif	// CAL_QUERY_H
