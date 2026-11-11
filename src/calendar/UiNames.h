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


#endif	// UI_NAMES_H
