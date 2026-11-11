/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H


// The main window of the Calendar (window "main", title "Calendar",
// docs/design/calendar-app.md section 2.1). Empty in CA-0; CA-6 adds the
// menu bar, toolbar, sidebar, view area and status line. Closing it quits
// the application.


#include <Window.h>


class MainWindow : public BWindow {
public:
								MainWindow();
};


#endif	// MAIN_WINDOW_H
