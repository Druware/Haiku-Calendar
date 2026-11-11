/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H


// The main window of the Calendar (window "main", title "Calendar",
// docs/design/calendar-app.md sections 2.1, 2.5 and 2.6, package CA-6):
// the menu bar, the toolbar (sidebar toggle, previous, next, Today, the
// period title, the Day/Week/Month/Year control, the new-event button, the
// search field), the sidebar and the view area side by side in a split
// view, and the status line.
//
// The date cursor. One CalDate, owned here. Switching the view keeps it;
// previous and next move it by one period of the view (CalStepPeriod);
// Today sets it to today in the display zone; the mini month and a view's
// kCalMsgShowDate set it. The view shown gets it with SetCursor, and the
// store is asked for the range the view then shows (GetVisibleRange).
//
// The views. The day, week, month and year views are made by the
// CalViewFactory of the context and hosted through the CalView interface
// (ViewInterface.h), one card of the view area each; a kind the factory
// gives no view for shows an empty area. The only calls beyond it are the
// day and week views' ScrollToNow on Today and Reload after a colour
// change. A view that needs to redraw when the events change listens to
// the store itself (CalEventStore::AddListener in SetContext); the window
// only invalidates the view shown on kCalMsgEventsChanged.
//
// Requests. The window writes nothing. What the views and the toolbar ask
// for that opens an event window or writes a file goes to the application
// messenger of the context: kCalMsgOpenEvent and kCalMsgDeleteEvent (with
// entry_ref "ref" added when the store holds the event), kCalMsgMoveEvent
// with commit true as it came (a move without commit only shows the target
// time in the status line, a cancelled one clears it) and kCalMsgNewEvent
// (Alt+N and "+" fill in the default range of section 2.6). Quit goes there
// as B_QUIT_REQUESTED, and closing the window sends kCalMsgMainWindowClosed
// after the settings were saved. kCalMsgStatusHint brings an outcome back
// to the status line, and so does a view's kCalMsgStatusNote.
//
// The calendars. Unticking a calendar in the sidebar hides its events
// through CalEventStore::SetHiddenSources, without a new query. The ticks
// and the colours are kept in the CalSettings of the context and in the
// source model (so that the views find the colour in CalSource).
//
// Settings. The frame, the view, the sidebar's visibility and width, the
// unticked calendars and the colours are read from the context's
// CalSettings when the window is built and written back, and saved to its
// directory, when it closes.
//
// Search (CA-10). The field kUiMainToolbarSearch exists and Alt+F focuses
// it; its message reaches _SearchRequested(), which CA-10 fills in, and a
// results view can be added as one more card of ViewCards().


#include <Messenger.h>
#include <String.h>
#include <Window.h>

#include "ViewInterface.h"
#include "model/CalEvent.h"
#include "model/CalTime.h"


class BButton;
class BCardLayout;
class BLocker;
class BMenu;
class BMenuItem;
class BMessageRunner;
class BSplitView;
class BStringView;
class BTextControl;
class CalNudgeSink;
class CalSettings;
class SegmentedControl;
class SidebarView;


// Makes the views of the window; main.cpp's makes the real ones, the tests
// a placeholder.
class CalViewFactory {
public:
	virtual						~CalViewFactory();

	// A new view of that kind with that name, or NULL for none.
	virtual	CalView*			CreateView(CalViewKind kind,
									const char* name) = 0;
};


enum {
	// To the application, once the window has saved the settings and is
	// about to close (no fields).
	kCalMsgMainWindowClosed		= 'CaMw',
	// To the window: string "text" for the status line (the outcome of a
	// write the window asked for; "" clears it).
	kCalMsgStatusHint			= 'CaSh'
};


struct MainWindowContext {
								MainWindowContext();

	CalContext*					calendar;	// store, zone, locale, clock and
											// sources; required (not owned)
	CalSettings*				settings;	// required (not owned)
	BLocker*					settingsLock;	// held around every use of
											// settings; NULL when only this
											// window uses them (not owned)
	BString						settingsDirectory;	// "": never saved
	CalViewFactory*				views;		// NULL: no views (not owned)
	CalNudgeSink*				sync;		// Sync now; NULL: disabled (not
											// owned)
	BMessenger					application;	// invalid: be_app_messenger
};


class MainWindow : public BWindow {
public:
								MainWindow(const MainWindowContext& context);
	virtual						~MainWindow();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);

	// The state, with the window locked.
			const CalDate&		Cursor() const { return fCursor; }
			CalViewKind			ViewKind() const { return fKind; }
			CalView*			ActiveView() const;
			CalView*			ViewFor(CalViewKind kind) const;
			bool				IsSidebarVisible() const;
			SidebarView*		Sidebar() const { return fSidebar; }
			bool				HasSelection() const { return fHasSelection; }
			const CalKey&		Selection() const { return fSelection; }
			BCardLayout*		ViewCards() const { return fViewCards; }

	// The actions of the menus and the toolbar, with the window locked.
			void				SetCursor(const CalDate& date);
			void				SetViewKind(CalViewKind kind);
			void				StepPeriod(int32 steps);
			void				GoToday();
			void				SetSidebarVisible(bool visible);
			void				SyncNow();

	// The day the display zone has now.
			CalDate				Today() const;
	// The range of a new event at the cursor (section 2.6, Alt+N): all-day
	// on the cursor's day in the month and year views; otherwise one hour,
	// from the next whole hour on today, from 09:00 on another day.
			void				NewEventRange(int64* start, int64* end,
									bool* allDay) const;
	// The status line's text for the last sync of the calendars shown.
	static	BString				SyncStatusText(int64 now, int64 lastSync);

private:
			void				_BuildMenus(BView** menuBar);
			BMenuItem*			_AddItem(BMenu* menu, const char* label,
									uint32 what, const char* name,
									char shortcut = 0, uint32 modifiers = 0);
			void				_BuildViews();
			void				_RestoreSettings();
			void				_SaveSettings();

			void				_CursorChanged();
			void				_UpdateRange();
			void				_UpdateToolbar();
			void				_UpdateMiniMonth();
			void				_UpdateMiniMonthDays();
			void				_UpdateStatus();
			void				_SetHint(const BString& hint);

			void				_ReloadSources();
			void				_UpdateHidden();
			void				_Toggled(const char* key, bool enabled);
			void				_ShowOnly(const char* key);
			void				_Colour(const char* key, int32 colourIndex);

			void				_OpenEvent(BMessage* message);
			void				_NewEvent();
			void				_MoveEvent(BMessage* message);
			void				_Selected(BMessage* message);
			void				_ForwardToApplication(BMessage* message);
			void				_AddRef(BMessage* message);

	// The search field's hook (CA-10).
			void				_SearchRequested();

			MainWindowContext	fContext;
			CalDate				fCursor;
			CalViewKind			fKind;
			CalView*			fViews[4];
			bool				fHasSelection;
			CalKey				fSelection;
			BString				fHint;
			bool				fSidebarVisible;

			BMenuItem*			fViewItems[4];
			BMenuItem*			fSidebarItem;
			BMenuItem*			fSyncItem;
			BButton*			fSidebarButton;
			BButton*			fPreviousButton;
			BButton*			fNextButton;
			BButton*			fTodayButton;
			BStringView*		fTitle;
			SegmentedControl*	fSegments;
			BButton*			fNewButton;
			BTextControl*		fSearch;
			BSplitView*			fSplit;
			SidebarView*		fSidebar;
			BView*				fViewArea;
			BCardLayout*		fViewCards;
			BStringView*		fStatus;
			BMessageRunner*		fPulse;
};


#endif	// MAIN_WINDOW_H
