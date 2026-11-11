/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef EVENT_WINDOW_H
#define EVENT_WINDOW_H


// The event window (window "event"), one per event being edited
// (section 4.2).
// Stub of package CA-0: CA-9 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <Window.h>


class EventWindow : public BWindow {
public:
								EventWindow();
};


#endif	// EVENT_WINDOW_H
