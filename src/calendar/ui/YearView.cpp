/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "YearView.h"

#include <math.h>

#include <algorithm>
#include <new>
#include <vector>

#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <MessageRunner.h>
#include <ScrollBar.h>
#include <Window.h>

#include "../CalReplicantHost.h"
#include "../layout/HitTest.h"
#include "../model/CalClock.h"
#include "../model/CalColour.h"
#include "../model/CalEventStore.h"
#include "../model/CalLocale.h"
#include "CalReplicant.h"


namespace {


enum {
	kMsgTick = 'cytk'
};

// Today is checked once a minute, so that the circle moves at midnight.
const bigtime_t kTickInterval = 60000000;
// The second click of a double click must be this close to the first.
const float kClickSlop = 4;
// Desktop style: the alpha of dimmed text.
const uint8 kDesktopDimAlpha = 0x99;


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


BString
date_text(const CalDate& date)
{
	BString text;
	text.SetToFormat("%04" B_PRId32 "-%02" B_PRId32 "-%02" B_PRId32,
		date.year, date.month, date.day);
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


// Where text of font goes to be centred in frame (truncated to fit).
BPoint
centred(const BFont& font, BString* text, BRect frame, float fontHeight,
	float ascent)
{
	font.TruncateString(text, B_TRUNCATE_END, frame.Width() + 1);
	float width = font.StringWidth(text->String());
	return BPoint(floorf((frame.left + frame.right + 1 - width) / 2),
		frame.top + floorf((frame.Height() + 1 - fontHeight) / 2) + ascent);
}


void
offset_frames(CalMiniMonthLayout* month, float dy)
{
	month->frame.OffsetBy(0, dy);
	month->titleFrame.OffsetBy(0, dy);
	month->previousFrame.OffsetBy(0, dy);
	month->nextFrame.OffsetBy(0, dy);
	for (int32 i = 0; i < 7; i++)
		month->weekdayFrames[i].OffsetBy(0, dy);
	for (int32 i = 0; i < kCalMiniMonthWeeks * 7; i++)
		month->cells[i].frame.OffsetBy(0, dy);
}


}	// namespace


YearView::YearView(const char* name)
	:
	CalView(name)
{
	_Init();
	CalAddDragger(this);
}


YearView::YearView(BMessage* archive)
	:
	CalView(archive)
{
	_Init();
	fHost = CalReplicantHost::Acquire();
	if (fHost != NULL) {
		// The context only: listening needs the window (AttachedToWindow).
		fContext = fHost->Context();
		SetTarget(fHost->Messenger());
		CalDate today = _Today();
		if (today.IsValid())
			fCursor = today;
	}
	CalAddDragger(this);
}


YearView::~YearView()
{
	_StopListening();
	delete fTicker;
	// Last: the host may be torn down here (its threads joined).
	if (fHost != NULL)
		CalReplicantHost::Release();
}


/*static*/ BArchivable*
YearView::Instantiate(BMessage* archive)
{
	if (!CalReplicantValid(archive, "YearView"))
		return NULL;
	return new(std::nothrow) YearView(archive);
}


status_t
YearView::Archive(BMessage* into, bool /*deep*/) const
{
	return CalReplicantArchive(this, into, CAL_VIEW_YEAR);
}


void
YearView::SetDesktopTextColour(rgb_color colour)
{
	fDesktopText = colour;
	Invalidate();
}


// #pragma mark - CalView


void
YearView::SetContext(CalContext* context)
{
	_StopListening();
	fContext = context;
	_StartListening();
	_Reload();
}


void
YearView::SetCursor(const CalDate& date)
{
	if (!date.IsValid())
		return;
	bool otherYear = date.year != fCursor.year;
	fCursor = date;
	if (otherYear)
		_Reload();

	// Keep the cursor's month in sight when the months do not all fit.
	_EnsureLayout();
	const BRect& month = fLayout.months[fCursor.month - 1].frame;
	BRect bounds = Bounds();
	if (bounds.IsValid() && (month.top < bounds.top
			|| month.bottom > bounds.bottom)) {
		float top = month.top - fLayout.gap;
		if (month.bottom > bounds.bottom && month.top >= bounds.top)
			top = month.bottom + fLayout.gap - bounds.Height();
		ScrollTo(bounds.left, std::max(0.0f, top));
	}
	Invalidate();
}


void
YearView::GetVisibleRange(int64* fromUtc, int64* toUtc) const
{
	*fromUtc = 0;
	*toUtc = 0;
	if (fContext == NULL || fContext->zone == NULL)
		return;
	CalLocalRange(*fContext->zone, CalDate(fCursor.year, 1, 1),
		CalDate(fCursor.year + 1, 1, 1), fromUtc, toUtc);
}


void
YearView::SelectEvent(const CalKey* /*key*/)
{
}


BString
YearView::DescribeForTest() const
{
	_EnsureLayout();
	BString text;
	text.SetToFormat("year %04" B_PRId32 " columns %" B_PRId32 " rows %"
		B_PRId32 " height %d cursor ", fLayout.year, fLayout.columns,
		fLayout.rows, (int)fLayout.height);
	text << date_text(fCursor) << " today " << date_text(_Today()) << "\n";
	for (int32 i = 0; i < 12; i++) {
		text << "month " << (i + 1) << " "
			<< frame_text(fLayout.months[i].frame) << "\n";
	}
	for (int32 i = 0; i < 12; i++) {
		const CalMiniMonthLayout& month = fLayout.months[i];
		for (int32 j = 0; j < kCalMiniMonthWeeks * 7; j++) {
			const CalMiniMonthCell& cell = month.cells[j];
			if (cell.inMonth && cell.hasEvents) {
				text << "dot " << date_text(cell.date) << " "
					<< frame_text(cell.frame) << "\n";
			}
		}
	}
	if (fCursor.year == fLayout.year) {
		const CalMiniMonthLayout& month = fLayout.months[fCursor.month - 1];
		for (int32 j = 0; j < kCalMiniMonthWeeks * 7; j++) {
			if (month.cells[j].inMonth && month.cells[j].date == fCursor) {
				text << "cursor " << date_text(fCursor) << " "
					<< frame_text(month.cells[j].frame) << "\n";
			}
		}
	}
	return text;
}


// #pragma mark - BView


void
YearView::AttachedToWindow()
{
	CalView::AttachedToWindow();
	SetViewColor(B_TRANSPARENT_COLOR);
	if (fStyle == CAL_STYLE_DESKTOP) {
		CalSetTransparent(this);
		fDesktopText = CalDesktopTextColour(this);
		if (fHost != NULL)
			fHost->ViewChanged(this);
	}
	CalPlaceDragger(this);
	_StartListening();
	delete fTicker;
	BMessage tick(kMsgTick);
	fTicker = new(std::nothrow) BMessageRunner(BMessenger(this), &tick,
		kTickInterval);
	_Reload();
}


void
YearView::DetachedFromWindow()
{
	if (fHost != NULL)
		fHost->ViewGone(this);
	_StopListening();
	delete fTicker;
	fTicker = NULL;
	CalView::DetachedFromWindow();
}


void
YearView::Draw(BRect updateRect)
{
	_EnsureLayout();
	fShownToday = fLayoutToday;
	float ascent;
	float fontHeight = _FontHeight(&ascent);

	SetDrawingMode(B_OP_COPY);
	if (fStyle == CAL_STYLE_DESKTOP) {
		if (fContext != NULL && fContext->locale != NULL) {
			BFont plain;
			GetFont(&plain);
			BFont bold(plain);
			bold.SetFace(B_BOLD_FACE);
			SetFont(&bold, B_FONT_FACE);
			BString title = CalPeriodTitle(*fContext->locale,
				CAL_PERIOD_YEAR, fCursor);
			float titleHeight = _TitleHeight();
			_Label(title.String(), BPoint(Bounds().left + fLayout.gap,
				floorf((titleHeight - fontHeight) / 2) + ascent),
				fDesktopText);
			SetFont(&plain, B_FONT_FACE);
		}
	} else {
		SetHighColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
		FillRect(updateRect);
	}
	for (int32 i = 0; i < 12; i++) {
		if (fLayout.months[i].frame.Intersects(updateRect))
			_DrawMonth(fLayout.months[i], fontHeight, ascent);
	}
}


void
YearView::FrameResized(float width, float height)
{
	CalView::FrameResized(width, height);
	_UpdateScrollBar();
	Invalidate();
}


void
YearView::DoLayout()
{
	CalView::DoLayout();
	CalPlaceDragger(this);
}


void
YearView::MakeFocus(bool focus)
{
	CalView::MakeFocus(focus);
	Invalidate();
}


void
YearView::MouseDown(BPoint where)
{
	if (fStyle == CAL_STYLE_DESKTOP) {
		_DesktopClick(where);
		return;
	}
	MakeFocus(true);
	int32 clicks = 1;
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	BMessage* current = Window() != NULL ? Window()->CurrentMessage() : NULL;
	if (current != NULL) {
		current->FindInt32("clicks", &clicks);
		current->FindInt32("buttons", &buttons);
	}
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
		return;

	_EnsureLayout();
	CalYearHit hit = CalHitTestYear(fLayout, where);
	if (hit.kind != CAL_MINI_HIT_DAY)
		return;
	bool again = clicks >= 2
		&& fabsf(where.x - fLastClickPoint.x) <= kClickSlop
		&& fabsf(where.y - fLastClickPoint.y) <= kClickSlop;
	fLastClickPoint = where;
	if (again) {
		_PostShowDate(fLastClickDate, CAL_VIEW_DAY);
		return;
	}
	fLastClickDate = hit.date;
	SetCursor(hit.date);
	_PostShowDate(hit.date, CAL_VIEW_YEAR);
}


void
YearView::KeyDown(const char* bytes, int32 numBytes)
{
	uint32 modifierKeys = modifiers();
	if (Window() != NULL && Window()->CurrentMessage() != NULL) {
		int32 value;
		if (Window()->CurrentMessage()->FindInt32("modifiers", &value)
				== B_OK)
			modifierKeys = (uint32)value;
	}
	if (numBytes != 1 || (modifierKeys
			& (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY)) != 0) {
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
		default:
			CalView::KeyDown(bytes, numBytes);
			break;
	}
}


void
YearView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalMsgEventsChanged:
			_Reload();
			break;
		case kMsgTick:
			if (fStyle == CAL_STYLE_DESKTOP)
				_FollowToday();
			else if (_Today() != fShownToday)
				Invalidate();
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
		default:
			CalView::MessageReceived(message);
			break;
	}
}


BSize
YearView::MinSize()
{
	float fontHeight = _FontHeight();
	float gap = ceilf(fontHeight);
	BSize size(CalMiniMonthPreferredWidth(fontHeight) + 2 * gap,
		CalMiniMonthPreferredHeight(fontHeight) + 2 * gap);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), size);
}


BSize
YearView::PreferredSize()
{
	float fontHeight = _FontHeight();
	float gap = ceilf(fontHeight);
	BSize size(kCalYearMaxColumns * CalMiniMonthPreferredWidth(fontHeight)
			+ (kCalYearMaxColumns + 1) * gap,
		3 * (CalMiniMonthPreferredHeight(fontHeight) + gap) + gap);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), size);
}


// #pragma mark - private


void
YearView::_Init()
{
	fContext = NULL;
	fHost = NULL;
	fDesktopText = ui_color(B_PANEL_TEXT_COLOR);
	fCursor = CalDate(1970, 1, 1);
	fListening = false;
	fTicker = NULL;
	fLayoutValid = false;
	fLayoutWidth = -1;
	fLayoutFontSize = 0;
}


// The year's title row of the desktop style; none in the window.
float
YearView::_TitleHeight() const
{
	return fStyle == CAL_STYLE_DESKTOP
		? CalReplicantTitleHeight(_FontHeight()) : 0;
}


// Desktop style: every click opens the Calendar (section 2 of
// replicants.md).
void
YearView::_DesktopClick(BPoint where)
{
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	if (Window() != NULL && Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
		return;
	_EnsureLayout();
	if (where.y < _TitleHeight()) {
		_PostShowDate(fCursor, CAL_VIEW_YEAR);
		return;
	}
	CalYearHit hit = CalHitTestYear(fLayout, where);
	if (hit.kind == CAL_MINI_HIT_DAY)
		_PostShowDate(hit.date, CAL_VIEW_DAY);
	else if (hit.kind == CAL_MINI_HIT_TITLE)
		_PostShowDate(CalDate(fLayout.year, hit.month, 1), CAL_VIEW_MONTH);
}


// Desktop style, every minute: the current year (and its events again,
// which also makes good a notification the store dropped).
void
YearView::_FollowToday()
{
	CalDate today = _Today();
	if (today.IsValid() && today != fCursor) {
		SetCursor(today);
		if (fHost != NULL)
			fHost->ViewChanged(this);
	}
	_Reload();
}


// Text that is not on a mark: as it is in the window, with the Desktop's
// halo in desktop style.
void
YearView::_Label(const char* text, BPoint where, rgb_color colour)
{
	if (fStyle == CAL_STYLE_DESKTOP) {
		CalDrawLabel(this, text, where, colour);
		return;
	}
	SetHighColor(colour);
	DrawString(text, where);
}


void
YearView::_LabelCentred(const BFont& font, BString text, BRect frame,
	float fontHeight, float ascent, rgb_color colour)
{
	BPoint where = centred(font, &text, frame, fontHeight, ascent);
	_Label(text.String(), where, colour);
}


void
YearView::_StartListening()
{
	if (fListening || fContext == NULL || fContext->store == NULL
		|| Looper() == NULL)
		return;
	fListener = BMessenger(this);
	fContext->store->AddListener(fListener);
	fListening = true;
}


void
YearView::_StopListening()
{
	if (!fListening)
		return;
	if (fContext != NULL && fContext->store != NULL)
		fContext->store->RemoveListener(fListener);
	fListening = false;
}


void
YearView::_Reload()
{
	fEventDays.clear();
	if (fContext != NULL && fContext->store != NULL) {
		CalDate first(fCursor.year, 1, 1);
		std::vector<int32> counts;
		fContext->store->CountsByDay(first, CalDate(fCursor.year + 1, 1, 1),
			&counts);
		for (size_t i = 0; i < counts.size(); i++) {
			if (counts[i] > 0)
				fEventDays.insert(first.AddDays(i).DayNumber());
		}
	}
	fLayoutValid = false;
	_UpdateScrollBar();
	Invalidate();
}


float
YearView::_FontHeight(float* ascent) const
{
	font_height height;
	GetFontHeight(&height);
	if (ascent != NULL)
		*ascent = ceilf(height.ascent);
	return ceilf(height.ascent + height.descent + height.leading);
}


void
YearView::_EnsureLayout() const
{
	BFont font;
	GetFont(&font);
	float width = Bounds().Width() + 1;
	CalDate today = _Today();
	if (fLayoutValid && width == fLayoutWidth
		&& font.Size() == fLayoutFontSize && today == fLayoutToday
		&& fLayout.year == fCursor.year)
		return;

	CalYearInput input;
	input.year = fCursor.year;
	input.firstWeekday = fContext != NULL && fContext->locale != NULL
		? fContext->locale->FirstWeekday() : 0;
	input.width = std::max(width, 0.0f);
	input.fontHeight = _FontHeight();
	input.today = today;
	input.eventDays = &fEventDays;
	CalLayoutYear(input, &fLayout);
	float titleHeight = _TitleHeight();
	if (titleHeight > 0) {
		for (int32 i = 0; i < 12; i++)
			offset_frames(&fLayout.months[i], titleHeight);
		fLayout.height += titleHeight;
	}

	fLayoutValid = true;
	fLayoutWidth = width;
	fLayoutFontSize = font.Size();
	fLayoutToday = today;
}


void
YearView::_UpdateScrollBar()
{
	BScrollBar* bar = ScrollBar(B_VERTICAL);
	if (bar == NULL)
		return;
	_EnsureLayout();
	float visible = Bounds().Height() + 1;
	float range = std::max(0.0f, fLayout.height - visible);
	bar->SetRange(0, range);
	bar->SetProportion(fLayout.height > 0
		? std::min(1.0f, visible / fLayout.height) : 1.0f);
	bar->SetSteps(_FontHeight(), std::max(1.0f, visible - _FontHeight()));
}


CalDate
YearView::_Today() const
{
	if (fContext == NULL || fContext->clock == NULL
		|| fContext->zone == NULL)
		return CalDate();
	return fContext->zone->ToLocal(fContext->clock->Now()).date;
}


void
YearView::_PostShowDate(const CalDate& date, int32 view)
{
	BMessage message(kCalMsgShowDate);
	message.AddInt32(kCalFieldYear, date.year);
	message.AddInt32(kCalFieldMonth, date.month);
	message.AddInt32(kCalFieldDay, date.day);
	message.AddInt32(kCalFieldView, view);
	// Never wait on the target: a replicant runs on Tracker's thread.
	if (fTarget.IsValid())
		fTarget.SendMessage(&message, (BHandler*)NULL, 0);
	else if (Window() != NULL)
		Window()->PostMessage(&message);
}


void
YearView::_MoveCursorBy(int32 days)
{
	CalDate date = fCursor.AddDays(days);
	if (!date.IsValid())
		return;
	SetCursor(date);
	_PostShowDate(date, CAL_VIEW_YEAR);
}


void
YearView::_DrawMonth(const CalMiniMonthLayout& month, float fontHeight,
	float ascent)
{
	bool desktop = fStyle == CAL_STYLE_DESKTOP;
	rgb_color text = desktop ? fDesktopText : ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color faint = desktop ? text : dimmed(text);
	faint.alpha = desktop ? kDesktopDimAlpha : 255;
	rgb_color highlight = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	BFont plain;
	GetFont(&plain);
	SetDrawingMode(B_OP_OVER);

	if (fContext != NULL && fContext->locale != NULL) {
		BFont bold(plain);
		bold.SetFace(B_BOLD_FACE);
		SetFont(&bold);
		_LabelCentred(bold,
			fContext->locale->MonthName(month.month, CAL_NAME_FULL),
			month.titleFrame, fontHeight, ascent, text);
		SetFont(&plain);

		for (int32 column = 0; column < 7; column++) {
			_LabelCentred(plain, fContext->locale->WeekdayName(
					month.weekdays[column], CAL_NAME_NARROW),
				month.weekdayFrames[column], fontHeight, ascent, faint);
		}
	}

	for (int32 i = 0; i < kCalMiniMonthWeeks * 7; i++) {
		const CalMiniMonthCell& cell = month.cells[i];
		if (!cell.inMonth)
			continue;
		BRect frame = cell.frame;
		BPoint centre((frame.left + frame.right + 1) / 2,
			(frame.top + frame.bottom + 1) / 2);
		float radius = floorf(std::min(frame.Width() + 1,
			frame.Height() + 1) / 2) - 1;
		rgb_color number = text;
		if (cell.today) {
			SetDrawingMode(B_OP_COPY);
			SetHighColor(highlight);
			FillEllipse(centre, radius, radius);
			SetDrawingMode(B_OP_OVER);
			number = contrast_text(highlight);
		}
		// A replicant has no cursor to show.
		if (cell.date == fCursor && !desktop) {
			SetHighColor(IsFocus() ? ui_color(B_KEYBOARD_NAVIGATION_COLOR)
				: highlight);
			StrokeEllipse(centre, radius, radius);
		}
		BString label;
		label << cell.date.day;
		if (cell.today) {
			// On the opaque circle: no halo.
			SetHighColor(number);
			BPoint where = centred(plain, &label, frame, fontHeight, ascent);
			DrawString(label.String(), where);
		} else
			_LabelCentred(plain, label, frame, fontHeight, ascent, number);
		if (cell.hasEvents) {
			float dot = std::max(1.0f, floorf(fontHeight / 8));
			SetHighColor(cell.today ? number : highlight);
			FillEllipse(BPoint(centre.x, frame.bottom - dot - 1), dot, dot);
		}
	}
	SetDrawingMode(B_OP_COPY);
}
