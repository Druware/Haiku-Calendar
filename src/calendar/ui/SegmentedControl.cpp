/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "SegmentedControl.h"

#include <math.h>

#include <algorithm>

#include <Bitmap.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Window.h>


namespace {


const float kCornerRadius = 3.0f;


}	// namespace


SegmentedControl::SegmentedControl(const char* name, BMessage* message)
	:
	BControl(name, "", message,
		B_WILL_DRAW | B_NAVIGABLE | B_FRAME_EVENTS),
	fToolTipSegment(-1)
{
}


SegmentedControl::~SegmentedControl()
{
	for (size_t i = 0; i < fIcons.size(); i++)
		delete fIcons[i];
}


void
SegmentedControl::AddSegment(const char* label, BBitmap* icon)
{
	fLabels.push_back(BString(label));
	fIcons.push_back(icon);
	if (fLabels.size() == 1)
		SetLabel(fLabels[0].String());
	InvalidateLayout();
	Invalidate();
}


int32
SegmentedControl::CountSegments() const
{
	return (int32)fLabels.size();
}


const char*
SegmentedControl::SegmentLabel(int32 index) const
{
	if (index < 0 || index >= CountSegments())
		return NULL;
	return fLabels[index].String();
}


int32
SegmentedControl::SegmentAt(BPoint where) const
{
	if (!Bounds().Contains(where))
		return -1;
	for (int32 i = 0; i < CountSegments(); i++) {
		BRect frame = SegmentFrame(i);
		// The frames of neighbours share their edge column; the left one
		// takes it.
		if (where.x >= frame.left && where.x < frame.right)
			return i;
	}
	return CountSegments() > 0 ? CountSegments() - 1 : -1;
}


BRect
SegmentedControl::SegmentFrame(int32 index) const
{
	BRect bounds = Bounds();
	int32 count = CountSegments();
	if (index < 0 || index >= count)
		return BRect();
	float width = bounds.Width() + 1;
	float left = bounds.left + floorf(width * index / count);
	float right = bounds.left + floorf(width * (index + 1) / count);
	// Neighbours overlap by one pixel so that their borders meet.
	if (index == count - 1)
		right = bounds.right;
	return BRect(left, bounds.top, right, bounds.bottom);
}


void
SegmentedControl::SetValue(int32 value)
{
	int32 count = CountSegments();
	if (count == 0)
		value = 0;
	else
		value = std::max((int32)0, std::min(value, count - 1));
	if (count > 0)
		SetLabel(fLabels[value].String());
	BControl::SetValue(value);
}


void
SegmentedControl::Draw(BRect updateRect)
{
	rgb_color base = ui_color(B_CONTROL_BACKGROUND_COLOR);
	rgb_color background = Parent() != NULL ? Parent()->ViewColor()
		: ui_color(B_PANEL_BACKGROUND_COLOR);
	int32 count = CountSegments();
	for (int32 i = 0; i < count; i++) {
		BRect frame = SegmentFrame(i);
		if (!frame.Intersects(updateRect))
			continue;
		uint32 flags = 0;
		if (!IsEnabled())
			flags |= BControlLook::B_DISABLED;
		if (i == Value())
			flags |= BControlLook::B_ACTIVATED;
		if (i == Value() && IsFocus() && Window() != NULL
				&& Window()->IsActive())
			flags |= BControlLook::B_FOCUSED;
		float leftRadius = i == 0 ? kCornerRadius : 0;
		float rightRadius = i == count - 1 ? kCornerRadius : 0;
		be_control_look->DrawButtonFrame(this, frame, updateRect, leftRadius,
			rightRadius, leftRadius, rightRadius, base, background, flags);
		be_control_look->DrawButtonBackground(this, frame, updateRect,
			leftRadius, rightRadius, leftRadius, rightRadius, base, flags);
		BAlignment center(B_ALIGN_CENTER, B_ALIGN_MIDDLE);
		if (fIcons[i] != NULL) {
			be_control_look->DrawLabel(this, NULL, fIcons[i], frame,
				updateRect, base, flags, center);
		} else {
			be_control_look->DrawLabel(this, fLabels[i].String(), frame,
				updateRect, base, flags, center);
		}
	}
}


void
SegmentedControl::MouseDown(BPoint where)
{
	if (!IsEnabled())
		return;
	int32 index = SegmentAt(where);
	if (index >= 0)
		_Select(index, true);
}


void
SegmentedControl::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	// One tool tip per segment: a new segment hides the old segment's tip,
	// and GetToolTipAt shows the new one.
	int32 index = transit == B_EXITED_VIEW ? -1 : SegmentAt(where);
	if (index != fToolTipSegment) {
		fToolTipSegment = index;
		HideToolTip();
	}
	BControl::MouseMoved(where, transit, dragMessage);
}


bool
SegmentedControl::GetToolTipAt(BPoint where, BToolTip** _tip)
{
	int32 index = SegmentAt(where);
	if (index < 0 || fIcons[index] == NULL)
		return false;
	SetToolTip(fLabels[index].String());
	return BControl::GetToolTipAt(where, _tip);
}


void
SegmentedControl::KeyDown(const char* bytes, int32 numBytes)
{
	if (numBytes == 1 && IsEnabled()) {
		switch (bytes[0]) {
			case B_LEFT_ARROW:
				if (Value() > 0)
					_Select(Value() - 1, true);
				return;
			case B_RIGHT_ARROW:
				if (Value() < CountSegments() - 1)
					_Select(Value() + 1, true);
				return;
		}
	}
	BControl::KeyDown(bytes, numBytes);
}


void
SegmentedControl::FrameResized(float width, float height)
{
	BControl::FrameResized(width, height);
	Invalidate();
}


BSize
SegmentedControl::MinSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(width, height));
}


BSize
SegmentedControl::MaxSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(width, height));
}


BSize
SegmentedControl::PreferredSize()
{
	float width;
	float height;
	GetPreferredSize(&width, &height);
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(),
		BSize(width, height));
}


void
SegmentedControl::GetPreferredSize(float* _width, float* _height)
{
	font_height fontHeight;
	GetFontHeight(&fontHeight);
	float contentHeight = ceilf(fontHeight.ascent + fontHeight.descent);
	for (size_t i = 0; i < fIcons.size(); i++) {
		if (fIcons[i] != NULL)
			contentHeight = std::max(contentHeight,
				fIcons[i]->Bounds().Height() + 1);
	}
	float spacing = ceilf(be_control_look->DefaultLabelSpacing());
	if (_width != NULL)
		*_width = ceilf(_SegmentWidth() * std::max(CountSegments(), (int32)1));
	if (_height != NULL)
		*_height = contentHeight + 2 * spacing + 4;
}


float
SegmentedControl::_SegmentWidth() const
{
	font_height fontHeight;
	GetFontHeight(&fontHeight);
	float textHeight = ceilf(fontHeight.ascent + fontHeight.descent);
	float spacing = ceilf(be_control_look->DefaultLabelSpacing());
	float widest = 0;
	for (size_t i = 0; i < fLabels.size(); i++) {
		// An icon gets the spacing a label gets above and below it.
		float width = fIcons[i] != NULL
			? fIcons[i]->Bounds().Width() + 1 + 2 * spacing + 4
			: StringWidth(fLabels[i].String()) + 2 * textHeight;
		widest = std::max(widest, width);
	}
	return ceilf(widest);
}


void
SegmentedControl::_Select(int32 index, bool invoke)
{
	if (index < 0 || index >= CountSegments() || index == Value())
		return;
	SetValue(index);
	if (invoke)
		Invoke();
}
