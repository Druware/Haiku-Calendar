/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_REPLICANT_H
#define CAL_REPLICANT_H


// What the views share as replicants (docs/design/replicants.md sections
// 3.1 and 4): the archive, the dragger, the transparent flags, the halo
// labels and the About window.
//
// The archive. class (BArchivable), add_on (kCalCalendarSignature),
// BView::Archive's fields written shallow whatever deep says (the children
// are not archivable; the dragger is made again), _frame sized to the
// replicant size of the kind, cal:version 1 and cal:view (CalViewKind).
// A replicant shows now: no cursor, selection or scroll is kept.


#include <GraphicsDefs.h>
#include <Message.h>
#include <Size.h>
#include <View.h>

#include "../ViewInterface.h"


static const char* const kCalFieldReplicantVersion = "cal:version";	// int32
static const char* const kCalFieldReplicantView = "cal:view";		// int32
static const int32 kCalReplicantVersion = 1;
// The side of the dragger in a view's bottom right corner.
static const float kCalDraggerSize = 7;


// The replicant size of a kind at the view's font (D7): the day 22 by 26
// font heights, the week 52 by 26, the month 30 by 22, the year its four
// months by three as the year view prefers them (month and year with the
// title row).
BSize			CalReplicantSize(CalViewKind kind, const BView* view);
// The title row of the desktop style.
float			CalReplicantTitleHeight(float fontHeight);

// BView::Archive(into, false) plus the fields above.
status_t		CalReplicantArchive(const BView* view, BMessage* into,
					CalViewKind kind);
// validate_instantiation of className and a cal:version this code knows
// (missing means 1).
bool			CalReplicantValid(BMessage* archive, const char* className);

// A 7 by 7 BDragger in the bottom right corner of view, and its place
// again after a resize (a layout view's children do not follow it).
void			CalAddDragger(BView* view);
void			CalPlaceDragger(BView* view);

// No background of its own, on view and every child below it: the view
// colour B_TRANSPARENT_COLOR and the flag B_TRANSPARENT_BACKGROUND.
void			CalSetTransparent(BView* view);

// The colour of the desktop's own labels: the parent's high colour (as
// Tracker sets it), else the panel text colour.
rgb_color		CalDesktopTextColour(const BView* view);

// Sets the B_OP_ALPHA mode the desktop style draws translucent marks with
// (B_PIXEL_ALPHA, B_ALPHA_OVERLAY: B_ALPHA_COMPOSITE comes out opaque on
// the Desktop).
void			CalSetAlphaMode(BView* view);

// text at where in colour (its alpha honoured) with Tracker's halo for
// desktop labels: a light glow around dark text, a dark shadow under light
// text. Leaves the view's state as it was.
void			CalDrawLabel(BView* view, const char* text, BPoint where,
					rgb_color colour);

// The Calendar's About window (the dragger's "About" item).
void			CalShowAbout();


#endif	// CAL_REPLICANT_H
