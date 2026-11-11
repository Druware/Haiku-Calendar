/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef TIME_GRID_VIEW_H
#define TIME_GRID_VIEW_H


// The day and week views: the hour grid and the all-day band (section 2.2
// of docs/design/calendar-app.md, package CA-7), with selection, creation
// and drag to move and resize (section 4.6).
//
// One class draws both: one column (day) or seven (week, from the locale's
// first weekday). The view is a container of three children laid out by
// hand: the header (the dates and the all-day band, which scrolls inside
// itself past kCalBandVisibleLanes lanes), the hour grid and its vertical
// scroll bar. The geometry is CA-3's (CalLayoutGrid); every point of the
// children is converted to the inclusive frames of that layout (the hour
// grid's scrolled y is the layout's y; the band's y is its content y, the
// band's scroll offset added) and hit-tested there (CalHitTestGrid,
// CalHitTestBand). Drags are CA-4's CalMove of a point hit-tested to a day
// and a minute of the grid, or a day of the band.
//
// The view reads the store's snapshot (it adds itself as a listener of
// the context's store while attached and reads again on
// kCalMsgEventsChanged) and never writes a file. It posts the requests of
// ViewInterface.h to its target (SetTarget; its window when none): a click
// selects (kCalMsgSelection), a double click opens (kCalMsgOpenEvent), a
// double click or a drag on empty space asks for a new event
// (kCalMsgNewEvent), a click on empty space or an arrow key moves the date
// cursor (kCalMsgShowDate), and a drag of an event sends kCalMsgMoveEvent
// with commit false while its ghost moves and once with commit true on
// release (the window hands that to CalGridMoveWriter on cal:io). Escape
// cancels a drag (a last kCalMsgMoveEvent with commit false, the original
// times and kFieldCancelled true). Series members and every other
// view-only event are never lifted: the view posts kMsgStatusNote instead.
//
// Every method is called with the window locked. The input methods
// (PointerDown, PointerMoved, PointerUp, KeyPressed) take points in this
// view's coordinates; the children forward theirs to them, and the tests
// call them directly.


#include <vector>

#include <Entry.h>
#include <GraphicsDefs.h>
#include <Messenger.h>
#include <String.h>

#include "../ViewInterface.h"
#include "../layout/CalGridLayout.h"
#include "../model/CalEvent.h"
#include "../model/CalMove.h"
#include "../model/CalTime.h"


class BMessageRunner;
class BScrollBar;
class CalEventWriter;
class CalSyncNudge;
class CalUndoStack;
class TimeGridBody;
class TimeGridHeader;
struct CalWriteResult;


class TimeGridView : public CalView {
public:
	// Requests of this view besides those of ViewInterface.h.
	enum {
		kMsgDeleteEvent	= 'CgDe',	// key: Delete on the selected event
									// (never sent for a view-only one)
		kMsgStatusNote	= 'CgSn'	// kFieldText: a line for the status
									// line ("Repeating events cannot be
									// changed yet")
	};

	static const char* const	kFieldText;			// string
	static const char* const	kFieldCancelled;	// bool, in the last
													// kCalMsgMoveEvent of a
													// cancelled drag

								TimeGridView(const char* name,
									CalViewKind kind = CAL_VIEW_WEEK);
	virtual						~TimeGridView();

	// CalView
	virtual	void				SetContext(CalContext* context);
	virtual	void				SetCursor(const CalDate& date);
	virtual	void				GetVisibleRange(int64* fromUtc,
									int64* toUtc) const;
	virtual	void				SelectEvent(const CalKey* key);
	// One line per item, in this view's coordinates (w and h are pixel
	// counts of the inclusive frames):
	//   view <day|week> <first day> <days>
	//   grid <top> <gutter width> <layout width> <hour height> <visible
	//        height>
	//   band <top> <lane height> <visible lanes> <lanes>
	//   column <date> x y w h [today] [cursor]
	//   event <uid> <start> <end> x y w h <grid|band> [flags]
	//   now <date> <hh:mm> x y w
	//   ghost <uid> <start> <end> <allday|timed> [x y w h <grid|band>]
	//   range <start> <end>
	//   more <n>
	//   scroll <grid top> <band top>
	// Times are local wall-clock "YYYY-MM-DDTHH:MM"; an all-day event's
	// are its first day and the day after its last, "YYYY-MM-DD". An event
	// crossing midnight has one event row per drawn piece. Flags: selected,
	// viewonly, cancelled, tentative, dirty, error, repeat, before, after
	// (continues from or into a day not drawn there), hidden (a band lane
	// scrolled out of sight).
	virtual	BString				DescribeForTest() const;

	// CAL_VIEW_DAY or CAL_VIEW_WEEK; any other kind is taken as a week.
			void				SetKind(CalViewKind kind);
			CalViewKind			Kind() const { return fKind; }
	// Where the requests go; an invalid messenger (the default) means the
	// window.
			void				SetTarget(const BMessenger& target);
	// Reads the events of the shown days from the store and the colours
	// from the source model again.
			void				Reload();
	// Scrolls the hour grid to the current hour minus two when today is
	// shown, else to 07:00 (the Today button; also the first layout).
			void				ScrollToNow();
	// Reads the clock again: the now line and today's mark (called every
	// minute by the view itself).
			void				ClockChanged();

			void				PointerDown(BPoint where, int32 clicks,
									uint32 modifiers);
			void				PointerMoved(BPoint where, uint32 modifiers);
			void				PointerUp(BPoint where, uint32 modifiers);
			void				KeyPressed(const char* bytes, int32 numBytes,
									uint32 modifiers);

	// The calendar colours (section 2.7): hsv(hue, 0.55, 0.85) for fills
	// and hsv(hue, 0.70, 0.60) for stripes, hue = 360 x index /
	// CalSettings::kColourCount.
	static	rgb_color			CalendarColour(int32 index, bool stripe);
	// The chip fill made from a calendar colour: a light tint on a light
	// panel, a darker one on a dark panel (brightness below 100).
	static	rgb_color			ChipFillColour(rgb_color base,
									rgb_color panel);
	// text when it stands out against fill (a brightness difference of at
	// least 100), else the darkest or lightest tint of fill.
	static	rgb_color			ChipTextColour(rgb_color fill,
									rgb_color text);

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				FrameResized(float width, float height);
	virtual	void				DoLayout();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

private:
	friend class TimeGridBody;
	friend class TimeGridHeader;

	enum DragKind {
		DRAG_NONE = 0,
		DRAG_PRESS_EVENT,		// pressed on an event, under the threshold
		DRAG_PRESS_SLOT,		// pressed on empty grid space
		DRAG_EVENT,				// moving or resizing an event
		DRAG_RANGE				// selecting a time range
	};

	struct Drag {
								Drag();

			DragKind			kind;
			CalMoveMode			mode;
			bool				viewOnly;
			CalKey				key;
			CalMoveTimes		original;
			CalMovePoint		from;
			BPoint				press;
			bool				moved;		// the target differs from the
											// original
			CalMoveTimes		target;
			CalDate				rangeDay;
			int32				rangeFrom;	// minutes of the press and of
			int32				rangeTo;	// the pointer
	};

	enum PointRegion {
		REGION_DATES = 0,
		REGION_BAND,
		REGION_GRID
	};

			void				_Relayout();
			void				_LayoutChildren();
			void				_UpdateScrollBar();
			float				_FontHeight() const;
			float				_GridTop() const;
			float				_BandTop() const;
			float				_GridScroll() const;
			float				_BandScrollLimit() const;
			void				_SetBandScroll(float offset);
			BRect				_ChipFrameInView(const BRect& frame) const;
			BRect				_BarFrameInView(const BRect& frame) const;
			PointRegion			_RegionOf(BPoint where) const;
			BPoint				_GridPoint(BPoint where) const;
			BPoint				_BandPoint(BPoint where) const;
			int32				_ClampedColumn(float x) const;
			CalMovePoint		_MovePointAt(BPoint where) const;
			int32				_GridMinuteAt(BPoint where) const;
			int32				_EventIndex(const CalKey& key) const;
			bool				_IsSelected(const CalKey& key) const;

			void				_Select(int32 eventIndex);
			void				_ClearSelection();
			void				_StartDrag(BPoint where, int32 event,
									CalMoveMode mode, const CalMovePoint&
										from);
			void				_UpdateDrag(BPoint where, uint32 modifiers);
			void				_CancelDrag();
			void				_UpdateAutoScroll(BPoint where);
			void				_AutoScrollStep();
			void				_StepSelection(bool backwards);
			void				_ScrollGridTo(float top);
			void				_ScrollToEvent(int32 eventIndex);
			void				_ArmTick();
			void				_StopAutoScroll();
			bool				_TodayShown() const;
			int32				_HiddenBars() const;
			bool				_BarHidden(const CalBandBar& bar) const;

			void				_Post(BMessage* message);
			void				_PostSelection();
			void				_PostShowDate(const CalDate& date,
									CalViewKind kind);
			void				_PostNewEvent(int64 start, int64 end,
									bool allDay);
			void				_PostMove(const CalMoveTimes& times,
									bool commit, bool cancelled);
			void				_PostNote(const char* text);
			void				_AddKey(BMessage* message,
									const CalKey& key) const;

			void				_GhostLayout(CalGridLayout* layout) const;
			void				_RangeTimes(int64* start, int64* end) const;
			BString				_LocalText(int64 utc, bool allDay) const;

			void				_DrawHeader(BView* view, BRect update);
			void				_DrawBody(BView* view, BRect update);
			void				_DrawChip(BView* view, BRect frame,
									int32 eventIndex, bool selected,
									bool before, bool after, bool bar,
									bool ghost);
			rgb_color			_EventColour(int32 eventIndex,
									bool stripe) const;

			CalContext*			fContext;
			CalViewKind			fKind;
			CalDate				fCursor;
			CalDate				fFirstDay;
			int32				fDays;
			BMessenger			fTarget;
			bool				fListening;

			std::vector<CalEvent> fEvents;
			std::vector<CalLayoutEvent> fLayoutEvents;
			std::vector<int32>	fColours;		// colour index per event
			CalGridLayout		fLayout;

			TimeGridHeader*		fHeader;
			TimeGridBody*		fBody;
			BScrollBar*			fScrollBar;
			float				fDateRowHeight;
			float				fBandScroll;
			bool				fInitialScroll;

			bool				fHasSelection;
			CalKey				fSelection;

			int64				fNow;
			CalDate				fToday;
			BMessageRunner*		fTickRunner;

			Drag				fDrag;
			bool				fShowCommitted;	// the committed ghost until
												// the store's next update
												// (at most 3 s)
			BMessageRunner*		fCommitRunner;
			BMessageRunner*		fAutoScrollRunner;
			float				fAutoScrollDelta;
			BPoint				fLastPointer;
			uint32				fLastModifiers;
};


// The write of a committed drag (kCalMsgMoveEvent with commit true), for
// the cal:io looper that owns the writer, the undo stack and the nudge:
// the file is loaded, the draft's times set to the moved ones (SetTimes:
// a timed event made all-day, or the other way round, as CalMove decided),
// written with CalEventWriter::Update against the version just loaded, the
// write recorded on the undo stack and the daemon nudged once
// (CalSyncNudge::Wrote). Nothing is written for a PIM:readonly file
// (B_NOT_ALLOWED), and on any error of the writer, which is returned as it
// is (with its text in *error); then neither the undo stack nor the nudge
// is touched.
class CalGridMoveWriter {
public:
								CalGridMoveWriter(CalEventWriter& writer,
									CalUndoStack& undo, CalSyncNudge& nudge,
									const CalZone& zone);

	// *nudgeDelay (optional): what CalSyncNudge::Wrote answered (0 when the
	// nudge went out now, else the seconds after which the owner calls
	// Pulse()); -1 when nothing was written.
			status_t			Commit(const entry_ref& ref,
									const CalMoveTimes& times,
									CalWriteResult* result = NULL,
									int64* nudgeDelay = NULL,
									BString* error = NULL);

private:
			CalEventWriter&		fWriter;
			CalUndoStack&		fUndo;
			CalSyncNudge&		fNudge;
			const CalZone&		fZone;
};


// The fields of a kCalMsgMoveEvent. B_BAD_VALUE when one is missing.
status_t			CalReadMoveRequest(const BMessage& message, CalKey* key,
						CalMoveTimes* times, bool* commit);


#endif	// TIME_GRID_VIEW_H
