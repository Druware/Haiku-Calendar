/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalEventStore.h"

#include <algorithm>
#include <new>

#include <Autolock.h>
#include <MessageRunner.h>
#include <NodeMonitor.h>

#include "CalTime.h"


namespace {


enum {
	kMsgFetch	= 'cfet',
	kMsgFlush	= 'cflu'
};

// Room beyond the default 200 messages for the live query's bursts (an
// import or a sync writes hundreds of files) while a long fetch keeps
// the looper busy.
const int32 kPortCapacity = 2000;

const char* const kFieldGeneration = "generation";
const char* const kFieldForce = "force";


// The query's own test (CAL:end > from and CAL:start < to), for the hits
// and the live updates.
bool
matches(const CalEvent& event, int64 from, int64 to)
{
	return event.end > from && event.start < to;
}


// The accessors' test: a zero-length event counts at its instant.
bool
overlaps(int64 start, int64 end, int64 from, int64 to)
{
	if (end <= start)
		return start >= from && start < to;
	return end > from && start < to;
}


// A failure to read that is a file to count as skipped, not one that is
// simply gone.
bool
is_skip(status_t status)
{
	return status != B_ENTRY_NOT_FOUND;
}


// Counts the keys of a batch by distinct key: one that went and came
// back is a change.
void
count_keys(const std::set<CalKey>& removed, const std::set<CalKey>& added,
	int32* addedCount, int32* removedCount, int32* changedCount)
{
	*addedCount = 0;
	*removedCount = 0;
	*changedCount = 0;
	for (std::set<CalKey>::const_iterator i = added.begin();
			i != added.end(); i++) {
		if (removed.find(*i) != removed.end())
			(*changedCount)++;
		else
			(*addedCount)++;
	}
	for (std::set<CalKey>::const_iterator i = removed.begin();
			i != removed.end(); i++) {
		if (added.find(*i) == added.end())
			(*removedCount)++;
	}
}


}	// namespace


// #pragma mark - CalStoreStatus


CalStoreStatus::CalStoreStatus()
	:
	loaded(false),
	from(0),
	to(0),
	count(0),
	skipped(0),
	truncated(false),
	indicesMissing(false),
	queryStatus(B_OK),
	fetches(0),
	batches(0)
{
}


// #pragma mark - CalEventStore


CalEventStore::CalEventStore(CalQuerySource* source, const char* root,
	const CalZone* zone)
	:
	BLooper("cal:store", B_NORMAL_PRIORITY, kPortCapacity),
	fSource(source),
	fZone(zone),
	fFilter(root, CalHitFilter::SystemTrashDirectories()),
	fRequestLock("cal:store request"),
	fGeneration(0),
	fRequestFrom(0),
	fRequestTo(0),
	fDataLock("cal:store data"),
	fLiveCurrent(false),
	fFlushRunner(NULL)
{
}


CalEventStore::~CalEventStore()
{
	delete fFlushRunner;
	for (size_t i = 0; i < fPending.size(); i++)
		delete fPending[i];
	if (fSource != NULL)
		fSource->StopLive();
	delete fSource;
}


void
CalEventStore::SetTrashDirectories(const std::vector<BString>& trash)
{
	fFilter.SetTrashDirectories(trash);
}


void
CalEventStore::AddListener(const BMessenger& listener)
{
	BAutolock _(fRequestLock);
	fListeners.push_back(listener);
}


void
CalEventStore::RemoveListener(const BMessenger& listener)
{
	BAutolock _(fRequestLock);
	for (size_t i = 0; i < fListeners.size(); i++) {
		if (fListeners[i] == listener) {
			fListeners.erase(fListeners.begin() + i);
			return;
		}
	}
}


void
CalEventStore::SetVisibleRange(int64 from, int64 to)
{
	if (to <= from)
		return;
	BMessage message(kMsgFetch);
	{
		BAutolock _(fRequestLock);
		fGeneration++;
		fRequestFrom = from;
		fRequestTo = to;
		message.AddInt32(kFieldGeneration, fGeneration);
	}
	PostMessage(&message);
}


void
CalEventStore::SetHiddenSources(const std::set<BString>& keys)
{
	{
		BAutolock _(fDataLock);
		fHidden = keys;
	}
	_Notify(false, 0, 0, 0);
}


void
CalEventStore::GetEvents(int64 from, int64 to,
	std::vector<CalEvent>* events) const
{
	events->clear();
	BAutolock _(fDataLock);
	for (size_t i = 0; i < fEvents.size(); i++) {
		const CalEvent& event = fEvents[i];
		if (!_Shown(event))
			continue;
		int64 start;
		int64 end;
		_LocalSpan(event, &start, &end);
		if (overlaps(start, end, from, to))
			events->push_back(event);
	}
}


void
CalEventStore::EventsOnDay(const CalDate& day,
	std::vector<CalEvent>* events) const
{
	int64 from;
	int64 to;
	CalDayRange(*fZone, day, &from, &to);
	GetEvents(from, to, events);
}


void
CalEventStore::CountsByDay(const CalDate& first, const CalDate& end,
	std::vector<int32>* counts) const
{
	int64 days = CalDate::DaysBetween(first, end);
	counts->assign(days > 0 ? days : 0, 0);
	if (days <= 0)
		return;
	BAutolock _(fDataLock);
	for (size_t i = 0; i < fEvents.size(); i++) {
		const CalEvent& event = fEvents[i];
		if (!_Shown(event))
			continue;
		CalDate eventFirst;
		CalDate eventLast;
		CalEventDays(*fZone, event.start, event.end, event.allDay,
			&eventFirst, &eventLast);
		int64 from = CalDate::DaysBetween(first, eventFirst);
		int64 to = CalDate::DaysBetween(first, eventLast);
		if (from < 0)
			from = 0;
		if (to >= days)
			to = days - 1;
		for (int64 day = from; day <= to; day++)
			(*counts)[day]++;
	}
}


bool
CalEventStore::FindEvent(const CalKey& key, CalEvent* event) const
{
	BAutolock _(fDataLock);
	for (size_t i = 0; i < fEvents.size(); i++) {
		if (fHidden.find(fEvents[i].sourceKey) != fHidden.end()
			|| fEvents[i].Key() != key)
			continue;
		if (event != NULL)
			*event = fEvents[i];
		return true;
	}
	return false;
}


void
CalEventStore::GetStatus(CalStoreStatus* status) const
{
	BAutolock _(fDataLock);
	*status = fStatus;
}


void
CalEventStore::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_QUERY_UPDATE:
			_QueueLive(DetachCurrentMessage());
			break;
		case kMsgFetch:
			_Fetch(message->GetInt32(kFieldGeneration, 0),
				message->GetBool(kFieldForce, false));
			break;
		case kMsgFlush:
			delete fFlushRunner;
			fFlushRunner = NULL;
			_ApplyBatch();
			break;
		default:
			BLooper::MessageReceived(message);
			break;
	}
}


bool
CalEventStore::_Shown(const CalEvent& event) const
{
	return !event.IsSeriesMaster()
		&& fHidden.find(event.sourceKey) == fHidden.end();
}


void
CalEventStore::_LocalSpan(const CalEvent& event, int64* from,
	int64* to) const
{
	if (!event.allDay) {
		*from = event.start;
		*to = event.end;
		return;
	}
	CalDate first;
	CalDate last;
	CalEventDays(*fZone, event.start, event.end, true, &first, &last);
	CalLocalRange(*fZone, first, last.AddDays(1), from, to);
}


void
CalEventStore::_Fetch(int32 generation, bool force)
{
	int64 from;
	int64 to;
	{
		BAutolock _(fRequestLock);
		if (generation != fGeneration)
			return;
		from = fRequestFrom;
		to = fRequestTo;
	}
	if (!force) {
		BAutolock _(fDataLock);
		if (fStatus.loaded && fLiveCurrent && from >= fStatus.from
			&& to <= fStatus.to)
			return;
	}

	int64 length = to - from;
	int64 paddedFrom = from - length;
	int64 paddedTo = to + length;
	std::vector<CalQueryHit> hits;
	// Until this fetch is published, the live query is not the one of the
	// range held.
	fLiveCurrent = false;
	status_t status = fSource->StartLive(paddedFrom, paddedTo,
		BMessenger(this), &hits);
	bool indices = fSource->IndicesPresent();

	std::map<node_ref, Known> known;
	std::set<node_ref> skipped;
	std::vector<CalEvent> events;
	for (size_t i = 0; i < hits.size(); i++) {
		{
			BAutolock _(fRequestLock);
			if (generation != fGeneration)
				return;
		}
		Known entry;
		entry.ref = hits[i].ref;
		if (!fFilter.Accept(hits[i].ref, &entry.sourceKey))
			continue;
		CalEvent event;
		status_t readStatus = _ReadHit(hits[i].ref, entry.sourceKey, &event);
		if (readStatus != B_OK) {
			known[hits[i].node] = entry;
			if (is_skip(readStatus))
				skipped.insert(hits[i].node);
			continue;
		}
		known[event.node] = entry;
		if (matches(event, paddedFrom, paddedTo))
			events.push_back(event);
	}
	std::sort(events.begin(), events.end(), CalEvent::Before);
	bool truncated = events.size() > (size_t)kMaxEvents;
	if (truncated)
		events.resize(kMaxEvents);

	{
		BAutolock _(fRequestLock);
		if (generation != fGeneration)
			return;
	}
	{
		BAutolock _(fDataLock);
		fEvents.swap(events);
		fStatus.loaded = true;
		fStatus.from = paddedFrom;
		fStatus.to = paddedTo;
		fStatus.count = fEvents.size();
		fStatus.skipped = skipped.size();
		fStatus.truncated = truncated;
		fStatus.indicesMissing = !indices;
		fStatus.queryStatus = status;
		fStatus.fetches++;
	}
	fKnown.swap(known);
	fSkipped.swap(skipped);
	fLiveCurrent = true;
	_Notify(false, 0, 0, 0);
}


void
CalEventStore::_QueueLive(BMessage* message)
{
	if (message == NULL)
		return;
	fPending.push_back(message);
	if (fFlushRunner != NULL)
		return;
	BMessage flush(kMsgFlush);
	fFlushRunner = new(std::nothrow) BMessageRunner(BMessenger(this), &flush,
		kCoalesceDelay, 1);
	if (fFlushRunner == NULL || fFlushRunner->InitCheck() != B_OK) {
		// No timer: apply at once rather than lose the update.
		delete fFlushRunner;
		fFlushRunner = NULL;
		_ApplyBatch();
	}
}


void
CalEventStore::_ApplyBatch()
{
	std::vector<BMessage*> pending;
	pending.swap(fPending);

	bool loaded;
	int64 from;
	int64 to;
	bool wasTruncated;
	{
		BAutolock _(fDataLock);
		loaded = fStatus.loaded;
		from = fStatus.from;
		to = fStatus.to;
		wasTruncated = fStatus.truncated;
	}

	// The nodes touched, in the order of their first message; fKnown
	// follows every message so that the end state of each node decides.
	std::vector<node_ref> touched;
	std::set<node_ref> seen;
	for (size_t i = 0; i < pending.size(); i++) {
		BMessage* message = pending[i];
		int32 opcode = message->GetInt32("opcode", -1);
		node_ref node;
		node.device = message->GetInt32("device", -1);
		node.node = message->GetInt64("node", -1);
		bool touch = false;
		switch (opcode) {
			case B_ENTRY_CREATED:
			case B_ENTRY_MOVED:
			{
				const char* name = message->GetString("name", NULL);
				ino_t directory = message->GetInt64(opcode == B_ENTRY_MOVED
					? "to directory" : "directory", -1);
				Known entry;
				if (name != NULL) {
					entry.ref = entry_ref(node.device, directory, name);
					if (fFilter.Accept(entry.ref, &entry.sourceKey)) {
						fKnown[node] = entry;
						touch = true;
						break;
					}
				}
				// Moved away (into the Trash, below a dot name, out of the
				// root): no longer an event of ours.
				if (opcode == B_ENTRY_MOVED) {
					fKnown.erase(node);
					touch = true;
				}
				break;
			}
			case B_ENTRY_REMOVED:
				fKnown.erase(node);
				touch = true;
				break;
			case B_ATTR_CHANGED:
				touch = fKnown.find(node) != fKnown.end();
				break;
			default:
				break;
		}
		if (touch && seen.insert(node).second)
			touched.push_back(node);
		delete message;
	}
	if (!loaded || touched.empty())
		return;

	std::vector<CalEvent> events;
	{
		BAutolock _(fDataLock);
		events = fEvents;
	}
	std::set<CalKey> removedKeys;
	std::set<CalKey> addedKeys;
	bool removedAny = false;
	for (size_t i = 0; i < touched.size(); i++) {
		const node_ref& node = touched[i];
		for (size_t j = events.size(); j-- > 0;) {
			if (events[j].node == node) {
				removedKeys.insert(events[j].Key());
				events.erase(events.begin() + j);
				removedAny = true;
			}
		}
		fSkipped.erase(node);
		std::map<node_ref, Known>::iterator known = fKnown.find(node);
		if (known == fKnown.end())
			continue;
		CalEvent event;
		status_t readStatus = _ReadHit(known->second.ref,
			known->second.sourceKey, &event);
		if (readStatus != B_OK) {
			if (is_skip(readStatus))
				fSkipped.insert(node);
			continue;
		}
		// The name now belongs to this node: any other node held under it
		// was replaced (a rewrite whose removal has not come yet).
		for (size_t j = events.size(); j-- > 0;) {
			if (events[j].ref == event.ref && events[j].node != event.node) {
				removedKeys.insert(events[j].Key());
				events.erase(events.begin() + j);
				removedAny = true;
			}
		}
		for (std::map<node_ref, Known>::iterator other = fKnown.begin();
				other != fKnown.end();) {
			if (other->first != node && other->second.ref == event.ref) {
				fSkipped.erase(other->first);
				fKnown.erase(other++);
			} else
				other++;
		}
		if (event.node != node) {
			// Read a newer node than the message named: keep it by its
			// own node.
			Known entry = known->second;
			fKnown.erase(node);
			fKnown[event.node] = entry;
		}
		if (!matches(event, from, to))
			continue;
		addedKeys.insert(event.Key());
		events.push_back(event);
	}
	std::sort(events.begin(), events.end(), CalEvent::Before);
	bool truncated = wasTruncated;
	if (events.size() > (size_t)kMaxEvents) {
		events.resize(kMaxEvents);
		truncated = true;
	}

	int32 added;
	int32 removed;
	int32 changed;
	count_keys(removedKeys, addedKeys, &added, &removed, &changed);
	{
		BAutolock _(fDataLock);
		fEvents.swap(events);
		fStatus.count = fEvents.size();
		fStatus.skipped = fSkipped.size();
		fStatus.truncated = truncated;
		fStatus.batches++;
	}
	if (wasTruncated && removedAny) {
		// Events cut at the limit may now fit: query the range again.
		BMessage message(kMsgFetch);
		{
			BAutolock _(fRequestLock);
			message.AddInt32(kFieldGeneration, fGeneration);
		}
		message.AddBool(kFieldForce, true);
		PostMessage(&message);
	}
	if (added != 0 || removed != 0 || changed != 0)
		_Notify(true, added, removed, changed);
}


status_t
CalEventStore::_ReadHit(const entry_ref& ref, const BString& sourceKey,
	CalEvent* event)
{
	status_t status = fSource->Read(ref, event);
	if (status == B_OK)
		event->sourceKey = sourceKey;
	return status;
}


void
CalEventStore::_Notify(bool live, int32 added, int32 removed, int32 changed)
{
	BMessage message(kCalMsgEventsChanged);
	{
		BAutolock _(fDataLock);
		message.AddInt64(kCalFieldFrom, fStatus.from);
		message.AddInt64(kCalFieldTo, fStatus.to);
	}
	message.AddBool(kCalFieldLive, live);
	message.AddInt32(kCalFieldAdded, added);
	message.AddInt32(kCalFieldRemoved, removed);
	message.AddInt32(kCalFieldChanged, changed);
	std::vector<BMessenger> listeners;
	{
		BAutolock _(fRequestLock);
		listeners = fListeners;
	}
	// A bounded wait: a listener whose port stays full (a stalled window,
	// Tracker's for a replicant) must not stall this looper. A dropped
	// notification is made good by the views' minute tick.
	for (size_t i = 0; i < listeners.size(); i++)
		listeners[i].SendMessage(&message, (BHandler*)NULL, kNotifyTimeout);
}
