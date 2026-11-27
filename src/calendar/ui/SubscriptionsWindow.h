/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef SUBSCRIPTIONS_WINDOW_H
#define SUBSCRIPTIONS_WINDOW_H


// The subscription windows of the Calendar (standalone-calendar.md
// section 9).
//
// SubscriptionsWindow (window "subscriptions", one per application) lists
// the subscriptions: name, refresh interval, and "Synced 5 minutes ago",
// "Refreshing…" or the last error in the failure colour, from the state
// the sync program writes on each mirror directory (CalSource; the window
// is a listener of the source model, so a change shows within the node
// monitor's latency). Add… and Edit… open a SubscriptionEditWindow;
// Remove asks first; Refresh now refreshes the selected one. Notes that
// are not failures of the request (the sync program is not running) go
// to the hint line.
//
// SubscriptionEditWindow (window "subscription") adds one or edits one:
// name, address, refresh interval and colour. Save checks what the dialog
// can (a name, not the name of another subscription by its directory name,
// an address IcalNormaliseUrl accepts) and leaves the rest to the sync
// program, whose verdict shows as the row's error. A successful save
// closes the window and hands the reply to the owner (the list window, if
// one is open), else its hint to the main window's status line.
//
// Neither window reads or writes a file: every request goes to the
// CalSubscriptionIo on cal:io and its kCalSubIoReply comes back.


#include <functional>
#include <vector>

#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <Window.h>


class BButton;
class BListView;
class BMenuField;
class BMessageRunner;
class BPopUpMenu;
class BTextControl;
class BTextView;
class CalClock;
class CalSourceModel;
struct CalSource;


struct SubscriptionsContext {
								SubscriptionsContext();

	CalSourceModel*				sources;	// the mirrors' state (not owned)
	const CalClock*				clock;		// not owned
	BMessenger					io;			// a CalSubscriptionIo
	BMessenger					status;		// gets kCalMsgStatusHint (the
											// main window)
};


// The choices of "Refresh every" (seconds), and their labels.
extern const int32 kSubscriptionIntervals[6];
BString			CalIntervalLabel(int32 seconds);


class SubscriptionsWindow : public BWindow {
public:
	// The answer of the remove question: 0 Cancel, 1 Remove.
	typedef std::function<int32(const BString& text)> AlertFunction;

								SubscriptionsWindow(
									const SubscriptionsContext& context,
									BRect frame);
	virtual						~SubscriptionsWindow();

	virtual	void				MessageReceived(BMessage* message);

	// For tests (lock the window first). The default alert is a BAlert.
			void				SetAlertFunction(AlertFunction function);
			bool				IsLoaded() const { return fLoaded; }
	// The row of a subscription: "<name> · every <interval> · <status>".
			int32				CountRows() const;
			BString				RowText(int32 index) const;
			bool				RowFailed(int32 index) const;

	// The status part of a row: the mirror of id among sources at now.
	static	BString				StatusText(
									const std::vector<CalSource>& sources,
									const char* id, int64 now, bool* failed);

private:
			void				_Build();
			void				_Request(uint32 what, const char* id = NULL);
			void				_Replied(BMessage* reply);
			void				_UpdateRows();
			void				_UpdateControls();
			const BMessage*		_Selected() const;
			void				_OpenEditor(const char* id);
			void				_Remove();
			void				_SetHint(const BString& text);

			SubscriptionsContext fContext;
			AlertFunction		fAlert;
			bool				fLoaded;
			std::vector<BMessage> fItems;	// kCalSubFieldSubscription
			BMessageRunner*		fPulse;

			BListView*			fList;
			BTextView*			fHint;
			BButton*			fAddButton;
			BButton*			fEditButton;
			BButton*			fRemoveButton;
			BButton*			fRefreshButton;
			BButton*			fCloseButton;
};


enum SubscriptionEditState {
	kSubscriptionEditLoading = 0,	// waiting for the list
	kSubscriptionEditReady,
	kSubscriptionEditBusy,			// saving
	kSubscriptionEditFailed			// the subscription is gone, or the
									// list cannot be read
};


class SubscriptionEditWindow : public BWindow {
public:
	// id NULL or "" adds a subscription. owner (may be invalid) gets the
	// reply of a successful save.
								SubscriptionEditWindow(
									const SubscriptionsContext& context,
									BRect frame, const char* id,
									const BMessenger& owner);

	virtual	void				MessageReceived(BMessage* message);

	// For tests (lock the window first).
			SubscriptionEditState State() const { return fState; }
			const BString&		Id() const { return fId; }

private:
			void				_Build();
			void				_Listed(BMessage* reply);
			void				_Save();
			void				_Saved(BMessage* reply);
			void				_SelectInterval(int32 seconds);
			void				_SelectColour(int32 colour);
			int32				_MarkedInt(BPopUpMenu* menu,
									const char* field, int32 fallback) const;
			void				_SetError(const BString& text);
			void				_UpdateControls();

			SubscriptionsContext fContext;
			BString				fId;
			BMessenger			fOwner;
			SubscriptionEditState fState;
			std::vector<BMessage> fOthers;	// the other subscriptions

			BTextControl*		fName;
			BTextControl*		fAddress;
			BPopUpMenu*			fIntervalMenu;
			BMenuField*			fIntervalField;
			BPopUpMenu*			fColourMenu;
			BMenuField*			fColourField;
			BTextView*			fError;
			BButton*			fCancelButton;
			BButton*			fSaveButton;
};


#endif	// SUBSCRIPTIONS_WINDOW_H
