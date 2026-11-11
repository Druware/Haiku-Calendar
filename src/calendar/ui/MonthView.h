/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MONTH_VIEW_H
#define MONTH_VIEW_H


// The month view (section 2.3).
// Stub of package CA-0: CA-8 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include "ViewInterface.h"


class MonthView : public CalView {
public:
								MonthView(const char* name);

	virtual	void				SetContext(CalContext* context);
	virtual	void				SetCursor(const CalDate& date);
	virtual	void				GetVisibleRange(int64* fromUtc,
									int64* toUtc) const;
	virtual	void				SelectEvent(const CalKey* key);
	virtual	BString				DescribeForTest() const;
};


#endif	// MONTH_VIEW_H
