/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// EnhancedMailCalendar: the Calendar application of the Enhanced Mail
// Daemon (docs/design/calendar-app.md).


#include "CalendarApp.h"
#include "MainWindow.h"
#include "ui/MonthView.h"
#include "ui/TimeGridView.h"
#include "ui/YearView.h"


namespace {


// The views of the main window: the day and the week view are each a
// TimeGridView of that kind (section 2.2), the month and the year view
// their own classes.
class StandardViewFactory : public CalViewFactory {
public:
	virtual CalView* CreateView(CalViewKind kind, const char* name)
	{
		switch (kind) {
			case CAL_VIEW_DAY:
			case CAL_VIEW_WEEK:
				return new TimeGridView(name, kind);
			case CAL_VIEW_MONTH:
				return new MonthView(name);
			case CAL_VIEW_YEAR:
				return new YearView(name);
		}
		return NULL;
	}
};


}	// namespace


int
main()
{
	StandardViewFactory views;
	CalendarApp application(&views);
	application.Run();
	return application.ExitStatus();
}
