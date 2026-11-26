/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// CalSyncNudge: one kCalDaemonMsgCheckNow per 10 s, the folded trailing nudge,
// with a fixed clock and a recording sink; and CalDaemonNudgeSink against
// this runner's own application (section 4.3 item 4 of
// docs/design/calendar-app.md, area calendar_search).


#include <vector>

#include <Application.h>
#include <Looper.h>
#include <Message.h>
#include <MessageFilter.h>
#include <OS.h>

#include "../../../src/calendar/model/CalDaemon.h"

#include "UnitTest.h"

#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalSyncNudge.h"


static const char* const kCalendarSearchTestSignature
	= "application/x-vnd.Druware-EmTest-calendar_search";

// The production sink addresses an application by signature; the runner is
// one.
EM_TEST_APP(kCalendarSearchTestSignature);


namespace {


const int64 kStart = 1794398400;	// 2026-11-11 12:00:00 UTC


class RecordingSink : public CalNudgeSink {
public:
	RecordingSink()
		:
		fStatus(B_OK)
	{
	}

	virtual status_t Send(BMessage* message)
	{
		fMessages.push_back(*message);
		return fStatus;
	}

	std::vector<BMessage>	fMessages;
	status_t				fStatus;
};


bool
is_calendar_check_now(const BMessage& message)
{
	int32 service = 0;
	bool manual = false;
	type_code type;
	int32 count = 0;
	return message.what == kCalDaemonMsgCheckNow
		&& message.FindInt32("service", &service) == B_OK
		&& service == (int32)kCalDaemonServiceCalendar
		&& message.FindBool("manual", &manual) == B_OK && manual
		&& message.GetInfo("account", &type, &count) == B_NAME_NOT_FOUND
		&& message.CountNames(B_ANY_TYPE) == 2;
}


// Captures kCalDaemonMsgCheckNow messages that reach be_app and drops them.
class CaptureFilter : public BMessageFilter {
public:
	CaptureFilter()
		:
		BMessageFilter(B_ANY_DELIVERY, B_ANY_SOURCE, kCalDaemonMsgCheckNow),
		fArrived(create_sem(0, "nudge arrived"))
	{
	}

	~CaptureFilter()
	{
		delete_sem(fArrived);
	}

	virtual filter_result Filter(BMessage* message, BHandler** /*target*/)
	{
		fMessage = *message;
		fReturnAddress = message->ReturnAddress();
		release_sem(fArrived);
		return B_SKIP_MESSAGE;
	}

	sem_id		fArrived;
	BMessage	fMessage;
	BMessenger	fReturnAddress;
};


}	// namespace


TEST(CalSyncNudgeMessage)
{
	BMessage message('junk');
	message.AddString("account", "left over");
	CalSyncNudge::MakeMessage(&message);
	CHECK(is_calendar_check_now(message));
}


TEST(CalSyncNudgeFirstWriteSendsAtOnce)
{
	CalFixedClock clock(kStart);
	RecordingSink sink;
	CalSyncNudge nudge(clock, sink);
	CHECK(!nudge.Pending());
	CHECK_EQ(nudge.DelayUntilDue(), (int64)-1);
	status_t status = B_ERROR;
	CHECK_EQ(nudge.Wrote(&status), (int64)0);
	CHECK_STATUS(status, B_OK);
	CHECK_EQ(sink.fMessages.size(), (size_t)1);
	CHECK(is_calendar_check_now(sink.fMessages[0]));
	CHECK(!nudge.Pending());
	CHECK_EQ(nudge.CountSent(), (int32)1);
	// Nothing pending: a pulse sends nothing.
	clock.Advance(60);
	CHECK(!nudge.Pulse());
	CHECK_EQ(sink.fMessages.size(), (size_t)1);
}


TEST(CalSyncNudgeFoldsWritesIntoOneTrailingNudge)
{
	CalFixedClock clock(kStart);
	RecordingSink sink;
	CalSyncNudge nudge(clock, sink);
	CHECK_EQ(nudge.Wrote(), (int64)0);

	// Writes at +3, +4 and +9 s: one pending nudge, due at +10.
	clock.Advance(3);
	CHECK_EQ(nudge.Wrote(), (int64)7);
	CHECK(nudge.Pending());
	clock.Advance(1);
	CHECK_EQ(nudge.Wrote(), (int64)6);
	clock.Advance(5);
	status_t status = B_ERROR;
	CHECK_EQ(nudge.Wrote(&status), (int64)1);
	CHECK_STATUS(status, B_OK);
	CHECK_EQ(sink.fMessages.size(), (size_t)1);

	// Not yet due.
	CHECK(!nudge.Pulse());
	CHECK_EQ(nudge.DelayUntilDue(), (int64)1);
	CHECK_EQ(sink.fMessages.size(), (size_t)1);

	// Due at +10: exactly one more nudge.
	clock.Advance(1);
	CHECK_EQ(nudge.DelayUntilDue(), (int64)0);
	status = B_ERROR;
	CHECK(nudge.Pulse(&status));
	CHECK_STATUS(status, B_OK);
	CHECK_EQ(sink.fMessages.size(), (size_t)2);
	CHECK(is_calendar_check_now(sink.fMessages[1]));
	CHECK(!nudge.Pending());
	CHECK(!nudge.Pulse());
	CHECK_EQ(sink.fMessages.size(), (size_t)2);

	// The interval counts from the trailing nudge: a write at +12 waits
	// until +20.
	clock.Advance(2);
	CHECK_EQ(nudge.Wrote(), (int64)8);
	clock.Advance(8);
	CHECK(nudge.Pulse());
	CHECK_EQ(sink.fMessages.size(), (size_t)3);
	CHECK_EQ(nudge.CountSent(), (int32)3);
}


TEST(CalSyncNudgeLatePulseStillSendsOnce)
{
	CalFixedClock clock(kStart);
	RecordingSink sink;
	CalSyncNudge nudge(clock, sink);
	nudge.Wrote();
	clock.Advance(2);
	CHECK_EQ(nudge.Wrote(), (int64)8);
	// The owner's timer fires late: the nudge goes out once.
	clock.Advance(100);
	CHECK(nudge.Pulse());
	CHECK(!nudge.Pulse());
	CHECK_EQ(sink.fMessages.size(), (size_t)2);
}


TEST(CalSyncNudgeAfterTheIntervalSendsAtOnce)
{
	CalFixedClock clock(kStart);
	RecordingSink sink;
	CalSyncNudge nudge(clock, sink);
	nudge.Wrote();
	clock.Advance(10);
	CHECK_EQ(nudge.Wrote(), (int64)0);
	clock.Advance(25);
	CHECK_EQ(nudge.Wrote(), (int64)0);
	CHECK_EQ(sink.fMessages.size(), (size_t)3);
}


TEST(CalSyncNudgeDaemonStopped)
{
	// The sink fails (no daemon): the status is handed back, nothing is
	// retried and nothing stays pending.
	CalFixedClock clock(kStart);
	RecordingSink sink;
	sink.fStatus = B_BAD_VALUE;
	CalSyncNudge nudge(clock, sink);
	status_t status = B_OK;
	CHECK_EQ(nudge.Wrote(&status), (int64)0);
	CHECK_STATUS(status, B_BAD_VALUE);
	CHECK(!nudge.Pending());
	clock.Advance(1);
	CHECK_EQ(nudge.Wrote(), (int64)9);
	clock.Advance(9);
	status = B_OK;
	CHECK(nudge.Pulse(&status));
	CHECK_STATUS(status, B_BAD_VALUE);
	CHECK(!nudge.Pending());
	clock.Advance(60);
	CHECK(!nudge.Pulse());
	CHECK_EQ(sink.fMessages.size(), (size_t)2);
	CHECK_EQ(nudge.CountSent(), (int32)2);
}


TEST(CalSyncNudgeClockSetBack)
{
	CalFixedClock clock(kStart);
	RecordingSink sink;
	CalSyncNudge nudge(clock, sink);
	nudge.Wrote();
	clock.Advance(-3600);
	CHECK_EQ(nudge.Wrote(), (int64)0);
	CHECK_EQ(sink.fMessages.size(), (size_t)2);
	// And the interval counts from the new time.
	clock.Advance(4);
	CHECK_EQ(nudge.Wrote(), (int64)6);
}


TEST(CalSyncNudgeOtherInterval)
{
	CalFixedClock clock(kStart);
	RecordingSink sink;
	CalSyncNudge nudge(clock, sink, 30);
	nudge.Wrote();
	clock.Advance(10);
	CHECK_EQ(nudge.Wrote(), (int64)20);
	// A non-positive interval is the default.
	CalSyncNudge fallback(clock, sink, 0);
	fallback.Wrote();
	clock.Advance(1);
	CHECK_EQ(fallback.Wrote(), (int64)CalSyncNudge::kDefaultInterval - 1);
}


TEST(CalDaemonNudgeSinkNoDaemon)
{
	BLooper* replies = new BLooper("nudge replies");
	replies->Run();
	CalDaemonNudgeSink sink("application/x-vnd.Druware-EmTest-no-such-app",
		BMessenger(replies));
	BMessage message;
	CalSyncNudge::MakeMessage(&message);
	bigtime_t started = system_time();
	status_t status = sink.Send(&message);
	bigtime_t took = system_time() - started;
	if (replies->Lock())
		replies->Quit();
	CHECK(status != B_OK);
	CHECK(took < 2000000);

	CalDaemonNudgeSink empty("", BMessenger());
	CHECK_STATUS(empty.Send(&message), B_BAD_VALUE);
	CHECK_STATUS(sink.Send(NULL), B_BAD_VALUE);
}


TEST(CalDaemonNudgeSinkDelivers)
{
	CHECK(be_app != NULL);
	CaptureFilter* filter = new CaptureFilter();
	CHECK(filter->fArrived >= B_OK);
	CHECK(be_app->Lock());
	be_app->AddCommonFilter(filter);
	be_app->Unlock();

	BLooper* replies = new BLooper("nudge replies");
	replies->Run();
	BMessenger replyTo(replies);
	CalDaemonNudgeSink sink(kCalendarSearchTestSignature, replyTo);
	CalFixedClock clock(kStart);
	CalSyncNudge nudge(clock, sink);
	status_t sent = B_ERROR;
	nudge.Wrote(&sent);
	status_t arrived = acquire_sem_etc(filter->fArrived, 1,
		B_RELATIVE_TIMEOUT, 5000000);

	CHECK(be_app->Lock());
	be_app->RemoveCommonFilter(filter);
	be_app->Unlock();
	BMessage message = filter->fMessage;
	BMessenger returnAddress = filter->fReturnAddress;
	delete filter;
	if (replies->Lock())
		replies->Quit();

	CHECK_STATUS(sent, B_OK);
	CHECK_STATUS(arrived, B_OK);
	CHECK(is_calendar_check_now(message));
	// The daemon's reply would go to the given target, not to be_app.
	CHECK(returnAddress == replyTo);
}
