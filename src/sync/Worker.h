/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_WORKER_H
#define CAL_SYNC_WORKER_H


// The sync server's one worker thread (standalone-calendar.md 6.4, 7.2,
// 7.3). Everything that touches the add-ons, the zone resolver (TZ is
// process-global) or the subscription directories runs on it, one job at a
// time from a queue:
// - reload: rescan the add-ons for ids not loaded yet, reconcile the
//   directories (CalSyncReconciler), rebuild the schedule, refresh the new
//   ones (and at start-up jitter the catch-up of the due ones); on a
//   reload that is not the start-up, also the added, renamed and changed
//   ones (renamed, new settings or type: the validators are ignored once);
// - refresh one subscription: create an instance of the add-on its type
//   names, one fetch through CalMirror::Refresh, destroy; every call into
//   the add-on is wrapped in try/catch, and an exception, an undocumented
//   status or outcome, a missing add-on or a refused create is a failed
//   refresh recorded by the mirror;
// - due: queue the refreshes CalSyncScheduler says are due.
// Reloads go to the front of the queue, a refresh of one id right after
// them, the rest to the back. After each job the earliest due time of the
// subscriptions not queued or running is posted to the target as
// kCalSyncMsgArm (int64 "due", epoch seconds, CalSyncScheduler::kNever
// for none).
//
// A fetch gets a deadline 150 s ahead; one still running 10 s after it
// (an add-on that ignores cancel and the deadline) cannot be stopped, so a
// watchdog thread logs it and ends the process with _exit(1)
// (section 7.3). Stop cancels the running fetch and waits for the thread.


#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <vector>

#include <Messenger.h>
#include <OS.h>
#include <Path.h>
#include <String.h>

#include <HaikuCalendar/SourceAbi.h>
#include <HaikuCalendar/Subscriptions.h>

#include "AddOnLoader.h"
#include "IcuZoneResolver.h"
#include "Scheduler.h"


class CalClock;


enum {
	kCalSyncMsgArm = 'CsAr',		// worker -> application: int64 "due"
	kCalSyncMsgTimer = 'CsTm'		// the timer: queue the due refreshes
};


class CalSyncWorker {
public:
	static constexpr bigtime_t	kFetchTime = 150000000;		// the deadline, from the fetch's start
	static constexpr bigtime_t	kFetchGrace = 10000000;		// after it, the process ends
	static constexpr uint32		kMaxFeedBytes = 16 * 1024 * 1024;

	// root is the calendar root (~/Calendar); clock is not owned.
							CalSyncWorker(const char* root,
								const std::vector<BPath>& addOnRoots,
								const CalClock& clock,
								const BMessenger& target);
							~CalSyncWorker();

			status_t		Start();

	// From any other thread. Reload takes the list subscriptions.settings
	// holds now; the ids a refresh accepts are its ids at once.
			void			Reload(const CalSubscriptions& list,
								bool startup);
	// id NULL or "": every subscription (B_OK). B_NAME_NOT_FOUND for an
	// unknown id, B_BUSY when it is already queued or running (a queued
	// refresh still becomes a forced one).
			status_t		QueueRefresh(const char* id, bool force);
			void			QueueDue();
	// Cancels the running fetch, ends the thread and waits up to timeout
	// for it: false when it did not end.
			bool			Stop(bigtime_t timeout);

private:
	struct Job {
		enum Kind { RELOAD, REFRESH, DUE };
				Kind			kind = DUE;
				BString			id;
				bool			force = false;
				bool			startup = false;
				CalSubscriptions list;
	};
	class Source;
	friend class Source;

	static	status_t		_Main(void* self);
	static	status_t		_WatchMain(void* self);
			void			_Loop();
			void			_Watch();
			void			_Insert(const Job& job, bool front);
			bool			_IsPendingLocked(const BString& id) const;

			void			_Reload(const Job& job);
			void			_Refresh(const BString& id, bool force);
			void			_Due();
			void			_Arm();
			CalSyncSchedule* _Schedule(const BString& id);

	// Any thread, with fLock.
			std::mutex		fLock;
			std::condition_variable fWake;
			std::condition_variable fWatchWake;
			std::deque<Job>	fQueue;
			std::set<BString> fKnown;
			BString			fRunning;
			bool			fQuit;
			bigtime_t		fFetchDeadline;		// 0 when no fetch runs
			CalSourceInstance* fInstance;
			const CalSourceOps* fOps;
			CalSourceHostData* fHostData;

			thread_id		fThread;
			thread_id		fWatchThread;
			BString			fRoot;
			const CalClock&	fClock;
			BMessenger		fTarget;

	// The worker thread only.
			CalAddOnLoader	fLoader;
			CalIcuZoneResolver fResolver;
			CalSubscriptions fList;
			std::map<BString, BString> fDirectories;
			std::vector<CalSyncSchedule> fSchedules;
};


#endif	// CAL_SYNC_WORKER_H
