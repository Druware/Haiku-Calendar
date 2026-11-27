/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef UI_NAMES_H
#define UI_NAMES_H


// Names of the Calendar's windows and controls (docs/design/calendar-app.md
// sections 2 and 4.2). Every window is found by BWindow::Name() and every
// control by BView::Name() (or, for a menu item, by the string field
// kUiNameField of its message), which is how the SettingsTestHook, the unit
// tests and the acceptance scripts address them. The rule is
// <window>.<area>.<control>, all lower case, as in the Settings
// application; the packages that build a window add its names here, in its
// block.


// The field of a BMenuItem's message that carries the item's name.
static const char* const kUiNameField = "ui:name";


// Windows
static const char* const kUiWindowMain = "main";
static const char* const kUiWindowEvent = "event";
static const char* const kUiWindowImport = "import";
static const char* const kUiWindowSubscriptions = "subscriptions";
static const char* const kUiWindowSubscription = "subscription";


// main: the main window (MainWindow, CA-6; section 2.1)
// The menu bar; its items carry their names in kUiNameField.
static const char* const kUiMainMenuBar = "main.menubar";
static const char* const kUiMainCalendarNew = "main.calendar.new";
// "Subscriptions…" and "Refresh subscriptions" (standalone-calendar.md 9).
static const char* const kUiMainCalendarSubscriptions
	= "main.calendar.subscriptions";
static const char* const kUiMainCalendarRefresh = "main.calendar.refresh";
// "Use Calendar for calendar files" (CA-12, section 5.5).
static const char* const kUiMainCalendarFiles = "main.calendar.files";
static const char* const kUiMainCalendarQuit = "main.calendar.quit";
static const char* const kUiMainViewDay = "main.view.day";
static const char* const kUiMainViewWeek = "main.view.week";
static const char* const kUiMainViewMonth = "main.view.month";
static const char* const kUiMainViewYear = "main.view.year";
static const char* const kUiMainViewToday = "main.view.today";
static const char* const kUiMainViewPrevious = "main.view.previous";
static const char* const kUiMainViewNext = "main.view.next";
static const char* const kUiMainViewSidebar = "main.view.sidebar";
static const char* const kUiMainViewFind = "main.view.find";
// The toolbar.
static const char* const kUiMainToolbarSidebar = "main.toolbar.sidebar";
static const char* const kUiMainToolbarPrevious = "main.toolbar.previous";
static const char* const kUiMainToolbarNext = "main.toolbar.next";
static const char* const kUiMainToolbarToday = "main.toolbar.today";
static const char* const kUiMainToolbarTitle = "main.toolbar.title";
static const char* const kUiMainToolbarViews = "main.toolbar.views";
static const char* const kUiMainToolbarNew = "main.toolbar.new";
static const char* const kUiMainToolbarSearch = "main.toolbar.search";
// The sidebar and the view area, split by kUiMainSplit.
static const char* const kUiMainSplit = "main.split";
static const char* const kUiMainSidebar = "main.sidebar";
static const char* const kUiMainSidebarCalendars = "main.sidebar.calendars";
static const char* const kUiMainSidebarMiniMonth = "main.sidebar.minimonth";
// The context menu items of a subscription's row (kUiNameField).
static const char* const kUiMainSidebarRefresh = "main.sidebar.refresh";
static const char* const kUiMainSidebarEdit = "main.sidebar.edit";
static const char* const kUiMainSidebarRemove = "main.sidebar.remove";
static const char* const kUiMainViews = "main.views";
static const char* const kUiMainViewsDay = "main.views.day";
static const char* const kUiMainViewsWeek = "main.views.week";
static const char* const kUiMainViewsMonth = "main.views.month";
static const char* const kUiMainViewsYear = "main.views.year";
// The status line.
static const char* const kUiMainStatus = "main.status";


// event: the event window (EventWindow, CA-9; section 4.2)
static const char* const kUiEventTitle = "event.title";
static const char* const kUiEventCalendar = "event.calendar";
static const char* const kUiEventAllDay = "event.allday";
static const char* const kUiEventStartDate = "event.start.date";
static const char* const kUiEventStartTime = "event.start.time";
static const char* const kUiEventEndDate = "event.end.date";
static const char* const kUiEventEndTime = "event.end.time";
static const char* const kUiEventLocation = "event.location";
static const char* const kUiEventAlert = "event.alert";
static const char* const kUiEventNotes = "event.notes";
static const char* const kUiEventSave = "event.save";
static const char* const kUiEventCancel = "event.cancel";
static const char* const kUiEventDelete = "event.delete";
static const char* const kUiEventZone = "event.zone";
static const char* const kUiEventSync = "event.sync";
static const char* const kUiEventNote = "event.note";
static const char* const kUiEventStale = "event.stale";
static const char* const kUiEventStaleText = "event.stale.text";
static const char* const kUiEventStaleReload = "event.stale.reload";
static const char* const kUiEventStaleKeep = "event.stale.keep";
static const char* const kUiEventError = "event.error";
static const char* const kUiEventRepeat = "event.repeat";
static const char* const kUiEventPeople = "event.people";


// import: the preview of a calendar file (ImportWindow, CA-12; section 5.5)
static const char* const kUiImportNote = "import.note";
static const char* const kUiImportEvents = "import.events";
static const char* const kUiImportCalendar = "import.calendar";
static const char* const kUiImportError = "import.error";
static const char* const kUiImportCancel = "import.cancel";
static const char* const kUiImportAdd = "import.add";


// subscriptions: the list of subscriptions (SubscriptionsWindow,
// standalone-calendar.md 9)
static const char* const kUiSubscriptionsList = "subscriptions.list";
static const char* const kUiSubscriptionsHint = "subscriptions.hint";
static const char* const kUiSubscriptionsAdd = "subscriptions.add";
static const char* const kUiSubscriptionsEdit = "subscriptions.edit";
static const char* const kUiSubscriptionsRemove = "subscriptions.remove";
static const char* const kUiSubscriptionsRefresh = "subscriptions.refresh";
static const char* const kUiSubscriptionsClose = "subscriptions.close";


// subscription: adding or editing one (SubscriptionEditWindow)
static const char* const kUiSubscriptionName = "subscription.name";
static const char* const kUiSubscriptionAddress = "subscription.address";
static const char* const kUiSubscriptionInterval = "subscription.interval";
static const char* const kUiSubscriptionColour = "subscription.colour";
static const char* const kUiSubscriptionError = "subscription.error";
static const char* const kUiSubscriptionCancel = "subscription.cancel";
static const char* const kUiSubscriptionSave = "subscription.save";


#endif	// UI_NAMES_H
