/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_SUBS_SUPPORT_H
#define CALENDAR_SUBS_SUPPORT_H


// Helpers of the calendar_subs tests (standalone-calendar.md 9). The
// subscription windows are driven as docs/spikes/settings-ui-testing.md
// describes: built, Run() without Show(), locked with a timeout, their
// views found by name (UiNames.h). Their file work runs on a real cal:io
// looper holding a CalSubscriptionIo over a scratch settings directory; the
// calendar sync program is this runner itself, registered under a test
// signature, whose message filter records and answers kCalSyncMsgRefresh
// and kCalSyncMsgReload. Nothing outside the build tree is touched and no
// sync program is started.


#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include <Font.h>
#include <Locker.h>
#include <Looper.h>
#include <Message.h>
#include <MessageFilter.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>
#include <Window.h>

#include <HaikuCalendar/Subscriptions.h>

#include "../../support/ScratchUtil.h"
#include "../../../src/calendar/UiNames.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalSettings.h"
#include "../../../src/calendar/model/CalSources.h"
#include "../../../src/calendar/model/CalSubscriptionIo.h"
#include "../../../src/calendar/model/CalSyncClient.h"
#include "../../../src/calendar/ui/SubscriptionsWindow.h"


// The runner's signature: the client's sync program.
extern const char* const kSubsSyncSignature;
// A signature nobody has: the sync program is not running.
extern const char* const kSubsAbsentSignature;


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


// Records the sync messages that reach be_app and answers each with
// error, as calendar_sync does.
class SubsServer : public BMessageFilter {
public:
								SubsServer();
								~SubsServer();

	virtual	filter_result		Filter(BMessage* message, BHandler** target);

			std::vector<BMessage> Messages();
			int32				Count(uint32 what);

			status_t			error;

private:
			BLocker				fLock;
			std::vector<BMessage> fMessages;
};


class SubsLauncher : public CalSyncLauncher {
public:
	virtual	status_t			Launch() { calls++; return result; }

			status_t			result = B_ENTRY_NOT_FOUND;
			int32				calls = 0;
};


// A looper that keeps the messages it gets (the main window of the
// tests).
class SubsRecorder : public BLooper {
public:
								SubsRecorder();

	virtual	void				MessageReceived(BMessage* message);

			int32				Count(uint32 what);
			bool				Last(uint32 what, BMessage* message);

private:
			BLocker				fLock;
			std::vector<BMessage> fMessages;
};


// Sets the size of be_plain_font for the windows built while it lives.
class SubsPlainFontSize {
public:
								SubsPlainFontSize(float size);
								~SubsPlainFontSize();

private:
			BFont				fSaved;
};


// One test's world: a scratch root and settings directory, the source
// model over the root on its own looper, a fixed clock, the settings and
// their lock, cal:io with the CalSubscriptionIo, the fake sync program
// (or, with present false, none and a launcher that fails) and a recorder
// as the main window.
class SubsRig {
public:
								SubsRig();
								~SubsRig();

			bool				Make(const char* name, bool present = true);

			SubscriptionsContext Context();
	// Built and run without Show(); the list window waits for its first
	// reply, the editor for its state to leave loading.
			SubscriptionsWindow* OpenList();
			SubscriptionEditWindow* OpenEditor(const char* id,
									const BMessenger& owner = BMessenger());

	// subscriptions.settings as it is now (Load's status).
			status_t			LoadList(CalSubscriptions* list);
	// A subscription written before a window opens; its id.
			BString				AddSubscription(const char* name,
									const char* url, int32 interval = 3600);

			std::string			dir;
			std::string			root;
			std::string			settingsDir;
			CalFixedClock		clock;
			CalSettings			settings;
			BLocker				settingsLock;
			BLooper*			sourceLooper;
			CalSourceModel*		sources;
			SubsLauncher		launcher;
			CalSyncClient*		sync;
			BLooper*			io;
			CalSubscriptionIo*	handler;
			SubsRecorder*		main;
			SubsServer*			server;

private:
			std::vector<BMessenger> fWindows;
};


// Views by name in a window, under its lock.
BView*		subs_view(BWindow* window, const char* name);
BString		subs_text(BWindow* window, const char* name);
void		subs_set_text(BWindow* window, const char* name, const char* text);
bool		subs_enabled(BWindow* window, const char* name);
bool		subs_visible(BWindow* window, const char* name);
bool		subs_click(BWindow* window, const char* name);
// Marks the item of a menu field whose message's int32 field has value.
bool		subs_choose(BWindow* window, const char* name, const char* field,
				int32 value);
BString		subs_marked(BWindow* window, const char* name);
// Returns once the window has handled every message posted before.
bool		subs_sync(BWindow* window);
bool		subs_wait_closed(BWindow* window, bigtime_t timeout = 5000000);
SubscriptionEditState subs_state(SubscriptionEditWindow* window);
std::vector<BString> subs_rows(SubscriptionsWindow* window);
// The layout problems of a window after ResizeToPreferred, and its view
// names.
void		subs_layout(BWindow* window, std::vector<std::string>* bad,
				std::vector<std::string>* names);
// An int32 or string attribute on a directory, as the sync program
// writes it; RemoveAttr for NULL.
bool		subs_set_int32(const std::string& path, const char* name,
				const int32* value);
bool		subs_set_string(const std::string& path, const char* name,
				const char* value);


#endif	// CALENDAR_SUBS_SUPPORT_H
