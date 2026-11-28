/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef VIEW_INTERFACE_H
#define VIEW_INTERFACE_H


// The interface between the Calendar's main window and its views
// (docs/design/calendar-app.md section 6.1; normative once committed).
//
// The day and week view (TimeGridView), the month view (MonthView) and the
// year view (YearView) derive from CalView. Views draw from the store's
// snapshot and post requests to the main window; they never write a file.
// MainWindow forwards writes to CalEventWriter on the cal:io looper.
//
// All methods are called on the thread of the window that holds the view,
// with that window locked.


#include <Messenger.h>
#include <String.h>
#include <SupportDefs.h>
#include <View.h>


class CalClock;					// model/CalClock.h
class CalEventStore;			// model/CalEventStore.h
class CalLocale;				// model/CalLocale.h
class CalSourceModel;			// model/CalSources.h
class CalZone;					// model/CalTime.h
struct CalDate;					// model/CalTime.h
struct CalKey;					// model/CalEvent.h


// What the main window hands to every view: non-owning pointers to objects
// of the application that outlive every window.
struct CalContext {
	CalEventStore*			store = NULL;
	const CalZone*			zone = NULL;
	const CalLocale*		locale = NULL;
	const CalClock*			clock = NULL;
	CalSourceModel*			sources = NULL;
};


// The views a window can show (kCalFieldView).
enum CalViewKind {
	CAL_VIEW_DAY = 0,
	CAL_VIEW_WEEK,
	CAL_VIEW_MONTH,
	CAL_VIEW_YEAR
};


// How a view draws (docs/design/replicants.md section 4.2). The window
// style is the Calendar's own; the desktop style is a replicant's: no
// opaque background, translucent chips, text in the desktop's colour with
// a halo, and every click a request to open the Calendar. Set by the
// archive constructor only.
enum CalViewStyle {
	CAL_STYLE_WINDOW = 0,
	CAL_STYLE_DESKTOP
};


// Requests a view posts to its window (section 6.1). An event is named by
// its CalKey: kCalFieldUid and, for a repeat member, kCalFieldRecurrenceId
// (absent for none). A date is kCalFieldYear, kCalFieldMonth, kCalFieldDay.
// Times are UTC epoch seconds (all-day: UTC midnights, end exclusive).
enum {
	kCalMsgOpenEvent	= 'CaOe',	// key
	kCalMsgNewEvent		= 'CaNe',	// start, end, allday
	kCalMsgMoveEvent	= 'CaMe',	// key, start, end, allday, commit (false
									// while the live ghost moves)
	kCalMsgShowDate		= 'CaSd',	// date, view
	kCalMsgSelection	= 'CaSl',	// key, or none for a cleared selection
	kCalMsgDeleteEvent	= 'CaMd',	// key: move the event to the Trash (the
									// window asks first, section 4.5)
	kCalMsgStatusNote	= 'CaMn'	// kCalFieldNote: a note for the status
									// line ("" clears it)
};


// Field names and types (kCalFieldView holds a CalViewKind).
static const char* const kCalFieldUid = "uid";					// string
static const char* const kCalFieldRecurrenceId = "recurrence_id";	// int64
static const char* const kCalFieldStart = "start";				// int64
static const char* const kCalFieldEnd = "end";					// int64
static const char* const kCalFieldAllDay = "allday";			// bool
static const char* const kCalFieldCommit = "commit";			// bool
static const char* const kCalFieldYear = "year";				// int32
static const char* const kCalFieldMonth = "month";				// int32, 1-12
static const char* const kCalFieldDay = "day";					// int32, 1-31
static const char* const kCalFieldView = "view";				// int32
static const char* const kCalFieldNote = "note";				// string
static const char* const kCalFieldCancelled = "cancelled";		// bool, in the
								// last kCalMsgMoveEvent of a cancelled drag
								// (commit false, the original times)


class CalView : public BView {
public:
								CalView(const char* name)
									:
									BView(name, B_WILL_DRAW | B_NAVIGABLE
										| B_FRAME_EVENTS),
									fStyle(CAL_STYLE_WINDOW)
								{
								}
	// A replicant: the view of a shallow archive, in desktop style.
								CalView(BMessage* archive)
									:
									BView(archive),
									fStyle(CAL_STYLE_DESKTOP)
								{
									SetFlags(Flags() & ~B_NAVIGABLE);
								}

			CalViewStyle		Style() const { return fStyle; }
	// Where the requests go; an invalid messenger (the default) means the
	// window.
			void				SetTarget(const BMessenger& target)
									{ fTarget = target; }
			const BMessenger&	Target() const { return fTarget; }

	// Store, zone, locale, clock and source model; set once, before the
	// view is shown.
	virtual	void				SetContext(CalContext* context) = 0;
	// The date cursor; the shown period follows it.
	virtual	void				SetCursor(const CalDate& date) = 0;
	// The UTC range the view shows; the store pads it.
	virtual	void				GetVisibleRange(int64* fromUtc,
									int64* toUtc) const = 0;
	// NULL clears the selection.
	virtual	void				SelectEvent(const CalKey* key) = 0;
	// One row per drawn event, "event <uid> <local start> <local end> x y
	// w h", for the tests and the test hook.
	virtual	BString				DescribeForTest() const = 0;

protected:
			CalViewStyle		fStyle;
			BMessenger			fTarget;
};


#endif	// VIEW_INTERFACE_H
