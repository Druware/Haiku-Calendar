/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SEARCH_RESULTS_VIEW_H
#define SEARCH_RESULTS_VIEW_H


// The search UI of the Calendar (docs/design/calendar-app.md sections 3.6,
// 3.7 and 2.6, package CA-10): the worker that runs a search and the list
// that shows its rows, one more card of the main window's view area.
//
// The worker. CalSearchWorker is a looper of its own ("cal:search"): the
// window thread never queries. Search() returns at once with a generation;
// on the looper the finder runs the query (CalBQuerySearch::Find on the
// volume that holds the calendar root), each hit goes through CalHitFilter
// (a file of a calendar below the root, no dot-named part, not in a Trash
// directory) and must belong to one of the calendars named in the request
// (the enabled ones), each kept file is read with CalEventReader, and
// CalSearch::Group makes the rows (series masters dropped, one row per
// uid, upcoming first, at most kCalSearchMaxRows). Files the reader skips
// (not text/calendar, no times, unreadable) are counted, not errors. A
// newer Search() or Cancel() supersedes an unfinished search: it stops at
// the next file and its result is never posted. The result of the current
// generation is posted as kCalMsgSearchResults and kept for GetResult.
//
// The list. SearchResultsView shows a summary line ("3 events found",
// "Searching…", "No events found", a failure) above a list of rows: the
// calendar's colour, the title (or "Untitled") and, below it, the date
// and time, the location and "Repeats". The arrow keys move the
// selection, Return and a double click open the row, Escape dismisses the
// search. Selecting, opening and dismissing are posted to the target (the
// main window) with the row's event, so that a message never refers to a
// row a later result replaced.


#include <set>
#include <vector>

#include <Entry.h>
#include <Locker.h>
#include <Looper.h>
#include <Messenger.h>
#include <String.h>
#include <SupportDefs.h>
#include <View.h>

#include "../model/CalEvent.h"
#include "../model/CalSearch.h"


class BListView;
class BScrollView;
class BStringView;
class CalLocale;
class CalSourceModel;
class CalZone;
class SearchResultsList;


// Names of the search card's views (kUiMainViews block of UiNames.h; the
// card is the window's, its names live here with its class).
static const char* const kUiMainViewsSearch = "main.views.search";
static const char* const kUiMainViewsSearchSummary
	= "main.views.search.summary";
static const char* const kUiMainViewsSearchList = "main.views.search.list";
static const char* const kUiMainViewsSearchScroll
	= "main.views.search.scroll";


enum {
	// To the worker (posted by Search): string "text", int32
	// "generation", int64 "now" (UTC), strings "calendar" (the CalSource
	// keys searched), messenger "target".
	kCalMsgSearchRequest		= 'CaSq',
	// From the worker to the request's target: int32 "generation", int32
	// "status" (B_OK, or why the search failed). The rows are fetched with
	// CalSearchWorker::GetResult.
	kCalMsgSearchResults		= 'CaSr',

	// From SearchResultsView to its target. Selected and open carry the
	// row's event: kCalFieldUid, kCalFieldRecurrenceId (repeat members),
	// kCalFieldStart, kCalFieldEnd, kCalFieldAllDay, kCalFieldSummary and
	// entry_ref "ref".
	kSearchResultsMsgSelected	= 'SrSl',
	kSearchResultsMsgOpen		= 'SrOp',
	kSearchResultsMsgDismiss	= 'SrDs'	// Escape in the list (no fields)
};


static const char* const kCalFieldText = "text";				// string
static const char* const kCalFieldGeneration = "generation";	// int32
static const char* const kCalFieldNow = "now";					// int64
static const char* const kCalFieldCalendar = "calendar";		// strings
static const char* const kCalFieldStatus = "status";			// int32
static const char* const kCalFieldSummary = "summary";			// string


// Where the worker finds and reads files; the production one queries the
// volume of the calendar root, tests give their own.
class CalSearchFinder {
public:
	virtual						~CalSearchFinder();

	// The files that match text (CalBQuerySearch::Find); *refs replaced.
	virtual	status_t			Find(const char* text,
									std::vector<entry_ref>* refs) = 0;
	// CalEventReader::Read unless a test replaces it.
	virtual	status_t			Read(const entry_ref& ref, CalEvent* event);
};


// The query on the volume that holds root, looked up at every search (the
// root may appear after the application started).
class CalBQuerySearchFinder : public CalSearchFinder {
public:
								CalBQuerySearchFinder(const char* root);

	virtual	status_t			Find(const char* text,
									std::vector<entry_ref>* refs);

private:
			BString				fRoot;
};


struct CalSearchOutcome {
								CalSearchOutcome();

	status_t					status;		// B_OK, or the finder's error
	CalSearchResult				result;
	int32						hits;		// files the finder returned
	int32						skipped;	// kept by the filter, not read
};


class CalSearchWorker : public BLooper {
public:
	// Takes finder (deleted with the worker). root is the calendar root,
	// zone the display zone (kept, not owned; it must outlive the worker).
	// The Trash directories are CalHitFilter::SystemTrashDirectories()
	// unless set before the first search.
								CalSearchWorker(CalSearchFinder* finder,
									const char* root, const CalZone* zone);
	virtual						~CalSearchWorker();

			void				SetTrashDirectories(
									const std::vector<BString>& trash);

	// Searches text over the calendars of calendars (CalSource keys) at
	// now (UTC); the answer goes to target. Returns the new generation
	// (> 0). Supersedes any unfinished search.
			int32				Search(const char* text,
									const std::set<BString>& calendars,
									int64 now, const BMessenger& target);
	// Supersedes any unfinished search without starting one.
			void				Cancel();
	// The outcome of generation, once its kCalMsgSearchResults was sent;
	// false for any other generation.
			bool				GetResult(int32 generation,
									CalSearchOutcome* outcome) const;
	// Searches run so far (started, not superseded before they began).
			int32				CountRuns() const;

	virtual	void				MessageReceived(BMessage* message);

private:
			bool				_IsCurrent(int32 generation) const;
			void				_Run(BMessage* request);

			CalSearchFinder*	fFinder;
			BString				fRoot;
			const CalZone*		fZone;
			std::vector<BString> fTrash;
			bool				fTrashSet;

	mutable	BLocker				fLock;
			int32				fGeneration;
			int32				fResultGeneration;
			CalSearchOutcome	fOutcome;
			int32				fRuns;
};


class SearchResultsView : public BView {
public:
								SearchResultsView(const char* name);
	virtual						~SearchResultsView();

	// The zone and locale the rows are written in and the sources that
	// give the colours (not owned). Before rows are set.
			void				SetContext(const CalZone* zone,
									const CalLocale* locale,
									const CalSourceModel* sources);
			void				SetTarget(const BMessenger& target);

	// The summary line and the rows. text is what was searched for.
			void				SetSearching(const char* text);
			void				SetResult(const char* text,
									const CalSearchOutcome& outcome);
			void				SetFailed(const char* text, status_t status);
	// Text that searches for nothing (only spaces or wildcards).
			void				SetRefused(const char* text);
			void				Clear();

			int32				CountRows() const;
			const CalSearchRow*	RowAt(int32 index) const;
			int32				CurrentRow() const;
	// Selects (and scrolls to) a row, -1 for none; posts like a click.
			void				SelectRow(int32 index);
			BListView*			List() const;
			BString				SummaryText() const;

	// "summary <text>", then one line per row: "row <uid> <start> <count>
	// <repeats 0|1> <colour index> <title>|<location>|<when>", start the
	// local "yyyy-mm-dd hh:mm" (all-day: "yyyy-mm-dd"), title as drawn.
			BString				DescribeForTest() const;

	// The date and time line of an event: "<date> <time> – <time>",
	// "<date> <time> – <date> <time>" across days, "<date>" for an all-day
	// day and "<date> – <date>" for several (CAL_DATE_LONG, civil dates of
	// all-day events never converted, section 3.5).
	static	BString				WhenText(const CalLocale& locale,
									const CalZone& zone,
									const CalEvent& event);

	virtual	void				AttachedToWindow();

private:
	friend class SearchResultsList;

			void				_SetSummary(const BString& text);
			void				_SetRows(const std::vector<CalSearchRow>&
									rows);
			void				_RowSelected(int32 index);
			void				_RowInvoked(int32 index);
			void				_Dismiss();
			void				_PostRow(uint32 what, int32 index);

			const CalZone*		fZone;
			const CalLocale*	fLocale;
			const CalSourceModel* fSources;
			BMessenger			fTarget;
			std::vector<CalSearchRow> fRows;
			bool				fUpdating;
			BStringView*		fSummary;
			SearchResultsList*	fList;
			BScrollView*		fScroll;
};


#endif	// SEARCH_RESULTS_VIEW_H
