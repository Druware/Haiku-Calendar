/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_APP_H
#define CALENDAR_APP_H


// EnhancedMailCalendar, the Calendar application (docs/design/
// calendar-app.md section 5, package CA-6). Registered as
// kEmCalendarSignature with B_SINGLE_LAUNCH. It builds what every window
// shares (the display zone, the clock, the locale, the calendar sources on
// the application's looper, the event store on its cal:store looper, the
// settings and the sync sink) and the cal:io looper with the one
// CalEventIo, whose CalEventWriter, CalSyncNudge and CalUndoStack serve
// the event windows and the views' drags alike (sections 3.7 and 4.3). It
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


#include <map>

#include <Application.h>
#include <Entry.h>
#include <Locker.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>

#include "ViewInterface.h"
#include "model/CalSettings.h"
#include "../preferences/SettingsTestHook.h"


class BLooper;
class CalClock;
class CalEventIo;
class CalEventWriter;
class CalGridMoveWriter;
class CalSyncNudge;
class CalUndoStack;
struct EventWindowContext;
class CalEventStore;
class CalLocale;
class CalNudgeSink;
class CalSourceModel;
class CalViewFactory;
class CalZone;


// Dev builds only (release builds accept no option and ignore their
// arguments; section 5.4):
//   --calendar-root <dir>   absolute; read this instead of
//                           EmPaths::CalendarRoot
//   --settings-dir <dir>    absolute; calendar.settings goes here instead
//                           of EmPaths::SettingsDirectory
//   --daemon <signature>    the daemon Sync now and the nudge address
//                           (kEmDaemonSignature)
//   --now <yyyy-mm-ddThh:mm:ssZ>  a clock standing at that UTC time
//   --zone <name|+hh:mm|-hh:mm>   the display zone: a fixed offset, or a
//                           zone of the kit's table (CalKitZone)
//   --test-hook             enables the SettingsTestHook
// Arguments that do not start with "--" are left for opening files
// (CA-12).
struct CalendarOptions {
								CalendarOptions();

	BString						calendarRoot;
	BString						settingsDir;
	BString						daemonSignature;
	bool						hasNow;
	int64						now;
	BString						zone;
	bool						testHook;
};


class CalendarApp : public BApplication
#ifdef EM_DEV_BUILD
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
	// a zone that does not parse.
	static	status_t			ParseOptions(int32 argc,
									const char* const* argv,
									CalendarOptions* options);
	// "yyyy-mm-ddThh:mm:ssZ" to UTC epoch seconds; B_BAD_VALUE otherwise.
	static	status_t			ParseTime(const char* text, int64* utc);
	// The display zone for a --zone value: "" the system zone, "+hh:mm" or
	// "-hh:mm" a fixed offset (up to 18 hours), else a name the kit's zone
	// table knows. B_BAD_VALUE for anything else (*zone untouched).
	static	status_t			MakeZone(const char* spec, CalZone** zone);

	virtual	void				ArgvReceived(int32 argc, char** argv);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

#ifdef EM_DEV_BUILD
	virtual	status_t			TestOpen(const BMessage& request);
#endif

private:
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
			void				_SaveSettings();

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
			CalNudgeSink*		fSyncSink;
			BLooper*			fIo;
			CalEventWriter*		fWriter;
			CalSyncNudge*		fNudge;
			CalUndoStack*		fUndo;
			CalEventIo*			fEventIo;
			CalGridMoveWriter*	fMoveWriter;
			BHandler*			fMoves;			// the drags' writes
			BLocker				fSettingsLock;
			bool				fAskBeforeDelete;	// this session
			std::map<int32, entry_ref> fDeletes;	// waiting for an answer
			int32				fNextDelete;
			int32				fEventWindows;		// opened, for cascading
			CalContext			fContext;
			BMessenger			fWindow;
#ifdef EM_DEV_BUILD
			SettingsTestHook*	fHook;
#endif
};


#endif	// CALENDAR_APP_H
