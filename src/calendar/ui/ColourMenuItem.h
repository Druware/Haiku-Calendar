/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef COLOUR_MENU_ITEM_H
#define COLOUR_MENU_ITEM_H


// A colour item of a menu: a swatch of CalCalendarStripeColour(colourIndex)
// before its label, an empty square for -1 (automatic). The sidebar's
// colour menu and the subscription dialog's colour field use it.


#include <MenuItem.h>


class ColourMenuItem : public BMenuItem {
public:
								ColourMenuItem(const char* label,
									int32 colourIndex, BMessage* message);

			int32				ColourIndex() const { return fColourIndex; }

protected:
	virtual	void				GetContentSize(float* width, float* height);
	virtual	void				DrawContent();

private:
			float				_Swatch() const;

			int32				fColourIndex;
};


#endif	// COLOUR_MENU_ITEM_H
