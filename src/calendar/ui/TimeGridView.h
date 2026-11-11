/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef TIME_GRID_VIEW_H
#define TIME_GRID_VIEW_H


// The day and week views: the hour grid and the all-day band (section
// 2.2).
// Stub of package CA-0: CA-7 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include "ViewInterface.h"


class TimeGridView : public CalView {
public:
								TimeGridView(const char* name);

	virtual	void				SetContext(CalContext* context);
	virtual	void				SetCursor(const CalDate& date);
	virtual	void				GetVisibleRange(int64* fromUtc,
									int64* toUtc) const;
	virtual	void				SelectEvent(const CalKey* key);
	virtual	BString				DescribeForTest() const;
};


#endif	// TIME_GRID_VIEW_H
