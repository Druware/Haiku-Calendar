/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MONTH_VIEW_H
#define MONTH_VIEW_H


// The month view (sections 2.3, 4.6 and 6.3 of docs/design/calendar-app.md,
// package CA-8): the weekday names, then five or six week rows of seven day
// cells laid out by CalLayoutMonth. Days outside the month are dimmed,
// today's number sits in a filled circle, the date cursor's cell has an
// outline. In each cell the spanning events are bars over their days (a
// bar that continues into the next or from the previous week has a flat
// end and a stub), then the day's timed events as rows (a dot, the start
// time, the title); what does not fit is a "N more" row.
//
// Input. A click on an event selects it; on a "N more" row it shows that
// day in the day view; elsewhere in a cell it clears the selection and
// moves the date cursor there. A double click on an event opens it, on
// empty space of a cell it asks for a new all-day event on that day. A
// press on an event and a move of more than 4 pixels picks it up whole;
// dropped on another day it moves by whole days, keeping its time of day
// and duration (CalMove::MoveByDays). The ghost is reported with
// kCalMsgMoveEvent, commit false, as the target day changes; the drop with
// commit true; Escape cancels (a last commit false with the original
// times). A view-only event (a series member, D5) refuses to lift.
// Keyboard: the arrows move the cursor by a day or a week, Tab and
// Shift+Tab select the next and the previous event of the grid in time
// order, Return opens the selected event, Delete asks to move it to the
// Trash, Escape cancels a drag or clears the selection.
//
// The view writes nothing: every request is a message posted to its
// window (ViewInterface.h), which forwards writes to CalEventWriter. It
// listens to the store (kCalMsgEventsChanged) while attached and reads the
// events of the grid from it. Colours come from ui_color() and
// tint_color() only.


#include <vector>

#include <Messenger.h>

#include "../ViewInterface.h"
#include "../layout/MonthLayout.h"
#include "../model/CalEvent.h"
#include "../model/CalMove.h"
#include "../model/CalTime.h"


class BMessageRunner;


class MonthView : public CalView {
public:
	// Requests of the month view that ViewInterface.h does not have yet;
	// posted to the window like the kCalMsg* ones.
	enum {
		kMsgDeleteEvent		= 'CaMd',	// key: move the event to the Trash
		kMsgStatusNote		= 'CaMn'	// kFieldNote: a note for the
										// status line
	};
	static constexpr const char* kFieldNote = "note";	// string

								MonthView(const char* name);
	virtual						~MonthView();

	// CalView
	virtual	void				SetContext(CalContext* context);
	virtual	void				SetCursor(const CalDate& date);
	virtual	void				GetVisibleRange(int64* fromUtc,
									int64* toUtc) const;
	virtual	void				SelectEvent(const CalKey* key);
	// Rows, one per line:
	//   month <yyyy-mm> weeks <n> first <date> cursor <date> today <date>
	//   grid <x> <y> <w> <h> number <h> row <h>
	//   event <uid> <local start> <local end> <x> <y> <w> <h> <flags>
	//   more <date> <count> <x> <y> <w> <h>
	//   selected <uid>
	//   ghost <uid> <local start> <local end> <first day> <last day>
	// An event row is one drawn bar part or timed row; its times are
	// yyyy-mm-ddThh:mm in the view's zone for a timed event and the dates
	// yyyy-mm-dd (end exclusive) for an all-day one. Flags: bar or timed,
	// then any of before, after (continues), cancelled, tentative, dirty,
	// error, repeat, viewonly, selected, rid=<recurrence id>.
	virtual	BString				DescribeForTest() const;

			const CalDate&		Cursor() const { return fCursor; }

	// BView
	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	BSize				MinSize();
	virtual	BSize				PreferredSize();

private:
			struct Metrics {
				float			fontHeight;
				float			ascent;
				float			headerHeight;	// the weekday names
				float			numberHeight;
				float			rowHeight;
			};

			void				_StartListening();
			void				_StopListening();
			void				_Reload();
			void				_GridDays(CalDate* first, int32* weeks)
									const;
			Metrics				_Metrics() const;
			void				_EnsureLayout() const;
			CalDate				_Today() const;
			int32				_FindEvent(const CalKey& key) const;
			bool				_IsSelected(const CalEvent& event) const;

			void				_Post(BMessage* message);
			void				_PostKey(uint32 what, const CalKey& key);
			void				_PostShowDate(const CalDate& date,
									int32 view);
			void				_PostSelection(const CalKey* key);
			void				_PostNote(const char* text);
			void				_PostMove(const CalMoveTimes& times,
									bool commit);
			void				_MoveCursorBy(int32 days);
			void				_SelectNext(bool backwards);

			void				_UpdateDrag(BPoint where);
			void				_CancelDrag(bool report);
			void				_EndPress();
			CalDate				_DateNear(BPoint where) const;

			void				_DrawHeader(const Metrics& metrics);
			void				_DrawCell(const CalMonthCell& cell,
									const CalDate& today,
									const Metrics& metrics);
			void				_DrawItem(const CalMonthItem& item,
									const Metrics& metrics);
			void				_DrawMarks(const CalEvent& event,
									BRect frame, rgb_color text,
									float* right);
			void				_DrawGhost();

			CalContext*			fContext;
			CalDate				fCursor;
			bool				fListening;
			BMessenger			fListener;
			BMessageRunner*		fTicker;
			CalDate				fShownToday;

			// The events of the grid as the store gave them, and the same as
			// the layout takes them (same indices).
			std::vector<CalEvent> fEvents;
			std::vector<CalLayoutEvent> fLayoutEvents;

			// The layout, made again when the bounds, the font, the month
			// or the events change.
	mutable	CalMonthLayout		fLayout;
	mutable	bool				fLayoutValid;
	mutable	BRect				fLayoutBounds;
	mutable	float				fLayoutFontSize;

			bool				fHasSelection;
			CalKey				fSelected;

			// The last click, so that the second click of a double click
			// that moved the cursor into another month still names the day
			// of the first.
			BPoint				fLastClickPoint;
			CalDate				fLastClickDate;

			// A press on an event, and the drag it may become.
			bool				fPressed;
			bool				fDragging;
			bool				fDragRefused;
			BPoint				fPressPoint;
			CalDate				fPressDate;
			CalKey				fDragKey;
			CalMoveTimes		fDragOriginal;
			bool				fGhostValid;
			int32				fGhostDays;
			CalMoveTimes		fGhost;
};


#endif	// MONTH_VIEW_H
