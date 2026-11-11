/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_LOCALE_H
#define CAL_LOCALE_H


// Month and weekday names, date and time formats, the first weekday and
// 12/24 hour from the Locale Kit, behind an interface so that tests inject
// fakes (sections 5.8 and 3.5; the accessors are a CA-1 spike item).
// Stub of package CA-0: CA-1 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


class CalLocale {
public:
	virtual						~CalLocale();
};


#endif	// CAL_LOCALE_H
