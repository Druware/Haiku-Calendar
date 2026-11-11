/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalendarApp.h"

#include <EnhancedMail/BuildConfig.h>

#include "MainWindow.h"


CalendarApp::CalendarApp()
	:
	BApplication(kEmCalendarSignature),
	fWindow(NULL)
{
}


void
CalendarApp::ReadyToRun()
{
	fWindow = new MainWindow();
	fWindow->Show();
}
