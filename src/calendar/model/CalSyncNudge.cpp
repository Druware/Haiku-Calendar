/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalSyncNudge.h"

#include <Message.h>

#include <EnhancedMail/Defs.h>
#include <EnhancedMail/Protocol.h>

#include "CalClock.h"


CalNudgeSink::~CalNudgeSink()
{
}


// #pragma mark - CalDaemonNudgeSink


CalDaemonNudgeSink::CalDaemonNudgeSink(const char* signature,
	BMessenger replyTo)
	:
	fSignature(signature),
	fReplyTo(replyTo)
{
}


status_t
CalDaemonNudgeSink::Send(BMessage* message)
{
	if (message == NULL || fSignature.IsEmpty())
		return B_BAD_VALUE;
	status_t status = B_OK;
	BMessenger daemon(fSignature.String(), -1, &status);
	if (status != B_OK)
		return status;
	if (!daemon.IsValid())
		return B_BAD_VALUE;
	return daemon.SendMessage(message, fReplyTo, 0);
}


// #pragma mark - CalSyncNudge


CalSyncNudge::CalSyncNudge(const CalClock& clock, CalNudgeSink& sink,
	int64 interval)
	:
	fClock(clock),
	fSink(sink),
	fInterval(interval > 0 ? interval : kDefaultInterval),
	fHasSent(false),
	fLastSent(0),
	fPending(false),
	fSent(0)
{
}


int64
CalSyncNudge::Wrote(status_t* sendStatus)
{
	if (sendStatus != NULL)
		*sendStatus = B_OK;
	fPending = true;
	int64 delay = DelayUntilDue();
	if (delay > 0)
		return delay;
	status_t status = _Send();
	if (sendStatus != NULL)
		*sendStatus = status;
	return 0;
}


bool
CalSyncNudge::Pulse(status_t* sendStatus)
{
	if (!fPending || DelayUntilDue() > 0)
		return false;
	status_t status = _Send();
	if (sendStatus != NULL)
		*sendStatus = status;
	return true;
}


int64
CalSyncNudge::DelayUntilDue() const
{
	if (!fPending)
		return -1;
	if (!fHasSent)
		return 0;
	int64 now = fClock.Now();
	// A clock set back before the last nudge does not hold the next one
	// back for longer than an interval.
	if (now < fLastSent)
		return 0;
	int64 elapsed = now - fLastSent;
	return elapsed >= fInterval ? 0 : fInterval - elapsed;
}


/*static*/ void
CalSyncNudge::MakeMessage(BMessage* message)
{
	message->MakeEmpty();
	message->what = kEmMsgCheckNow;
	message->AddInt32("service", (int32)EM_SERVICE_CALENDAR);
	message->AddBool("manual", true);
}


status_t
CalSyncNudge::_Send()
{
	fPending = false;
	fHasSent = true;
	fLastSent = fClock.Now();
	fSent++;
	BMessage message;
	MakeMessage(&message);
	return fSink.Send(&message);
}
