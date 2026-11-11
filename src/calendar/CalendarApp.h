/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_APP_H
#define CALENDAR_APP_H


// EnhancedMailCalendar, the Calendar application (docs/design/
// calendar-app.md section 5). Registered as kEmCalendarSignature with
// B_SINGLE_LAUNCH; it opens the main window, and closing that window quits
// the application. The command-line options of section 5.4, the stores and
// the loopers arrive with CA-6.


#include <Application.h>


class MainWindow;


class CalendarApp : public BApplication {
public:
								CalendarApp();

	virtual	void				ReadyToRun();

private:
			MainWindow*			fWindow;
};


#endif	// CALENDAR_APP_H
