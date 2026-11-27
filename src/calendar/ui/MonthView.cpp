/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MonthView.h"

#include <math.h>
#include <stdlib.h>

#include <algorithm>
#include <new>

#include <Catalog.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <MessageRunner.h>
#include <Window.h>

#include "../layout/CalGridLayout.h"
#include "../layout/HitTest.h"
#include "../model/CalClock.h"
#include "../model/CalColour.h"
#include "../model/CalEventStore.h"
#include "../model/CalLocale.h"
#include "../model/CalSources.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MonthView"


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
	kMsgTick = 'cmtk'
};

// Today is checked once a minute, so that the circle moves at midnight.
const bigtime_t kTickInterval = 60000000;
// A press turns into a drag after this many pixels.
const float kDragThreshold = 4;
// The rounding of event bars.
const float kRadius = 3;

const pattern kHatch = { { 0x88, 0x44, 0x22, 0x11, 0x88, 0x44, 0x22,
	0x11 } };

// The zone used before a context is set, so that an empty grid lays out.
const CalFixedZone kUtc(0);


bool
dark_scheme()
{
	return CalIsDark(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
}


// tint_color with a darkening tint turned into the matching lightening one
// on a dark colour scheme, so that "darker" reads as "less like the page".
rgb_color
shade(rgb_color colour, float tint)
{
	if (dark_scheme())
		tint = 2.0f - tint;
	return tint_color(colour, tint);
}


// The text on fill: the document text, or a tint of fill when that does
// not stand out (CalChipTextColour, the one contrast rule).
rgb_color
contrast_text(rgb_color fill)
{
	return CalChipTextColour(fill, ui_color(B_DOCUMENT_TEXT_COLOR));
}


rgb_color
dimmed(rgb_color text)
{
	return tint_color(text, text.IsDark() ? B_LIGHTEN_2_TINT
		: B_DARKEN_2_TINT);
}


// The colour index of an event's calendar (its source's choice, else the
// automatic one of its key).
int32
event_colour_index(const CalContext* context, const CalEvent& event)
{
	CalSource source;
	if (context != NULL && context->sources != NULL
		&& context->sources->FindSource(event.sourceKey.String(), &source))
		return CalColourIndex(source.key.String(), source.colourIndex);
	return CalColourIndex(event.sourceKey.String(), -1);
}


// An event's fill, its stripe and its text, from its calendar's colour
// (model/CalColour.h); a selected event is filled with its stripe colour.
void
event_colours(int32 colourIndex, bool selected, rgb_color* fill,
	rgb_color* stripe, rgb_color* text)
{
	*stripe = CalCalendarStripeColour(colourIndex);
	*fill = selected ? *stripe : CalChipFillColour(
		CalCalendarFillColour(colourIndex),
		ui_color(B_DOCUMENT_BACKGROUND_COLOR));
	*text = contrast_text(*fill);
}


BString
date_text(const CalDate& date)
{
	BString text;
	text.SetToFormat("%04" B_PRId32 "-%02" B_PRId32 "-%02" B_PRId32,
		date.year, date.month, date.day);
	return text;
}


// Local wall-clock time of a timed event; the UTC date of an all-day one.
BString
time_text(const CalZone& zone, int64 utc, bool allDay)
{
	if (allDay)
		return date_text(CalUtcFields(utc).date);
	CalDateTime local = zone.ToLocal(utc);
	BString text = date_text(local.date);
	text << BString().SetToFormat("T%02" B_PRId32 ":%02" B_PRId32,
		local.hour, local.minute);
	return text;
}


BString
frame_text(const BRect& frame)
{
	BString text;
	text.SetToFormat("%d %d %d %d", (int)frame.left, (int)frame.top,
		(int)(frame.Width() + 1), (int)(frame.Height() + 1));
	return text;
}


void
add_key(BMessage* message, const CalKey& key)
{
	message->AddString(kCalFieldUid, key.uid);
	if (key.hasRecurrenceId)
		message->AddInt64(kCalFieldRecurrenceId, key.recurrenceId);
}


uint32
current_modifiers(BWindow* window)
{
	int32 value;
	if (window != NULL && window->CurrentMessage() != NULL
		&& window->CurrentMessage()->FindInt32("modifiers", &value) == B_OK)
		return (uint32)value;
	return modifiers();
}


}	// namespace


MonthView::MonthView(const char* name)
	:
	CalView(name),
	fContext(NULL),
	fListening(false),
	fTicker(NULL),
	fLayoutValid(false),
	fLayoutFontSize(0),
	fHasSelection(false),
	fPressed(false),
	fDragging(false),
	fDragRefused(false),
	fGhostValid(false),
	fGhostDays(0)
{
	fCursor = CalDate(1970, 1, 1);
}


MonthView::~MonthView()
{
	_StopListening();
	delete fTicker;
}


// #pragma mark - CalView


void
MonthView::SetContext(CalContext* context)
{
	_StopListening();
	fContext = context;
	_StartListening();
	_Reload();
}


void
MonthView::SetCursor(const CalDate& date)
{
	if (!date.IsValid())
		return;
	bool otherMonth = date.year != fCursor.year
		|| date.month != fCursor.month;
	fCursor = date;
	if (otherMonth) {
		if (fPressed)
			_CancelDrag(true);
		_Reload();
	}
	Invalidate();
}


void
MonthView::GetVisibleRange(int64* fromUtc, int64* toUtc) const
{
	*fromUtc = 0;
	*toUtc = 0;
	if (fContext == NULL || fContext->zone == NULL)
		return;
	CalDate first;
	int32 weeks;
	_GridDays(&first, &weeks);
	CalLocalRange(*fContext->zone, first, first.AddDays(weeks * 7), fromUtc,
		toUtc);
}


void
MonthView::SelectEvent(const CalKey* key)
{
	fHasSelection = key != NULL;
	if (key != NULL)
		fSelected = *key;
	Invalidate();
}


BString
MonthView::DescribeForTest() const
{
	_EnsureLayout();
	const CalZone& zone = fContext != NULL && fContext->zone != NULL
		? *fContext->zone : (const CalZone&)kUtc;
	Metrics metrics = _Metrics();

	BString text;
	text.SetToFormat("month %04" B_PRId32 "-%02" B_PRId32 " weeks %"
		B_PRId32 " first ", fCursor.year, fCursor.month, fLayout.weeks);
	text << date_text(fLayout.firstDay) << " cursor " << date_text(fCursor)
		<< " today " << date_text(_Today()) << "\n";
	if (!fLayout.cells.empty()) {
		BRect grid = fLayout.cells.front().frame
			| fLayout.cells.back().frame;
		text << "grid " << frame_text(grid) << " number "
			<< (int)metrics.numberHeight << " row " << (int)metrics.rowHeight
			<< "\n";
	}

	for (size_t i = 0; i < fLayout.items.size(); i++) {
		const CalMonthItem& item = fLayout.items[i];
		if (item.event < 0 || item.event >= (int32)fEvents.size())
			continue;
		const CalEvent& event = fEvents[item.event];
		text << "event " << event.uid << " "
			<< time_text(zone, event.start, event.allDay) << " "
			<< time_text(zone, event.end, event.allDay) << " "
			<< frame_text(item.frame)
			<< (item.kind == CAL_MONTH_BAR ? " bar" : " timed");
		if (item.startsBefore)
			text << " before";
		if (item.endsAfter)
			text << " after";
		if (event.IsCancelled())
			text << " cancelled";
		if (event.status == "TENTATIVE")
			text << " tentative";
		if (event.dirty)
			text << " dirty";
		if (!event.error.IsEmpty())
			text << " error";
		if (event.IsRepeatMember() || event.hasRrule)
			text << " repeat";
		if (event.IsViewOnly())
			text << " viewonly";
		if (_IsSelected(event))
			text << " selected";
		if (event.hasRecurrenceId)
			text << " rid=" << event.recurrenceId;
		text << "\n";
	}

	for (size_t i = 0; i < fLayout.cells.size(); i++) {
		const CalMonthCell& cell = fLayout.cells[i];
		if (!cell.hasMore)
			continue;
		text << "more " << date_text(cell.date) << " " << cell.hidden << " "
			<< frame_text(cell.moreFrame) << "\n";
	}
	if (fHasSelection)
		text << "selected " << fSelected.uid << "\n";
	if (fDragging && fGhostValid) {
		CalDate first;
		CalDate last;
		CalEventDays(zone, fGhost.start, fGhost.end, fGhost.allDay, &first,
			&last);
		text << "ghost " << fDragKey.uid << " "
			<< time_text(zone, fGhost.start, fGhost.allDay) << " "
			<< time_text(zone, fGhost.end, fGhost.allDay) << " "
			<< date_text(first) << " " << date_text(last) << "\n";
	}
	return text;
}


// #pragma mark - BView


void
MonthView::AttachedToWindow()
{
	CalView::AttachedToWindow();
	SetViewColor(B_TRANSPARENT_COLOR);
	_StartListening();
	delete fTicker;
	BMessage tick(kMsgTick);
	fTicker = new(std::nothrow) BMessageRunner(BMessenger(this), &tick,
		kTickInterval);
	_Reload();
}


void
MonthView::DetachedFromWindow()
{
	_StopListening();
	delete fTicker;
	fTicker = NULL;
	CalView::DetachedFromWindow();
}


void
MonthView::Draw(BRect updateRect)
{
	_EnsureLayout();
	Metrics metrics = _Metrics();
	CalDate today = _Today();
	fShownToday = today;

	SetDrawingMode(B_OP_COPY);
	SetHighColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
	FillRect(updateRect);
	_DrawHeader(metrics);

	for (size_t i = 0; i < fLayout.cells.size(); i++) {
		if (fLayout.cells[i].frame.Intersects(updateRect))
			_DrawCell(fLayout.cells[i], today, metrics);
	}
	for (size_t i = 0; i < fLayout.items.size(); i++) {
		if (fLayout.items[i].frame.Intersects(updateRect))
			_DrawItem(fLayout.items[i], metrics);
	}

	BFont font;
	GetFont(&font);
	SetDrawingMode(B_OP_OVER);
	for (size_t i = 0; i < fLayout.cells.size(); i++) {
		const CalMonthCell& cell = fLayout.cells[i];
		if (!cell.hasMore || !cell.moreFrame.Intersects(updateRect))
			continue;
		BString more(B_TRANSLATE("%count% more"));
		BString count;
		count << cell.hidden;
		more.ReplaceFirst("%count%", count);
		font.TruncateString(&more, B_TRUNCATE_END,
			cell.moreFrame.Width() - 4);
		SetHighColor(dimmed(ui_color(B_DOCUMENT_TEXT_COLOR)));
		DrawString(more.String(), BPoint(cell.moreFrame.left + 4,
			cell.moreFrame.top + floorf((cell.moreFrame.Height() + 1
				- metrics.fontHeight) / 2) + metrics.ascent));
	}
	SetDrawingMode(B_OP_COPY);

	_DrawGhost();

	int32 cursor = fLayout.CellIndex(fCursor);
	if (cursor >= 0) {
		BRect frame = fLayout.cells[cursor].frame;
		SetHighColor(IsFocus() ? ui_color(B_KEYBOARD_NAVIGATION_COLOR)
			: ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		SetPenSize(2);
		StrokeRect(BRect(frame.left + 1, frame.top + 1, frame.right,
			frame.bottom));
		SetPenSize(1);
	}
}


void
MonthView::FrameResized(float width, float height)
{
	CalView::FrameResized(width, height);
	Invalidate();
}


void
MonthView::MakeFocus(bool focus)
{
	CalView::MakeFocus(focus);
	Invalidate();
}


void
MonthView::MouseDown(BPoint where)
{
	MakeFocus(true);
	int32 clicks = 1;
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	BMessage* current = Window() != NULL ? Window()->CurrentMessage() : NULL;
	if (current != NULL) {
		current->FindInt32("clicks", &clicks);
		current->FindInt32("buttons", &buttons);
	}
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0 || fContext == NULL
		|| fContext->zone == NULL)
		return;

	_EnsureLayout();
	CalMonthHit hit = CalHitTestMonth(fLayout, where);
	bool again = clicks >= 2 && fabsf(where.x - fLastClickPoint.x)
			<= kDragThreshold
		&& fabsf(where.y - fLastClickPoint.y) <= kDragThreshold;
	if (hit.kind != CAL_MONTH_HIT_NONE) {
		fLastClickPoint = where;
		if (!again)
			fLastClickDate = hit.date;
	}

	switch (hit.kind) {
		case CAL_MONTH_HIT_ITEM:
		{
			if (hit.event < 0 || hit.event >= (int32)fEvents.size())
				break;
			const CalEvent& event = fEvents[hit.event];
			CalKey key = event.Key();
			if (clicks >= 2) {
				_PostKey(kCalMsgOpenEvent, key);
				break;
			}
			fHasSelection = true;
			fSelected = key;
			_PostSelection(&key);
			Invalidate();

			fPressed = true;
			fDragging = false;
			fDragRefused = false;
			fGhostValid = false;
			fGhostDays = 0;
			fPressPoint = where;
			fPressDate = hit.date;
			fDragKey = key;
			fDragOriginal = CalMoveTimes::Of(event);
			SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
			break;
		}

		case CAL_MONTH_HIT_MORE:
			SetCursor(hit.date);
			_PostShowDate(hit.date, CAL_VIEW_DAY);
			break;

		case CAL_MONTH_HIT_CELL:
		{
			if (again) {
				int64 start = CalUtcSeconds(CalDateTime(fLastClickDate));
				BMessage message(kCalMsgNewEvent);
				message.AddInt64(kCalFieldStart, start);
				message.AddInt64(kCalFieldEnd, start + kCalSecondsPerDay);
				message.AddBool(kCalFieldAllDay, true);
				_Post(&message);
				break;
			}
			if (fHasSelection) {
				fHasSelection = false;
				_PostSelection(NULL);
			}
			SetCursor(hit.date);
			_PostShowDate(hit.date, CAL_VIEW_MONTH);
			break;
		}

		case CAL_MONTH_HIT_NONE:
			break;
	}
}


void
MonthView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	CalView::MouseMoved(where, transit, dragMessage);
	if (!fPressed || fDragRefused)
		return;
	if (!fDragging) {
		if (fabsf(where.x - fPressPoint.x) <= kDragThreshold
			&& fabsf(where.y - fPressPoint.y) <= kDragThreshold)
			return;
		int32 index = _FindEvent(fDragKey);
		if (index < 0) {
			_EndPress();
			return;
		}
		if (fEvents[index].IsViewOnly()) {
			fDragRefused = true;
			_PostNote(view_only_note(fEvents[index].sourceReadOnly));
			return;
		}
		fDragging = true;
	}
	_UpdateDrag(where);
}


void
MonthView::MouseUp(BPoint where)
{
	CalView::MouseUp(where);
	if (!fPressed)
		return;
	if (fDragging && !fDragRefused) {
		_UpdateDrag(where);
		if (fGhostValid && fGhostDays != 0)
			_PostMove(fGhost, true);
	}
	_EndPress();
	Invalidate();
}


void
MonthView::KeyDown(const char* bytes, int32 numBytes)
{
	uint32 modifiers = current_modifiers(Window());
	if (numBytes != 1
		|| (modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) != 0) {
		CalView::KeyDown(bytes, numBytes);
		return;
	}

	switch (bytes[0]) {
		case B_LEFT_ARROW:
			_MoveCursorBy(-1);
			break;
		case B_RIGHT_ARROW:
			_MoveCursorBy(1);
			break;
		case B_UP_ARROW:
			_MoveCursorBy(-7);
			break;
		case B_DOWN_ARROW:
			_MoveCursorBy(7);
			break;
		case B_TAB:
			_SelectNext((modifiers & B_SHIFT_KEY) != 0);
			break;
		case B_ENTER:
			if (fHasSelection)
				_PostKey(kCalMsgOpenEvent, fSelected);
			break;
		case B_DELETE:
		{
			if (!fHasSelection)
				break;
			int32 index = _FindEvent(fSelected);
			if (index >= 0 && fEvents[index].IsViewOnly()) {
				_PostNote(view_only_note(fEvents[index].sourceReadOnly));
				break;
			}
			_PostKey(kCalMsgDeleteEvent, fSelected);
			break;
		}
		case B_ESCAPE:
			if (fPressed)
				_CancelDrag(true);
			else if (fHasSelection) {
				fHasSelection = false;
				_PostSelection(NULL);
				Invalidate();
			}
			break;
		default:
			CalView::KeyDown(bytes, numBytes);
			break;
	}
}


void
MonthView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalMsgEventsChanged:
			_Reload();
			break;
		case kMsgTick:
			if (_Today() != fShownToday)
				Invalidate();
			break;
		default:
			CalView::MessageReceived(message);
			break;
	}
}


BSize
MonthView::MinSize()
{
	Metrics metrics = _Metrics();
	BSize size(7 * ceilf(metrics.fontHeight * 2.5f),
		metrics.headerHeight + 6 * (metrics.numberHeight
			+ metrics.rowHeight));
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), size);
}


BSize
MonthView::PreferredSize()
{
	Metrics metrics = _Metrics();
	BSize size(7 * ceilf(metrics.fontHeight * 8),
		metrics.headerHeight + 6 * (metrics.numberHeight
			+ 4 * metrics.rowHeight));
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), size);
}


// #pragma mark - private


void
MonthView::_StartListening()
{
	if (fListening || fContext == NULL || fContext->store == NULL
		|| Looper() == NULL)
		return;
	fListener = BMessenger(this);
	fContext->store->AddListener(fListener);
	fListening = true;
}


void
MonthView::_StopListening()
{
	if (!fListening)
		return;
	if (fContext != NULL && fContext->store != NULL)
		fContext->store->RemoveListener(fListener);
	fListening = false;
}


void
MonthView::_Reload()
{
	fEvents.clear();
	fLayoutEvents.clear();
	if (fContext != NULL && fContext->store != NULL
		&& fContext->zone != NULL) {
		int64 from;
		int64 to;
		GetVisibleRange(&from, &to);
		fContext->store->GetEvents(from, to, &fEvents);
	}
	for (size_t i = 0; i < fEvents.size(); i++) {
		CalLayoutEvent event = { fEvents[i].start, fEvents[i].end,
			fEvents[i].allDay, fEvents[i].Key() };
		fLayoutEvents.push_back(event);
	}
	fLayoutValid = false;

	// A drag in progress follows its event across a rewrite of its file
	// (same key), and ends when the event is gone.
	if (fPressed) {
		int32 index = _FindEvent(fDragKey);
		if (index < 0)
			_CancelDrag(false);
		else {
			fDragOriginal = CalMoveTimes::Of(fEvents[index]);
			if (fGhostValid && fContext != NULL && fContext->zone != NULL)
				CalMove::MoveByDays(fDragOriginal, fGhostDays,
					*fContext->zone, &fGhost);
		}
	}
	Invalidate();
}


void
MonthView::_GridDays(CalDate* first, int32* weeks) const
{
	int32 firstWeekday = fContext != NULL && fContext->locale != NULL
		? fContext->locale->FirstWeekday() : 0;
	*first = CalMonthGridStart(fCursor.year, fCursor.month, firstWeekday);
	*weeks = CalMonthGridWeeks(fCursor.year, fCursor.month, firstWeekday);
}


MonthView::Metrics
MonthView::_Metrics() const
{
	font_height height;
	GetFontHeight(&height);
	Metrics metrics;
	metrics.fontHeight = ceilf(height.ascent + height.descent
		+ height.leading);
	metrics.ascent = ceilf(height.ascent);
	metrics.headerHeight = ceilf(metrics.fontHeight * 1.4f);
	metrics.numberHeight = ceilf(metrics.fontHeight * 1.3f);
	metrics.rowHeight = metrics.fontHeight + 3;
	return metrics;
}


void
MonthView::_EnsureLayout() const
{
	BRect bounds = Bounds();
	BFont font;
	GetFont(&font);
	if (fLayoutValid && bounds == fLayoutBounds
		&& font.Size() == fLayoutFontSize)
		return;

	Metrics metrics = _Metrics();
	CalMonthInput input;
	input.year = fCursor.year;
	input.month = fCursor.month;
	input.firstWeekday = fContext != NULL && fContext->locale != NULL
		? fContext->locale->FirstWeekday() : 0;
	input.frame.Set(bounds.left, bounds.top + metrics.headerHeight,
		bounds.right, bounds.bottom);
	if (input.frame.bottom < input.frame.top)
		input.frame.bottom = input.frame.top;
	if (input.frame.right < input.frame.left)
		input.frame.right = input.frame.left;
	input.numberHeight = metrics.numberHeight;
	input.rowHeight = metrics.rowHeight;
	const CalZone& zone = fContext != NULL && fContext->zone != NULL
		? *fContext->zone : (const CalZone&)kUtc;
	CalLayoutMonth(input, zone, fLayoutEvents, &fLayout);

	fLayoutValid = true;
	fLayoutBounds = bounds;
	fLayoutFontSize = font.Size();
}


CalDate
MonthView::_Today() const
{
	if (fContext == NULL || fContext->clock == NULL
		|| fContext->zone == NULL)
		return CalDate();
	return fContext->zone->ToLocal(fContext->clock->Now()).date;
}


int32
MonthView::_FindEvent(const CalKey& key) const
{
	for (size_t i = 0; i < fEvents.size(); i++) {
		if (fEvents[i].Key() == key)
			return (int32)i;
	}
	return -1;
}


bool
MonthView::_IsSelected(const CalEvent& event) const
{
	return fHasSelection && event.Key() == fSelected;
}


void
MonthView::_Post(BMessage* message)
{
	if (Window() != NULL)
		Window()->PostMessage(message);
}


void
MonthView::_PostKey(uint32 what, const CalKey& key)
{
	BMessage message(what);
	add_key(&message, key);
	_Post(&message);
}


void
MonthView::_PostShowDate(const CalDate& date, int32 view)
{
	BMessage message(kCalMsgShowDate);
	message.AddInt32(kCalFieldYear, date.year);
	message.AddInt32(kCalFieldMonth, date.month);
	message.AddInt32(kCalFieldDay, date.day);
	message.AddInt32(kCalFieldView, view);
	_Post(&message);
}


void
MonthView::_PostSelection(const CalKey* key)
{
	BMessage message(kCalMsgSelection);
	if (key != NULL)
		add_key(&message, *key);
	_Post(&message);
}


void
MonthView::_PostNote(const char* text)
{
	BMessage message(kCalMsgStatusNote);
	message.AddString(kCalFieldNote, text);
	_Post(&message);
}


void
MonthView::_PostMove(const CalMoveTimes& times, bool commit)
{
	BMessage message(kCalMsgMoveEvent);
	add_key(&message, fDragKey);
	message.AddInt64(kCalFieldStart, times.start);
	message.AddInt64(kCalFieldEnd, times.end);
	message.AddBool(kCalFieldAllDay, times.allDay);
	message.AddBool(kCalFieldCommit, commit);
	_Post(&message);
}


void
MonthView::_MoveCursorBy(int32 days)
{
	CalDate date = fCursor.AddDays(days);
	if (!date.IsValid())
		return;
	SetCursor(date);
	_PostShowDate(date, CAL_VIEW_MONTH);
}


void
MonthView::_SelectNext(bool backwards)
{
	int32 count = (int32)fEvents.size();
	if (count == 0)
		return;
	int32 index = fHasSelection ? _FindEvent(fSelected) : -1;
	int32 next;
	if (index < 0)
		next = backwards ? count - 1 : 0;
	else
		next = (index + (backwards ? count - 1 : 1)) % count;
	fHasSelection = true;
	fSelected = fEvents[next].Key();
	_PostSelection(&fSelected);
	Invalidate();
}


void
MonthView::_UpdateDrag(BPoint where)
{
	if (fContext == NULL || fContext->zone == NULL)
		return;
	CalDate target = _DateNear(where);
	int32 days = (int32)CalDate::DaysBetween(fPressDate, target);
	if (fGhostValid && days == fGhostDays)
		return;
	CalMoveTimes moved;
	if (CalMove::MoveByDays(fDragOriginal, days, *fContext->zone, &moved)
			!= B_OK)
		return;
	fGhost = moved;
	fGhostDays = days;
	fGhostValid = true;
	_PostMove(moved, false);
	Invalidate();
}


void
MonthView::_CancelDrag(bool report)
{
	if (report && fDragging && fGhostValid && fGhostDays != 0)
		_PostMove(fDragOriginal, false);
	_EndPress();
	Invalidate();
}


void
MonthView::_EndPress()
{
	fPressed = false;
	fDragging = false;
	fDragRefused = false;
	fGhostValid = false;
	fGhostDays = 0;
}


CalDate
MonthView::_DateNear(BPoint where) const
{
	_EnsureLayout();
	if (fLayout.cells.empty())
		return fPressDate;
	BRect grid = fLayout.cells.front().frame | fLayout.cells.back().frame;
	where.x = std::min(std::max(where.x, grid.left), grid.right);
	where.y = std::min(std::max(where.y, grid.top), grid.bottom);
	CalMonthHit hit = CalHitTestMonth(fLayout, where);
	if (hit.cell < 0)
		return fPressDate;
	return hit.date;
}


void
MonthView::_DrawHeader(const Metrics& metrics)
{
	BRect bounds = Bounds();
	BRect header(bounds.left, bounds.top, bounds.right,
		bounds.top + metrics.headerHeight - 1);
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	SetHighColor(panel);
	FillRect(header);
	SetHighColor(tint_color(panel, B_DARKEN_2_TINT));
	StrokeLine(BPoint(header.left, header.bottom),
		BPoint(header.right, header.bottom));
	if (fContext == NULL || fContext->locale == NULL
		|| fLayout.cells.size() < 7)
		return;

	BFont font;
	GetFont(&font);
	SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
	SetDrawingMode(B_OP_OVER);
	int32 firstWeekday = fContext->locale->FirstWeekday();
	float baseline = header.top + floorf((metrics.headerHeight
		- metrics.fontHeight) / 2) + metrics.ascent;
	for (int32 column = 0; column < 7; column++) {
		const BRect& cell = fLayout.cells[column].frame;
		BString name = fContext->locale->WeekdayName(
			(firstWeekday + column) % 7, CAL_NAME_ABBREVIATED);
		font.TruncateString(&name, B_TRUNCATE_END, cell.Width() - 2);
		float width = font.StringWidth(name.String());
		DrawString(name.String(), BPoint(floorf((cell.left + cell.right + 1
			- width) / 2), baseline));
	}
	SetDrawingMode(B_OP_COPY);
}


void
MonthView::_DrawCell(const CalMonthCell& cell, const CalDate& today,
	const Metrics& metrics)
{
	rgb_color background = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_DOCUMENT_TEXT_COLOR);
	SetHighColor(cell.inMonth ? background
		: shade(background, B_DARKEN_1_TINT));
	FillRect(cell.frame);
	SetHighColor(shade(background, B_DARKEN_2_TINT));
	StrokeLine(BPoint(cell.frame.right, cell.frame.top),
		BPoint(cell.frame.right, cell.frame.bottom));
	StrokeLine(BPoint(cell.frame.left, cell.frame.bottom),
		BPoint(cell.frame.right, cell.frame.bottom));

	BString number;
	number << cell.date.day;
	float width = StringWidth(number.String());
	float left = cell.frame.left + 4;
	float baseline = cell.frame.top + floorf((metrics.numberHeight
		- metrics.fontHeight) / 2) + metrics.ascent;
	if (cell.date == today) {
		rgb_color highlight = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		float radius = std::max(floorf(metrics.numberHeight / 2) - 1,
			ceilf(width / 2) + 2);
		left = std::max(left, cell.frame.left + 2 + radius - width / 2);
		BPoint centre(left + width / 2,
			cell.frame.top + metrics.numberHeight / 2);
		SetHighColor(highlight);
		FillEllipse(centre, radius, radius);
		text = contrast_text(highlight);
	} else if (!cell.inMonth)
		text = dimmed(text);
	SetHighColor(text);
	SetDrawingMode(B_OP_OVER);
	DrawString(number.String(), BPoint(left, baseline));
	SetDrawingMode(B_OP_COPY);
}


void
MonthView::_DrawItem(const CalMonthItem& item, const Metrics& metrics)
{
	if (item.event < 0 || item.event >= (int32)fEvents.size())
		return;
	const CalEvent& event = fEvents[item.event];
	bool selected = _IsSelected(event);
	bool bar = item.kind == CAL_MONTH_BAR;
	rgb_color fill;
	rgb_color stripe;
	rgb_color text;
	event_colours(event_colour_index(fContext, event), selected, &fill,
		&stripe, &text);

	BRect frame = item.frame;
	float middle = floorf((frame.top + frame.bottom) / 2);
	float stub = std::max(2.0f, floorf((frame.Height() + 1) / 3));
	float left = frame.left + 3;
	float right = frame.right - 2;

	if (bar || selected) {
		SetHighColor(fill);
		FillRoundRect(frame, kRadius, kRadius);
		if (bar && item.startsBefore) {
			FillRect(BRect(frame.left, frame.top, frame.left + kRadius,
				frame.bottom));
		}
		if (bar && item.endsAfter) {
			FillRect(BRect(frame.right - kRadius, frame.top, frame.right,
				frame.bottom));
		}
		if (event.status == "TENTATIVE") {
			SetDrawingMode(B_OP_OVER);
			SetHighColor(stripe);
			FillRect(frame, kHatch);
			SetDrawingMode(B_OP_COPY);
		}
	}

	if (bar) {
		SetHighColor(stripe);
		if (item.startsBefore) {
			FillTriangle(BPoint(frame.left, middle),
				BPoint(frame.left + stub, middle - stub),
				BPoint(frame.left + stub, middle + stub));
			left = frame.left + stub + 3;
		} else {
			FillRect(BRect(frame.left, frame.top + 1, frame.left + 2,
				frame.bottom - 1));
			left = frame.left + 6;
		}
		if (item.endsAfter) {
			FillTriangle(BPoint(frame.right, middle),
				BPoint(frame.right - stub, middle - stub),
				BPoint(frame.right - stub, middle + stub));
			right = frame.right - stub - 2;
		}
	} else {
		float diameter = std::max(4.0f, floorf(metrics.fontHeight / 2));
		SetHighColor(selected ? text : stripe);
		FillEllipse(BRect(frame.left + 2, middle - floorf(diameter / 2),
			frame.left + 1 + diameter, middle - floorf(diameter / 2)
				+ diameter - 1));
		left = frame.left + 2 + diameter + 3;
		if (!selected)
			text = ui_color(B_DOCUMENT_TEXT_COLOR);
	}
	if (event.IsCancelled())
		text = dimmed(text);

	_DrawMarks(event, frame, text, &right);

	BString line;
	if (!bar && !item.startsBefore && fContext != NULL
		&& fContext->locale != NULL && fContext->zone != NULL) {
		CalDateTime local = fContext->zone->ToLocal(event.start);
		line << fContext->locale->FormatTime(local.hour, local.minute)
			<< " ";
	}
	line << (event.summary.IsEmpty() ? BString(B_TRANSLATE("Untitled"))
		: event.summary);
	if (right - left < 1)
		return;
	BFont font;
	GetFont(&font);
	font.TruncateString(&line, B_TRUNCATE_END, right - left);
	float baseline = frame.top + floorf((frame.Height() + 1
		- metrics.fontHeight) / 2) + metrics.ascent;
	SetHighColor(text);
	SetDrawingMode(B_OP_OVER);
	DrawString(line.String(), BPoint(left, baseline));
	SetDrawingMode(B_OP_COPY);
	if (event.IsCancelled()) {
		float width = font.StringWidth(line.String());
		StrokeLine(BPoint(left, middle), BPoint(left + width, middle));
	}
}


void
MonthView::_DrawMarks(const CalEvent& event, BRect frame, rgb_color text,
	float* right)
{
	float height = frame.Height() + 1;
	float middle = floorf((frame.top + frame.bottom) / 2);
	if (!event.error.IsEmpty()) {
		// An exclamation mark: a bar and a dot.
		SetHighColor(ui_color(B_FAILURE_COLOR));
		float x = *right - 1;
		FillRect(BRect(x, frame.top + 2, x + 1, frame.bottom - 4));
		FillRect(BRect(x, frame.bottom - 2, x + 1, frame.bottom - 1));
		*right -= 5;
	}
	if (event.dirty) {
		// Waiting to sync: a dot in the corner.
		SetHighColor(text);
		FillEllipse(BPoint(*right - 2, frame.top + 3), 2, 2);
		*right -= 6;
	}
	if (event.IsRepeatMember() || event.hasRrule) {
		// The repeat glyph: an open circle with an arrow head.
		float radius = std::max(2.0f, floorf(height / 4));
		BPoint centre(*right - radius, middle);
		SetHighColor(text);
		StrokeArc(centre, radius, radius, 60, 300);
		FillTriangle(BPoint(centre.x + radius - 2, centre.y - radius - 1),
			BPoint(centre.x + radius + 2, centre.y - radius - 1),
			BPoint(centre.x + radius, centre.y - radius + 2));
		*right -= 2 * radius + 4;
	}
}


void
MonthView::_DrawGhost()
{
	if (!fDragging || !fGhostValid || fContext == NULL
		|| fContext->zone == NULL)
		return;
	CalDate first;
	CalDate last;
	CalEventDays(*fContext->zone, fGhost.start, fGhost.end, fGhost.allDay,
		&first, &last);
	SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
	SetPenSize(2);
	for (size_t i = 0; i < fLayout.cells.size(); i++) {
		const CalMonthCell& cell = fLayout.cells[i];
		if (cell.date < first || cell.date > last)
			continue;
		StrokeRect(cell.frame.InsetByCopy(2, 2));
	}
	SetPenSize(1);
}
