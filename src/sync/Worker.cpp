/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "Worker.h"

#include <string.h>
#include <unistd.h>

#include <chrono>

#include <DataIO.h>
#include <Message.h>
#include <Node.h>

#include <HaikuCalendar/Log.h>
#include <HaikuCalendar/PimFiles.h>

#include "CalClock.h"
#include "Mirror.h"
#include "Reconciler.h"


namespace {


const char* const kComponent = "sync.sched";


bool
same_settings(const CalSubscription& a, const CalSubscription& b)
{
	if (a.type != b.type)
		return false;
	BMallocIO left, right;
	return a.settings.Flatten(&left) == B_OK
		&& b.settings.Flatten(&right) == B_OK
		&& left.BufferLength() == right.BufferLength()
		&& memcmp(left.Buffer(), right.Buffer(), left.BufferLength()) == 0;
}


template<typename T>
T
read_attr(const char* path, const char* name, type_code type, T fallback)
{
	BNode node(path);
	T value;
	if (node.InitCheck() != B_OK
		|| node.ReadAttr(name, type, 0, &value, sizeof(value))
			!= (ssize_t)sizeof(value))
		return fallback;
	return value;
}


}	// namespace


// #pragma mark - CalSyncWorker::Source


// One refresh's view of the add-on, for CalMirror::Refresh.
class CalSyncWorker::Source : public CalMirrorSource {
public:
	Source(CalSyncWorker& worker, const CalSubscription& subscription)
		:
		fWorker(worker),
		fSubscription(subscription),
		retryAfter(0)
	{
	}

	virtual void Fetch(const char* etag, const char* lastModified,
		CalMirrorFetch* result)
	{
		const CalSourceAddOn* addOn
			= fWorker.fLoader.Find(fSubscription.type.String());
		if (addOn == NULL) {
			_Fail(result, B_NAME_NOT_FOUND,
				"No add-on for this subscription type");
			return;
		}
		BString unexpected("The add-on '");
		unexpected << addOn->id << "' failed unexpectedly";

		CalSourceHostData data;
		data.subscriptionId = fSubscription.id;
		data.addOnId = addOn->id;
		CalSourceHost host;
		cal_source_host_init(&host, &data);
		CalSourceInstance* instance = NULL;
		const CalSourceOps* ops = NULL;
		status_t status;
		try {
			status = addOn->create(&host, &fSubscription.settings, &instance,
				&ops);
		} catch (...) {
			status = B_ERROR;
			data.error = "";
		}
		if (status == B_OK && (instance == NULL || ops == NULL
				|| !CAL_HAS(ops, destroy) || ops->fetch == NULL
				|| ops->cancel == NULL || ops->destroy == NULL)) {
			status = B_ERROR;
			data.error = "";
		}
		if (status != B_OK) {
			if (status != B_BAD_VALUE || data.error.IsEmpty()) {
				CalLog::Write(kCalLogError, kComponent, status,
					"subscription %s: add-on '%s' failed creating an instance",
					fSubscription.id.String(), addOn->id.String());
			}
			_Fail(result, status, data.error.IsEmpty()
				? unexpected.String() : data.error.String());
			return;
		}

		BString calendar;
		CalFetchRequest request;
		memset(&request, 0, sizeof(request));
		request.size = sizeof(request);
		request.etag = etag;
		request.last_modified = lastModified;
		request.max_bytes = kMaxFeedBytes;
		request.deadline = system_time() + kFetchTime;
		CalFetchResult answer;
		memset(&answer, 0, sizeof(answer));
		answer.size = sizeof(answer);
		answer.calendar = &calendar;

		{
			std::lock_guard<std::mutex> lock(fWorker.fLock);
			fWorker.fInstance = instance;
			fWorker.fOps = ops;
			fWorker.fHostData = &data;
			fWorker.fFetchDeadline = request.deadline;
			if (fWorker.fQuit)
				data.cancel = true;
		}
		fWorker.fWatchWake.notify_all();
		bool threw = false;
		try {
			status = ops->fetch(instance, &request, &answer);
		} catch (...) {
			threw = true;
		}
		{
			std::lock_guard<std::mutex> lock(fWorker.fLock);
			fWorker.fInstance = NULL;
			fWorker.fOps = NULL;
			fWorker.fHostData = NULL;
			fWorker.fFetchDeadline = 0;
		}
		try {
			ops->destroy(instance);
		} catch (...) {
			threw = true;
		}

		answer.etag[sizeof(answer.etag) - 1] = '\0';
		answer.last_modified[sizeof(answer.last_modified) - 1] = '\0';
		answer.text[sizeof(answer.text) - 1] = '\0';
		bool ok = !threw && status == B_OK
			&& answer.outcome == CAL_FETCH_OK;
		bool notModified = !threw && status == B_OK
			&& answer.outcome == CAL_FETCH_NOT_MODIFIED;
		if (threw || (status == B_OK && !ok && !notModified)) {
			CalLog::Write(kCalLogError, kComponent, B_OK,
				"subscription %s: add-on '%s' failed unexpectedly",
				fSubscription.id.String(), addOn->id.String());
			_Fail(result, B_ERROR, unexpected.String());
		} else if (ok) {
			result->outcome = CalMirrorFetch::FETCH_OK;
			result->data = calendar;
			result->etag = answer.etag;
			result->lastModified = answer.last_modified;
			result->error = B_OK;
		} else if (notModified) {
			result->outcome = CalMirrorFetch::FETCH_NOT_MODIFIED;
			result->error = B_OK;
		} else {
			retryAfter = answer.retry_after > 0 ? answer.retry_after : 0;
			_Fail(result, status, answer.text[0] != '\0' ? answer.text
				: "The calendar could not be fetched");
		}
	}

private:
	void _Fail(CalMirrorFetch* result, status_t status, const char* text)
	{
		result->outcome = CalMirrorFetch::FETCH_FAILED;
		result->error = status != B_OK ? status : B_ERROR;
		result->errorText = text;
	}

	CalSyncWorker&			fWorker;
	const CalSubscription&	fSubscription;

public:
	int32					retryAfter;
};


// #pragma mark - CalSyncWorker


CalSyncWorker::CalSyncWorker(const char* root,
	const std::vector<BPath>& addOnRoots, const CalClock& clock,
	const BMessenger& target)
	:
	fQuit(false),
	fFetchDeadline(0),
	fInstance(NULL),
	fOps(NULL),
	fHostData(NULL),
	fThread(-1),
	fWatchThread(-1),
	fRoot(root),
	fClock(clock),
	fTarget(target),
	fLoader(addOnRoots)
{
}


CalSyncWorker::~CalSyncWorker()
{
	Stop(0);
}


status_t
CalSyncWorker::Start()
{
	fThread = spawn_thread(_Main, "sync worker", B_LOW_PRIORITY, this);
	fWatchThread = spawn_thread(_WatchMain, "sync watchdog",
		B_NORMAL_PRIORITY, this);
	if (fThread < 0 || fWatchThread < 0)
		return fThread < 0 ? fThread : fWatchThread;
	resume_thread(fWatchThread);
	return resume_thread(fThread);
}


void
CalSyncWorker::Reload(const CalSubscriptions& list, bool startup)
{
	Job job;
	job.kind = Job::RELOAD;
	job.startup = startup;
	job.list = list;
	{
		std::lock_guard<std::mutex> lock(fLock);
		fKnown.clear();
		for (int32 i = 0; i < list.Count(); i++)
			fKnown.insert(list.At(i)->id);
		_Insert(job, true);
	}
	fWake.notify_all();
}


status_t
CalSyncWorker::QueueRefresh(const char* id, bool force)
{
	std::unique_lock<std::mutex> lock(fLock);
	if (id == NULL || id[0] == '\0') {
		for (std::set<BString>::const_iterator it = fKnown.begin();
				it != fKnown.end(); it++) {
			if (_IsPendingLocked(*it))
				continue;
			Job job;
			job.kind = Job::REFRESH;
			job.id = *it;
			job.force = force;
			_Insert(job, false);
		}
		lock.unlock();
		fWake.notify_all();
		return B_OK;
	}
	if (fKnown.count(id) == 0)
		return B_NAME_NOT_FOUND;
	if (fRunning == id)
		return B_BUSY;
	for (size_t i = 0; i < fQueue.size(); i++) {
		if (fQueue[i].kind == Job::REFRESH && fQueue[i].id == id) {
			fQueue[i].force = fQueue[i].force || force;
			return B_BUSY;
		}
	}
	Job job;
	job.kind = Job::REFRESH;
	job.id = id;
	job.force = force;
	_Insert(job, true);
	lock.unlock();
	fWake.notify_all();
	return B_OK;
}


void
CalSyncWorker::QueueDue()
{
	Job job;
	job.kind = Job::DUE;
	{
		std::lock_guard<std::mutex> lock(fLock);
		_Insert(job, false);
	}
	fWake.notify_all();
}


bool
CalSyncWorker::Stop(bigtime_t timeout)
{
	{
		std::lock_guard<std::mutex> lock(fLock);
		fQuit = true;
		if (fHostData != NULL)
			fHostData->cancel = true;
		if (fInstance != NULL) {
			try {
				fOps->cancel(fInstance);
			} catch (...) {
			}
		}
	}
	fWake.notify_all();
	fWatchWake.notify_all();

	if (fWatchThread >= 0) {
		status_t ignored;
		wait_for_thread(fWatchThread, &ignored);
		fWatchThread = -1;
	}
	if (fThread < 0)
		return true;
	status_t ignored;
	status_t status = wait_for_thread_etc(fThread, B_RELATIVE_TIMEOUT,
		timeout, &ignored);
	if (status == B_TIMED_OUT || status == B_WOULD_BLOCK)
		return false;
	fThread = -1;
	return true;
}


/*static*/ status_t
CalSyncWorker::_Main(void* self)
{
	((CalSyncWorker*)self)->_Loop();
	return B_OK;
}


/*static*/ status_t
CalSyncWorker::_WatchMain(void* self)
{
	((CalSyncWorker*)self)->_Watch();
	return B_OK;
}


void
CalSyncWorker::_Loop()
{
	while (true) {
		Job job;
		{
			std::unique_lock<std::mutex> lock(fLock);
			fWake.wait(lock, [this] { return fQuit || !fQueue.empty(); });
			if (fQuit)
				return;
			job = fQueue.front();
			fQueue.pop_front();
			if (job.kind == Job::REFRESH)
				fRunning = job.id;
		}
		switch (job.kind) {
			case Job::RELOAD:
				_Reload(job);
				break;
			case Job::REFRESH:
				_Refresh(job.id, job.force);
				break;
			case Job::DUE:
				_Due();
				break;
		}
		{
			std::lock_guard<std::mutex> lock(fLock);
			fRunning = "";
		}
		_Arm();
	}
}


void
CalSyncWorker::_Watch()
{
	std::unique_lock<std::mutex> lock(fLock);
	while (!fQuit) {
		if (fFetchDeadline == 0) {
			fWatchWake.wait(lock);
			continue;
		}
		fWatchWake.wait_for(lock, std::chrono::seconds(1));
		if (fFetchDeadline != 0
			&& system_time() > fFetchDeadline + kFetchGrace) {
			CalLog::Write(kCalLogError, kComponent, B_TIMED_OUT,
				"a fetch ignored its deadline; the server ends");
			_exit(1);
		}
	}
}


// With fLock held. A reload goes after the reloads already at the front,
// a refresh to the front goes after every reload queued.
void
CalSyncWorker::_Insert(const Job& job, bool front)
{
	if (!front) {
		fQueue.push_back(job);
		return;
	}
	std::deque<Job>::iterator position = fQueue.begin();
	if (job.kind == Job::RELOAD) {
		while (position != fQueue.end() && position->kind == Job::RELOAD)
			position++;
	} else {
		for (std::deque<Job>::iterator it = fQueue.begin();
				it != fQueue.end(); it++) {
			if (it->kind == Job::RELOAD)
				position = it + 1;
		}
	}
	fQueue.insert(position, job);
}


// With fLock held.
bool
CalSyncWorker::_IsPendingLocked(const BString& id) const
{
	if (fRunning == id)
		return true;
	for (size_t i = 0; i < fQueue.size(); i++) {
		if (fQueue[i].kind == Job::REFRESH && fQueue[i].id == id)
			return true;
	}
	return false;
}


void
CalSyncWorker::_Reload(const Job& job)
{
	fLoader.Scan();
	CalSubscriptions old = fList;
	fList = job.list;
	CalReconcileResult result;
	CalSyncReconciler::Reconcile(fRoot.String(), fList, &result);
	fDirectories = result.directories;

	std::vector<CalSyncSchedule> schedules;
	for (int32 i = 0; i < fList.Count(); i++) {
		const CalSubscription* subscription = fList.At(i);
		CalSyncSchedule schedule;
		CalSyncSchedule* previous = _Schedule(subscription->id);
		if (previous != NULL)
			schedule = *previous;
		schedule.id = subscription->id;
		schedule.interval = subscription->interval;
		const CalSourceAddOn* addOn
			= fLoader.Find(subscription->type.String());
		if (addOn != NULL && addOn->minInterval > schedule.interval)
			schedule.interval = addOn->minInterval;
		std::map<BString, BString>::const_iterator directory
			= fDirectories.find(subscription->id);
		if (directory != fDirectories.end()) {
			const char* path = directory->second.String();
			schedule.attempt = read_attr<int64>(path, CAL_ATTR_SUB_ATTEMPT,
				B_INT64_TYPE, 0);
			schedule.failures = read_attr<int32>(path, CAL_ATTR_SUB_FAILURES,
				B_INT32_TYPE, 0);
		}
		schedules.push_back(schedule);
	}
	fSchedules = schedules;
	if (job.startup) {
		CalSyncScheduler::CatchUp(&fSchedules, fClock.Now(),
			(uint32)system_time());
	}

	// The refreshes now: the new folders, and after a reload also the
	// added, renamed and changed subscriptions (forced: the last two need
	// the whole feed).
	std::map<BString, bool> refresh;	// id -> force
	for (size_t i = 0; i < result.created.size(); i++)
		refresh[result.created[i]] = false;
	if (!job.startup) {
		// A 304 would keep the old CAL:calendar on the files.
		for (size_t i = 0; i < result.renamed.size(); i++)
			refresh[result.renamed[i]] = true;
		for (int32 i = 0; i < fList.Count(); i++) {
			const CalSubscription* now = fList.At(i);
			const CalSubscription* before = old.FindById(now->id.String());
			if (before == NULL)
				refresh.insert(std::make_pair(now->id, false));
			else if (!same_settings(*before, *now))
				refresh[now->id] = true;
		}
	}
	CalLog::Write(kCalLogInfo, "sync.app", B_OK,
		"%" B_PRId32 " subscriptions; %zu folders made, %zu renamed, %zu "
		"removed", fList.Count(), result.created.size(),
		result.renamed.size(), result.removed.size());
	{
		std::lock_guard<std::mutex> lock(fLock);
		for (std::map<BString, bool>::const_iterator it = refresh.begin();
				it != refresh.end(); it++) {
			bool queued = false;
			for (size_t i = 0; i < fQueue.size(); i++) {
				if (fQueue[i].kind == Job::REFRESH
					&& fQueue[i].id == it->first) {
					fQueue[i].force = fQueue[i].force || it->second;
					queued = true;
				}
			}
			if (queued)
				continue;
			Job refreshJob;
			refreshJob.kind = Job::REFRESH;
			refreshJob.id = it->first;
			refreshJob.force = it->second;
			_Insert(refreshJob, false);
		}
	}
}


void
CalSyncWorker::_Refresh(const BString& id, bool force)
{
	const CalSubscription* subscription = fList.FindById(id.String());
	CalSyncSchedule* schedule = _Schedule(id);
	if (subscription == NULL || schedule == NULL)
		return;
	int64 now = fClock.Now();
	std::map<BString, BString>::const_iterator directory
		= fDirectories.find(id);
	if (directory == fDirectories.end()) {
		CalLog::Write(kCalLogWarning, kComponent, B_ENTRY_NOT_FOUND,
			"subscription %s: no folder to refresh", id.String());
		schedule->attempt = now;
		schedule->failures++;
		return;
	}
	const char* path = directory->second.String();
	if (force) {
		BNode node(path);
		node.RemoveAttr(CAL_ATTR_SUB_ETAG);
		node.RemoveAttr(CAL_ATTR_SUB_MODIFIED);
	}

	CalLog::Write(kCalLogInfo, kComponent, B_OK,
		"subscription %s: refresh%s", id.String(), force ? " (forced)" : "");
	Source source(*this, *subscription);
	status_t status = CalMirror::Refresh(path, source, &fResolver, now, NULL);
	schedule->attempt = now;
	schedule->notBefore = 0;
	schedule->retryAfter = status == B_OK ? 0 : source.retryAfter;
	schedule->failures = status == B_OK ? 0
		: read_attr<int32>(path, CAL_ATTR_SUB_FAILURES, B_INT32_TYPE,
			schedule->failures + 1);
}


void
CalSyncWorker::_Due()
{
	std::vector<BString> due;
	CalSyncScheduler::Due(fSchedules, fClock.Now(), &due);
	{
		std::lock_guard<std::mutex> lock(fLock);
		for (size_t i = 0; i < due.size(); i++) {
			if (_IsPendingLocked(due[i]))
				continue;
			Job job;
			job.kind = Job::REFRESH;
			job.id = due[i];
			_Insert(job, false);
		}
	}
}


void
CalSyncWorker::_Arm()
{
	std::vector<CalSyncSchedule> idle;
	{
		std::lock_guard<std::mutex> lock(fLock);
		if (fQuit)
			return;
		for (size_t i = 0; i < fSchedules.size(); i++) {
			if (!_IsPendingLocked(fSchedules[i].id))
				idle.push_back(fSchedules[i]);
		}
	}
	BMessage message(kCalSyncMsgArm);
	message.AddInt64("due", CalSyncScheduler::Earliest(idle));
	fTarget.SendMessage(&message);
}


CalSyncSchedule*
CalSyncWorker::_Schedule(const BString& id)
{
	for (size_t i = 0; i < fSchedules.size(); i++) {
		if (fSchedules[i].id == id)
			return &fSchedules[i];
	}
	return NULL;
}
