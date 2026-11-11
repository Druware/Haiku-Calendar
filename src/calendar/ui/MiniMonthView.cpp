/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "MiniMonthView.h"

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Window.h>

#include "../ViewInterface.h"
#include "../layout/HitTest.h"
#include "../layout/MonthLayout.h"
#include "../model/CalLocale.h"


namespace {


BString
date_text(const CalDate& date)
{
	char text[32];
	snprintf(text, sizeof(text), "%04d-%02d-%02d", (int)date.year,
		(int)date.month, (int)date.day);
	return BString(text);
}


// Halfway between a text colour and its background: the days of the other
// months and the weekday initials, in light and dark schemes alike.
rgb_color
dimmed_colour(rgb_color text, rgb_color background)
{
	rgb_color colour;
	colour.red = (uint8)(((int)text.red + background.red) / 2);
	colour.green = (uint8)(((int)text.green + background.green) / 2);
	colour.blue = (uint8)(((int)text.blue + background.blue) / 2);
	colour.alpha = 255;
	return colour;
}


void
draw_centred(BView* view, const char* text, BRect frame)
{
	font_height fontHeight;
	view->GetFontHeight(&fontHeight);
	float width = view->StringWidth(text);
	float x = floorf(frame.left + (frame.Width() + 1 - width) / 2);
	float y = floorf(frame.top + (frame.Height() + 1 + fontHeight.ascent
		- fontHeight.descent) / 2);
	view->DrawString(text, BPoint(x, y));
}


}	// namespace


MiniMonthView::MiniMonthView(const char* name)
	:
	BView(name, B_WILL_DRAW | B_FRAME_EVENTS),
	fLocale(NULL),
	fYear(1970),
	fMonth(1)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


MiniMonthView::~MiniMonthView()
{
}


void
MiniMonthView::SetLocale(const CalLocale* locale)
{
	fLocale = locale;
	Invalidate();
}


void
MiniMonthView::SetTarget(const BMessenger& target)
{
	fTarget = target;
}


void
MiniMonthView::SetMonth(int32 year, int32 month)
{
	if (month < 1 || month > 12 || (year == fYear && month == fMonth))
		return;
	fYear = year;
	fMonth = month;
	Invalidate();
}


void
MiniMonthView::StepMonth(int32 steps)
{
	CalDate date = CalDate(fYear, fMonth, 1).AddMonths(steps);
	if (!date.IsValid())
		return;
	SetMonth(date.year, date.month);
	BMessage message(kMiniMonthMsgMonthChanged);
	message.AddInt32("year", fYear);
	message.AddInt32("month", fMonth);
	fTarget.SendMessage(&message);
}


void
MiniMonthView::SetToday(const CalDate& today)
{
	if (today == fToday)
		return;
	fToday = today;
	Invalidate();
}


void
MiniMonthView::SetShaded(const CalDate& first, const CalDate& end)
{
	if (first == fShadeFirst && end == fShadeEnd)
		return;
	fShadeFirst = first;
	fShadeEnd = end;
	Invalidate();
}


void
MiniMonthView::SetEventDays(const CalDaySet& days)
{
	if (days == fEventDays)
		return;
	fEventDays = days;
	Invalidate();
}


void
MiniMonthView::GetShownDays(CalDate* first, CalDate* end) const
{
	*first = CalMonthGridStart(fYear, fMonth,
		fLocale != NULL ? fLocale->FirstWeekday() : 0);
	*end = first->AddDays(kCalMiniMonthWeeks * 7);
}


BString
MiniMonthView::DescribeForTest()
{
	CalMiniMonthLayout layout;
	_Layout(&layout);
	BString text;
	char line[160];
	snprintf(line, sizeof(line), "month %04d-%02d today %s shaded %s %s "
		"events %d\n", (int)fYear, (int)fMonth, date_text(fToday).String(),
		date_text(fShadeFirst).String(), date_text(fShadeEnd).String(),
		(int)fEventDays.size());
	text << line;
	for (int32 i = 0; i < kCalMiniMonthWeeks * 7; i++) {
		const CalMiniMonthCell& cell = layout.cells[i];
		BString flags;
		if (cell.today)
			flags << " today";
		if (cell.shaded)
			flags << " shaded";
		if (cell.hasEvents)
			flags << " dot";
		snprintf(line, sizeof(line), "cell %s %s%s %.0f %.0f %.0f %.0f\n",
			date_text(cell.date).String(), cell.inMonth ? "in" : "out",
			flags.String(), cell.frame.left, cell.frame.top,
			cell.frame.Width() + 1, cell.frame.Height() + 1);
		text << line;
	}
	return text;
}


void
MiniMonthView::AttachedToWindow()
{
	BView::AttachedToWindow();
	if (!fTarget.IsValid())
		fTarget = BMessenger(Window());
}


void
MiniMonthView::Draw(BRect updateRect)
{
	(void)updateRect;
	CalMiniMonthLayout layout;
	_Layout(&layout);

	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color dimmed = dimmed_colour(text, panel);

	SetHighColor(text);
	if (fLocale != NULL) {
		BString title = fLocale->FormatDate(CalDate(fYear, fMonth, 1),
			CAL_DATE_MONTH_YEAR);
		BFont bold(be_bold_font);
		bold.SetSize(be_plain_font->Size());
		SetFont(&bold);
		BRect titleFrame = layout.titleFrame;
		if (layout.previousFrame.IsValid())
			titleFrame.left = layout.previousFrame.right + 1;
		if (layout.nextFrame.IsValid())
			titleFrame.right = layout.nextFrame.left - 1;
		TruncateString(&title, B_TRUNCATE_END,
			std::max(0.0f, titleFrame.Width() - 2));
		draw_centred(this, title.String(), titleFrame);
		SetFont(be_plain_font);
	}

	// The arrows: small triangles pointing left and right.
	if (layout.previousFrame.IsValid()) {
		BRect frame = layout.previousFrame.InsetByCopy(
			floorf(layout.previousFrame.Width() / 3),
			floorf(layout.previousFrame.Height() / 3));
		FillTriangle(BPoint(frame.left, (frame.top + frame.bottom) / 2),
			BPoint(frame.right, frame.top), BPoint(frame.right,
				frame.bottom));
	}
	if (layout.nextFrame.IsValid()) {
		BRect frame = layout.nextFrame.InsetByCopy(
			floorf(layout.nextFrame.Width() / 3),
			floorf(layout.nextFrame.Height() / 3));
		FillTriangle(BPoint(frame.right, (frame.top + frame.bottom) / 2),
			BPoint(frame.left, frame.top), BPoint(frame.left, frame.bottom));
	}

	if (fLocale != NULL) {
		SetHighColor(dimmed);
		for (int32 column = 0; column < 7; column++) {
			BString initial = fLocale->WeekdayName(layout.weekdays[column],
				CAL_NAME_NARROW);
			draw_centred(this, initial.String(),
				layout.weekdayFrames[column]);
		}
	}

	rgb_color shade = tint_color(panel, B_DARKEN_1_TINT);
	rgb_color highlight = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	for (int32 i = 0; i < kCalMiniMonthWeeks * 7; i++) {
		const CalMiniMonthCell& cell = layout.cells[i];
		if (cell.shaded) {
			SetHighColor(shade);
			FillRect(cell.frame);
		}
		char number[8];
		snprintf(number, sizeof(number), "%d", (int)cell.date.day);
		if (cell.today) {
			float side = std::min(cell.frame.Width(), cell.frame.Height());
			BPoint centre((cell.frame.left + cell.frame.right) / 2,
				(cell.frame.top + cell.frame.bottom) / 2);
			SetHighColor(highlight);
			FillEllipse(centre, side / 2 - 1, side / 2 - 1);
			SetHighColor(tint_color(highlight, highlight.IsLight()
				? B_DARKEN_MAX_TINT : B_LIGHTEN_MAX_TINT));
		} else
			SetHighColor(cell.inMonth ? text : dimmed);
		SetLowColor(cell.shaded ? shade : panel);
		draw_centred(this, number, cell.frame);
		if (cell.hasEvents) {
			float radius = std::max(1.0f, floorf(_FontHeight() / 10));
			SetHighColor(cell.inMonth ? text : dimmed);
			FillEllipse(BPoint((cell.frame.left + cell.frame.right) / 2,
				cell.frame.bottom - radius - 1), radius, radius);
		}
	}
	SetLowColor(panel);
}


void
MiniMonthView::MouseDown(BPoint where)
{
	CalMiniMonthLayout layout;
	_Layout(&layout);
	CalMiniHit hit = CalHitTestMiniMonth(layout, where);
	switch (hit.kind) {
		case CAL_MINI_HIT_PREVIOUS:
			StepMonth(-1);
			break;
		case CAL_MINI_HIT_NEXT:
			StepMonth(1);
			break;
		case CAL_MINI_HIT_DAY:
		{
			BMessage message(kCalMsgShowDate);
			message.AddInt32(kCalFieldYear, hit.date.year);
			message.AddInt32(kCalFieldMonth, hit.date.month);
			message.AddInt32(kCalFieldDay, hit.date.day);
			fTarget.SendMessage(&message);
			break;
		}
		default:
			break;
	}
}


void
MiniMonthView::MessageReceived(BMessage* message)
{
	if (message->what == B_MOUSE_WHEEL_CHANGED) {
		float delta = message->GetFloat("be:wheel_delta_y", 0);
		if (delta > 0)
			StepMonth(1);
		else if (delta < 0)
			StepMonth(-1);
		return;
	}
	BView::MessageReceived(message);
}


void
MiniMonthView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	Invalidate();
}


BSize
MiniMonthView::MinSize()
{
	float fontHeight = _FontHeight();
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(CalMiniMonthPreferredWidth(fontHeight) - 1,
			CalMiniMonthPreferredHeight(fontHeight) - 1));
}


BSize
MiniMonthView::MaxSize()
{
	float fontHeight = _FontHeight();
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED,
			CalMiniMonthPreferredHeight(fontHeight) - 1));
}


BSize
MiniMonthView::PreferredSize()
{
	float fontHeight = _FontHeight();
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(CalMiniMonthPreferredWidth(fontHeight) - 1,
			CalMiniMonthPreferredHeight(fontHeight) - 1));
}


float
MiniMonthView::_FontHeight()
{
	font_height fontHeight;
	be_plain_font->GetHeight(&fontHeight);
	return ceilf(fontHeight.ascent + fontHeight.descent
		+ fontHeight.leading);
}


void
MiniMonthView::_Layout(CalMiniMonthLayout* layout)
{
	CalMiniMonthInput input;
	input.year = fYear;
	input.month = fMonth;
	input.firstWeekday = fLocale != NULL ? fLocale->FirstWeekday() : 0;
	input.frame = Bounds();
	input.fontHeight = _FontHeight();
	input.arrows = true;
	input.today = fToday;
	input.shadeFirst = fShadeFirst;
	input.shadeEnd = fShadeEnd;
	input.eventDays = &fEventDays;
	CalLayoutMiniMonth(input, layout);
}
