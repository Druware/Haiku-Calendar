/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef EVENT_APP_H
#define EVENT_APP_H


// Event, the Event application (docs/design/note-event-apps.md
// Part C): edits one event per window with the Calendar's own EventWindow
// (src/calendar/shared.mk). Registered as kCalEventSignature with
// B_SINGLE_LAUNCH. It builds what the Calendar builds for its event windows
// (zone, clock, locale, calendar sources, the cal:io looper with one
// CalEventIo), without the main window and without the live event store
// (the windows check for changes when activated).
//
// Opening files: as the Calendar does (B_REFS_RECEIVED, or the arguments
// of the command line, also those of a later launch). A file below the
// calendar root opens its EventWindow (an open one comes forward); any
// other file opens an ImportWindow previewing its events; a folder or a
// missing file is named in an alert. No file: a new event at the next full
// hour, one hour long, in the default calendar; B_SILENT_RELAUNCH does the
// same. The application quits when its last window (or alert) has closed.
//
// The default calendar and the "ask before deleting" choice are the
// Calendar's settings (CalSettings): read when a window opens, and written
// back at once (read, change, save) when a window reports them. The
// preferred application of text/calendar is never changed here: the
// release build only declares the type as supported.


#include <Application.h>
#include <Entry.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>
#include <StringList.h>

#include <vector>


class BLooper;
class CalClock;
class CalEventIo;
class CalEventWriter;
class CalLocale;
class CalNudgeSink;
class CalSourceModel;
class CalSyncNudge;
class CalUndoStack;
class CalZone;
struct EventWindowContext;


// Dev builds only (release builds accept no option and ignore arguments
// that start with "--"):
//   --calendar-root <dir>   absolute; instead of CalChooseRoot's root
//   --settings-dir <dir>    absolute; calendar.settings (and the daemon's
//                           accounts) here instead of
//                           CalPaths::SettingsDirectory
//   --daemon <signature>    the sync nudge's address (kCalDaemonSignature)
// Other arguments are files to open, in every build.
struct EventOptions {
								EventOptions();

	BStringList					files;
	BString						calendarRoot;
	BString						settingsDir;
	BString						daemonSignature;
};


// What a file opens as.
enum EventOpenKind {
	kEventOpenEvent = 0,		// below the calendar root: an EventWindow
	kEventOpenImport,			// elsewhere: an ImportWindow
	kEventOpenFolder,			// a folder: refused
	kEventOpenMissing			// missing or unreadable: refused
};


class EventApp : public BApplication {
public:
								EventApp();
	virtual						~EventApp();

	// 0, 1 when the directories cannot be found, 2 after invalid options.
			int					ExitStatus() const;

	// argv[0] is the program. B_BAD_VALUE for an unknown option, a missing
	// or empty value, or a relative directory.
	static	status_t			ParseOptions(int32 argc,
									const char* const* argv,
									EventOptions* options);
	// The decision for ref (symbolic links followed into *target).
	static	EventOpenKind		Classify(const char* root,
									const entry_ref& ref, entry_ref* target,
									status_t* error);
	// The start of the next full local hour after now (UTC seconds).
	static	int64				NextFullHour(const CalZone& zone, int64 now);
	// Read, change, save of the settings file in directory.
	static	status_t			RememberCalendar(const char* directory,
									const char* key);
	static	status_t			RememberNoDeleteQuestion(
									const char* directory);

	virtual	void				ArgvReceived(int32 argc, char** argv);
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

private:
			status_t			_Setup();
			EventWindowContext	_Context();
			BRect				_Frame();
			void				_OpenFile(const entry_ref& ref);
			void				_NewEvent();
			void				_Problem(const BString& text);
			void				_Opened();
			void				_Closed();

			EventOptions		fOptions;
			bool				fArgvSeen;
			status_t			fOptionsStatus;
			int					fExitStatus;
			bool				fReady;
			bool				fHadFiles;
			std::vector<entry_ref> fPendingFiles;

			BPath				fRoot;
			BPath				fSettingsDirectory;
			bool				fAskBeforeDelete;	// this session
			bool				fAccountCalendars;	// CalChooseRoot; true with
											// --calendar-root
			CalZone*			fZone;
			CalClock*			fClock;
			CalLocale*			fLocale;
			CalSourceModel*		fSources;
			CalNudgeSink*		fSyncSink;
			BLooper*			fIo;
			CalEventWriter*		fWriter;
			CalSyncNudge*		fNudge;
			CalUndoStack*		fUndo;
			CalEventIo*			fEventIo;
			int32				fOpen;			// windows and alerts
			int32				fCascade;
};


#endif	// EVENT_APP_H
