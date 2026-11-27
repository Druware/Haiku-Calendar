/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_CLIENT_H
#define CAL_SYNC_CLIENT_H


// The apps' side of the sync server calendar_sync (standalone-calendar.md
// sections 6.2 and 6.3): starts it when it is not running and sends it the
// messages of HaikuCalendar/SyncProtocol.h. The signature is injectable
// (the Calendar's dev option --sync) so tests talk to a fake server, and
// so is the launcher. UI-free; any thread.


#include <String.h>
#include <SupportDefs.h>


class BMessage;


// Starts the server. B_OK or B_ALREADY_RUNNING mean it is (being) started.
class CalSyncLauncher {
public:
	virtual					~CalSyncLauncher();
	virtual	status_t		Launch() = 0;
};


// The default launcher: kCalSyncProgramName in the directory of the running
// application (so a dev build finds the server of its own build/dev/bin),
// with BRoster::Launch. B_NO_INIT without be_app, B_ENTRY_NOT_FOUND when
// there is no such file.
class CalSyncSiblingLauncher : public CalSyncLauncher {
public:
	virtual	status_t		Launch();
};


static const char* const kCalSyncProgramName = "calendar_sync";


class CalSyncClient {
public:
	// launcher is not owned; NULL is a CalSyncSiblingLauncher.
							CalSyncClient(const char* signature,
								CalSyncLauncher* launcher = NULL);

			const BString&	Signature() const { return fSignature; }

	// B_OK at once when the server runs; else launches it and waits up to
	// timeout for it to be reachable: the launcher's error, or B_TIMED_OUT.
			status_t		EnsureRunning(bigtime_t timeout = 3000000);

	// kCalSyncMsgRefresh for id (NULL or "": every subscription). Without
	// wait the message is sent with no reply expected and the result is
	// the send's; with wait it is the reply's error (B_NAME_NOT_FOUND for
	// an unknown id), each step bounded by 1 s. A server that is not
	// running is the messenger's error (B_BAD_VALUE or B_BAD_PORT_ID).
			status_t		Refresh(const char* id = NULL, bool force = false,
								bool wait = false);
	// kCalSyncMsgReload, as Refresh.
			status_t		Reload(bool wait = false);

private:
			status_t		_Send(BMessage* message, bool wait);

			BString			fSignature;
			CalSyncLauncher* fLauncher;
			CalSyncSiblingLauncher fDefaultLauncher;
};


#endif	// CAL_SYNC_CLIENT_H
