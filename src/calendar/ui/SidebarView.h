/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SIDEBAR_VIEW_H
#define SIDEBAR_VIEW_H


// The sidebar: the calendars by account and the mini month (section
// 2.1).
// Stub of package CA-0: CA-6 replaces this file and keeps the names and
// signatures below (docs/design/calendar-app.md sections 3 to 6).
// Nothing here has a body yet; no code calls it.


#include <View.h>


class SidebarView : public BView {
public:
								SidebarView(const char* name);
};


#endif	// SIDEBAR_VIEW_H
