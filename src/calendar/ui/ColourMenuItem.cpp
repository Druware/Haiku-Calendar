/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "ColourMenuItem.h"

#include <math.h>

#include <Menu.h>

#include "../model/CalColour.h"


ColourMenuItem::ColourMenuItem(const char* label, int32 colourIndex,
	BMessage* message)
	:
	BMenuItem(label, message),
	fColourIndex(colourIndex)
{
}


void
ColourMenuItem::GetContentSize(float* width, float* height)
{
	BMenuItem::GetContentSize(width, height);
	*width += _Swatch() * 1.5f;
}


void
ColourMenuItem::DrawContent()
{
	BMenu* menu = Menu();
	BPoint location = ContentLocation();
	float side = _Swatch();
	font_height fontHeight;
	menu->GetFontHeight(&fontHeight);
	float top = location.y + floorf((fontHeight.ascent
		+ fontHeight.descent - side) / 2);
	rgb_color saved = menu->HighColor();
	if (fColourIndex >= 0) {
		menu->SetHighColor(CalCalendarStripeColour(fColourIndex));
		menu->FillRect(BRect(location.x, top, location.x + side - 1,
			top + side - 1));
	} else {
		menu->SetHighColor(saved);
		menu->StrokeRect(BRect(location.x, top, location.x + side - 1,
			top + side - 1));
	}
	menu->SetHighColor(saved);
	menu->MovePenTo(location.x + floorf(side * 1.5f), location.y);
	BMenuItem::DrawContent();
}


float
ColourMenuItem::_Swatch() const
{
	font_height fontHeight;
	be_plain_font->GetHeight(&fontHeight);
	return ceilf((fontHeight.ascent + fontHeight.descent) * 0.8f);
}
