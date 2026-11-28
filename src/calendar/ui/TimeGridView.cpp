/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "TimeGridView.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <new>

#include <Catalog.h>
#include <Cursor.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <MessageRunner.h>
#include <OS.h>
#include <ScrollBar.h>
#include <Window.h>

#include "../CalReplicantHost.h"
#include "../layout/HitTest.h"
#include "../model/CalEventStore.h"
#include "../model/CalEventWriter.h"
#include "../model/CalLocale.h"
#include "../model/CalClock.h"
#include "../model/CalColour.h"
#include "../model/CalSettings.h"
#include "../model/CalSources.h"
#include "../model/CalUndo.h"
#include "CalReplicant.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TimeGridView"




namespace {


// The note for a view-only event the user tried to change: a
// subscription's mirror (standalone-calendar.md 5.5) or a series.
BString
view_only_note(bool mirror)
{
	return mirror
		? B_TRANSLATE("This event is part of a read-only subscription")
		: B_TRANSLATE("Repeating events cannot be changed yet");
}


enum {
	kMsgTick			= 'CgTk',
	kMsgAutoScroll		= 'CgAs',
	kMsgCommitTimeout	= 'CgCt'
};


const float kDragThreshold = 4;
const bigtime_t kAutoScrollInterval = 50000;
const bigtime_t kCommitGhostTime = 3000000;
const pattern kHatch = { { 0x11, 0x22, 0x44, 0x88, 0x11, 0x22, 0x44,
	0x88 } };

// Desktop style: the alpha of chips, of hour rules, of the other rules and
// of dimmed text.
const uint8 kDesktopChipAlpha = 0xc0;
const uint8 kDesktopHourAlpha = 0x60;
const uint8 kDesktopRuleAlpha = 0x30;
const uint8 kDesktopDimAlpha = 0x99;


rgb_color
with_alpha(rgb_color colour, uint8 alpha)
{
	colour.alpha = alpha;
	return colour;
}


// base made a little darker on a light background and a little lighter on
// a dark one, steps times.
rgb_color
shade(rgb_color base, int32 steps)
{
	rgb_color result = base;
	for (int32 i = 0; i < steps; i++) {
		result = tint_color(result, CalBrightness(base) >= 128 ? 1.08f
			: 0.88f);
	}
	return result;
}


BString
date_text(const CalDate& date)
{
	BString text;
	text.SetToFormat("%04" B_PRId32 "-%02" B_PRId32 "-%02" B_PRId32,
		date.year, date.month, date.day);
	return text;
}


uint32
message_modifiers(BView* view)
{
	BMessage* message = view->Window() != NULL
		? view->Window()->CurrentMessage() : NULL;
	int32 value;
	if (message != NULL && message->FindInt32("modifiers", &value) == B_OK)
		return (uint32)value;
	return modifiers();
}


}	// namespace


// #pragma mark - Children


// The dates and the all-day band.
class TimeGridHeader : public BView {
public:
	TimeGridHeader(TimeGridView* owner)
		:
		BView(BRect(0, 0, 0, 0), "timegrid.header", B_FOLLOW_NONE,
			B_WILL_DRAW),
		fOwner(owner)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect update)
	{
		fOwner->_DrawHeader(this, update);
	}

	virtual void MouseDown(BPoint where)
	{
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
		BMessage* message = Window()->CurrentMessage();
		int32 clicks = message != NULL ? message->GetInt32("clicks", 1) : 1;
		fOwner->PointerDown(ConvertToParent(where), clicks,
			message_modifiers(this));
	}

	virtual void MouseMoved(BPoint where, uint32 /*transit*/,
		const BMessage* /*dragMessage*/)
	{
		fOwner->PointerMoved(ConvertToParent(where), message_modifiers(this));
	}

	virtual void MouseUp(BPoint where)
	{
		fOwner->PointerUp(ConvertToParent(where), message_modifiers(this));
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == B_MOUSE_WHEEL_CHANGED) {
			float delta = message->GetFloat("be:wheel_delta_y", 0);
			fOwner->_SetBandScroll(fOwner->fBandScroll
				+ delta * fOwner->fLayout.metrics.laneHeight);
			return;
		}
		BView::MessageReceived(message);
	}

private:
	TimeGridView*	fOwner;
};


// The hour grid; its scrolled coordinates are those of the layout.
class TimeGridBody : public BView {
public:
	TimeGridBody(TimeGridView* owner)
		:
		BView(BRect(0, 0, 0, 0), "timegrid.grid", B_FOLLOW_NONE,
			B_WILL_DRAW),
		fOwner(owner),
		fResizeCursor(B_CURSOR_ID_RESIZE_NORTH_SOUTH),
		fResizing(false)
	{
		SetViewColor(B_TRANSPARENT_COLOR);
	}

	virtual void Draw(BRect update)
	{
		fOwner->_DrawBody(this, update);
	}

	virtual void MouseDown(BPoint where)
	{
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
		BMessage* message = Window()->CurrentMessage();
		int32 clicks = message != NULL ? message->GetInt32("clicks", 1) : 1;
		fOwner->PointerDown(ConvertToParent(where), clicks,
			message_modifiers(this));
	}

	virtual void MouseMoved(BPoint where, uint32 transit,
		const BMessage* /*dragMessage*/)
	{
		if (fOwner->fDrag.kind == TimeGridView::DRAG_NONE) {
			// The resize cursor over the ends of a chip.
			CalGridHit hit = CalHitTestGrid(fOwner->fLayout, where);
			bool resize = transit != B_EXITED_VIEW
				&& (hit.kind == CAL_GRID_HIT_EVENT_TOP
					|| hit.kind == CAL_GRID_HIT_EVENT_BOTTOM);
			if (resize != fResizing) {
				fResizing = resize;
				SetViewCursor(resize ? &fResizeCursor : B_CURSOR_SYSTEM_DEFAULT);
			}
		}
		fOwner->PointerMoved(ConvertToParent(where), message_modifiers(this));
	}

	virtual void MouseUp(BPoint where)
	{
		fOwner->PointerUp(ConvertToParent(where), message_modifiers(this));
	}

	virtual void MessageReceived(BMessage* message)
	{
		// No scroll bar to take the wheel in desktop style.
		if (message->what == B_MOUSE_WHEEL_CHANGED
			&& fOwner->fScrollBar == NULL) {
			float delta = message->GetFloat("be:wheel_delta_y", 0);
			fOwner->_ScrollGridTo(fOwner->_GridScroll()
				+ delta * fOwner->fLayout.metrics.hourHeight);
			return;
		}
		BView::MessageReceived(message);
	}

private:
	TimeGridView*	fOwner;
	BCursor			fResizeCursor;
	bool			fResizing;
};


// #pragma mark - TimeGridView


TimeGridView::Drag::Drag()
	:
	kind(DRAG_NONE),
	mode(CAL_MOVE_BODY),
	viewOnly(false),
	mirror(false),
	moved(false),
	rangeFrom(0),
	rangeTo(0)
{
}


TimeGridView::TimeGridView(const char* name, CalViewKind kind)
	:
	CalView(name)
{
	_Init(kind);
}


TimeGridView::TimeGridView(BMessage* archive)
	:
	CalView(archive)
{
	fHost = CalReplicantHost::Acquire();
	_Init((CalViewKind)archive->GetInt32(kCalFieldReplicantView,
		CAL_VIEW_WEEK));
}


TimeGridView::~TimeGridView()
{
	delete fTickRunner;
	delete fCommitRunner;
	delete fAutoScrollRunner;
	// Last: the host may be torn down here (its threads joined).
	if (fHost != NULL)
		CalReplicantHost::Release();
}


/*static*/ BArchivable*
TimeGridView::Instantiate(BMessage* archive)
{
	if (!CalReplicantValid(archive, "TimeGridView"))
		return NULL;
	return new(std::nothrow) TimeGridView(archive);
}


status_t
TimeGridView::Archive(BMessage* into, bool /*deep*/) const
{
	return CalReplicantArchive(this, into, fKind);
}


void
TimeGridView::SetDesktopTextColour(rgb_color colour)
{
	fDesktopText = colour;
	fHeader->Invalidate();
	fBody->Invalidate();
}


// Both constructors; fHost is set before (NULL in the window style).
void
TimeGridView::_Init(CalViewKind kind)
{
	bool desktop = fStyle == CAL_STYLE_DESKTOP;
	if (!desktop)
		fHost = NULL;
	fContext = NULL;
	fDesktopText = ui_color(B_PANEL_TEXT_COLOR);
	fScrolledHour = -1;
	fKind = kind == CAL_VIEW_DAY ? CAL_VIEW_DAY : CAL_VIEW_WEEK;
	fDays = 0;
	fListening = false;
	fDateRowHeight = 0;
	fBandScroll = 0;
	fInitialScroll = false;
	fHasSelection = false;
	fNow = 0;
	fTickRunner = NULL;
	fShowCommitted = false;
	fCommitRunner = NULL;
	fAutoScrollRunner = NULL;
	fAutoScrollDelta = 0;
	fLastModifiers = 0;

	if (!desktop)
		SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fLayout.metrics = CalGridMetricsFor(_FontHeight());
	fLayout.gutterWidth = 0;
	fLayout.lanes = 0;
	fLayout.visibleLanes = 1;
	fLayout.hiddenBars = 0;
	fLayout.bandHeight = fLayout.metrics.laneHeight;
	fLayout.bandContentHeight = fLayout.metrics.laneHeight;

	fHeader = new TimeGridHeader(this);
	fBody = new TimeGridBody(this);
	AddChild(fHeader);
	AddChild(fBody);
	// The wheel scrolls a replicant's grid (TimeGridBody).
	fScrollBar = NULL;
	if (!desktop) {
		fScrollBar = new BScrollBar(BRect(0, 0, B_V_SCROLL_BAR_WIDTH, 100),
			"timegrid.scroll", fBody, 0, 0, B_VERTICAL);
		AddChild(fScrollBar);
	}
	// Last, so it is drawn over the others.
	CalAddDragger(this);

	if (desktop && fHost != NULL) {
		// The context only: listening needs the window (AttachedToWindow).
		fContext = fHost->Context();
		SetTarget(fHost->Messenger());
		ClockChanged();
		fCursor = fToday;
	}
	SetCursor(fCursor);
}


void
TimeGridView::SetContext(CalContext* context)
{
	if (fListening && fContext != NULL && fContext->store != NULL) {
		fContext->store->RemoveListener(BMessenger(this));
		fListening = false;
	}
	fContext = context;
	if (Window() != NULL && fContext != NULL && fContext->store != NULL) {
		fContext->store->AddListener(BMessenger(this));
		fListening = true;
	}
	ClockChanged();
	// The first weekday may differ now.
	fDays = 0;
	SetCursor(fCursor);
}


void
TimeGridView::SetCursor(const CalDate& date)
{
	fCursor = date;
	int32 days = fKind == CAL_VIEW_DAY ? 1 : 7;
	int32 firstWeekday = fContext != NULL && fContext->locale != NULL
		? fContext->locale->FirstWeekday() : 0;
	CalDate first = days == 1 ? date : CalWeekStart(date, firstWeekday);
	if (first != fFirstDay || days != fDays) {
		_CancelDrag();
		fShowCommitted = false;
		fFirstDay = first;
		fDays = days;
		Reload();
	} else
		fHeader->Invalidate();
}


void
TimeGridView::GetVisibleRange(int64* fromUtc, int64* toUtc) const
{
	CalDate end = fFirstDay.AddDays(std::max((int32)1, fDays));
	if (fContext != NULL && fContext->zone != NULL) {
		CalLocalRange(*fContext->zone, fFirstDay, end, fromUtc, toUtc);
		return;
	}
	*fromUtc = CalUtcSeconds(CalDateTime(fFirstDay));
	*toUtc = CalUtcSeconds(CalDateTime(end));
}


void
TimeGridView::SelectEvent(const CalKey* key)
{
	fHasSelection = key != NULL;
	if (key != NULL)
		fSelection = *key;
	fHeader->Invalidate();
	fBody->Invalidate();
}


BString
TimeGridView::DescribeForTest() const
{
	BString out;
	out << "view " << (fKind == CAL_VIEW_DAY ? "day" : "week") << " "
		<< date_text(fFirstDay) << " " << fDays << "\n";
	out << "grid " << (int32)_GridTop() << " " << (int32)fLayout.gutterWidth
		<< " " << (int32)(fLayout.columns.empty() ? 0
			: fLayout.columns.back().right + 1)
		<< " " << (int32)fLayout.metrics.hourHeight << " "
		<< (int32)(fBody->Bounds().Height() + 1) << "\n";
	out << "band " << (int32)_BandTop() << " "
		<< (int32)fLayout.metrics.laneHeight << " " << fLayout.visibleLanes
		<< " " << fLayout.lanes << "\n";

	float height = Bounds().Height() + 1;
	for (size_t i = 0; i < fLayout.columns.size(); i++) {
		const CalGridColumn& column = fLayout.columns[i];
		out << "column " << date_text(column.date) << " "
			<< (int32)column.left << " 0 "
			<< (int32)(column.right - column.left + 1) << " "
			<< (int32)height;
		if (column.date == fToday)
			out << " today";
		if (column.date == fCursor)
			out << " cursor";
		out << "\n";
	}

	struct Piece {
		int32	event;
		BRect	frame;
		bool	band;
		bool	before;
		bool	after;
		bool	hidden;
	};
	std::vector<Piece> pieces;
	for (size_t i = 0; i < fLayout.chips.size(); i++) {
		const CalGridChip& chip = fLayout.chips[i];
		Piece piece = { chip.event, _ChipFrameInView(chip.frame), false,
			chip.continuesBefore, chip.continuesAfter, false };
		pieces.push_back(piece);
	}
	for (size_t i = 0; i < fLayout.bars.size(); i++) {
		const CalBandBar& bar = fLayout.bars[i];
		Piece piece = { bar.event, _BarFrameInView(bar.frame), true,
			bar.startsBefore, bar.endsAfter, _BarHidden(bar) };
		pieces.push_back(piece);
	}
	for (size_t i = 0; i < pieces.size(); i++) {
		const Piece& piece = pieces[i];
		const CalEvent& event = fEvents[piece.event];
		out << "event " << event.uid << " "
			<< _LocalText(event.start, event.allDay) << " "
			<< _LocalText(event.end, event.allDay) << " "
			<< (int32)piece.frame.left << " " << (int32)piece.frame.top << " "
			<< (int32)(piece.frame.Width() + 1) << " "
			<< (int32)(piece.frame.Height() + 1) << " "
			<< (piece.band ? "band" : "grid");
		if (_IsSelected(event.Key()))
			out << " selected";
		if (event.IsViewOnly())
			out << " viewonly";
		if (event.IsCancelled())
			out << " cancelled";
		if (event.status == "TENTATIVE")
			out << " tentative";
		if (event.dirty)
			out << " dirty";
		if (!event.error.IsEmpty())
			out << " error";
		if (event.IsRepeatMember() || event.hasRrule)
			out << " repeat";
		if (piece.before)
			out << " before";
		if (piece.after)
			out << " after";
		if (piece.hidden)
			out << " hidden";
		out << "\n";
	}

	if (_TodayShown() && fContext != NULL && fContext->zone != NULL) {
		CalDateTime local = fContext->zone->ToLocal(fNow);
		int32 column = (int32)CalDate::DaysBetween(fFirstDay, local.date);
		const CalGridColumn& todayColumn = fLayout.columns[column];
		float y = floorf(fLayout.YForMinute(local.hour * 60 + local.minute))
			+ _GridTop() - _GridScroll();
		BString time;
		time.SetToFormat("%02" B_PRId32 ":%02" B_PRId32, local.hour,
			local.minute);
		out << "now " << date_text(local.date) << " " << time << " "
			<< (int32)todayColumn.left << " " << (int32)y << " "
			<< (int32)(todayColumn.right - todayColumn.left + 1) << "\n";
	}

	if ((fDrag.kind == DRAG_EVENT && fDrag.moved) || fShowCommitted) {
		CalGridLayout ghost;
		_GhostLayout(&ghost);
		BString prefix;
		prefix << "ghost " << fDrag.key.uid << " "
			<< _LocalText(fDrag.target.start, fDrag.target.allDay) << " "
			<< _LocalText(fDrag.target.end, fDrag.target.allDay) << " "
			<< (fDrag.target.allDay ? "allday" : "timed");
		int32 rows = 0;
		for (size_t i = 0; i < ghost.chips.size(); i++) {
			BRect frame = _ChipFrameInView(ghost.chips[i].frame);
			out << prefix << " " << (int32)frame.left << " "
				<< (int32)frame.top << " " << (int32)(frame.Width() + 1)
				<< " " << (int32)(frame.Height() + 1) << " grid\n";
			rows++;
		}
		for (size_t i = 0; i < ghost.bars.size(); i++) {
			BRect frame = _BarFrameInView(ghost.bars[i].frame);
			out << prefix << " " << (int32)frame.left << " "
				<< (int32)frame.top << " " << (int32)(frame.Width() + 1)
				<< " " << (int32)(frame.Height() + 1) << " band\n";
			rows++;
		}
		if (rows == 0)
			out << prefix << "\n";
	}

	if (fDrag.kind == DRAG_RANGE) {
		int64 start;
		int64 end;
		_RangeTimes(&start, &end);
		out << "range " << _LocalText(start, false) << " "
			<< _LocalText(end, false) << "\n";
	}

	int32 hidden = _HiddenBars();
	if (hidden > 0)
		out << "more " << hidden << "\n";
	out << "scroll " << (int32)_GridScroll() << " " << (int32)fBandScroll
		<< "\n";
	return out;
}


void
TimeGridView::SetKind(CalViewKind kind)
{
	fKind = kind == CAL_VIEW_DAY ? CAL_VIEW_DAY : CAL_VIEW_WEEK;
	fDays = 0;
	SetCursor(fCursor);
}


void
TimeGridView::Reload()
{
	fEvents.clear();
	fLayoutEvents.clear();
	fColours.clear();
	if (fContext != NULL && fContext->store != NULL && fDays > 0) {
		int64 from;
		int64 to;
		GetVisibleRange(&from, &to);
		fContext->store->GetEvents(from, to, &fEvents);
	}
	// The store returns no series masters (D5); never draw one anyway.
	for (size_t i = fEvents.size(); i-- > 0;) {
		if (fEvents[i].IsSeriesMaster())
			fEvents.erase(fEvents.begin() + i);
	}

	for (size_t i = 0; i < fEvents.size(); i++) {
		const CalEvent& event = fEvents[i];
		CalLayoutEvent layoutEvent;
		layoutEvent.start = event.start;
		layoutEvent.end = event.end;
		layoutEvent.allDay = event.allDay;
		layoutEvent.key = event.Key();
		fLayoutEvents.push_back(layoutEvent);

		int32 colour = -1;
		CalSource source;
		if (fContext != NULL && fContext->sources != NULL
			&& fContext->sources->FindSource(event.sourceKey.String(),
				&source))
			colour = source.colourIndex;
		fColours.push_back(CalColourIndex(event.sourceKey.String(), colour));
	}

	if (fShowCommitted) {
		fShowCommitted = false;
		delete fCommitRunner;
		fCommitRunner = NULL;
	}
	// A running drag survives a rewrite of its event (the same key).
	if (fDrag.kind != DRAG_NONE && fDrag.kind != DRAG_PRESS_SLOT
		&& fDrag.kind != DRAG_RANGE && _EventIndex(fDrag.key) < 0)
		_CancelDrag();

	_Relayout();
}


void
TimeGridView::ScrollToNow()
{
	int32 hour = 7;
	if (_TodayShown() && fContext != NULL && fContext->zone != NULL) {
		fScrolledHour = fContext->zone->ToLocal(fNow).hour;
		hour = std::max((int32)0, fScrolledHour - 2);
	}
	_ScrollGridTo(fLayout.YForMinute(hour * 60));
}


void
TimeGridView::ClockChanged()
{
	if (fContext != NULL && fContext->clock != NULL)
		fNow = fContext->clock->Now();
	else
		fNow = (int64)real_time_clock();
	if (fContext != NULL && fContext->zone != NULL)
		fToday = fContext->zone->ToLocal(fNow).date;
	else
		fToday = CalUtcFields(fNow).date;
	fHeader->Invalidate();
	fBody->Invalidate();
	_ArmTick();
}


// #pragma mark - Input


void
TimeGridView::PointerDown(BPoint where, int32 clicks, uint32 modifiers)
{
	if (fStyle == CAL_STYLE_DESKTOP) {
		_DesktopClick(where);
		return;
	}
	MakeFocus(true);
	if (fDrag.kind != DRAG_NONE)
		_CancelDrag();
	if (fShowCommitted) {
		fShowCommitted = false;
		fBody->Invalidate();
		fHeader->Invalidate();
	}
	fLastPointer = where;
	fLastModifiers = modifiers;

	PointRegion region = _RegionOf(where);
	if (region == REGION_GRID) {
		CalGridHit hit = CalHitTestGrid(fLayout, _GridPoint(where));
		if (hit.kind == CAL_GRID_HIT_NONE)
			return;
		if (hit.kind != CAL_GRID_HIT_SLOT) {
			_Select(hit.event);
			if (clicks >= 2) {
				BMessage message(kCalMsgOpenEvent);
				_AddKey(&message, fEvents[hit.event].Key());
				_Post(&message);
				return;
			}
			CalMoveMode mode = CAL_MOVE_BODY;
			if (hit.kind == CAL_GRID_HIT_EVENT_TOP)
				mode = CAL_MOVE_START;
			else if (hit.kind == CAL_GRID_HIT_EVENT_BOTTOM)
				mode = CAL_MOVE_END;
			_StartDrag(where, hit.event, mode,
				CalMovePoint(hit.date, _GridMinuteAt(where)));
			return;
		}
		if (clicks >= 2) {
			if (fContext == NULL || fContext->zone == NULL)
				return;
			int64 start = fContext->zone->ToUtc(CalDateTime(hit.date,
				hit.minute / 60));
			_PostNewEvent(start, start + 3600, false);
			return;
		}
		_ClearSelection();
		if (hit.date != fCursor)
			_PostShowDate(hit.date, fKind);
		fDrag.kind = DRAG_PRESS_SLOT;
		fDrag.press = where;
		fDrag.rangeDay = hit.date;
		fDrag.rangeFrom = _GridMinuteAt(where);
		fDrag.rangeTo = fDrag.rangeFrom;
		return;
	}

	if (region == REGION_BAND) {
		CalBandHit hit = CalHitTestBand(fLayout, _BandPoint(where));
		if (hit.kind == CAL_BAND_HIT_NONE)
			return;
		if (hit.kind == CAL_BAND_HIT_BAR) {
			_Select(hit.event);
			if (clicks >= 2) {
				BMessage message(kCalMsgOpenEvent);
				_AddKey(&message, fEvents[hit.event].Key());
				_Post(&message);
				return;
			}
			_StartDrag(where, hit.event, CAL_MOVE_BODY,
				CalMovePoint::AllDay(hit.date));
			return;
		}
		if (clicks >= 2) {
			int64 start = CalUtcSeconds(CalDateTime(hit.date));
			_PostNewEvent(start, start + kCalSecondsPerDay, true);
			return;
		}
		_ClearSelection();
		if (hit.date != fCursor)
			_PostShowDate(hit.date, fKind);
		return;
	}

	int32 column = fLayout.ColumnAt(where.x);
	if (column < 0)
		return;
	const CalDate& date = fLayout.columns[column].date;
	if (clicks >= 2)
		_PostShowDate(date, CAL_VIEW_DAY);
	else if (date != fCursor)
		_PostShowDate(date, fKind);
}


void
TimeGridView::PointerMoved(BPoint where, uint32 modifiers)
{
	fLastPointer = where;
	fLastModifiers = modifiers;
	switch (fDrag.kind) {
		case DRAG_NONE:
			return;
		case DRAG_PRESS_EVENT:
		case DRAG_PRESS_SLOT:
			if (fabsf(where.x - fDrag.press.x) < kDragThreshold
				&& fabsf(where.y - fDrag.press.y) < kDragThreshold)
				return;
			if (fDrag.kind == DRAG_PRESS_SLOT)
				fDrag.kind = DRAG_RANGE;
			else if (fDrag.viewOnly) {
				bool mirror = fDrag.mirror;
				fDrag = Drag();
				_PostNote(view_only_note(mirror));
				return;
			} else
				fDrag.kind = DRAG_EVENT;
			break;
		default:
			break;
	}
	_UpdateDrag(where, modifiers);
	_UpdateAutoScroll(where);
}


void
TimeGridView::PointerUp(BPoint where, uint32 modifiers)
{
	_StopAutoScroll();
	if (fDrag.kind == DRAG_EVENT) {
		_UpdateDrag(where, modifiers);
		if (fDrag.moved) {
			_PostMove(fDrag.target, true, false);
			// The ghost stays where it was dropped until the store reports
			// the write (or a while has passed).
			fShowCommitted = true;
			delete fCommitRunner;
			BMessage timeout(kMsgCommitTimeout);
			fCommitRunner = new BMessageRunner(BMessenger(this), &timeout,
				kCommitGhostTime, 1);
			Drag committed = fDrag;
			fDrag = Drag();
			fDrag.key = committed.key;
			fDrag.target = committed.target;
		} else
			fDrag = Drag();
	} else if (fDrag.kind == DRAG_RANGE) {
		_UpdateDrag(where, modifiers);
		int64 start;
		int64 end;
		_RangeTimes(&start, &end);
		fDrag = Drag();
		_PostNewEvent(start, end, false);
	} else
		fDrag = Drag();
	fHeader->Invalidate();
	fBody->Invalidate();
}


void
TimeGridView::KeyPressed(const char* bytes, int32 numBytes,
	uint32 modifiers)
{
	// A replicant takes no keys (it never has the focus).
	if (fStyle == CAL_STYLE_DESKTOP)
		return;
	if (numBytes != 1 || (modifiers & B_COMMAND_KEY) != 0) {
		CalView::KeyDown(bytes, numBytes);
		return;
	}
	CalPeriod period = fKind == CAL_VIEW_DAY ? CAL_PERIOD_DAY
		: CAL_PERIOD_WEEK;
	switch (bytes[0]) {
		case B_ESCAPE:
			if (fDrag.kind != DRAG_NONE)
				_CancelDrag();
			else if (fHasSelection)
				_ClearSelection();
			break;
		case B_LEFT_ARROW:
			_PostShowDate(fCursor.AddDays(-1), fKind);
			break;
		case B_RIGHT_ARROW:
			_PostShowDate(fCursor.AddDays(1), fKind);
			break;
		case B_UP_ARROW:
			_ScrollGridTo(_GridScroll() - fLayout.metrics.hourHeight);
			break;
		case B_DOWN_ARROW:
			_ScrollGridTo(_GridScroll() + fLayout.metrics.hourHeight);
			break;
		case B_PAGE_UP:
			_PostShowDate(CalStepPeriod(period, fCursor, -1), fKind);
			break;
		case B_PAGE_DOWN:
			_PostShowDate(CalStepPeriod(period, fCursor, 1), fKind);
			break;
		case B_HOME:
			_PostShowDate(fToday, fKind);
			ScrollToNow();
			break;
		case B_TAB:
			_StepSelection((modifiers & B_SHIFT_KEY) != 0);
			break;
		case B_RETURN:
			if (fHasSelection) {
				BMessage message(kCalMsgOpenEvent);
				_AddKey(&message, fSelection);
				_Post(&message);
			}
			break;
		case B_DELETE:
		{
			int32 index = fHasSelection ? _EventIndex(fSelection) : -1;
			if (index < 0)
				break;
			if (fEvents[index].IsViewOnly()) {
				_PostNote(view_only_note(fEvents[index].sourceReadOnly));
				break;
			}
			BMessage message(kCalMsgDeleteEvent);
			_AddKey(&message, fSelection);
			_Post(&message);
			break;
		}
		default:
			CalView::KeyDown(bytes, numBytes);
			break;
	}
}


// #pragma mark - BView


void
TimeGridView::AttachedToWindow()
{
	CalView::AttachedToWindow();
	if (fStyle == CAL_STYLE_DESKTOP) {
		CalSetTransparent(this);
		fDesktopText = CalDesktopTextColour(this);
		if (fHost != NULL)
			fHost->ViewChanged(this);
	}
	if (!fListening && fContext != NULL && fContext->store != NULL) {
		fContext->store->AddListener(BMessenger(this));
		fListening = true;
	}
	ClockChanged();
	Reload();
}


void
TimeGridView::DetachedFromWindow()
{
	if (fHost != NULL)
		fHost->ViewGone(this);
	if (fListening && fContext != NULL && fContext->store != NULL)
		fContext->store->RemoveListener(BMessenger(this));
	fListening = false;
	delete fTickRunner;
	fTickRunner = NULL;
	delete fCommitRunner;
	fCommitRunner = NULL;
	_StopAutoScroll();
	CalView::DetachedFromWindow();
}


void
TimeGridView::FrameResized(float width, float height)
{
	CalView::FrameResized(width, height);
	_Relayout();
}


void
TimeGridView::DoLayout()
{
	CalView::DoLayout();
	_Relayout();
}


void
TimeGridView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalMsgEventsChanged:
			Reload();
			break;
		case kMsgTick:
			ClockChanged();
			if (fStyle == CAL_STYLE_DESKTOP)
				_FollowNow();
			break;
		case B_WORKSPACE_ACTIVATED:
			// Tracker forwards it after a new desktop background.
			if (fStyle == CAL_STYLE_DESKTOP)
				SetDesktopTextColour(CalDesktopTextColour(this));
			CalView::MessageReceived(message);
			break;
		case B_ABOUT_REQUESTED:
			// A replicant's host shows it, off Tracker's thread.
			if (fTarget.IsValid())
				fTarget.SendMessage(message, (BHandler*)NULL, 0);
			else
				CalShowAbout();
			break;
		case kMsgAutoScroll:
			_AutoScrollStep();
			break;
		case kMsgCommitTimeout:
			delete fCommitRunner;
			fCommitRunner = NULL;
			if (fShowCommitted) {
				fShowCommitted = false;
				fHeader->Invalidate();
				fBody->Invalidate();
			}
			break;
		default:
			CalView::MessageReceived(message);
			break;
	}
}


void
TimeGridView::KeyDown(const char* bytes, int32 numBytes)
{
	KeyPressed(bytes, numBytes, message_modifiers(this));
}


// #pragma mark - Desktop style


// Every click opens the Calendar (section 2 of replicants.md): an event at
// that event, a date, the band or an empty slot at that day in the day
// view. Nothing is selected, moved or created here.
void
TimeGridView::_DesktopClick(BPoint where)
{
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	if (Window() != NULL && Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
		return;
	PointRegion region = _RegionOf(where);
	if (region == REGION_GRID) {
		CalGridHit hit = CalHitTestGrid(fLayout, _GridPoint(where));
		if (hit.kind == CAL_GRID_HIT_SLOT)
			_PostShowDate(hit.date, CAL_VIEW_DAY);
		else if (hit.kind != CAL_GRID_HIT_NONE) {
			BMessage message(kCalMsgOpenEvent);
			_AddKey(&message, fEvents[hit.event].Key());
			_Post(&message);
		}
		return;
	}
	if (region == REGION_BAND) {
		CalBandHit hit = CalHitTestBand(fLayout, _BandPoint(where));
		if (hit.kind == CAL_BAND_HIT_BAR) {
			BMessage message(kCalMsgOpenEvent);
			_AddKey(&message, fEvents[hit.event].Key());
			_Post(&message);
		} else if (hit.kind != CAL_BAND_HIT_NONE)
			_PostShowDate(hit.date, CAL_VIEW_DAY);
		return;
	}
	int32 column = fLayout.ColumnAt(where.x);
	if (column >= 0)
		_PostShowDate(fLayout.columns[column].date, CAL_VIEW_DAY);
}


// Every minute: today or this week (and its events again, which also makes
// good a notification the store dropped), and the grid scrolled to now
// minus two hours whenever the hour changes.
void
TimeGridView::_FollowNow()
{
	CalDate shown = fFirstDay;
	SetCursor(fToday);
	if (fFirstDay != shown && fHost != NULL)
		fHost->ViewChanged(this);
	Reload();
	int32 hour = fContext != NULL && fContext->zone != NULL
		? fContext->zone->ToLocal(fNow).hour : -1;
	if (hour != fScrolledHour) {
		fScrolledHour = hour;
		ScrollToNow();
	}
}


// Text that is not on a chip: as it is in the window, with the Desktop's
// halo in desktop style.
void
TimeGridView::_Label(BView* view, const char* text, BPoint where,
	rgb_color colour)
{
	if (fStyle == CAL_STYLE_DESKTOP) {
		CalDrawLabel(view, text, where, colour);
		return;
	}
	view->SetHighColor(colour);
	view->DrawString(text, where);
}


// The colour of the rules that follow: the window's colour, or the desktop
// text at desktopAlpha in the alpha mode.
void
TimeGridView::_Rule(BView* view, rgb_color colour, uint8 desktopAlpha)
{
	if (fStyle == CAL_STYLE_DESKTOP) {
		CalSetAlphaMode(view);
		view->SetHighColor(with_alpha(fDesktopText, desktopAlpha));
		return;
	}
	view->SetHighColor(colour);
}


// #pragma mark - Layout


void
TimeGridView::_Relayout()
{
	float fontHeight = _FontHeight();
	float gutter = 0;
	if (fContext != NULL && fContext->locale != NULL) {
		for (int32 hour = 0; hour < 24; hour++) {
			gutter = std::max(gutter, StringWidth(
				fContext->locale->FormatTime(hour, 0).String()));
		}
	}
	gutter = std::max(gutter, StringWidth("+999"));
	gutter = ceilf(gutter + fontHeight);

	float barWidth = fScrollBar != NULL ? B_V_SCROLL_BAR_WIDTH + 1 : 0;
	float width = floorf(Bounds().Width() + 1 - barWidth);
	CalGridInput input;
	input.firstDay = fFirstDay;
	input.days = std::max((int32)1, fDays);
	input.width = std::max(width, gutter + input.days);
	input.gutterWidth = gutter;
	input.fontHeight = fontHeight;
	CalFixedZone utc(0);
	const CalZone& zone = fContext != NULL && fContext->zone != NULL
		? *fContext->zone : (const CalZone&)utc;
	CalLayoutGrid(input, zone, fLayoutEvents, &fLayout);

	fDateRowHeight = ceilf(fontHeight * 1.6f) + 4;
	_SetBandScroll(fBandScroll);
	_LayoutChildren();
	fHeader->Invalidate();
	fBody->Invalidate();
}


void
TimeGridView::_LayoutChildren()
{
	BRect bounds = Bounds();
	float headerHeight = fDateRowHeight + fLayout.bandHeight + 1;
	float barWidth = fScrollBar != NULL ? B_V_SCROLL_BAR_WIDTH + 1 : 0;
	// The dragger's corner: below the scroll bar in the window, below the
	// grid on the Desktop (it has no scroll bar).
	float bodyWidth = std::max((float)1, floorf(bounds.Width() + 1
		- barWidth));
	float bodyHeight = std::max((float)1, floorf(bounds.Height() + 1
		- headerHeight - (fScrollBar != NULL ? 0 : kCalDraggerSize)));

	fHeader->MoveTo(0, 0);
	fHeader->ResizeTo(std::max((float)0, bounds.Width()), headerHeight - 1);
	fBody->MoveTo(0, headerHeight);
	fBody->ResizeTo(bodyWidth - 1, bodyHeight - 1);
	if (fScrollBar != NULL) {
		fScrollBar->MoveTo(bodyWidth, headerHeight);
		fScrollBar->ResizeTo(barWidth - 1, std::max((float)0,
			bodyHeight - 1 - kCalDraggerSize));
	}
	CalPlaceDragger(this);
	_UpdateScrollBar();

	if (!fInitialScroll && Window() != NULL && bounds.Height() > headerHeight) {
		fInitialScroll = true;
		ScrollToNow();
	}
}


void
TimeGridView::_UpdateScrollBar()
{
	if (fScrollBar == NULL)
		return;
	float visible = fBody->Bounds().Height() + 1;
	float total = fLayout.metrics.gridHeight;
	float range = std::max((float)0, total - visible);
	fScrollBar->SetRange(0, range);
	fScrollBar->SetProportion(total > 0 ? std::min((float)1, visible / total)
		: 1);
	float hour = fLayout.metrics.hourHeight;
	fScrollBar->SetSteps(ceilf(hour / 4), std::max(hour, visible - hour));
}


float
TimeGridView::_FontHeight() const
{
	font_height height;
	GetFontHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


float
TimeGridView::_GridTop() const
{
	return fBody->Frame().top;
}


float
TimeGridView::_BandTop() const
{
	return fDateRowHeight;
}


float
TimeGridView::_GridScroll() const
{
	return fBody->Bounds().top;
}


float
TimeGridView::_BandScrollLimit() const
{
	return std::max((int32)0, fLayout.lanes - fLayout.visibleLanes)
		* fLayout.metrics.laneHeight;
}


void
TimeGridView::_SetBandScroll(float offset)
{
	float lane = fLayout.metrics.laneHeight;
	float snapped = lane > 0 ? roundf(offset / lane) * lane : 0;
	snapped = std::max((float)0, std::min(snapped, _BandScrollLimit()));
	if (snapped != fBandScroll) {
		fBandScroll = snapped;
		fHeader->Invalidate();
	}
}


BRect
TimeGridView::_ChipFrameInView(const BRect& frame) const
{
	return frame.OffsetByCopy(0, _GridTop() - _GridScroll());
}


BRect
TimeGridView::_BarFrameInView(const BRect& frame) const
{
	return frame.OffsetByCopy(0, _BandTop() - fBandScroll);
}


TimeGridView::PointRegion
TimeGridView::_RegionOf(BPoint where) const
{
	if (where.y >= _GridTop())
		return REGION_GRID;
	if (where.y >= _BandTop())
		return REGION_BAND;
	return REGION_DATES;
}


BPoint
TimeGridView::_GridPoint(BPoint where) const
{
	return BPoint(where.x, where.y - _GridTop() + _GridScroll());
}


BPoint
TimeGridView::_BandPoint(BPoint where) const
{
	return BPoint(where.x, where.y - _BandTop() + fBandScroll);
}


int32
TimeGridView::_ClampedColumn(float x) const
{
	if (fLayout.columns.empty())
		return -1;
	x = std::max(fLayout.columns.front().left,
		std::min(x, fLayout.columns.back().right));
	return fLayout.ColumnAt(x);
}


int32
TimeGridView::_GridMinuteAt(BPoint where) const
{
	int32 minute = (int32)floorf(fLayout.MinuteForY(_GridPoint(where).y));
	return std::max((int32)0, std::min(minute, kCalMinutesPerDay));
}


CalMovePoint
TimeGridView::_MovePointAt(BPoint where) const
{
	int32 column = _ClampedColumn(where.x);
	CalDate date = column >= 0 ? fLayout.columns[column].date : fFirstDay;
	if (_RegionOf(where) == REGION_GRID)
		return CalMovePoint(date, _GridMinuteAt(where));
	return CalMovePoint::AllDay(date);
}


int32
TimeGridView::_EventIndex(const CalKey& key) const
{
	for (size_t i = 0; i < fEvents.size(); i++) {
		if (fEvents[i].Key() == key)
			return (int32)i;
	}
	return -1;
}


bool
TimeGridView::_IsSelected(const CalKey& key) const
{
	return fHasSelection && fSelection == key;
}


bool
TimeGridView::_TodayShown() const
{
	return fDays > 0 && fToday >= fFirstDay
		&& fToday < fFirstDay.AddDays(fDays)
		&& !fLayout.columns.empty();
}


bool
TimeGridView::_BarHidden(const CalBandBar& bar) const
{
	float lane = fLayout.metrics.laneHeight;
	int32 first = lane > 0 ? (int32)roundf(fBandScroll / lane) : 0;
	return bar.lane < first || bar.lane >= first + fLayout.visibleLanes;
}


int32
TimeGridView::_HiddenBars() const
{
	int32 hidden = 0;
	for (size_t i = 0; i < fLayout.bars.size(); i++)
		hidden += _BarHidden(fLayout.bars[i]) ? 1 : 0;
	return hidden;
}


// #pragma mark - Selection and drag


void
TimeGridView::_Select(int32 eventIndex)
{
	CalKey key = fEvents[eventIndex].Key();
	if (fHasSelection && fSelection == key)
		return;
	fHasSelection = true;
	fSelection = key;
	_PostSelection();
	fHeader->Invalidate();
	fBody->Invalidate();
}


void
TimeGridView::_ClearSelection()
{
	if (!fHasSelection)
		return;
	fHasSelection = false;
	_PostSelection();
	fHeader->Invalidate();
	fBody->Invalidate();
}


void
TimeGridView::_StartDrag(BPoint where, int32 event, CalMoveMode mode,
	const CalMovePoint& from)
{
	fDrag = Drag();
	fDrag.kind = DRAG_PRESS_EVENT;
	fDrag.mode = mode;
	fDrag.viewOnly = fEvents[event].IsViewOnly();
	fDrag.mirror = fEvents[event].sourceReadOnly;
	fDrag.key = fEvents[event].Key();
	fDrag.original = CalMoveTimes::Of(fEvents[event]);
	fDrag.target = fDrag.original;
	fDrag.from = from;
	fDrag.press = where;
}


void
TimeGridView::_UpdateDrag(BPoint where, uint32 modifiers)
{
	if (fDrag.kind == DRAG_RANGE) {
		int32 minute = _GridMinuteAt(where);
		if (minute != fDrag.rangeTo) {
			fDrag.rangeTo = minute;
			fBody->Invalidate();
		}
		return;
	}
	if (fDrag.kind != DRAG_EVENT || fContext == NULL
		|| fContext->zone == NULL)
		return;
	int32 snap = (modifiers & B_SHIFT_KEY) != 0 ? 1 : kCalMoveSnapMinutes;
	CalMoveTimes target;
	if (CalMove::Drag(fDrag.original, fDrag.mode, fDrag.from,
			_MovePointAt(where), snap, *fContext->zone, &target) != B_OK)
		return;
	if (target == fDrag.target)
		return;
	fDrag.target = target;
	fDrag.moved = !(target == fDrag.original);
	_PostMove(target, false, false);
	fHeader->Invalidate();
	fBody->Invalidate();
}


void
TimeGridView::_CancelDrag()
{
	_StopAutoScroll();
	if (fDrag.kind == DRAG_EVENT)
		_PostMove(fDrag.original, false, true);
	bool shown = fDrag.kind != DRAG_NONE;
	fDrag = Drag();
	if (shown) {
		fHeader->Invalidate();
		fBody->Invalidate();
	}
}


void
TimeGridView::_UpdateAutoScroll(BPoint where)
{
	float delta = 0;
	if ((fDrag.kind == DRAG_EVENT || fDrag.kind == DRAG_RANGE)
		&& _RegionOf(where) == REGION_GRID) {
		float row = fLayout.metrics.hourHeight;
		float y = where.y - _GridTop();
		float visible = fBody->Bounds().Height() + 1;
		float step = ceilf(row / 6);
		if (y < row)
			delta = -step;
		else if (y >= visible - row)
			delta = step;
	}
	fAutoScrollDelta = delta;
	if (delta == 0) {
		_StopAutoScroll();
		return;
	}
	if (fAutoScrollRunner == NULL && Window() != NULL) {
		BMessage message(kMsgAutoScroll);
		fAutoScrollRunner = new BMessageRunner(BMessenger(this), &message,
			kAutoScrollInterval);
	}
}


void
TimeGridView::_StopAutoScroll()
{
	fAutoScrollDelta = 0;
	delete fAutoScrollRunner;
	fAutoScrollRunner = NULL;
}


void
TimeGridView::_AutoScrollStep()
{
	if (fAutoScrollDelta == 0
		|| (fDrag.kind != DRAG_EVENT && fDrag.kind != DRAG_RANGE)) {
		_StopAutoScroll();
		return;
	}
	float before = _GridScroll();
	_ScrollGridTo(before + fAutoScrollDelta);
	if (_GridScroll() != before)
		_UpdateDrag(fLastPointer, fLastModifiers);
}


void
TimeGridView::_StepSelection(bool backwards)
{
	int32 count = (int32)fEvents.size();
	if (count == 0)
		return;
	int32 index = fHasSelection ? _EventIndex(fSelection) : -1;
	int32 next;
	if (index < 0)
		next = backwards ? count - 1 : 0;
	else
		next = (index + (backwards ? count - 1 : 1)) % count;
	_Select(next);
	_ScrollToEvent(next);
}


void
TimeGridView::_ScrollGridTo(float top)
{
	float minimum = 0;
	float maximum = std::max((float)0, fLayout.metrics.gridHeight
		- (fBody->Bounds().Height() + 1));
	if (fScrollBar != NULL)
		fScrollBar->GetRange(&minimum, &maximum);
	top = std::max(minimum, std::min(floorf(top), maximum));
	if (fScrollBar != NULL)
		fScrollBar->SetValue(top);
	if (_GridScroll() != top)
		fBody->ScrollTo(0, top);
}


void
TimeGridView::_ScrollToEvent(int32 eventIndex)
{
	float visible = fBody->Bounds().Height() + 1;
	for (size_t i = 0; i < fLayout.chips.size(); i++) {
		const CalGridChip& chip = fLayout.chips[i];
		if (chip.event != eventIndex)
			continue;
		if (chip.frame.top < _GridScroll()
			|| chip.frame.bottom >= _GridScroll() + visible)
			_ScrollGridTo(chip.frame.top - fLayout.metrics.hourHeight / 2);
		return;
	}
	for (size_t i = 0; i < fLayout.bars.size(); i++) {
		const CalBandBar& bar = fLayout.bars[i];
		if (bar.event != eventIndex)
			continue;
		if (_BarHidden(bar)) {
			_SetBandScroll(std::min((int32)bar.lane, fLayout.lanes
				- fLayout.visibleLanes) * fLayout.metrics.laneHeight);
		}
		return;
	}
}


void
TimeGridView::_ArmTick()
{
	delete fTickRunner;
	fTickRunner = NULL;
	if (Window() == NULL)
		return;
	// At the next whole minute, so the line moves on the minute and the
	// day changes at midnight.
	int64 seconds = 60 - ((fNow % 60) + 60) % 60;
	BMessage message(kMsgTick);
	fTickRunner = new BMessageRunner(BMessenger(this), &message,
		seconds * 1000000, 1);
}


// #pragma mark - Requests


void
TimeGridView::_Post(BMessage* message)
{
	if (fTarget.IsValid())
		fTarget.SendMessage(message);
	else if (Window() != NULL)
		Window()->PostMessage(message);
}


void
TimeGridView::_AddKey(BMessage* message, const CalKey& key) const
{
	message->AddString(kCalFieldUid, key.uid);
	if (key.hasRecurrenceId)
		message->AddInt64(kCalFieldRecurrenceId, key.recurrenceId);
}


void
TimeGridView::_PostSelection()
{
	BMessage message(kCalMsgSelection);
	if (fHasSelection)
		_AddKey(&message, fSelection);
	_Post(&message);
}


void
TimeGridView::_PostShowDate(const CalDate& date, CalViewKind kind)
{
	BMessage message(kCalMsgShowDate);
	message.AddInt32(kCalFieldYear, date.year);
	message.AddInt32(kCalFieldMonth, date.month);
	message.AddInt32(kCalFieldDay, date.day);
	message.AddInt32(kCalFieldView, kind);
	_Post(&message);
}


void
TimeGridView::_PostNewEvent(int64 start, int64 end, bool allDay)
{
	BMessage message(kCalMsgNewEvent);
	message.AddInt64(kCalFieldStart, start);
	message.AddInt64(kCalFieldEnd, end);
	message.AddBool(kCalFieldAllDay, allDay);
	_Post(&message);
}


void
TimeGridView::_PostMove(const CalMoveTimes& times, bool commit,
	bool cancelled)
{
	BMessage message(kCalMsgMoveEvent);
	_AddKey(&message, fDrag.key);
	message.AddInt64(kCalFieldStart, times.start);
	message.AddInt64(kCalFieldEnd, times.end);
	message.AddBool(kCalFieldAllDay, times.allDay);
	message.AddBool(kCalFieldCommit, commit);
	if (cancelled)
		message.AddBool(kCalFieldCancelled, true);
	_Post(&message);
}


void
TimeGridView::_PostNote(const char* text)
{
	BMessage message(kCalMsgStatusNote);
	message.AddString(kCalFieldNote, text);
	_Post(&message);
}


// #pragma mark - Drawing helpers


void
TimeGridView::_GhostLayout(CalGridLayout* layout) const
{
	CalGridInput input;
	input.firstDay = fFirstDay;
	input.days = std::max((int32)1, fDays);
	input.width = fLayout.columns.empty() ? 1
		: fLayout.columns.back().right + 1;
	input.gutterWidth = fLayout.gutterWidth;
	input.fontHeight = _FontHeight();
	std::vector<CalLayoutEvent> events(1);
	events[0].start = fDrag.target.start;
	events[0].end = fDrag.target.end;
	events[0].allDay = fDrag.target.allDay;
	events[0].key = fDrag.key;
	CalFixedZone utc(0);
	const CalZone& zone = fContext != NULL && fContext->zone != NULL
		? *fContext->zone : (const CalZone&)utc;
	CalLayoutGrid(input, zone, events, layout);
}


void
TimeGridView::_RangeTimes(int64* start, int64* end) const
{
	int32 low = std::min(fDrag.rangeFrom, fDrag.rangeTo);
	int32 high = std::max(fDrag.rangeFrom, fDrag.rangeTo);
	int32 first = low / kCalSnapMinutes * kCalSnapMinutes;
	int32 last = (high + kCalSnapMinutes - 1) / kCalSnapMinutes
		* kCalSnapMinutes;
	first = std::min(first, kCalMinutesPerDay - kCalSnapMinutes);
	last = std::max(last, first + kCalSnapMinutes);
	last = std::min(last, kCalMinutesPerDay);
	CalFixedZone utc(0);
	const CalZone& zone = fContext != NULL && fContext->zone != NULL
		? *fContext->zone : (const CalZone&)utc;
	*start = zone.ToUtc(CalDateTime(fDrag.rangeDay, first / 60, first % 60));
	if (last == kCalMinutesPerDay)
		*end = zone.ToUtc(CalDateTime(fDrag.rangeDay.AddDays(1)));
	else
		*end = zone.ToUtc(CalDateTime(fDrag.rangeDay, last / 60, last % 60));
}


BString
TimeGridView::_LocalText(int64 utc, bool allDay) const
{
	if (allDay)
		return date_text(CalUtcFields(utc).date);
	CalDateTime local = fContext != NULL && fContext->zone != NULL
		? fContext->zone->ToLocal(utc) : CalUtcFields(utc);
	BString text = date_text(local.date);
	BString time;
	time.SetToFormat("T%02" B_PRId32 ":%02" B_PRId32, local.hour,
		local.minute);
	text << time;
	return text;
}


rgb_color
TimeGridView::_EventColour(int32 eventIndex, bool stripe) const
{
	return stripe ? CalCalendarStripeColour(fColours[eventIndex])
		: CalCalendarFillColour(fColours[eventIndex]);
}


// #pragma mark - Drawing


void
TimeGridView::_DrawHeader(BView* view, BRect update)
{
	bool desktop = fStyle == CAL_STYLE_DESKTOP;
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = desktop ? fDesktopText : ui_color(B_PANEL_TEXT_COLOR);
	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color highlight = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	BRect bounds = view->Bounds();
	if (!desktop) {
		view->SetHighColor(panel);
		view->FillRect(update);
	}

	font_height height;
	view->GetFontHeight(&height);
	float baseline = floorf((fDateRowHeight - (height.ascent
		+ height.descent)) / 2 + height.ascent);
	for (size_t i = 0; i < fLayout.columns.size(); i++) {
		const CalGridColumn& column = fLayout.columns[i];
		BString name;
		if (fContext != NULL && fContext->locale != NULL) {
			name = fContext->locale->WeekdayName(column.date.Weekday(),
				CAL_NAME_ABBREVIATED);
		}
		BString number;
		number << column.date.day;
		float nameWidth = view->StringWidth(name.String());
		float numberWidth = view->StringWidth(number.String());
		float space = view->StringWidth(" ");
		float radius = ceilf(std::max(numberWidth, height.ascent) / 2) + 2;
		float total = nameWidth + space + 2 * radius;
		float x = column.left + std::max((float)2, floorf((column.right
			- column.left + 1 - total) / 2));
		_Label(view, name.String(), BPoint(x, baseline), text);
		BPoint centre(x + nameWidth + space + radius,
			floorf(baseline - height.ascent / 2));
		BPoint numberAt(centre.x - numberWidth / 2, baseline);
		if (column.date == fToday) {
			// On the opaque circle: no halo.
			view->SetHighColor(highlight);
			view->FillEllipse(centre, radius, radius);
			view->SetHighColor(CalChipTextColour(highlight, text));
			view->DrawString(number.String(), numberAt);
		} else
			_Label(view, number.String(), numberAt, text);
		// A replicant has no cursor to show.
		if (fDays > 1 && column.date == fCursor && !desktop) {
			view->SetHighColor(highlight);
			view->StrokeRoundRect(BRect(column.left + 1, 1, column.right - 1,
				fDateRowHeight - 2), 3, 3);
		}
	}

	// The all-day band.
	BRect band(0, _BandTop(), bounds.right,
		_BandTop() + fLayout.bandHeight - 1);
	if (!desktop) {
		view->SetHighColor(document);
		view->FillRect(band);
	}
	view->PushState();
	view->ClipToRect(band);
	_Rule(view, shade(document, 2), kDesktopRuleAlpha);
	for (size_t i = 0; i + 1 < fLayout.columns.size(); i++) {
		float x = fLayout.columns[i].right;
		view->StrokeLine(BPoint(x, band.top), BPoint(x, band.bottom));
	}
	view->SetDrawingMode(B_OP_COPY);
	bool dragging = fDrag.kind == DRAG_EVENT && fDrag.moved;
	for (size_t i = 0; i < fLayout.bars.size(); i++) {
		const CalBandBar& bar = fLayout.bars[i];
		BRect frame = _BarFrameInView(bar.frame);
		if (!frame.Intersects(band) || !frame.Intersects(update))
			continue;
		const CalEvent& event = fEvents[bar.event];
		_DrawChip(view, frame, bar.event, !desktop
			&& _IsSelected(event.Key()), bar.startsBefore, bar.endsAfter, true,
			false);
	}
	int32 ghostEvent = _EventIndex(fDrag.key);
	if ((dragging || fShowCommitted) && ghostEvent >= 0) {
		CalGridLayout ghost;
		_GhostLayout(&ghost);
		for (size_t i = 0; i < ghost.bars.size(); i++) {
			_DrawChip(view, _BarFrameInView(ghost.bars[i].frame), ghostEvent,
				false, ghost.bars[i].startsBefore, ghost.bars[i].endsAfter,
				true, true);
		}
	}
	view->PopState();

	int32 hidden = _HiddenBars();
	if (hidden > 0) {
		BString more;
		more << "+" << hidden;
		_Label(view, more.String(), BPoint(fLayout.gutterWidth
			- view->StringWidth(more.String()) - 4,
			band.bottom - height.descent - 1), text);
	}

	_Rule(view, shade(panel, 3), kDesktopHourAlpha);
	view->StrokeLine(BPoint(fLayout.gutterWidth - 1, band.top),
		BPoint(fLayout.gutterWidth - 1, bounds.bottom));
	view->StrokeLine(BPoint(0, bounds.bottom),
		BPoint(bounds.right, bounds.bottom));
	view->SetDrawingMode(B_OP_COPY);
}


void
TimeGridView::_DrawBody(BView* view, BRect update)
{
	bool desktop = fStyle == CAL_STYLE_DESKTOP;
	rgb_color document = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color highlight = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	BRect bounds = view->Bounds();
	if (!desktop) {
		view->SetHighColor(document);
		view->FillRect(update);
	}

	float gutter = fLayout.gutterWidth;
	float right = fLayout.columns.empty() ? bounds.right
		: fLayout.columns.back().right;
	font_height height;
	view->GetFontHeight(&height);
	rgb_color hourRule = shade(document, 3);
	rgb_color halfRule = shade(document, 1);
	rgb_color label = desktop ? fDesktopText : tint_color(text,
		CalBrightness(text) < 128 ? B_LIGHTEN_1_TINT : B_DARKEN_1_TINT);
	for (int32 hour = 0; hour < 24; hour++) {
		float y = floorf(fLayout.YForMinute(hour * 60));
		float half = floorf(fLayout.YForMinute(hour * 60 + 30));
		_Rule(view, halfRule, kDesktopRuleAlpha);
		view->StrokeLine(BPoint(gutter, half), BPoint(right, half));
		if (hour == 0) {
			view->SetDrawingMode(B_OP_COPY);
			continue;
		}
		_Rule(view, hourRule, kDesktopHourAlpha);
		view->StrokeLine(BPoint(gutter, y), BPoint(right, y));
		view->SetDrawingMode(B_OP_COPY);
		if (fContext != NULL && fContext->locale != NULL) {
			BString name = fContext->locale->FormatTime(hour, 0);
			_Label(view, name.String(), BPoint(gutter
				- view->StringWidth(name.String()) - ceilf(height.ascent / 2),
				y + floorf(height.ascent / 2) - 1), label);
		}
	}
	_Rule(view, hourRule, kDesktopHourAlpha);
	for (size_t i = 0; i + 1 < fLayout.columns.size(); i++) {
		float x = fLayout.columns[i].right;
		view->StrokeLine(BPoint(x, bounds.top), BPoint(x, bounds.bottom));
	}
	view->StrokeLine(BPoint(gutter - 1, bounds.top),
		BPoint(gutter - 1, bounds.bottom));
	view->SetDrawingMode(B_OP_COPY);

	if (fDrag.kind == DRAG_RANGE && !fLayout.columns.empty()) {
		int32 column = (int32)CalDate::DaysBetween(fFirstDay,
			fDrag.rangeDay);
		if (column >= 0 && column < (int32)fLayout.columns.size()) {
			int32 low = std::min(fDrag.rangeFrom, fDrag.rangeTo);
			int32 high = std::max(fDrag.rangeFrom, fDrag.rangeTo);
			int32 first = low / kCalSnapMinutes * kCalSnapMinutes;
			int32 last = std::max(first + kCalSnapMinutes,
				(high + kCalSnapMinutes - 1) / kCalSnapMinutes
					* kCalSnapMinutes);
			BRect range(fLayout.columns[column].left + 1,
				floorf(fLayout.YForMinute(first)),
				fLayout.columns[column].right - kCalChipGap,
				floorf(fLayout.YForMinute(last)) - 1);
			rgb_color fill = highlight;
			fill.alpha = 96;
			view->PushState();
			view->SetDrawingMode(B_OP_ALPHA);
			view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
			view->SetHighColor(fill);
			view->FillRect(range);
			view->PopState();
			view->SetHighColor(highlight);
			view->StrokeRect(range);
		}
	}

	for (size_t i = 0; i < fLayout.chips.size(); i++) {
		const CalGridChip& chip = fLayout.chips[i];
		if (!chip.frame.Intersects(update))
			continue;
		const CalEvent& event = fEvents[chip.event];
		_DrawChip(view, chip.frame, chip.event, !desktop
			&& _IsSelected(event.Key()), chip.continuesBefore,
			chip.continuesAfter, false, false);
	}

	int32 ghostEvent = _EventIndex(fDrag.key);
	if (((fDrag.kind == DRAG_EVENT && fDrag.moved) || fShowCommitted)
		&& ghostEvent >= 0) {
		CalGridLayout ghost;
		_GhostLayout(&ghost);
		for (size_t i = 0; i < ghost.chips.size(); i++) {
			_DrawChip(view, ghost.chips[i].frame, ghostEvent, false,
				ghost.chips[i].continuesBefore, ghost.chips[i].continuesAfter,
				false, true);
		}
	}

	if (_TodayShown() && fContext != NULL && fContext->zone != NULL) {
		CalDateTime local = fContext->zone->ToLocal(fNow);
		const CalGridColumn& column = fLayout.columns[
			CalDate::DaysBetween(fFirstDay, local.date)];
		float y = floorf(fLayout.YForMinute(local.hour * 60 + local.minute));
		view->SetHighColor(highlight);
		view->StrokeLine(BPoint(column.left, y), BPoint(column.right, y));
		view->FillEllipse(BPoint(column.left + 3, y), 3, 3);
	}
}


void
TimeGridView::_DrawChip(BView* view, BRect frame, int32 eventIndex,
	bool selected, bool before, bool after, bool bar, bool ghost)
{
	const CalEvent& event = fEvents[eventIndex];
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color documentText = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color fill = CalChipFillColour(_EventColour(eventIndex, false), panel);
	rgb_color stripe = _EventColour(eventIndex, true);
	rgb_color text = CalChipTextColour(fill, documentText);
	bool cancelled = event.IsCancelled();
	bool desktop = fStyle == CAL_STYLE_DESKTOP;
	if (desktop) {
		// The calendar's own fill, translucent; the text where it stands
		// out on it. Cancelled: dimmed text, struck through.
		fill = _EventColour(eventIndex, false);
		text = CalChipTextColour(fill, fDesktopText);
		fill.alpha = kDesktopChipAlpha;
		if (cancelled)
			text.alpha = kDesktopDimAlpha;
	} else if (cancelled) {
		fill = shade(ui_color(B_DOCUMENT_BACKGROUND_COLOR), 2);
		stripe = shade(fill, 4);
		text = CalChipTextColour(fill, documentText);
		text = tint_color(text, CalBrightness(text) < 128 ? B_LIGHTEN_1_TINT
			: B_DARKEN_1_TINT);
	}

	view->PushState();
	if (ghost || desktop)
		CalSetAlphaMode(view);
	if (ghost) {
		fill.alpha = 160;
		stripe.alpha = 220;
	}
	float radius = std::min((float)3, floorf((frame.Height() + 1) / 2));
	if (desktop) {
		// One translucent fill (a hatch's low colour would blend twice);
		// the tentative hatch over it.
		view->SetHighColor(fill);
		view->FillRoundRect(frame, radius, radius);
		if (event.status == "TENTATIVE") {
			view->SetDrawingMode(B_OP_OVER);
			view->SetHighColor(stripe);
			view->FillRoundRect(frame, radius, radius, kHatch);
			CalSetAlphaMode(view);
		}
	} else if (event.status == "TENTATIVE") {
		view->SetLowColor(fill);
		view->SetHighColor(shade(fill, 3));
		view->FillRoundRect(frame, radius, radius, kHatch);
	} else {
		view->SetHighColor(fill);
		view->FillRoundRect(frame, radius, radius);
	}
	view->SetHighColor(stripe);
	view->FillRect(BRect(frame.left, frame.top,
		std::min(frame.left + 2, frame.right), frame.bottom));
	if (ghost || selected) {
		view->SetHighColor(ghost ? stripe
			: ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		view->StrokeRoundRect(frame, radius, radius);
		if (selected && frame.Width() > 4 && frame.Height() > 4) {
			view->StrokeRoundRect(frame.InsetByCopy(1, 1), radius, radius);
		}
	}

	// Where the event goes on beyond what is drawn here.
	view->SetHighColor(stripe);
	float middleX = floorf((frame.left + frame.right) / 2);
	float middleY = floorf((frame.top + frame.bottom) / 2);
	if (bar) {
		float reach = std::min((float)4, floorf((frame.Height() + 1) / 2));
		if (before) {
			view->FillTriangle(BPoint(frame.left + 3, middleY),
				BPoint(frame.left + 7, middleY - reach),
				BPoint(frame.left + 7, middleY + reach));
		}
		if (after) {
			view->FillTriangle(BPoint(frame.right - 1, middleY),
				BPoint(frame.right - 5, middleY - reach),
				BPoint(frame.right - 5, middleY + reach));
		}
	} else {
		if (before) {
			view->FillTriangle(BPoint(middleX, frame.top + 1),
				BPoint(middleX - 4, frame.top + 5),
				BPoint(middleX + 4, frame.top + 5));
		}
		if (after) {
			view->FillTriangle(BPoint(middleX, frame.bottom - 1),
				BPoint(middleX - 4, frame.bottom - 5),
				BPoint(middleX + 4, frame.bottom - 5));
		}
	}

	// The text, clipped to the chip.
	BRect inside = frame.InsetByCopy(1, 1);
	if (inside.IsValid() && inside.Width() > 6) {
		view->ClipToRect(inside);
		float left = frame.left + 5 + (bar && before ? 6 : 0);
		float right = frame.right - 3 - (bar && after ? 6 : 0);
		float width = std::max((float)0, right - left);

		BFont bold(be_bold_font);
		bold.SetSize(be_plain_font->Size());
		font_height boldHeight;
		bold.GetHeight(&boldHeight);
		font_height plainHeight;
		be_plain_font->GetHeight(&plainHeight);
		BString title = event.summary.IsEmpty()
			? BString(B_TRANSLATE("Untitled")) : event.summary;
		view->SetFont(&bold);
		view->TruncateString(&title, B_TRUNCATE_END, width);
		float baseline = bar ? floorf(middleY + (boldHeight.ascent
				- boldHeight.descent) / 2)
			: frame.top + 1 + ceilf(boldHeight.ascent);
		view->SetHighColor(text);
		view->DrawString(title.String(), BPoint(left, baseline));
		if (cancelled) {
			float strike = floorf(baseline - boldHeight.ascent / 3);
			view->StrokeLine(BPoint(left, strike),
				BPoint(left + view->StringWidth(title.String()), strike));
		}

		float second = baseline + ceilf(boldHeight.descent
			+ plainHeight.leading + plainHeight.ascent);
		if (!bar && second + plainHeight.descent <= frame.bottom
			&& fContext != NULL && fContext->zone != NULL
			&& fContext->locale != NULL) {
			CalDateTime local = fContext->zone->ToLocal(event.start);
			BString line = fContext->locale->FormatTime(local.hour,
				local.minute);
			if (!event.location.IsEmpty())
				line << "  " << event.location;
			view->SetFont(be_plain_font);
			view->TruncateString(&line, B_TRUNCATE_END, width);
			view->DrawString(line.String(), BPoint(left, second));
		}
	}

	// The marks in the top right corner: waiting to sync, a sync error, a
	// repeat member.
	float markX = frame.right - 5;
	float markY = frame.top + 5;
	if (bar)
		markY = middleY;
	if (event.dirty && frame.Width() > 12) {
		view->SetHighColor(text);
		view->FillEllipse(BPoint(markX, markY), 2, 2);
		markX -= 7;
	}
	if (!event.error.IsEmpty() && frame.Width() > 20) {
		view->SetHighColor(ui_color(B_FAILURE_COLOR));
		view->FillRect(BRect(markX - 1, markY - 3, markX, markY + 1));
		view->FillRect(BRect(markX - 1, markY + 3, markX, markY + 4));
		markX -= 7;
	}
	if ((event.IsRepeatMember() || event.hasRrule) && frame.Width() > 28) {
		view->SetHighColor(text);
		view->StrokeArc(BPoint(markX - 1, markY), 3, 3, 60, 270);
		view->FillTriangle(BPoint(markX + 1, markY - 5),
			BPoint(markX + 3, markY - 1), BPoint(markX - 1, markY - 1));
	}
	view->PopState();
}


// #pragma mark - CalGridMoveWriter


CalGridMoveWriter::CalGridMoveWriter(CalEventWriter& writer,
	CalUndoStack& undo, const CalZone& zone)
	:
	fWriter(writer),
	fUndo(undo),
	fZone(zone)
{
}


status_t
CalGridMoveWriter::Commit(const entry_ref& ref, const CalMoveTimes& times,
	CalWriteResult* result, BString* error)
{
	BString text;
	CalLoadedEvent loaded;
	status_t status = fWriter.Load(ref, &loaded, &text);
	if (status == B_OK && (loaded.sync.readonly || loaded.sourceReadOnly))
		status = B_NOT_ALLOWED;
	CalWriteResult written;
	if (status == B_OK) {
		CalEventDraft draft = loaded.draft;
		draft.SetTimes(times.start, times.end, times.allDay, fZone);
		status = fWriter.Update(ref, draft, loaded.version, &written);
		if (status != B_OK)
			text = written.error;
	}
	if (status != B_OK) {
		if (error != NULL)
			*error = text;
		return status;
	}

	fUndo.Record(written);
	if (result != NULL)
		*result = written;
	if (error != NULL)
		error->Truncate(0);
	return B_OK;
}


status_t
CalReadMoveRequest(const BMessage& message, CalKey* key, CalMoveTimes* times,
	bool* commit)
{
	if (message.what != kCalMsgMoveEvent || key == NULL || times == NULL
		|| commit == NULL)
		return B_BAD_VALUE;
	const char* uid;
	int64 start;
	int64 end;
	bool allDay;
	bool isCommit;
	if (message.FindString(kCalFieldUid, &uid) != B_OK
		|| message.FindInt64(kCalFieldStart, &start) != B_OK
		|| message.FindInt64(kCalFieldEnd, &end) != B_OK
		|| message.FindBool(kCalFieldAllDay, &allDay) != B_OK
		|| message.FindBool(kCalFieldCommit, &isCommit) != B_OK)
		return B_BAD_VALUE;
	int64 recurrenceId;
	if (message.FindInt64(kCalFieldRecurrenceId, &recurrenceId) == B_OK)
		*key = CalKey(uid, recurrenceId);
	else
		*key = CalKey(uid);
	*times = CalMoveTimes(start, end, allDay);
	*commit = isCommit;
	return B_OK;
}
