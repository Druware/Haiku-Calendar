/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "CalReplicant.h"

#include <math.h>

#include <AboutWindow.h>
#include <Catalog.h>
#include <Dragger.h>
#include <Font.h>
#include <InterfaceDefs.h>

#include <HaikuCalendar/BuildConfig.h>

#include "../layout/YearLayout.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Replicant"


namespace {


float
font_height_of(const BView* view)
{
	font_height height;
	view->GetFontHeight(&height);
	return ceilf(height.ascent + height.descent + height.leading);
}


BDragger*
find_dragger(BView* view)
{
	for (int32 i = 0; BView* child = view->ChildAt(i); i++) {
		if (BDragger* dragger = dynamic_cast<BDragger*>(child))
			return dragger;
	}
	return NULL;
}


}	// namespace


BSize
CalReplicantSize(CalViewKind kind, const BView* view)
{
	float fontHeight = font_height_of(view);
	float title = CalReplicantTitleHeight(fontHeight);
	if (kind == CAL_VIEW_YEAR) {
		// YearView::PreferredSize: CalLayoutYear's four columns exactly.
		float gap = ceilf(fontHeight);
		return BSize(kCalYearMaxColumns * CalMiniMonthPreferredWidth(
				fontHeight) + (kCalYearMaxColumns + 1) * gap,
			3 * (CalMiniMonthPreferredHeight(fontHeight) + gap) + gap
				+ title);
	}
	if (kind == CAL_VIEW_DAY)
		return BSize(ceilf(22 * fontHeight), ceilf(26 * fontHeight));
	if (kind == CAL_VIEW_WEEK)
		return BSize(ceilf(52 * fontHeight), ceilf(26 * fontHeight));
	return BSize(ceilf(30 * fontHeight), ceilf(22 * fontHeight));
}


float
CalReplicantTitleHeight(float fontHeight)
{
	return ceilf(fontHeight * 1.6f);
}


status_t
CalReplicantArchive(const BView* view, BMessage* into, CalViewKind kind)
{
	// Shallow also when the shelf asks for a deep archive (section 3.1).
	status_t status = view->BView::Archive(into, false);
	if (status == B_OK)
		status = into->AddString("add_on", kCalCalendarSignature);
	if (status == B_OK)
		status = into->AddInt32(kCalFieldReplicantVersion,
			kCalReplicantVersion);
	if (status == B_OK)
		status = into->AddInt32(kCalFieldReplicantView, kind);
	if (status == B_OK) {
		BRect frame = view->Frame();
		BSize size = CalReplicantSize(kind, view);
		frame.right = frame.left + size.width - 1;
		frame.bottom = frame.top + size.height - 1;
		status = into->ReplaceRect("_frame", frame);
	}
	return status;
}


bool
CalReplicantValid(BMessage* archive, const char* className)
{
	if (!validate_instantiation(archive, className))
		return false;
	return archive->GetInt32(kCalFieldReplicantVersion, 1)
		<= kCalReplicantVersion;
}


void
CalAddDragger(BView* view)
{
	BRect bounds = view->Bounds();
	BRect frame(0, 0, kCalDraggerSize - 1, kCalDraggerSize - 1);
	frame.OffsetTo(bounds.right - kCalDraggerSize + 1,
		bounds.bottom - kCalDraggerSize + 1);
	view->AddChild(new BDragger(frame, view,
		B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM));
}


void
CalPlaceDragger(BView* view)
{
	BDragger* dragger = find_dragger(view);
	if (dragger == NULL)
		return;
	BRect bounds = view->Bounds();
	dragger->MoveTo(bounds.right - kCalDraggerSize + 1,
		bounds.bottom - kCalDraggerSize + 1);
}


void
CalSetTransparent(BView* view)
{
	view->SetViewColor(B_TRANSPARENT_COLOR);
	view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
	for (int32 i = 0; BView* child = view->ChildAt(i); i++)
		CalSetTransparent(child);
}


rgb_color
CalDesktopTextColour(const BView* view)
{
	if (view->Parent() != NULL)
		return view->Parent()->HighColor();
	return ui_color(B_PANEL_TEXT_COLOR);
}


void
CalSetAlphaMode(BView* view)
{
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
}


// Tracker's recipe for desktop labels (kits/tracker/TextWidget.cpp).
void
CalDrawLabel(BView* view, const char* text, BPoint where, rgb_color colour)
{
	view->PushState();
	CalSetAlphaMode(view);
	BFont font;
	view->GetFont(&font);
	BFont halo(font);
	if (colour.IsDark()) {
		rgb_color glow = ui_color(B_SHINE_COLOR);
		halo.SetFalseBoldWidth(2.0f);
		view->SetFont(&halo, B_FONT_FALSE_BOLD_WIDTH);
		glow.alpha = 30;
		view->SetHighColor(glow);
		view->DrawString(text, where);
		halo.SetFalseBoldWidth(1.0f);
		view->SetFont(&halo, B_FONT_FALSE_BOLD_WIDTH);
		glow.alpha = 65;
		view->SetHighColor(glow);
		view->DrawString(text, where);
	} else {
		view->SetHighColor(make_color(0, 0, 0, 200));
		view->DrawString(text, where + BPoint(1, 1));
		halo.SetFalseBoldWidth(1.0f);
		view->SetFont(&halo, B_FONT_FALSE_BOLD_WIDTH);
		view->SetHighColor(make_color(0, 0, 0, 30));
		view->DrawString(text, where);
	}
	view->SetFont(&font, B_FONT_FALSE_BOLD_WIDTH);
	view->SetHighColor(colour);
	view->DrawString(text, where);
	view->PopState();
}


void
CalShowAbout()
{
	BAboutWindow* window = new BAboutWindow(B_TRANSLATE("Calendar"),
		kCalCalendarSignature);
	window->SetVersion(kCalVersionString);
	window->AddDescription(B_TRANSLATE("A calendar for Haiku: your events "
		"by day, week, month and year, also on the Desktop."));
	window->AddCopyright(2026, "Druware");
	window->AddText(B_TRANSLATE("Distributed under the terms of the MIT "
		"License."));
	window->Show();
}
