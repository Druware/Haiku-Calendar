/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalSyncClient.h"

#include <Application.h>
#include <Directory.h>
#include <Entry.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <Roster.h>

#include <HaikuCalendar/SyncProtocol.h>


namespace {


const bigtime_t kMessageTimeout = 1000000;
const bigtime_t kPollInterval = 20000;


}	// namespace


CalSyncLauncher::~CalSyncLauncher()
{
}


status_t
CalSyncSiblingLauncher::Launch()
{
	if (be_app == NULL || be_roster == NULL)
		return B_NO_INIT;
	app_info info;
	status_t status = be_roster->GetRunningAppInfo(be_app->Team(), &info);
	BEntry application(&info.ref);
	BDirectory directory;
	if (status == B_OK)
		status = application.GetParent(&directory);
	BEntry program;
	if (status == B_OK)
		status = program.SetTo(&directory, kCalSyncProgramName);
	if (status == B_OK && !program.Exists())
		status = B_ENTRY_NOT_FOUND;
	entry_ref ref;
	if (status == B_OK)
		status = program.GetRef(&ref);
	if (status == B_OK)
		status = be_roster->Launch(&ref);
	return status;
}


CalSyncClient::CalSyncClient(const char* signature, CalSyncLauncher* launcher)
	:
	fSignature(signature),
	fLauncher(launcher != NULL ? launcher : &fDefaultLauncher)
{
}


status_t
CalSyncClient::EnsureRunning(bigtime_t timeout)
{
	if (BMessenger(fSignature.String()).IsValid())
		return B_OK;
	status_t status = fLauncher->Launch();
	if (status != B_OK && status != B_ALREADY_RUNNING)
		return status;
	bigtime_t deadline = system_time() + timeout;
	while (!BMessenger(fSignature.String()).IsValid()) {
		if (system_time() >= deadline)
			return B_TIMED_OUT;
		snooze(kPollInterval);
	}
	return B_OK;
}


status_t
CalSyncClient::Refresh(const char* id, bool force, bool wait)
{
	BMessage message(kCalSyncMsgRefresh);
	if (id != NULL && id[0] != '\0')
		message.AddString(kCalSyncFieldId, id);
	if (force)
		message.AddBool(kCalSyncFieldForce, true);
	return _Send(&message, wait);
}


status_t
CalSyncClient::Reload(bool wait)
{
	BMessage message(kCalSyncMsgReload);
	return _Send(&message, wait);
}


status_t
CalSyncClient::_Send(BMessage* message, bool wait)
{
	status_t status = B_OK;
	BMessenger sync(fSignature.String(), -1, &status);
	if (status != B_OK)
		return status;
	if (!wait) {
		// An invalid reply messenger: the server's reply is dropped.
		return sync.SendMessage(message, BMessenger(), kMessageTimeout);
	}
	BMessage reply;
	status = sync.SendMessage(message, &reply, kMessageTimeout,
		kMessageTimeout);
	if (status != B_OK)
		return status;
	int32 error;
	if (reply.what != B_REPLY
		|| reply.FindInt32(kCalSyncFieldError, &error) != B_OK)
		return B_BAD_REPLY;
	return error;
}
