/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CALENDAR_MONTH_TEST_SUPPORT_H
#define CALENDAR_MONTH_TEST_SUPPORT_H


// Helpers of the calendar_month tests (package CA-8). The month and the
// year view are hosted alone in a window that is Run() but never shown
// (docs/spikes/settings-ui-testing.md) and that records the requests the
// view posts. Events come from a real CalEventStore over a fake
// CalQuerySource that serves them from memory (or, for files written by
// the kit, reads them with CalEventReader). Input is synthetic: mouse and
// key BMessages sent to the view, which BWindow dispatches to MouseDown,
// MouseMoved, MouseUp and KeyDown exactly as for real input. Every
// directory is scratch under the build tree; ~/calendar is never touched.


#include <math.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <Entry.h>
#include <Message.h>
#include <Messenger.h>
#include <Node.h>
#include <OS.h>
#include <String.h>
#include <Window.h>

#include "../calendar_time/support/FakeCalLocale.h"
#include "../../../src/calendar/ViewInterface.h"
#include "../../../src/calendar/layout/MonthLayout.h"
#include "../../../src/calendar/model/CalClock.h"
#include "../../../src/calendar/model/CalEvent.h"
#include "../../../src/calendar/model/CalEventStore.h"
#include "../../../src/calendar/model/CalQuery.h"
#include "../../../src/calendar/model/CalTime.h"


static const int64 kMoHour = 3600;
static const int64 kMoDay = 86400;


// UTC epoch seconds of a civil date and time read as UTC.
int64			mo_utc(int32 year, int32 month, int32 day, int32 hour = 0,
					int32 minute = 0);

// "yyyy-mm-dd" and the view's "yyyy-mm-ddThh:mm" (zone) or the all-day
// "yyyy-mm-dd" of the UTC fields.
BString			mo_date(const CalDate& date);
BString			mo_time(const CalZone& zone, int64 utc, bool allDay);


// Serves events from memory. An event put with Put has ref and node of a
// file that need not exist (its directory must); one put with PutFile is
// read from the file on every Read.
class MonthFakeSource : public CalQuerySource {
public:
								MonthFakeSource();

	virtual	status_t			Fetch(int64 from, int64 to,
									std::vector<CalQueryHit>* hits);
	virtual	status_t			StartLive(int64 from, int64 to,
									const BMessenger& target,
									std::vector<CalQueryHit>* hits);
	virtual	void				StopLive();
	virtual	status_t			Read(const entry_ref& ref, CalEvent* event);

			void				Put(const CalEvent& event);
			void				PutFile(const entry_ref& ref,
									const node_ref& node, int64 start,
									int64 end);
			// Replaces the event held under event.ref.
			void				Change(const CalEvent& event);

	// Live messages as BFS sends them (B_QUERY_UPDATE) to the target of
	// the last StartLive.
			bool				SendAttrChanged(const node_ref& node);
			bool				SendCreated(const entry_ref& ref,
									const node_ref& node);

private:
	struct Item {
		CalEvent	event;			// ref, node, start and end at least
		bool		fromFile;
	};

			std::mutex			fLock;
			std::map<entry_ref, Item> fItems;
			BMessenger			fTarget;
};


// Records the view's requests (every kCalMsg* and MonthView::kMsg*) and
// answers a synchronous kMsgSync once everything before it was handled.
class RecordingWindow : public BWindow {
public:
								RecordingWindow(BRect frame);

	virtual	void				MessageReceived(BMessage* message);

			std::vector<BMessage> Requests();
			std::vector<BMessage> Requests(uint32 what);
			void				ClearRequests();

	static	const uint32		kMsgSync = 'mSyn';

private:
			std::mutex			fLock;
			std::vector<BMessage> fRequests;
};


// One test's view in its window over a store with a fake source. The
// calendar directory (root/<account>/<calendar>) exists in the scratch.
struct ViewRig {
								ViewRig(const char* name, CalView* view,
									const CalZone* zone,
									const FakeCalLocale& locale,
									int64 now, float width = 700,
									float height = 600);
								~ViewRig();

	// The view's visible range given to the store; waits until the store
	// loaded it and the view read it (its description is stable). False
	// on a timeout.
			bool				Load();
	// Waits until every message sent to the window before was handled.
			bool				Sync();

	// A CalEvent of this rig's calendar for the fake source (file name
	// <uid>.ics, a node number of its own).
			CalEvent			Event(const char* uid, int64 start,
									int64 end, bool allDay = false,
									const char* summary = NULL);

			BString				Describe();
			// Under the window lock.
			void				SetCursor(const CalDate& date);
			void				Resize(float width, float height);
			void				SetFontSize(float size);

	// Synthetic input, sent to the view (and Sync()ed).
			void				MouseDown(BPoint where, int32 clicks = 1);
			void				MouseMoved(BPoint where);
			void				MouseUp(BPoint where);
			void				Click(BPoint where, int32 clicks = 1);
			void				DoubleClick(BPoint where);
			void				Key(char byte, int32 modifiers = 0);

			std::string			scratch;
			std::string			root;
			std::string			calendar;		// the directory
			BString				sourceKey;		// "Account/Work"
			const CalZone*		zone;
			FakeCalLocale		locale;
			CalFixedClock		clock;
			MonthFakeSource*	source;			// owned by the store
			CalEventStore*		store;
			CalContext			context;
			RecordingWindow*	window;
			CalView*			view;
			BMessenger			viewMessenger;
			BMessenger			windowMessenger;
			ino_t				nextNode;
};


// The lines of a description that start with prefix ("event ", "more ").
std::vector<std::string> mo_rows(const BString& description,
					const char* prefix);
// Space-separated words of a row.
std::vector<std::string> mo_words(const std::string& row);
// The frame x y w h of the index-th event row of uid (description order);
// false when there is none.
bool			mo_event_frame(const BString& description, const char* uid,
					BRect* frame, int32 index = 0);
inline BPoint	mo_centre(const BRect& frame)
{
	return BPoint(floorf((frame.left + frame.right) / 2),
		floorf((frame.top + frame.bottom) / 2));
}

// The month layout the view should have: the "grid" row of its
// description and the store's events of the view's visible range, laid out
// by CalLayoutMonth. Events in *events (same indices). False when the
// description has no grid.
bool			mo_reference_layout(ViewRig& rig, CalMonthLayout* layout,
					std::vector<CalEvent>* events);
// A point on the number line of the cell of date (empty space of the
// cell), from the reference layout.
bool			mo_cell_point(ViewRig& rig, const CalDate& date,
					BPoint* where);
bool			mo_cell_centre(ViewRig& rig, const CalDate& date,
					BPoint* where);

// The fields of a request.
BString			mo_uid(const BMessage& message);
CalDate			mo_message_date(const BMessage& message);


#endif	// CALENDAR_MONTH_TEST_SUPPORT_H
