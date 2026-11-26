/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef EVENT_WINDOW_H
#define EVENT_WINDOW_H


// The event window (window "event"), one per event being edited, and the
// handler that does its file work on the cal:io looper
// (docs/design/calendar-app.md sections 4.1 to 4.5, package CA-9).
//
// EventWindow shows one event file or the draft of a new event. It never
// reads or writes a file itself: every load, save, create, delete and
// check is a request to a CalEventIo, which runs on the cal:io looper and
// replies to the window. Nothing is written until Save (or Delete, after
// the confirmation). A successful write closes the window; a failed one
// shows its error in red under the fields and keeps the draft.
//
// View-only events (PIM:readonly: series occurrences, exceptions and
// masters) show every field disabled and the note of section 4.1; Save and
// Delete are disabled. An event of a synced calendar keeps its calendar; an
// event of a local calendar (no PIM:* identity) may move to another one.
//
// Stale edits. The window keeps the version (PIM:href, PIM:hash, node) and
// the content it loaded. A save refused with B_MISMATCHED_VALUES (a pull
// replaced the file since) and a live batch of the store after which the
// file reads differently both show the bar "This event was changed on the
// server" with Reload (re-read the file, drop the draft) and Keep my
// version (re-read the file's version, keep the draft, so that the next
// Save is a checked edit on top of it). Nothing overwrites a newer file
// without that choice. A change that leaves the content as the window
// loaded it (the daemon only updated the sync attributes after pushing) is
// taken silently, and so is a new content while the draft is unchanged.
//
// To the application messenger (be_app_messenger unless set) the window
// posts kEventWindowMsgCalendarUsed after a create and
// kEventWindowMsgDeleteConfirmed after the delete question was answered
// with a delete, so that the application keeps the default calendar and
// the "ask before deleting" choice (CalSettings).
//
// ImportWindow (window "import", package CA-12, section 5.5) previews the
// events of a calendar file from outside the calendar root, read only, and
// "Add to calendar" writes every event that can be added into the calendar
// of its menu as a new event (CalImport). It reads the file and writes the
// events through the same CalEventIo, so every added event is a create on
// the undo stack and is followed by the sync nudge.


#include <functional>
#include <vector>

#include <Entry.h>
#include <Handler.h>
#include <Messenger.h>
#include <Node.h>
#include <String.h>
#include <Window.h>

#include <HaikuCalendar/ICalendar.h>
#include <HaikuCalendar/PimFiles.h>

#include "../model/CalEventDraft.h"
#include "../model/CalEventWriter.h"
#include "../model/CalImport.h"
#include "../model/CalSources.h"


class BButton;
class BCheckBox;
class BMenuField;
class BMessageRunner;
class BPopUpMenu;
class BStringView;
class BTextControl;
class BTextView;
class BListView;
class CalClock;
class CalEventStore;
class CalLocale;
class CalSyncNudge;
class CalUndoStack;
class CalZone;


// #pragma mark - CalEventIo


// Requests to CalEventIo and its replies. Every request is answered with
// one reply to the message's reply target.
enum {
	// ref; int32 "purpose" (echoed) -> kCalIoLoaded
	kCalIoLoad			= 'CiLd',
	// ref, the base version and content, the draft, optional calendar (a
	// move of a local event) -> kCalIoWritten
	kCalIoSave			= 'CiSv',
	// calendar, the draft -> kCalIoWritten
	kCalIoCreate		= 'CiCr',
	// ref -> kCalIoWritten
	kCalIoDelete		= 'CiDl',
	// ref, the base version and content -> kCalIoChecked
	kCalIoCheck			= 'CiCk',
	// The sync nudge's timer (the handler's own).
	kCalIoPulse			= 'CiPu',
	// ref -> kCalIoFileRead
	kCalIoReadFile		= 'CiRf',
	// content (the file's text), int32 "index" (the items to add, any
	// number), calendar -> kCalIoImported
	kCalIoImport		= 'CiIm',

	// status; on B_OK the loaded fields (see CalEventIo::AddLoaded)
	kCalIoLoaded		= 'CiLr',
	// status, error, kind, ref; on B_MISMATCHED_VALUES the loaded fields
	// of the file as it is now
	kCalIoWritten		= 'CiWr',
	// bool "changed" (the version differs); when changed, bool
	// "same_content" and the loaded fields
	kCalIoChecked		= 'CiCh',
	// status; on B_OK content
	kCalIoFileRead		= 'CiFr',
	// status, error (of the item that failed), int32 "index" and ref
	// "ref" for every item added (in order; also before a failure)
	kCalIoImported		= 'CiId'
};


// Fields of the messages above.
static const char* const kCalIoFieldStatus = "status";			// int32
static const char* const kCalIoFieldError = "error";			// string
static const char* const kCalIoFieldRef = "ref";				// entry_ref
static const char* const kCalIoFieldPurpose = "purpose";		// int32
static const char* const kCalIoFieldKind = "kind";				// int32
static const char* const kCalIoFieldChanged = "changed";		// bool
static const char* const kCalIoFieldSameContent = "same_content";	// bool
static const char* const kCalIoFieldContent = "content";		// string
static const char* const kCalIoFieldCalendarName = "calendar_name";
static const char* const kCalIoFieldCalendarKey = "calendar_key";
static const char* const kCalIoFieldCalendarPath = "calendar_path";
static const char* const kCalIoFieldIndex = "index";			// int32


// The file work of the event windows. Add it to the cal:io looper (the
// writer is used on that looper only). zone is the writer's (the drafts of
// the requests are read with it). nudge and undo may be NULL; nothing is
// owned. After every successful write the result is recorded in
// undo and nudge->Wrote() is called; a folded nudge is sent by Pulse() on
// a one-shot timer of this handler. clock gives the DTSTAMP of imported
// events (the writer's own clock); NULL is the system's clock.
class CalEventIo : public BHandler {
public:
								CalEventIo(CalEventWriter& writer,
									const CalZone& zone,
									CalSyncNudge* nudge = NULL,
									CalUndoStack* undo = NULL,
									const CalClock* clock = NULL);
	virtual						~CalEventIo();

	virtual	void				MessageReceived(BMessage* message);

	// The fields of a loaded event in a message, and back: "content"
	// (CalICalendar::Write of the parsed file), the version, the sync
	// attributes the window shows, "calendar_name" and "ref".
	static	void				AddLoaded(BMessage* message,
									const CalLoadedEvent& loaded,
									const BString& content,
									const entry_ref& ref);
	static	void				AddVersion(BMessage* message,
									const CalPimEventVersion& version);
	static	CalPimEventVersion	GetVersion(const BMessage* message);
	static	void				GetSync(const BMessage* message,
									CalPimSyncAttributes* sync);
	// The draft's fields; the times as GetTimes gives them (the draft must
	// be valid). GetDraft makes a draft whose times are exactly those.
	static	status_t			AddDraft(BMessage* message,
									const CalEventDraft& draft,
									const CalZone& zone);
	static	status_t			GetDraft(const BMessage* message,
									const CalZone& zone,
									CalEventDraft* draft);

private:
			void				_Load(BMessage* message);
			void				_Save(BMessage* message);
			void				_Create(BMessage* message);
			void				_Delete(BMessage* message);
			void				_Check(BMessage* message);
			void				_ReadFile(BMessage* message);
			void				_Import(BMessage* message);
			void				_Pulse();
			void				_Wrote(const CalWriteResult& result);
			void				_SchedulePulse(int64 seconds);
			status_t			_LoadText(const entry_ref& ref,
									CalLoadedEvent* loaded,
									BString* content, BString* error);

			CalEventWriter&		fWriter;
			const CalZone&		fZone;
			CalSyncNudge*		fNudge;
			CalUndoStack*		fUndo;
			const CalClock*		fClock;
			BMessageRunner*		fPulseRunner;
};


// #pragma mark - Field helpers


// The text of a date field (the locale's short date) and of a time field
// (its short time).
BString				CalFormatDateField(const CalLocale& locale,
						const CalDate& date);
BString				CalFormatTimeField(const CalLocale& locale, int32 hour,
						int32 minute);

// A date typed as the locale's short format writes it (its order of day,
// month and year, any separators), or as yyyy-mm-dd. A year of one or two
// digits is taken in the century that puts it nearest to reference's year.
// Only digits and separators: false for anything else or a day that does
// not exist.
bool				CalParseDateField(const CalLocale& locale,
						const char* text, const CalDate& reference,
						CalDate* date);
// A time as "13:05", "13.05", "1305", "13", or with the locale's (or the
// English) AM/PM marker, "1:05 PM", "1 pm". False for anything else.
bool				CalParseTimeField(const CalLocale& locale,
						const char* text, int32* hour, int32* minute);

// The repeat line of the event window from an RRULE value: "Repeats every
// day", "Repeats every 2 weeks on Monday, Wednesday", ...; "Repeats" for a
// rule it cannot describe (or an empty one).
BString				CalDescribeRepeat(const CalLocale& locale,
						const char* rrule);

// The text the window shows for a validation problem ("" for
// CAL_DRAFT_VALID).
BString				CalDraftProblemText(CalDraftProblem problem);


// #pragma mark - EventWindow


// Posted to the application messenger.
enum {
	// string "key": the calendar a new event was created in (the default
	// for the next new event).
	kEventWindowMsgCalendarUsed		= 'EwCu',
	// bool "ask_again": a delete was confirmed; false when the user chose
	// not to be asked again.
	kEventWindowMsgDeleteConfirmed	= 'EwDc',
	// From ImportWindow, after its events were added: int32 "count", the
	// first added event's int64 kCalFieldStart and bool kCalFieldAllDay
	// (ViewInterface.h), string "calendar" (its calendar's name).
	kImportWindowMsgImported		= 'IwIm'
};


// The questions the window asks; the answer is the index of the button.
enum EventAlertKind {
	// Closing with a changed draft: 0 Keep editing, 1 Discard.
	kEventAlertDiscard = 0,
	// Deleting: 0 Cancel, 1 Move to Trash and do not ask again, 2 Move to
	// Trash.
	kEventAlertDelete
};


// What the window needs; non-owning pointers to objects that outlive it.
struct EventWindowContext {
								EventWindowContext();

	const CalZone*				zone;
	const CalLocale*			locale;
	CalSourceModel*				sources;		// the calendars
	CalEventStore*				store;			// may be NULL: no live
												// check
	BMessenger					io;				// a CalEventIo
	BMessenger					application;	// invalid: be_app_messenger
	BString						defaultCalendar;	// a key, or ""
	bool						confirmDeletes;
	bool						accountCalendars;	// false: local files only, the
												// calendar menus are hidden
};


enum EventWindowState {
	kEventWindowLoading = 0,		// waiting for the file
	kEventWindowReady,
	kEventWindowBusy,				// a write is under way
	kEventWindowFailed				// the file could not be loaded
};


class EventWindow : public BWindow {
public:
	typedef std::function<int32(EventAlertKind kind, const BString& text)>
		AlertFunction;

	// The event of the file at ref (loaded through context.io).
								EventWindow(const EventWindowContext& context,
									BRect frame, const entry_ref& ref);
	// A new event at [start, end) (UTC; all-day: UTC midnights, end
	// exclusive) in context.defaultCalendar or the first enabled calendar.
								EventWindow(const EventWindowContext& context,
									BRect frame, int64 start, int64 end,
									bool allDay);
	virtual						~EventWindow();

	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);

	// For tests (lock the window first). The default alert is a BAlert.
			void				SetAlertFunction(AlertFunction function);

			EventWindowState	State() const { return fState; }
			bool				IsNew() const { return fIsNew; }
			bool				IsViewOnly() const { return fViewOnly; }
			bool				IsStale() const { return fStale; }
			const entry_ref&	Ref() const { return fRef; }
	// The draft the fields describe now.
			CalEventDraft		CurrentDraft() const;
			bool				HasChanges() const;

private:
			void				_Build();
			void				_BuildCalendarMenu();
			void				_BuildAlertMenu(int32 minutes);
			void				_StartLoad(int32 purpose);
			void				_Loaded(BMessage* reply);
			void				_Adopt(const BMessage* reply,
									bool keepDraft);
			void				_ShowDraft();
			void				_UpdateControls();
			void				_UpdateNote();
			void				_UpdateInfo();
			void				_UpdateTimeFields();
			void				_UpdateTitle();
			void				_SetError(const BString& text);
			void				_SetStale(bool stale);
			const CalSource*	_ChosenCalendar() const;
			bool				_FindSourceOfRef(CalSource* source) const;

			void				_Save();
			void				_Delete();
			void				_Written(BMessage* reply);
			void				_Check();
			void				_Checked(BMessage* reply);
			bool				_Send(BMessage* request);
			int32				_Ask(EventAlertKind kind,
									const BString& text);
			void				_PostToApplication(BMessage* message);

			EventWindowContext	fContext;
			AlertFunction		fAlert;
			EventWindowState	fState;
			bool				fIsNew;
			bool				fViewOnly;
			bool				fStale;
			bool				fClosing;
			bool				fCheckPending;
			bool				fListening;

			entry_ref			fRef;
			CalPimEventVersion	fVersion;
			CalPimSyncAttributes	fSync;
			BString				fBaseContent;	// as loaded (Write of it)
			CalICalComponent	fCalendar;		// as loaded
			CalEventDraft		fBase;			// the draft as loaded
			BString				fCalendarName;
			BString				fRrule;			// the master's
			bool				fHasSource;
			CalSource			fSource;		// of an existing event
			std::vector<CalSource> fCalendars;	// the menu's

			BTextView*			fNote;
			BView*				fStaleBar;
			BTextView*			fStaleText;
			BButton*			fReloadButton;
			BButton*			fKeepButton;
			BTextControl*		fTitle;
			BPopUpMenu*			fCalendarMenu;
			BMenuField*			fCalendarField;
			BCheckBox*			fAllDay;
			BTextControl*		fStartDate;
			BTextControl*		fStartTime;
			BTextControl*		fEndDate;
			BTextControl*		fEndTime;
			BTextControl*		fLocation;
			BPopUpMenu*			fAlertMenu;
			BMenuField*			fAlertField;
			BTextView*			fNotes;
			BTextView*			fPeople;
			BStringView*		fZone;
			BStringView*		fRepeat;
			BStringView*		fSyncLine;
			BTextView*			fError;
			BButton*			fDeleteButton;
			BButton*			fCancelButton;
			BButton*			fSaveButton;
};


// #pragma mark - ImportWindow


enum ImportWindowState {
	kImportWindowLoading = 0,		// waiting for the file
	kImportWindowReady,
	kImportWindowBusy,				// adding
	kImportWindowFailed				// the file could not be read or parsed
};


class ImportWindow : public BWindow {
public:
	// The events of the file at ref (read through context.io), to be
	// added to context.defaultCalendar or the first enabled calendar.
								ImportWindow(const EventWindowContext& context,
									BRect frame, const entry_ref& ref);

	virtual	void				MessageReceived(BMessage* message);

	// For tests (lock the window first).
			ImportWindowState	State() const { return fState; }
			const entry_ref&	Ref() const { return fRef; }
			const std::vector<CalImportItem>& Items() const { return fItems; }
	// Items added so far (a failed add keeps the window open with the
	// rest).
			int32				CountAdded() const { return fAddedCount; }

	// The preview line of an item ("Lunch, <date> <time> - <time>", with
	// the reason when it cannot be added).
	static	BString				DescribeItem(const CalImportItem& item,
									const CalZone& zone,
									const CalLocale& locale);

private:
			void				_Build();
			void				_BuildCalendarMenu();
			void				_FileRead(BMessage* reply);
			void				_FillList();
			void				_Add();
			void				_Imported(BMessage* reply);
			void				_UpdateControls();
			void				_SetError(const BString& text);
			const CalSource*	_ChosenCalendar() const;

			EventWindowContext	fContext;
			ImportWindowState	fState;
			entry_ref			fRef;
			BString				fContent;
			std::vector<CalImportItem> fItems;
			std::vector<bool>	fAdded;
			int32				fAddedCount;
			bool				fHasFirst;
			int64				fFirstStart;
			bool				fFirstAllDay;
			std::vector<CalSource> fCalendars;

			BTextView*			fNote;
			BListView*			fList;
			BPopUpMenu*			fCalendarMenu;
			BMenuField*			fCalendarField;
			BTextView*			fError;
			BButton*			fCancelButton;
			BButton*			fAddButton;
};


#endif	// EVENT_WINDOW_H
