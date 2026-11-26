/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_NUDGE_H
#define CAL_SYNC_NUDGE_H


// The sync nudge (section 4.3 item 4 of docs/design/calendar-app.md,
// package CA-5): after a successful write the Calendar asks the daemon for
// one calendar sync of every account, a kCalDaemonMsgCheckNow with int32 "service"
// = kCalDaemonServiceCalendar, bool "manual" = true and no "account", and awaits
// no reply. At most one nudge goes out per interval (10 s); writes inside
// the interval are folded into one nudge at its end. With the daemon
// stopped the send fails and nothing else happens (Q20).
//
// The owner (the cal:io looper) calls Wrote() after each successful write
// and, when it answers a delay, arranges a call of Pulse() after that delay
// (a one-shot BMessageRunner); Pulse() sends the folded nudge once it is
// due. CalSyncNudge itself has no timer and no thread; it is not thread
// safe (one owner).


#include <Messenger.h>
#include <String.h>
#include <SupportDefs.h>


class BMessage;
class CalClock;


// Where the nudge goes: CalDaemonNudgeSink in the application, a recorder
// in the tests.
class CalNudgeSink {
public:
	virtual						~CalNudgeSink();

	// Delivers message without waiting for an answer.
	virtual	status_t			Send(BMessage* message) = 0;
};


// Sends to the running application with the given signature
// (kCalDaemonSignature, or the --daemon option of dev builds), looked up at
// every send so that a daemon started later is found. The daemon's B_REPLY
// goes to replyTo, which must accept and drop it (the cal:io looper); an
// invalid replyTo would send it to be_app. A daemon that is not running is
// B_BAD_VALUE from the roster lookup (or the messenger's own error); a full
// port is B_WOULD_BLOCK: the send never blocks.
class CalDaemonNudgeSink : public CalNudgeSink {
public:
								CalDaemonNudgeSink(const char* signature,
									BMessenger replyTo);

	virtual	status_t			Send(BMessage* message);

private:
			BString				fSignature;
			BMessenger			fReplyTo;
};


class CalSyncNudge {
public:
	static constexpr int64		kDefaultInterval = 10;	// seconds

	// clock and sink are not owned and must outlive the nudge.
								CalSyncNudge(const CalClock& clock,
									CalNudgeSink& sink,
									int64 interval = kDefaultInterval);

	// After a successful write. Sends at once when the last nudge was at
	// least one interval ago (or there was none) and returns 0; otherwise
	// folds the write into the pending nudge and returns the seconds until
	// it is due (at least 1), after which the owner calls Pulse().
	// *sendStatus (optional) is the send's status, or B_OK when nothing
	// was sent now.
			int64				Wrote(status_t* sendStatus = NULL);

	// Sends the pending nudge when it is due. Returns true when it sent
	// (*sendStatus then holds the send's status); false when nothing was
	// pending or it is not due yet (call again after DelayUntilDue()).
			bool				Pulse(status_t* sendStatus = NULL);

			bool				Pending() const { return fPending; }
	// Seconds until the pending nudge is due (0 when due now); -1 when
	// nothing is pending.
			int64				DelayUntilDue() const;
	// The number of nudges sent, successful or not.
			int32				CountSent() const { return fSent; }

	// The message a nudge sends (for the sink and the tests).
	static	void				MakeMessage(BMessage* message);

private:
			status_t			_Send();

			const CalClock&		fClock;
			CalNudgeSink&		fSink;
			int64				fInterval;
			bool				fHasSent;
			int64				fLastSent;
			bool				fPending;
			int32				fSent;
};


#endif	// CAL_SYNC_NUDGE_H
