/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MainWindow.h"

#include <Catalog.h>

#include "UiNames.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"


MainWindow::MainWindow()
	:
	BWindow(BRect(100, 100, 800, 600), B_TRANSLATE("Calendar"),
		B_TITLED_WINDOW, B_QUIT_ON_WINDOW_CLOSE | B_ASYNCHRONOUS_CONTROLS)
{
	SetName(kUiWindowMain);
}
