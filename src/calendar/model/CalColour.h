/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_COLOUR_H
#define CAL_COLOUR_H


// The colours of the calendars (section 2.7 of docs/design/calendar-app.md),
// the one rule of the whole application: the sidebar, the views and the
// event window all draw a calendar with these. A formula, not a table: the
// palette has kCalColourCount hues, index i is the hue 360 * i /
// kCalColourCount, and a calendar without a chosen index gets the one of
// a stable hash of its key. A calendar's colour is saturation 0.55 at
// value 0.85 (fills), 0.70 at 0.60 (stripes and dots). A chip or bar is
// filled with its fill colour tinted for the page (a light tint on a light
// page, a darker one on a dark page: brightness below 100), and its text
// is the document text when that differs in brightness from the fill by at
// least 100, else the fill's darkest or lightest tint (the contrast
// check). Pure functions of their arguments, inline, so that every program
// and test runner can use them without an object file.


#include <math.h>

#include <algorithm>

#include <GraphicsDefs.h>
#include <InterfaceDefs.h>
#include <SupportDefs.h>


// The size of the palette: twelve hues (the design's sketch had eight;
// CalSettings, the views and their tests were built on twelve, and twelve
// keeps more calendars apart). CalSettings accepts the indices
// 0 .. kCalColourCount - 1.
static const int32 kCalColourCount = 12;


// hue in degrees (any value, taken modulo 360), saturation and value 0 .. 1.
inline rgb_color
CalHsvColour(float hue, float saturation, float value)
{
	hue = fmodf(hue, 360.0f);
	if (hue < 0)
		hue += 360.0f;
	saturation = std::max(0.0f, std::min(saturation, 1.0f));
	value = std::max(0.0f, std::min(value, 1.0f));
	float chroma = value * saturation;
	float sector = hue / 60.0f;
	float second = chroma * (1 - fabsf(fmodf(sector, 2.0f) - 1));
	float red = 0;
	float green = 0;
	float blue = 0;
	switch ((int)sector) {
		case 0:
			red = chroma;
			green = second;
			break;
		case 1:
			red = second;
			green = chroma;
			break;
		case 2:
			green = chroma;
			blue = second;
			break;
		case 3:
			green = second;
			blue = chroma;
			break;
		case 4:
			red = second;
			blue = chroma;
			break;
		default:
			red = chroma;
			blue = second;
			break;
	}
	float minimum = value - chroma;
	rgb_color colour;
	colour.red = (uint8)roundf((red + minimum) * 255);
	colour.green = (uint8)roundf((green + minimum) * 255);
	colour.blue = (uint8)roundf((blue + minimum) * 255);
	colour.alpha = 255;
	return colour;
}


// The hue of a colour index; indices outside the palette wrap.
inline float
CalColourHue(int32 colourIndex)
{
	int32 index = colourIndex % kCalColourCount;
	if (index < 0)
		index += kCalColourCount;
	return 360.0f * index / kCalColourCount;
}


// The automatic colour index of a calendar key: 32 bit FNV-1a of its bytes
// modulo kCalColourCount, the same on every machine and in every version.
inline int32
CalDefaultColourIndex(const char* key)
{
	uint32 hash = 2166136261u;
	if (key != NULL) {
		for (const uint8* byte = (const uint8*)key; *byte != 0; byte++) {
			hash ^= *byte;
			hash *= 16777619u;
		}
	}
	return (int32)(hash % (uint32)kCalColourCount);
}


// The index in effect: the chosen one (0 .. kCalColourCount - 1), or the
// automatic one of the key when none is chosen (a negative chosen index,
// as CalSource::colourIndex has it).
inline int32
CalColourIndex(const char* key, int32 chosenIndex)
{
	return chosenIndex >= 0 ? chosenIndex : CalDefaultColourIndex(key);
}


// Perceived brightness, 0 .. 255.
inline int32
CalBrightness(rgb_color colour)
{
	return (colour.red * 299 + colour.green * 587 + colour.blue * 114)
		/ 1000;
}


// Whether a background counts as dark: brightness below 100.
inline bool
CalIsDark(rgb_color background)
{
	return CalBrightness(background) < 100;
}


inline rgb_color
CalCalendarFillColour(int32 colourIndex)
{
	return CalHsvColour(CalColourHue(colourIndex), 0.55f, 0.85f);
}


inline rgb_color
CalCalendarStripeColour(int32 colourIndex)
{
	return CalHsvColour(CalColourHue(colourIndex), 0.70f, 0.60f);
}


// The fill of a chip or bar of a calendar colour on a page: a light tint
// on a light page, a darker one on a dark page.
inline rgb_color
CalChipFillColour(rgb_color base, rgb_color page)
{
	if (CalIsDark(page))
		return tint_color(base, B_DARKEN_3_TINT);
	return tint_color(base, B_LIGHTEN_1_TINT);
}


// The text on a fill: text when it stands out (a brightness difference of
// at least 100), else the fill's darkest or lightest tint.
inline rgb_color
CalChipTextColour(rgb_color fill, rgb_color text)
{
	int32 difference = CalBrightness(text) - CalBrightness(fill);
	if (difference >= 100 || difference <= -100)
		return text;
	return tint_color(fill, CalBrightness(fill) > 127 ? B_DARKEN_MAX_TINT
		: B_LIGHTEN_MAX_TINT);
}


#endif	// CAL_COLOUR_H
