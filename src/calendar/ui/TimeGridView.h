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
// times and kCalFieldCancelled true). Delete on the selected event posts
// kCalMsgDeleteEvent. Series members and every other view-only event are
// never lifted nor deleted: the view posts kCalMsgStatusNote instead. The
// colours are model/CalColour.h's.
//
// Every method is called with the window locked. The input methods
// (PointerDown, PointerMoved, PointerUp, KeyPressed) take points in this
// view's coordinates; the children forward theirs to them, and the tests
// call them directly.
//
// As a replicant (docs/design/replicants.md; the archive constructor, desktop
// style) it shows today or the current week over the Desktop: no background
// of its own and no scroll bar, translucent chips and rules, the desktop's
// text colour with a halo. It draws from the team's CalReplicantHost, moves
// on at midnight and scrolls to now minus two hours at attach and on every
// hour; the wheel scrolls the grid. Every click asks the Calendar to open:
// an event at that event, anything else at that day in the day view. There
// is no selection, drag or keyboard. A 7 by 7 BDragger sits in the bottom
// right corner in both styles (in the window below the shortened scroll
// bar): in the Calendar window it is how the user drags a replicant out.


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
class CalReplicantHost;
class CalEventWriter;
class CalUndoStack;
class TimeGridBody;
class TimeGridHeader;
struct CalWriteResult;


class TimeGridView : public CalView {
public:
								TimeGridView(const char* name,
									CalViewKind kind = CAL_VIEW_WEEK);
	// A replicant (desktop style) from an archive of Archive(); a missing
	// cal:view gives a week.
								TimeGridView(BMessage* archive);
	virtual						~TimeGridView();

	// NULL for an archive that is not a TimeGridView's or is of a newer
	// cal:version.
	static	BArchivable*		Instantiate(BMessage* archive);
	// Shallow whatever deep says, sized as a replicant (ui/CalReplicant.h).
	virtual	status_t			Archive(BMessage* into,
									bool deep = true) const;

	// The text colour of the desktop style (the Desktop's label colour,
	// read at attach and on B_WORKSPACE_ACTIVATED; tests set it).
			void				SetDesktopTextColour(rgb_color colour);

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
			bool				mirror;		// CalEvent::sourceReadOnly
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

			void				_Init(CalViewKind kind);
			void				_DesktopClick(BPoint where);
			void				_FollowNow();
			void				_Label(BView* view, const char* text,
									BPoint where, rgb_color colour);
			void				_Rule(BView* view, rgb_color colour,
									uint8 desktopAlpha);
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
			CalReplicantHost*	fHost;			// desktop style only
			rgb_color			fDesktopText;
			int32				fScrolledHour;	// desktop style: of the last
												// scroll to now
			CalViewKind			fKind;
			CalDate				fCursor;
			CalDate				fFirstDay;
			int32				fDays;
			bool				fListening;

			std::vector<CalEvent> fEvents;
			std::vector<CalLayoutEvent> fLayoutEvents;
			std::vector<int32>	fColours;		// colour index per event
			CalGridLayout		fLayout;

			TimeGridHeader*		fHeader;
			TimeGridBody*		fBody;
			BScrollBar*			fScrollBar;		// NULL in desktop style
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
// the cal:io looper that owns the writer and the undo stack: the file is
// loaded, the draft's times set to the moved ones (SetTimes: a timed event
// made all-day, or the other way round, as CalMove decided), written with
// CalEventWriter::Update against the version just loaded and the write
// recorded on the undo stack. Nothing is written for a PIM:readonly file
// (B_NOT_ALLOWED), and on any error of the writer, which is returned as it
// is (with its text in *error); then the undo stack is not touched.
class CalGridMoveWriter {
public:
								CalGridMoveWriter(CalEventWriter& writer,
									CalUndoStack& undo, const CalZone& zone);

			status_t			Commit(const entry_ref& ref,
									const CalMoveTimes& times,
									CalWriteResult* result = NULL,
									BString* error = NULL);

private:
			CalEventWriter&		fWriter;
			CalUndoStack&		fUndo;
			const CalZone&		fZone;
};


// The fields of a kCalMsgMoveEvent. B_BAD_VALUE when one is missing.
status_t			CalReadMoveRequest(const BMessage& message, CalKey* key,
						CalMoveTimes* times, bool* commit);


#endif	// TIME_GRID_VIEW_H
