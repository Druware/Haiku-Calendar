/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_EVENT_STORE_H
#define CAL_EVENT_STORE_H


// The events of the padded range, kept up to date from one live query on
// the cal:store looper (docs/design/calendar-app.md sections 3.3 and 3.7).
//
// The range. A view asks for its visible UTC range; the store holds that
// range padded by its own length on each side (so paging one period is
// instant) and queries again only when a request leaves the padded range
// it holds. A newer request supersedes an unfinished one: its results are
// dropped, never shown.
//
// What is kept. The hits CalHitFilter accepts (a file of a calendar below
// the root, not hidden, not in a Trash directory) that the reader can read
// (text/calendar, with CAL:start and CAL:end) and that overlap the padded
// range, at most kMaxEvents of them in the order of CalEvent::Before (the
// rest is cut and the status says so). Files the reader skips are counted.
// Every calendar's events are kept; SetHiddenSources only filters what the
// accessors return, so ticking a calendar back needs no query. Series
// masters are kept but never returned (D5).
//
// Live updates. The live query's messages are coalesced for
// kCoalesceDelay and applied as one batch: a removal by node, a creation,
// a rename and an attribute change by reading the file again. A file that
// arrives under the name of another node held for it replaces that node
// (a rewrite of the file is a new node under the same name; the old node's
// removal may come later or never). The batch's notification counts keys
// added, removed and changed, so a removal of the old node and the arrival
// of the new one for the same CalKey is one change: the selection, an open
// editor and a running drag find the key again. A batch that removes an
// event while the range is cut at kMaxEvents queries the range again.
//
// Threads. Requests return at once; queries, reads and batches run on the
// store's looper. The accessors copy from a snapshot under a lock and may
// be called from any thread.


#include <map>
#include <set>
#include <vector>

#include <Locker.h>
#include <Looper.h>
#include <Messenger.h>
#include <String.h>
#include <SupportDefs.h>

#include "CalEvent.h"
#include "CalQuery.h"


class BMessageRunner;
class CalZone;
struct CalDate;


// Sent to every listener after a new range was loaded (live false) or a
// live batch or a source filter change was applied (live true for a batch,
// false for the filter).
enum {
	kCalMsgEventsChanged	= 'CaEc'
};


// Fields of kCalMsgEventsChanged.
static const char* const kCalFieldFrom = "from";		// int64, padded range
static const char* const kCalFieldTo = "to";			// int64
static const char* const kCalFieldLive = "live";		// bool
static const char* const kCalFieldAdded = "added";		// int32, keys
static const char* const kCalFieldRemoved = "removed";	// int32, keys
static const char* const kCalFieldChanged = "changed";	// int32, keys


struct CalStoreStatus {
								CalStoreStatus();

	bool		loaded;				// a range has been fetched
	int64		from, to;			// the padded range held
	int32		count;				// events held, masters included
	int32		skipped;			// hits the reader skipped (type, no
									// CAL:start or CAL:end, unreadable)
	bool		truncated;			// cut at kMaxEvents
	bool		indicesMissing;		// CAL:start or CAL:end not indexed
	status_t	queryStatus;		// of the last query
	int32		fetches;			// queries run so far
	int32		batches;			// live batches applied so far
};


class CalEventStore : public BLooper {
public:
	// Takes source (deleted with the store). root is the calendar root,
	// zone the display zone (kept, not owned). The Trash directories are
	// CalHitFilter::SystemTrashDirectories() unless set before Run.
								CalEventStore(CalQuerySource* source,
									const char* root, const CalZone* zone);
	virtual						~CalEventStore();

			void				SetTrashDirectories(
									const std::vector<BString>& trash);

			void				AddListener(const BMessenger& listener);
			void				RemoveListener(const BMessenger& listener);

	// The visible UTC range [from, to), to > from. Returns at once.
			void				SetVisibleRange(int64 from, int64 to);
	// The calendars (CalSource keys) whose events the accessors leave
	// out. Sends kCalMsgEventsChanged (live false).
			void				SetHiddenSources(
									const std::set<BString>& keys);

	// Events of shown calendars, no masters, in CalEvent::Before order.
	// A timed event counts for [start, end); an all-day event for the
	// local days it covers (its UTC fields, section 3.5), so a view of a
	// local day finds exactly the all-day events of that date. A
	// zero-length event counts at its instant.
			void				GetEvents(int64 from, int64 to,
									std::vector<CalEvent>* events) const;
			void				EventsOnDay(const CalDate& day,
									std::vector<CalEvent>* events) const;
	// One count per day of [first, end), of the events covering each.
			void				CountsByDay(const CalDate& first,
									const CalDate& end,
									std::vector<int32>* counts) const;
	// The event of key among shown calendars, masters included (the event
	// window of an occurrence looks for its master).
			bool				FindEvent(const CalKey& key,
									CalEvent* event) const;
			void				GetStatus(CalStoreStatus* status) const;

	virtual	void				MessageReceived(BMessage* message);

	static	constexpr int32		kMaxEvents = 5000;
	static	constexpr bigtime_t	kCoalesceDelay = 150000;	// 150 ms
	// The longest wait for a listener's port (replicants.md 3.4).
	static	constexpr bigtime_t	kNotifyTimeout = 200000;	// 200 ms

private:
			bool				_Shown(const CalEvent& event) const;
			void				_LocalSpan(const CalEvent& event,
									int64* from, int64* to) const;
			void				_Fetch(int32 generation, bool force);
			void				_QueueLive(BMessage* message);
			void				_ApplyBatch();
			status_t			_ReadHit(const entry_ref& ref,
									const BString& sourceKey,
									CalEvent* event);
			void				_Notify(bool live, int32 added,
									int32 removed, int32 changed);

			CalQuerySource*		fSource;
			const CalZone*		fZone;
			CalHitFilter		fFilter;

			// The request, written by any thread.
	mutable	BLocker				fRequestLock;
			int32				fGeneration;
			int64				fRequestFrom;
			int64				fRequestTo;
			std::vector<BMessenger> fListeners;

			// The snapshot: the looper writes the events and the status, any
			// thread the hidden set, all under fDataLock.
	mutable	BLocker				fDataLock;
			std::vector<CalEvent> fEvents;
			std::set<BString>	fHidden;
			CalStoreStatus		fStatus;

			// The looper's own: every accepted hit by node (also the ones the
			// reader skipped or that lie outside the range, so that a later
			// attribute change reads them again), and the live messages
			// waiting for the next batch.
			struct Known {
				entry_ref	ref;
				BString		sourceKey;
			};
			std::map<node_ref, Known> fKnown;
			std::set<node_ref>	fSkipped;		// known, unreadable
			bool				fLiveCurrent;	// the live query is the
												// one of the range held
			std::vector<BMessage*> fPending;
			BMessageRunner*		fFlushRunner;
};


#endif	// CAL_EVENT_STORE_H
