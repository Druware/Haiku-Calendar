/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SyncApp.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <Directory.h>
#include <FindDirectory.h>
#include <MessageRunner.h>

#include <HaikuCalendar/BuildConfig.h>
#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/Paths.h>
#include <HaikuCalendar/Subscriptions.h>
#include <HaikuCalendar/SyncProtocol.h>

#include "CalClock.h"
#include "Worker.h"


namespace {


const char* const kComponent = "sync.app";
const bigtime_t kStopTimeout = 10000000;


#ifdef CAL_DEV_BUILD
// Appends the absolute directories of a colon-separated list; false for a
// relative one.
bool
add_paths(const char* list, BStringList* paths)
{
	BStringList parts;
	BString(list).Split(":", true, parts);
	for (int32 i = 0; i < parts.CountStrings(); i++) {
		if (parts.StringAt(i)[0] != '/')
			return false;
		paths->Add(parts.StringAt(i));
	}
	return true;
}
#endif


std::vector<BPath>
add_on_roots(const SyncOptions& options)
{
	std::vector<BPath> roots;
#ifdef CAL_DEV_BUILD
	roots.push_back(BPath(kCalDevAddOnRoot, "sources"));
	BStringList paths;
	const char* environment = getenv("CAL_ADDON_PATH");
	if (environment != NULL && !add_paths(environment, &paths)) {
		CalLog::Write(kCalLogWarning, kComponent, B_BAD_VALUE,
			"CAL_ADDON_PATH has a relative directory; it is ignored");
		paths.MakeEmpty();
	}
	paths.Add(options.addOnPaths);
	for (int32 i = 0; i < paths.CountStrings(); i++)
		roots.push_back(BPath(paths.StringAt(i).String()));
#else
	(void)options;
	CalPaths::AddOnSearchPaths(&roots);
#endif
	return roots;
}


}	// namespace


SyncApp::SyncApp(const SyncOptions& options, status_t* error)
	:
	BApplication(kCalSyncSignature, error),
	fOptions(options),
	fClock(NULL),
	fWorker(NULL),
	fTimer(NULL),
	fExitStatus(0)
{
}


SyncApp::~SyncApp()
{
	delete fTimer;
	delete fWorker;
	delete fClock;
	CalLog::SetSink(NULL);
}


/*static*/ status_t
SyncApp::ParseOptions(int32 argc, const char* const* argv,
	SyncOptions* options)
{
#ifdef CAL_DEV_BUILD
	for (int32 i = 1; i < argc; i++) {
		const char* option = argv[i];
		if (strcmp(option, "--no-timer") == 0) {
			options->noTimer = true;
			continue;
		}
		if (i + 1 >= argc || argv[i + 1][0] == '\0')
			return B_BAD_VALUE;
		const char* value = argv[++i];
		BString* directory = NULL;
		if (strcmp(option, "--root") == 0)
			directory = &options->root;
		else if (strcmp(option, "--settings-dir") == 0)
			directory = &options->settingsDir;
		else if (strcmp(option, "--log-dir") == 0)
			directory = &options->logDir;
		else if (strcmp(option, "--addon-path") == 0) {
			if (!add_paths(value, &options->addOnPaths))
				return B_BAD_VALUE;
		} else if (strcmp(option, "--now") == 0) {
			char* end = NULL;
			long long now = strtoll(value, &end, 10);
			if (end == value || *end != '\0' || now <= 0)
				return B_BAD_VALUE;
			options->fixedClock = true;
			options->now = now;
		} else
			return B_BAD_VALUE;
		if (directory != NULL) {
			if (value[0] != '/')
				return B_BAD_VALUE;
			*directory = value;
		}
	}
	return B_OK;
#else
	(void)argc;
	(void)argv;
	(void)options;
	return B_OK;
#endif
}


int
SyncApp::ExitStatus() const
{
	return fExitStatus;
}


void
SyncApp::ReadyToRun()
{
	BPath logPath;
	status_t status = fOptions.logDir.IsEmpty()
		? find_directory(B_USER_LOG_DIRECTORY, &logPath, true)
		: logPath.SetTo(fOptions.logDir.String());
	if (status == B_OK)
		status = create_directory(logPath.Path(), 0700);
	if (status == B_OK)
		status = logPath.Append(kCalLogFileName);
	if (status == B_OK)
		status = fLog.Open(logPath.Path());
	if (status == B_OK)
		CalLog::SetSink(&fLog);
	CalLog::Write(kCalLogInfo, kComponent, B_OK, "calendar_sync %s started",
		kCalVersionString);
	if (status != B_OK)
		CalLog::Write(kCalLogError, kComponent, status, "no log file");

	status = fOptions.root.IsEmpty() ? CalPaths::LocalRoot(&fRoot)
		: fRoot.SetTo(fOptions.root.String());
	if (status == B_OK) {
		status = fOptions.settingsDir.IsEmpty()
			? CalPaths::SettingsDirectory(&fSettingsDirectory, false)
			: fSettingsDirectory.SetTo(fOptions.settingsDir.String());
	}
	if (status != B_OK) {
		CalLog::Write(kCalLogError, kComponent, status,
			"the directories cannot be found");
		fExitStatus = 1;
		Quit();
		return;
	}

	if (fOptions.fixedClock)
		fClock = new CalFixedClock(fOptions.now);
	else
		fClock = new CalSystemClock;
	fWorker = new CalSyncWorker(fRoot.Path(), add_on_roots(fOptions), *fClock,
		BMessenger(this));
	status = fWorker->Start();
	if (status != B_OK) {
		CalLog::Write(kCalLogError, kComponent, status,
			"the worker cannot start");
		fExitStatus = 1;
		Quit();
		return;
	}
	// An unusable file must not remove the mirrors: nothing is reconciled.
	CalSubscriptions list;
	if (_Load(&list) == B_OK)
		fWorker->Reload(list, true);
}


void
SyncApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalSyncMsgRefresh:
		{
			const char* id = NULL;
			if (message->FindString(kCalSyncFieldId, &id) != B_OK)
				id = NULL;
			bool force = message->GetBool(kCalSyncFieldForce, false);
			_Reply(message, fWorker != NULL
				? fWorker->QueueRefresh(id, force) : B_NO_INIT);
			break;
		}
		case kCalSyncMsgReload:
		{
			if (fWorker == NULL) {
				_Reply(message, B_NO_INIT);
				break;
			}
			CalSubscriptions list;
			status_t status = _Load(&list);
			if (status == B_OK)
				fWorker->Reload(list, false);
			_Reply(message, status);
			break;
		}
		case kCalSyncMsgArm:
			_Arm(message->GetInt64("due", CalSyncScheduler::kNever));
			break;
		case kCalSyncMsgTimer:
			if (fWorker != NULL)
				fWorker->QueueDue();
			break;
		default:
			BApplication::MessageReceived(message);
	}
}


bool
SyncApp::QuitRequested()
{
	delete fTimer;
	fTimer = NULL;
	if (fWorker != NULL && !fWorker->Stop(kStopTimeout)) {
		// A thread inside an add-on cannot be stopped (section 7.3).
		CalLog::Write(kCalLogError, kComponent, B_TIMED_OUT,
			"the worker did not stop; the server ends");
		_exit(1);
	}
	CalLog::Write(kCalLogInfo, kComponent, B_OK, "calendar_sync stopped");
	return true;
}


// B_OK with the list (also an empty one for a missing file); B_BAD_DATA
// for an unusable file, logged.
status_t
SyncApp::_Load(CalSubscriptions* list)
{
	status_t status = list->Load(fSettingsDirectory.Path());
	if (status == B_ENTRY_NOT_FOUND)
		return B_OK;
	if (status != B_OK) {
		CalLog::Write(kCalLogError, kComponent, status,
			"the subscriptions file cannot be used; nothing changes");
	}
	return status;
}


void
SyncApp::_Arm(int64 due)
{
	delete fTimer;
	fTimer = NULL;
	if (fOptions.noTimer || due == CalSyncScheduler::kNever)
		return;
	int64 seconds = due - fClock->Now();
	// At most a day: a long delay is re-armed at the wake-up.
	if (seconds > 24 * 3600)
		seconds = 24 * 3600;
	bigtime_t delay = seconds > 0 ? seconds * 1000000LL : 100000;
	BMessage timer(kCalSyncMsgTimer);
	fTimer = new BMessageRunner(BMessenger(this), &timer, delay, 1);
}


void
SyncApp::_Reply(BMessage* message, status_t status)
{
	BMessage reply(B_REPLY);
	reply.AddInt32(kCalSyncFieldError, status);
	message->SendReply(&reply);
}
