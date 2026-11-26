/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SETTINGS_TEST_HOOK_H
#define SETTINGS_TEST_HOOK_H


// The test hook of the Settings application (section 3.3 of
// docs/design/phase4.md; technique: docs/spikes/settings-ui-testing.md).
//
// SettingsTestHook drives the application's windows by window and control
// name (UiNames.h). Unit tests use it in-process on windows they build; the
// dev application started with --test-hook hands every kSettingsTestCommand
// message to it, which is how the cross-process tests and the acceptance
// scripts reach it. It exists only in dev builds.
//
// Request (what = kSettingsTestCommand) and reply (what = B_REPLY, int32
// "error" always present):
//
//   command  other fields                              reply
//   windows  -                                         messages "window":
//                                                      string name, title,
//                                                      bool visible
//   open     string target (wizard, import, main,     error
//            account), string account and page for
//            account
//   dump     string window                             messages "control"
//                                                      (below)
//   set      string window, control and one of         error
//            string value, int32 index, bool on
//            (a list takes index and optionally on)
//   click    string window, control; list and tabs:    error
//            int32 row
//   wait     string window, control, until (enabled,  error
//            visible, text-contains:<s>), int32
//            timeout_ms (default 5000)
//   quit     -                                         error; the
//                                                      application quits
//                                                      after the reply
//
// A dumped "control": string name, kind (text, button, check, menu, list,
// label), text, int32 index, bool enabled, visible, on, tooltip (the view
// has a tool tip; its text is not public API); a list adds
// messages "row" (string text, bool on). Controls are the views whose name
// contains a '.', and the menu items whose message carries kUiNameField. A
// BTabView is a list whose rows are the tab labels. A control whose typing
// is hidden (a password) reports as text the number of its characters,
// never the characters.
//
// Errors: B_BAD_VALUE (unknown command, missing field, wrong value type for
// the control), B_ENTRY_NOT_FOUND (no window of that name),
// B_NAME_NOT_FOUND (no control of that name), B_NOT_ALLOWED (the control is
// disabled or hidden), B_NOT_SUPPORTED (the control cannot take that
// action), B_BAD_INDEX (row or index out of range), B_TIMED_OUT (the window
// lock, or the wait condition).
//
// set and click act as the user would: set of a text control replaces the
// text and invokes the control's modification and then its own message (as
// typing followed by Enter does); set of a check box sets the value and
// invokes it; set of a menu field marks the item and invokes it; click of a
// check box toggles it and invokes it; click of a button or menu item
// invokes it; a list row is selected through BListView::Select, which sends
// the list's selection message.


#include <ListItem.h>
#include <Message.h>
#include <String.h>

#include <HaikuCalendar/BuildConfig.h>


class BListView;
class BWindow;


// A list row that knows more than BStringItem: BListItem subclasses of the
// pages implement it (with multiple inheritance) when their rows have their
// own text or a check box. Rows without it report BStringItem::Text() (or
// an empty text) and their selection as "on". It is compiled into release
// builds as well, so pages need no build switch to use it.
class SettingsTestRow {
public:
	virtual						~SettingsTestRow();

	virtual	BString				TestRowText() const = 0;
	virtual	bool				TestRowIsOn() const = 0;
	// Sets the row's check box as a click on it would (including what the
	// page does on such a click). index is the row's index in list.
	virtual	status_t			TestRowSetOn(BListView* list, int32 index,
									bool on) = 0;
};


#ifdef CAL_DEV_BUILD


static const uint32 kSettingsTestCommand = 'SeTc';


// Opens windows for the "open" command; implemented by the application.
class SettingsTestOpener {
public:
	virtual						~SettingsTestOpener();

	// request holds "target" and, for "account", "account" and "page".
	// Returns once the opening has been requested; the caller uses "wait"
	// for the window.
	virtual	status_t			TestOpen(const BMessage& request) = 0;
};


class SettingsTestHook {
public:
								SettingsTestHook(
									SettingsTestOpener* opener = NULL);
								// Waits up to 5 s for running commands.
								~SettingsTestHook();

			// The window lock timeout; 5 s unless a test shortens it.
			void				SetLockTimeout(bigtime_t timeout);

			// Runs one request on the calling thread, which must not be a
			// window thread. Fills reply (what = B_REPLY, "error") and
			// returns the same status. "quit" only answers; the caller
			// quits.
			status_t			Handle(const BMessage* request,
									BMessage* reply);

			// For the application: takes ownership of a request detached
			// from its looper, runs it on a short-lived thread
			// (em:settings:hook), sends the reply and, for "quit", posts
			// B_QUIT_REQUESTED to be_app afterwards.
			status_t			HandleDetached(BMessage* request);

private:
	static	status_t			_Thread(void* data);

			status_t			_Windows(BMessage* reply);
			status_t			_Open(const BMessage* request);
			status_t			_Dump(const char* window, BMessage* reply);
			status_t			_Set(const BMessage* request);
			status_t			_Click(const BMessage* request);
			status_t			_Wait(const BMessage* request);

			status_t			_LockWindow(const char* name,
									BWindow** window);

			SettingsTestOpener*	fOpener;
			bigtime_t			fLockTimeout;
			int32				fRunning;
			bool				fQuitting;
};


#endif	// CAL_DEV_BUILD


#endif	// SETTINGS_TEST_HOOK_H
