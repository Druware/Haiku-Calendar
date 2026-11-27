/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_APP_H
#define CAL_SYNC_APP_H


// calendar_sync, the calendar subscription server (standalone-calendar.md
// section 6): a background application (kCalSyncSignature,
// B_SINGLE_LAUNCH | B_BACKGROUND_APP) with no window. It reads
// subscriptions.settings (never writes it), keeps the mirrors in
// <root>/Subscriptions current through the source add-ons on its one
// worker thread (CalSyncWorker), and answers the messages of
// <HaikuCalendar/SyncProtocol.h>. One one-shot BMessageRunner wakes it at
// the earliest due time; between wake-ups it does nothing. It logs to
// <B_USER_LOG_DIRECTORY>/<kCalLogFileName> (CalLogFile) and never logs an
// address, a path, an event's text or a header value.
//
// Start: the add-ons are loaded, the directories reconciled, the new ones
// refreshed and the due ones queued with a jitter of up to 30 s.
// kCalSyncMsgReload: subscriptions.settings is read again (an unusable
// file is an ERROR and changes nothing; a missing one is an empty list),
// then reconciled as at the start. B_QUIT_REQUESTED: the running fetch is
// cancelled and the worker given 10 s; a worker that does not end makes
// the process end with _exit(1) (logged).


#include <Application.h>
#include <Path.h>
#include <String.h>
#include <StringList.h>

#include <vector>

#include "LogFile.h"


class BMessageRunner;
class CalClock;
class CalSubscriptions;
class CalSyncWorker;


// Dev builds only (release builds accept no option and ignore every
// argument):
//   --root <dir>               absolute; the calendar root instead of
//                              ~/Calendar
//   --settings-dir <dir>       absolute; subscriptions.settings here
//                              instead of CalPaths::SettingsDirectory
//   --addon-path <dir>[:<dir>] absolute; more add-on roots, after
//                              kCalDevAddOnRoot/sources and CAL_ADDON_PATH
//   --log-dir <dir>            absolute; the log here instead of
//                              B_USER_LOG_DIRECTORY
//   --now <epoch>              a fixed clock
//   --no-timer                 no wake-ups: refreshes only on request and
//                              for new subscriptions
struct SyncOptions {
	BString						root;
	BString						settingsDir;
	BString						logDir;
	BStringList					addOnPaths;
	bool						fixedClock = false;
	int64						now = 0;
	bool						noTimer = false;
};


class SyncApp : public BApplication {
public:
								SyncApp(const SyncOptions& options,
									status_t* error);
	virtual						~SyncApp();

	// argv[0] is the program. B_BAD_VALUE for an unknown option, a missing
	// or empty value, a relative directory or a --now that is not a
	// number.
	static	status_t			ParseOptions(int32 argc,
									const char* const* argv,
									SyncOptions* options);

			int					ExitStatus() const;

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			status_t			_Load(CalSubscriptions* list);
			void				_Arm(int64 due);
			void				_Reply(BMessage* message, status_t status);

			SyncOptions			fOptions;
			BPath				fRoot;
			BPath				fSettingsDirectory;
			CalLogFile			fLog;
			CalClock*			fClock;
			CalSyncWorker*		fWorker;
			BMessageRunner*		fTimer;
			int					fExitStatus;
};


#endif	// CAL_SYNC_APP_H
