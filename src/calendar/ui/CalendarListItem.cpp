/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// The test hook is a copy of the Enhanced Mail Settings application's
// (src/testhook; design D18, Q17): SettingsTestRow, which this row
// implements, in every build, and SettingsTestHook in dev builds. It is
// compiled here, in the one translation unit that needs SettingsTestRow, so
// that every program and test runner that links the sidebar rows has it
// once.
#include "../../testhook/SettingsTestHook.cpp"


#include "CalendarListItem.h"

#include <math.h>

#include <algorithm>

#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <ListView.h>
#include <View.h>

#include "../model/CalSettings.h"
#include "SidebarView.h"


CalendarListItem::CalendarListItem(const CalSource& source)
	:
	BListItem(1),
	fSource(source),
	fBoxSize(12)
{
}


CalendarListItem::~CalendarListItem()
{
}


void
CalendarListItem::SetSource(const CalSource& source)
{
	fSource = source;
}


int32
CalendarListItem::ColourIndex() const
{
	return CalColourIndex(fSource.key.String(), fSource.colourIndex);
}


BRect
CalendarListItem::CheckBoxFrame(BRect itemFrame) const
{
	float top = floorf(itemFrame.top
		+ (itemFrame.Height() + 1 - fBoxSize) / 2);
	float left = itemFrame.left + 2;
	return BRect(left, top, left + fBoxSize - 1, top + fBoxSize - 1);
}


void
CalendarListItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	fLastFrame = frame;
	rgb_color background = ui_color(IsSelected()
		? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
	if (IsSelected() || complete) {
		owner->SetLowColor(background);
		owner->FillRect(frame, B_SOLID_LOW);
	}
	owner->SetLowColor(background);

	BRect box = CheckBoxFrame(frame);
	uint32 flags = IsOn() ? (uint32)BControlLook::B_ACTIVATED : 0;
	if (!IsEnabled())
		flags |= BControlLook::B_DISABLED;
	be_control_look->DrawCheckBox(owner, box, frame,
		ui_color(B_CONTROL_BACKGROUND_COLOR), flags);

	BRect boxFrame = CheckBoxFrame(frame);
	float dot = floorf(fBoxSize * 0.6f);
	float dotLeft = boxFrame.right + floorf(fBoxSize / 2);
	float dotTop = floorf(frame.top + (frame.Height() + 1 - dot) / 2);
	owner->SetHighColor(CalCalendarStripeColour(ColourIndex()));
	owner->FillEllipse(BRect(dotLeft, dotTop, dotLeft + dot - 1,
		dotTop + dot - 1));

	font_height fontHeight;
	owner->GetFontHeight(&fontHeight);
	float textLeft = dotLeft + dot + floorf(fBoxSize / 2);
	float baseline = floorf(frame.top + (frame.Height() + 1
		+ fontHeight.ascent - fontHeight.descent) / 2);
	// A read-only calendar (a subscription's mirror) ends in a lock.
	float lockWidth = fSource.readOnly ? floorf(fBoxSize * 0.6f) : 0;
	float lockGap = fSource.readOnly ? floorf(fBoxSize / 3) : 0;
	BString name(fSource.calendarName);
	owner->TruncateString(&name, B_TRUNCATE_END,
		std::max(0.0f, frame.right - textLeft - 2 - lockWidth - lockGap));
	rgb_color text = ui_color(IsSelected()
		? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR);
	owner->SetHighColor(text);
	owner->DrawString(name.String(), BPoint(textLeft, baseline));
	if (fSource.readOnly) {
		float left = textLeft + owner->StringWidth(name.String()) + lockGap;
		float height = ceilf(fontHeight.ascent);
		_DrawLock(owner, BRect(left, baseline - height + 1,
			left + lockWidth - 1, baseline), text);
	}
}


// A padlock in frame: the shackle's arc over the upper part, the body
// filled below it.
void
CalendarListItem::_DrawLock(BView* owner, BRect frame, rgb_color colour)
{
	float bodyTop = floorf(frame.top + frame.Height() * 0.45f);
	float inset = floorf(frame.Width() * 0.2f);
	owner->SetHighColor(colour);
	owner->SetPenSize(std::max(1.0f, floorf(frame.Width() / 6)));
	owner->StrokeArc(BRect(frame.left + inset, frame.top,
		frame.right - inset, bodyTop + (bodyTop - frame.top)), 0, 180);
	owner->SetPenSize(1);
	owner->FillRect(BRect(frame.left, bodyTop, frame.right, frame.bottom));
}


void
CalendarListItem::Update(BView* owner, const BFont* font)
{
	BListItem::Update(owner, font);
	font_height fontHeight;
	font->GetHeight(&fontHeight);
	float textHeight = ceilf(fontHeight.ascent + fontHeight.descent);
	fBoxSize = std::max(10.0f, textHeight);
	SetHeight(std::max(Height(), fBoxSize + 6));
}


BString
CalendarListItem::TestRowText() const
{
	return fSource.calendarName;
}


bool
CalendarListItem::TestRowIsOn() const
{
	return IsOn();
}


status_t
CalendarListItem::TestRowSetOn(BListView* list, int32 index, bool on)
{
	(void)index;
	for (BView* view = list; view != NULL; view = view->Parent()) {
		SidebarView* sidebar = dynamic_cast<SidebarView*>(view);
		if (sidebar != NULL)
			return sidebar->SetCalendarOn(Key().String(), on);
	}
	return B_NOT_SUPPORTED;
}
