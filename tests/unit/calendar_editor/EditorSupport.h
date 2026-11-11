/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_EDITOR_SUPPORT_H
#define CALENDAR_EDITOR_SUPPORT_H


// Helpers of the calendar_editor tests. The event window is driven as
// docs/spikes/settings-ui-testing.md describes: built, Run() without
// Show(), locked with a timeout, its views found by name (UiNames.h and
// EventWindow.h) and driven through them. Its file work runs on a real
// cal:io looper holding a CalEventIo over a CalEventWriter; every calendar
// is a scratch directory below the build tree (MailStoreTestUtil's
// reset_scratch), never ~/calendar.


#include <stdio.h>
#include <string.h>

#include <mutex>
#include <string>
#include <vector>

#include <Autolock.h>
#include <Button.h>
#include <CheckBox.h>
#include <Font.h>
#include <Locker.h>
#include <Looper.h>
#include <Menu.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>
#include <TextControl.h>
#include <TextView.h>
#include <View.h>
#include <Window.h>

#include "../calendar_edit/EditSupport.h"
#include "../calendar_time/support/FakeCalLocale.h"
#include "../../../src/calendar/UiNames.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalEventWriter.h"
#include "../../../src/calendar/model/CalQuery.h"
#include "../../../src/calendar/model/CalSources.h"
#include "../../../src/calendar/model/CalSyncNudge.h"
#include "../../../src/calendar/model/CalTime.h"
#include "../../../src/calendar/model/CalUndo.h"
#include "../../../src/calendar/ui/EventWindow.h"


// The account and calendar directories of a rig, below its root.
static const char* const kEdtAccountDir = "Work";
static const char* const kEdtSyncedName = "Calendar";
static const char* const kEdtLocalName = "Home";
static const char* const kEdtTripsName = "Trips";
static const char* const kEdtFileName = "2026-11-10 Lunch.ics";


// Polls condition every 10 ms for up to timeout.
template<typename Condition>
static bool
wait_until(Condition condition, bigtime_t timeout = 5000000)
{
	bigtime_t deadline = system_time() + timeout;
	while (!condition()) {
		if (system_time() > deadline)
			return false;
		snooze(10000);
	}
	return true;
}


// Runs function with window locked; false if the lock is not had in 5 s.
template<typename Function>
static bool
with_lock(BLooper* looper, Function function)
{
	if (looper->LockWithTimeout(5000000) != B_OK)
		return false;
	function();
	looper->Unlock();
	return true;
}


// Views of a window tree whose frame is empty or not inside the parent's
// bounds, skipping hidden views. Call with the window locked and laid out.
void		edt_bad_frames(BView* view, std::vector<std::string>* bad);
// Every view name of a tree.
void		edt_view_names(BView* view, std::vector<std::string>* names);


// Sets the size of be_plain_font for the windows built while it lives.
class EdtPlainFontSize {
public:
								EdtPlainFontSize(float size);
								~EdtPlainFontSize();

private:
			BFont				fSaved;
};


// A looper that keeps the messages it gets (the application messenger of
// the windows).
class EdtRecorder : public BLooper {
public:
								EdtRecorder();

	virtual	void				MessageReceived(BMessage* message);

			std::vector<BMessage> Messages();
			int32				Count(uint32 what);

private:
			BLocker				fLock;
			std::vector<BMessage> fMessages;
};


// The nudge's sink: counts what it is given.
class EdtNudgeSink : public CalNudgeSink {
public:
								EdtNudgeSink();

	virtual	status_t			Send(BMessage* message);

			int32				Count();

private:
			std::mutex			fLock;
			int32				fCount;
};


// A query source that answers with the hits the test sets and gives the
// test the live target, for a CalEventStore over real scratch files (the
// reader is the production one).
class EdtQuerySource : public CalQuerySource {
public:
	virtual	status_t			Fetch(int64 from, int64 to,
									std::vector<CalQueryHit>* hits);
	virtual	status_t			StartLive(int64 from, int64 to,
									const BMessenger& target,
									std::vector<CalQueryHit>* hits);
	virtual	void				StopLive();

			void				SetHits(const std::vector<std::string>& paths);
			BMessenger			Target();

private:
			std::mutex			fLock;
			std::vector<CalQueryHit> fHits;
			BMessenger			fTarget;
};


// One test's world: a scratch root with the account directory "Work"
// holding the synced calendar "Calendar" (PIM:collection_href set) and the
// local calendars "Home" and "Trips"; the source model over it; a fixed
// zone (UTC+1), a fixed clock and the en_GB-like fake locale; the cal:io
// looper with a CalEventIo, its writer (Trash in the scratch root), undo
// stack and nudge (interval 1 s); a recorder for the application and a
// recorder of the questions the windows ask.
class EdtRig {
public:
								EdtRig();
								~EdtRig();

			bool				SetUp(const char* name);

			EventWindowContext	Context();
			EventWindow*		Open(const std::string& path);
			EventWindow*		OpenNew(int64 start, int64 end,
									bool allDay = false);
			// Before Open: the window gets this context instead.
			void				UseContext(const EventWindowContext& context);

			std::vector<EventAlertKind> Asked();
			std::vector<BString> AskedTexts();
			void				Answer(int32 value);

			int32				CountUndo();
			int32				CountNudges();
			void				AdvanceClock(int64 seconds);

			std::string			name;
			std::string			root;
			std::string			synced;
			std::string			local;
			std::string			trips;
			std::string			trash;
			CalFixedZone		zone;
			FakeCalLocale		locale;
			CalFixedClock		clock;
			CalSourceModel*		sources;
			CalEventWriter		writer;
			EdtNudgeSink		sink;
			CalSyncNudge		nudge;
			CalUndoStack		undo;
			BLooper*			io;
			CalEventIo*			handler;
			EdtRecorder*		app;

private:
			EventWindow*		_Prepare(EventWindow* window);

			BLocker				fLock;
			std::vector<EventAlertKind> fAsked;
			std::vector<BString> fTexts;
			int32				fAnswer;
			bool				fHasContext;
			EventWindowContext	fContext;
};


// The state of a window, read under its lock.
EventWindowState	edt_state(EventWindow* window);
bool				edt_wait_ready(EventWindow* window);
// Until the window has quit.
bool				edt_wait_closed(EventWindow* window,
						bigtime_t timeout = 5000000);
// Returns once the window has handled every message posted before (a
// synchronous round trip); false if it did not answer in 5 s.
bool				edt_sync(EventWindow* window);
// Quits a window that is still open (end of a test).
void				edt_close(EventWindow* window);

// Views by name, and their text (under the window's lock).
BView*				edt_view(EventWindow* window, const char* name);
BString				edt_text(EventWindow* window, const char* name);
void				edt_set_text(EventWindow* window, const char* name,
						const char* text);
bool				edt_enabled(EventWindow* window, const char* name);
bool				edt_visible(EventWindow* window, const char* name);
// Invokes a button (as a click); false if it is missing.
bool				edt_click(EventWindow* window, const char* name);
// Marks the item of a menu field whose message field (int32 "minutes" or
// string "key") has the value.
bool				edt_choose_alert(EventWindow* window, int32 minutes);
bool				edt_choose_calendar(EventWindow* window,
						const char* key);
// The label of a menu field's marked item.
BString				edt_marked(EventWindow* window, const char* name);


#endif	// CALENDAR_EDITOR_SUPPORT_H
