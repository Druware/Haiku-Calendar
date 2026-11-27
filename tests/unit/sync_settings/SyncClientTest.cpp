/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSyncClient against a fake server: this runner's own application,
// registered under a test signature, with a message filter that records
// the sync messages and answers them; and EnsureRunning with an injected
// launcher (standalone-calendar.md 6.2 and 6.3, area sync_settings).


#include <Application.h>
#include <Entry.h>
#include <Message.h>
#include <MessageFilter.h>
#include <OS.h>
#include <Path.h>

#include <HaikuCalendar/SyncProtocol.h>

#include "UnitTest.h"

#include "../../../src/calendar/model/CalSyncClient.h"


static const char* const kFakeServerSignature
	= "application/x-vnd.Druware-EmTest-sync_settings";

// The client addresses the server by signature; the runner is one.
EM_TEST_APP(kFakeServerSignature);


namespace {


const char* const kAbsentSignature
	= "application/x-vnd.Druware-EmTest-sync_settings-absent";


// Records kCalSyncMsgRefresh and kCalSyncMsgReload that reach be_app,
// answers each with fError as the server does, and drops it.
class FakeServer : public BMessageFilter {
public:
	FakeServer()
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE),
		fArrived(create_sem(0, "sync message arrived")),
		fError(B_OK),
		fWaiting(false)
	{
		if (be_app->Lock()) {
			be_app->AddCommonFilter(this);
			be_app->Unlock();
		}
	}

	~FakeServer()
	{
		if (be_app->Lock()) {
			be_app->RemoveCommonFilter(this);
			be_app->Unlock();
		}
		delete_sem(fArrived);
	}

	virtual filter_result Filter(BMessage* message, BHandler** /*target*/)
	{
		if (message->what != kCalSyncMsgRefresh
			&& message->what != kCalSyncMsgReload)
			return B_DISPATCH_MESSAGE;
		fMessage = *message;
		fWaiting = message->IsSourceWaiting();
		BMessage reply(B_REPLY);
		reply.AddInt32(kCalSyncFieldError, fError);
		message->SendReply(&reply);
		release_sem(fArrived);
		return B_SKIP_MESSAGE;
	}

	bool WaitForMessage()
	{
		return acquire_sem_etc(fArrived, 1, B_RELATIVE_TIMEOUT, 5000000)
			== B_OK;
	}

	sem_id		fArrived;
	status_t	fError;
	BMessage	fMessage;
	bool		fWaiting;
};


class FakeLauncher : public CalSyncLauncher {
public:
	FakeLauncher(status_t result)
		:
		fResult(result),
		fCalls(0)
	{
	}

	virtual status_t Launch()
	{
		fCalls++;
		return fResult;
	}

	status_t	fResult;
	int32		fCalls;
};


int32
count_fields(const BMessage& message)
{
	return message.CountNames(B_ANY_TYPE);
}


}	// namespace


TEST(SyncClientProtocolConstants)
{
	CHECK_EQ((uint32)kCalSyncMsgRefresh, (uint32)'CsRf');
	CHECK_EQ((uint32)kCalSyncMsgReload, (uint32)'CsRl');
	CHECK_STR_EQ(kCalSyncFieldId, "id");
	CHECK_STR_EQ(kCalSyncFieldForce, "force");
	CHECK_STR_EQ(kCalSyncFieldError, "error");
	CHECK_STR_EQ(kCalSyncProgramName, "calendar_sync");
	CalSyncClient client(kFakeServerSignature);
	CHECK_STR_EQ(client.Signature().String(), kFakeServerSignature);
}


TEST(SyncClientRefreshAll)
{
	FakeServer server;
	CalSyncClient client(kFakeServerSignature);
	CHECK_STATUS(client.Refresh(), B_OK);
	CHECK(server.WaitForMessage());
	CHECK_EQ(server.fMessage.what, (uint32)kCalSyncMsgRefresh);
	CHECK_EQ(count_fields(server.fMessage), (int32)0);
	CHECK(!server.fWaiting);

	// "" is every subscription too.
	CHECK_STATUS(client.Refresh(""), B_OK);
	CHECK(server.WaitForMessage());
	CHECK_EQ(count_fields(server.fMessage), (int32)0);
}


TEST(SyncClientRefreshOne)
{
	FakeServer server;
	CalSyncClient client(kFakeServerSignature);
	CHECK_STATUS(client.Refresh("6f1c2a9e-3b7d-4e21-9a55-0c8d1e2f3a4b",
		true), B_OK);
	CHECK(server.WaitForMessage());
	CHECK_EQ(server.fMessage.what, (uint32)kCalSyncMsgRefresh);
	CHECK_STR_EQ(server.fMessage.GetString(kCalSyncFieldId, ""),
		"6f1c2a9e-3b7d-4e21-9a55-0c8d1e2f3a4b");
	CHECK(server.fMessage.GetBool(kCalSyncFieldForce, false));
	CHECK_EQ(count_fields(server.fMessage), (int32)2);

	// Waiting returns the server's answer.
	server.fError = B_NAME_NOT_FOUND;
	CHECK_STATUS(client.Refresh("unknown", false, true), B_NAME_NOT_FOUND);
	CHECK(server.WaitForMessage());
	CHECK(server.fWaiting);
	CHECK_STR_EQ(server.fMessage.GetString(kCalSyncFieldId, ""), "unknown");
	CHECK_EQ(count_fields(server.fMessage), (int32)1);
	server.fError = B_BUSY;
	CHECK_STATUS(client.Refresh(NULL, false, true), B_BUSY);
	CHECK(server.WaitForMessage());
}


TEST(SyncClientReload)
{
	FakeServer server;
	CalSyncClient client(kFakeServerSignature);
	CHECK_STATUS(client.Reload(), B_OK);
	CHECK(server.WaitForMessage());
	CHECK_EQ(server.fMessage.what, (uint32)kCalSyncMsgReload);
	CHECK_EQ(count_fields(server.fMessage), (int32)0);
	CHECK(!server.fWaiting);

	CHECK_STATUS(client.Reload(true), B_OK);
	CHECK(server.WaitForMessage());
	CHECK(server.fWaiting);
}


TEST(SyncClientServerWithoutAnswer)
{
	// No filter: the runner's application does not understand the message,
	// and its answer has no error field.
	CalSyncClient client(kFakeServerSignature);
	CHECK_STATUS(client.Reload(true), B_BAD_REPLY);
}


TEST(SyncClientServerAbsent)
{
	CalSyncClient client(kAbsentSignature);
	status_t status = client.Refresh();
	CHECK(status == B_BAD_VALUE || status == B_BAD_PORT_ID);
	status = client.Refresh("id", true, true);
	CHECK(status == B_BAD_VALUE || status == B_BAD_PORT_ID);
	status = client.Reload();
	CHECK(status == B_BAD_VALUE || status == B_BAD_PORT_ID);
}


TEST(SyncClientEnsureRunning)
{
	// Running: the launcher is not used.
	FakeLauncher unused(B_ERROR);
	CalSyncClient running(kFakeServerSignature, &unused);
	CHECK_STATUS(running.EnsureRunning(), B_OK);
	CHECK_EQ(unused.fCalls, (int32)0);

	// Not running and the launch fails: its error.
	FakeLauncher failing(B_ENTRY_NOT_FOUND);
	CalSyncClient absent(kAbsentSignature, &failing);
	CHECK_STATUS(absent.EnsureRunning(), B_ENTRY_NOT_FOUND);
	CHECK_EQ(failing.fCalls, (int32)1);

	// Launched (or already running) but never reachable: a timeout after
	// the given time, one launch each.
	const status_t launched[] = { B_OK, B_ALREADY_RUNNING };
	for (size_t i = 0; i < sizeof(launched) / sizeof(launched[0]); i++) {
		FakeLauncher silent(launched[i]);
		CalSyncClient client(kAbsentSignature, &silent);
		bigtime_t start = system_time();
		CHECK_STATUS(client.EnsureRunning(200000), B_TIMED_OUT);
		bigtime_t elapsed = system_time() - start;
		CHECK(elapsed >= 200000 && elapsed < 2000000);
		CHECK_EQ(silent.fCalls, (int32)1);
	}
}


TEST(SyncClientSiblingLauncher)
{
	// The default launcher looks for calendar_sync next to the running
	// program, here the runner in the build's bin directory.
	BPath server(EM_BUILD_DIR "/bin", kCalSyncProgramName);
	if (BEntry(server.Path()).Exists())
		SKIP("a calendar_sync is built next to the runner");
	CalSyncSiblingLauncher launcher;
	CHECK_STATUS(launcher.Launch(), B_ENTRY_NOT_FOUND);
	CalSyncClient client(kAbsentSignature);
	CHECK_STATUS(client.EnsureRunning(), B_ENTRY_NOT_FOUND);
}
