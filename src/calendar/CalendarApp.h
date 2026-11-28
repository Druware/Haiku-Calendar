/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_APP_H
#define CALENDAR_APP_H


// Calendar, the Calendar application (docs/design/
// calendar-app.md section 5, package CA-6). Registered as
// kCalCalendarSignature with B_SINGLE_LAUNCH. It builds what every window
// shares (the display zone, the clock, the locale, the calendar sources on
// the application's looper, the event store on its cal:store looper and
// the settings) and the cal:io looper with the one CalEventIo, whose
// CalEventWriter and CalUndoStack serve the event windows and the views'
// drags alike (sections 3.7 and 4.3). It
// opens the main window and quits when that window has closed.
//
// The main window sends here what opens an event window or writes:
// kCalMsgOpenEvent (with "ref", or a key the store holds) opens an
// EventWindow for that file (or
// brings the one already open forward), kCalMsgNewEvent one for a new
// event, and kCalMsgMoveEvent with commit true (not cancelled) goes to
// cal:io, where CalGridMoveWriter writes it as a checked edit;
// kCalMsgDeleteEvent (with "ref") asks first, once per session (section
// 4.5), then moves the file to the Trash on cal:io. Refusals and failures
// go back to the main window's status line.
//
// From the event windows: kEventWindowMsgCalendarUsed makes that calendar
// the default of the next new event, kEventWindowMsgDeleteConfirmed ends
// the delete question for this session (section 4.5: asked once per
// session) and, with "ask_again" false, for good. Both are written to the
// settings and saved at once. The settings are shared with the main window
// under one lock.
//
// Opening files (CA-12, section 5.5). Files come as B_REFS_RECEIVED
// (Tracker, Open With, a launch by entry_ref) or as the arguments of the
// command line, also those of a later launch of the running application;
// those that arrive before the application is set up wait for it. A file
// below the calendar root is an event: the main window shows its day and
// selects it, and its event window opens. Any other file opens an
// ImportWindow previewing its events. Symbolic links are followed; a
// folder or a missing file is named in the status line.
//
// The menu item kUiMainCalendarFiles sends kCalMsgCalendarFiles here: after
// a confirmation it makes the Calendar the preferred application of
// text/calendar (CalPreferredApp::Use, the previous one kept in the
// settings), and while that is in effect the same item reads "Stop using
// Calendar for calendar files" and gives the type back. Nothing else
// changes the MIME database: not the build, not a start, not a test.
//
// From other teams (a replicant, docs/design/replicants.md 3.5, through
// BRoster::Launch): kCalMsgShowDate brings the main window forward at that
// date and view, kCalMsgOpenEvent opens the event's window as above. Both
// wait when they arrive before the application is set up (the message of
// a Launch that starts the application comes before B_READY_TO_RUN).
//
// At start, when subscriptions.settings lists a subscription, the sync
// server is started if it is not running (CalSyncClient::EnsureRunning,
// standalone-calendar.md 6.2); --sync names its signature.
//
// Subscriptions (section 9). The main window sends kCalMsgSubscriptions
// (the Subscriptions window, one at a time), kCalMsgRefreshSubscriptions,
// kCalMsgEditSubscription (a SubscriptionEditWindow) and
// kCalMsgRemoveSubscription (asked first). Their file work and the
// messages to the sync program run on cal:io in the CalSubscriptionIo;
// what its replies say goes to the status line.


#include <map>

#include <Application.h>
#include <Entry.h>
#include <Locker.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>
#include <StringList.h>

#include <vector>

#include "ViewInterface.h"
#include "model/CalImport.h"
#include "model/CalSettings.h"
#include "../testhook/SettingsTestHook.h"


class BLooper;
class CalClock;
class CalEventIo;
class CalEventWriter;
class CalGridMoveWriter;
class CalUndoStack;
struct CalEvent;
struct EventWindowContext;
struct SubscriptionsContext;
class CalEventStore;
class CalLocale;
class CalSourceModel;
class CalSubscriptionIo;
class CalSyncClient;
class CalViewFactory;
class CalZone;


// Dev builds only (release builds accept no option and ignore their
// arguments; section 5.4):
//   --calendar-root <dir>   absolute; read this instead of
//                           ~/Calendar (CalLocalRoot)
//   --settings-dir <dir>    absolute; calendar.settings here instead of
//                           CalPaths::SettingsDirectory
//   --sync <signature>      the calendar sync server's signature
//                           (kCalSyncSignature), for the tests' fake server
//   --now <yyyy-mm-ddThh:mm:ssZ>  a clock standing at that UTC time
//   --zone <name|+hh:mm|-hh:mm>   the display zone: a fixed offset, or a
//                           zone of the kit's table (CalKitZone)
//   --test-hook             enables the SettingsTestHook
// Arguments that do not start with "--" (and are no option's value) are
// files to open, in every build.
//
// With --test-hook the application also answers kCalMsgTestDescribe, the
// hook's companion for what the views draw (design D18; the hook itself
// sees named controls only): the reply (B_REPLY) has int32 "error", string
// "view" (day, week, month, year, or search while the search results are
// shown) and string "text", the DescribeForTest() of the view shown in the
// main window. Dev builds only; without --test-hook it is not understood.
#ifdef CAL_DEV_BUILD
enum {
	kCalMsgTestDescribe		= 'CaTd'
};
#endif
struct CalendarOptions {
								CalendarOptions();

	BStringList					files;

	BString						calendarRoot;
	BString						settingsDir;
	BString						syncSignature;
	bool						hasNow;
	int64						now;
	BString						zone;
	bool						testHook;
};


class CalendarApp : public BApplication
#ifdef CAL_DEV_BUILD
	, public SettingsTestOpener
#endif
{
public:
	// views makes the main window's views (not owned; NULL for none).
								CalendarApp(CalViewFactory* views);
	virtual						~CalendarApp();

	// Exit status for main(): 0, 1 when a directory cannot be found or
	// the store cannot be set up, 2 after invalid options.
			int					ExitStatus() const;

	// Parses argv (argv[0] is the program). B_BAD_VALUE for an unknown
	// option, a missing or empty argument, a relative directory, a time or
	// a zone that does not parse. The files are collected in every build
	// (up to a failing option), as given (relative paths too).
	static	status_t			ParseOptions(int32 argc,
									const char* const* argv,
									CalendarOptions* options);
	// "yyyy-mm-ddThh:mm:ssZ" to UTC epoch seconds; B_BAD_VALUE otherwise.
	static	status_t			ParseTime(const char* text, int64* utc);
	// The display zone for a --zone value: "" the system zone, "+hh:mm" or
	// "-hh:mm" a fixed offset (up to 18 hours), else a name the kit's zone
	// table knows. B_BAD_VALUE for anything else (*zone untouched).
	static	status_t			MakeZone(const char* spec, CalZone** zone);

	// The label of the menu item kUiMainCalendarFiles while the choice is
	// in effect or not.
	static	BString				CalendarFilesLabel(bool inEffect);

	virtual	void				ArgvReceived(int32 argc, char** argv);
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

#ifdef CAL_DEV_BUILD
	virtual	status_t			TestOpen(const BMessage& request);
#endif

private:
#ifdef CAL_DEV_BUILD
			void				_TestDescribe(BMessage* message);
#endif
			status_t			_Setup();
			EventWindowContext	_EventWindowContext();
			BRect				_EventWindowFrame();
			bool				_FindRef(const BMessage* message,
									entry_ref* ref) const;
			void				_OpenEventWindow(BMessage* message);
			void				_NewEventWindow(BMessage* message);
			void				_Delete(BMessage* message);
			void				_DeleteAnswered(BMessage* message);
			void				_Written(BMessage* reply);
			void				_Hint(const BString& text);
			void				_CalendarUsed(BMessage* message);
			void				_DeleteConfirmed(BMessage* message);
			status_t			_SaveSettings();
			void				_StartSync();
			SubscriptionsContext _SubscriptionsContext();
			void				_OpenSubscriptions();
			void				_OpenSubscriptionEditor(const char* id);
			void				_RemoveSubscription(BMessage* message);
			void				_SubscriptionReplied(BMessage* reply);

			void				_OpenFile(const entry_ref& ref);
			void				_OpenOwnEvent(const entry_ref& ref);
			void				_ShowInMainWindow(const CalEvent* event,
									int64 start, bool allDay);
			void				_Imported(BMessage* message);
			void				_CalendarFiles();
			void				_CalendarFilesAnswered(BMessage* message);
			void				_UpdateCalendarFilesItem();

			CalViewFactory*		fViewFactory;
			CalendarOptions		fOptions;
			bool				fArgvSeen;
			status_t			fOptionsStatus;
			int					fExitStatus;

			BPath				fRoot;
			BPath				fSettingsDirectory;
			CalSettings			fSettings;
			CalZone*			fZone;
			CalClock*			fClock;
			CalLocale*			fLocale;
			CalSourceModel*		fSources;
			CalEventStore*		fStore;
			BLooper*			fIo;
			CalEventWriter*		fWriter;
			CalUndoStack*		fUndo;
			CalEventIo*			fEventIo;
			CalSyncClient*		fSync;
			CalSubscriptionIo*	fSubscriptionIo;
			BMessenger			fSubscriptionsWindow;
			CalGridMoveWriter*	fMoveWriter;
			BHandler*			fMoves;			// the drags' writes
			BLocker				fSettingsLock;
			bool				fAskBeforeDelete;	// this session
			std::map<int32, entry_ref> fDeletes;	// waiting for an answer
			int32				fNextDelete;
			int32				fEventWindows;		// opened, for cascading
			CalContext			fContext;
			BMessenger			fWindow;
			bool				fReady;			// set up: files open at once
			std::vector<entry_ref> fPendingFiles;
			std::vector<BMessage> fPendingRequests;
			CalSystemMimeDatabase fMime;
#ifdef CAL_DEV_BUILD
			SettingsTestHook*	fHook;
#endif
};


#endif	// CALENDAR_APP_H
