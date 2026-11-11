/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SEGMENTED_CONTROL_H
#define SEGMENTED_CONTROL_H


// The Day, Week, Month, Year control of the toolbar: a BControl drawn
// with be_control_look, exactly one segment on (section 2.1).
// Stub of package CA-0: CA-6 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <Control.h>


class SegmentedControl : public BControl {
public:
								SegmentedControl(const char* name,
									BMessage* message);
};


#endif	// SEGMENTED_CONTROL_H
