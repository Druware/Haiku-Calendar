/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef YEAR_VIEW_H
#define YEAR_VIEW_H


// The year view (sections 2.4 and 6.4 of docs/design/calendar-app.md,
// package CA-8): the twelve months of the cursor's year as small grids,
// four columns by three rows, fewer columns when the view is narrow
// (CalLayoutYear; the content is then taller than the view and a vertical
// scroll bar targeting the view, if any, scrolls it). Each month has its
// name, the weekday initials and the numbers of its own days; today is in
// a filled circle, the date cursor's day has an outline and a day with at
// least one event of a shown calendar has a dot under its number. The
// view needs only a count per day (CalEventStore::CountsByDay) and draws
// no event.
//
// Input. A click on a day moves the date cursor there; a double click
// shows that day in the day view. The arrows move the cursor by a day or a
// week. There is no dragging. Requests are messages posted to the window
// (ViewInterface.h); the view writes nothing. Colours come from ui_color()
// and tint_color() only.
//
// As a replicant (docs/design/replicants.md; the archive constructor,
// desktop style) it shows the current year under a title row, over the
// Desktop: no background of its own, the desktop's text colour with a
// halo. It draws from the team's CalReplicantHost and moves on to the next
// year by itself. A click on a day asks the Calendar to show that day in
// the day view, on a month name that month, on the title the year. A 7 by
// 7 BDragger sits in the bottom right corner in both styles.


#include <Messenger.h>

#include "../ViewInterface.h"
#include "../layout/YearLayout.h"
#include "../model/CalTime.h"


class BMessageRunner;
class CalReplicantHost;


class YearView : public CalView {
public:
								YearView(const char* name);
	// A replicant (desktop style) from an archive of Archive().
								YearView(BMessage* archive);
	virtual						~YearView();

	// NULL for an archive that is not a YearView's or is of a newer
	// cal:version.
	static	BArchivable*		Instantiate(BMessage* archive);
	// Shallow whatever deep says, sized as a replicant (ui/CalReplicant.h).
	virtual	status_t			Archive(BMessage* into,
									bool deep = true) const;

	// The text colour of the desktop style (the Desktop's label colour,
	// read at attach and on B_WORKSPACE_ACTIVATED; tests set it).
			void				SetDesktopTextColour(rgb_color colour);

	// CalView
	virtual	void				SetContext(CalContext* context);
	virtual	void				SetCursor(const CalDate& date);
	virtual	void				GetVisibleRange(int64* fromUtc,
									int64* toUtc) const;
	// The year view shows no event; the selection is kept for the other
	// views only.
	virtual	void				SelectEvent(const CalKey* key);
	// Rows, one per line:
	//   year <yyyy> columns <n> rows <n> height <h> cursor <date>
	//     today <date>
	//   month <m> <x> <y> <w> <h>
	//   dot <date> <x> <y> <w> <h>		(the day's cell)
	//   cursor <date> <x> <y> <w> <h>
	// The view draws no event, so it has no event rows.
	virtual	BString				DescribeForTest() const;

			const CalDate&		Cursor() const { return fCursor; }

	// BView
	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				DoLayout();
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
			void				_Init();
			float				_TitleHeight() const;
			void				_DesktopClick(BPoint where);
			void				_FollowToday();
			void				_Label(const char* text, BPoint where,
									rgb_color colour);
			void				_LabelCentred(const BFont& font,
									BString text, BRect frame,
									float fontHeight, float ascent,
									rgb_color colour);
			void				_StartListening();
			void				_StopListening();
			void				_Reload();
			float				_FontHeight(float* ascent = NULL) const;
			void				_EnsureLayout() const;
			void				_UpdateScrollBar();
			CalDate				_Today() const;
			void				_PostShowDate(const CalDate& date,
									int32 view);
			void				_MoveCursorBy(int32 days);
			void				_DrawMonth(const CalMiniMonthLayout& month,
									float fontHeight, float ascent);

			CalContext*			fContext;
			CalReplicantHost*	fHost;			// desktop style only
			rgb_color			fDesktopText;
			CalDate				fCursor;
			bool				fListening;
			BMessenger			fListener;
			BMessageRunner*		fTicker;
			CalDate				fShownToday;

			CalDaySet			fEventDays;

	mutable	CalYearLayout		fLayout;
	mutable	bool				fLayoutValid;
	mutable	float				fLayoutWidth;
	mutable	float				fLayoutFontSize;
	mutable	CalDate				fLayoutToday;

			BPoint				fLastClickPoint;
			CalDate				fLastClickDate;
};


#endif	// YEAR_VIEW_H
