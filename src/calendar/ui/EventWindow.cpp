/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


#include "EventWindow.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <Catalog.h>
#include <ListItem.h>
#include <ListView.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include <HaikuCalendar/EventAttributes.h>

#include "../UiNames.h"
#include "../ViewInterface.h"
#include "../model/CalClock.h"
#include "../model/CalEvent.h"
#include "../model/CalEventStore.h"
#include "../model/CalLocale.h"
#include "../model/CalSettings.h"
#include "../model/CalSyncNudge.h"
#include "../model/CalTime.h"
#include "../model/CalColour.h"
#include "../model/CalUndo.h"
#include "CalIcons.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "EventWindow"


namespace {


// The window's own messages.
enum {
	kMsgSave		= 'EwSv',
	kMsgCancel		= 'EwCn',
	kMsgDelete		= 'EwDl',
	kMsgAllDay		= 'EwAd',
	kMsgReload		= 'EwRl',
	kMsgKeep		= 'EwKp',
	kMsgCalendar	= 'EwCa',
	kMsgAlert		= 'EwAl',

	// ImportWindow's.
	kMsgImportAdd		= 'IwAd',
	kMsgImportCancel	= 'IwCn',
	kMsgImportCalendar	= 'IwCa'
};


// Why a load was asked for (kCalIoFieldPurpose).
enum {
	kPurposeOpen = 0,
	kPurposeReload,
	kPurposeKeep,
	kPurposeMaster
};


const char* const kFieldMinutes = "minutes";
const char* const kFieldIndex = "index";
const char* const kFieldKey = "key";
const char* const kFieldAskAgain = "ask_again";

const char* const kVersionHref = "version:href";
const char* const kVersionHash = "version:hash";
const char* const kVersionDevice = "version:device";
const char* const kVersionNode = "version:node";
const char* const kSyncAccount = "sync:account";
const char* const kSyncHref = "sync:href";
const char* const kSyncEtag = "sync:etag";
const char* const kSyncError = "sync:error";
const char* const kSyncReadonly = "sync:readonly";
const char* const kSyncDirty = "sync:dirty";
const char* const kSyncSynthesised = "sync:synthesised";
const char* const kDraftTitle = "draft:title";
const char* const kDraftLocation = "draft:location";
const char* const kDraftNotes = "draft:notes";
const char* const kDraftAllDay = "draft:allday";
const char* const kDraftStart = "draft:start";
const char* const kDraftEnd = "draft:end";
const char* const kDraftAlert = "draft:alert";

// Messages to other loopers are queued, never waited for; this only bounds
// a full port.
const bigtime_t kPostTimeout = 1000000;

// The alert menu's choices, in minutes before the start (section 4.2).
const int32 kAlertChoices[] = { kCalAlertNone, 0, 5, 10, 15, 30, 60, 1440 };

// The default times shown when an all-day event is made a timed one.
const int32 kDefaultStartHour = 9;
const int32 kDefaultEndHour = 10;


void
set_visible(BView* view, bool visible)
{
	if (visible && view->IsHidden(view))
		view->Show();
	else if (!visible && !view->IsHidden(view))
		view->Hide();
}


// A read-only text that wraps, on the panel colour (tinted for a bar).
BTextView*
info_text(const char* name, bool tinted, color_which textColour)
{
	BTextView* view = new BTextView(name, B_WILL_DRAW);
	view->MakeEditable(false);
	view->MakeSelectable(false);
	view->SetWordWrap(true);
	view->SetStylable(false);
	if (tinted)
		view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
	else
		view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	rgb_color colour = ui_color(textColour);
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &colour);
	view->SetExplicitMinSize(BSize(60, B_SIZE_UNSET));
	return view;
}


BString
with_error(const char* text, status_t status, const BString& detail)
{
	BString result(text);
	result.ReplaceFirst("%error%", strerror(status));
	if (!detail.IsEmpty())
		result << "\n" << detail;
	return result;
}


// A calendar in the calendar menu: a colour dot before the name.
class CalendarMenuItem : public BMenuItem {
public:
	CalendarMenuItem(const char* label, BMessage* message, rgb_color colour)
		:
		BMenuItem(label, message),
		fColour(colour)
	{
	}

	virtual void GetContentSize(float* width, float* height)
	{
		BMenuItem::GetContentSize(width, height);
		*width += _DotSpace();
	}

	virtual void DrawContent()
	{
		BMenu* menu = Menu();
		BPoint where = ContentLocation();
		font_height metrics;
		menu->GetFontHeight(&metrics);
		float line = ceilf(metrics.ascent + metrics.descent);
		float size = floorf(line * 0.6f);
		float top = where.y + floorf((line - size) / 2);
		BRect dot(where.x, top, where.x + size, top + size);
		rgb_color saved = menu->HighColor();
		menu->SetHighColor(fColour);
		menu->FillEllipse(dot);
		menu->SetHighColor(saved);
		menu->MovePenTo(where.x + _DotSpace(), where.y);
		BMenuItem::DrawContent();
	}

private:
	float _DotSpace() const
	{
		BFont font(be_plain_font);
		if (Menu() != NULL)
			Menu()->GetFont(&font);
		font_height metrics;
		font.GetHeight(&metrics);
		return ceilf((metrics.ascent + metrics.descent) * 0.6f)
			+ ceilf(font.Size() * 0.5f);
	}

	rgb_color	fColour;
};


BString
alert_label(int32 minutes)
{
	BString label;
	if (minutes == kCalAlertNone)
		return BString(B_TRANSLATE("None"));
	if (minutes == kCalAlertCustom)
		return BString(B_TRANSLATE("Custom"));
	if (minutes == 0)
		return BString(B_TRANSLATE("At time of event"));
	if (minutes == 60)
		return BString(B_TRANSLATE("1 hour before"));
	if (minutes == 1440)
		return BString(B_TRANSLATE("1 day before"));
	int32 count = minutes;
	if (minutes % 1440 == 0) {
		label = B_TRANSLATE("%count% days before");
		count = minutes / 1440;
	} else if (minutes % 60 == 0) {
		label = B_TRANSLATE("%count% hours before");
		count = minutes / 60;
	} else
		label = B_TRANSLATE("%count% minutes before");
	BString number;
	number << count;
	label.ReplaceFirst("%count%", number);
	return label;
}


// The runs of ASCII digits of text and their lengths. With strict, false
// when text has an ASCII letter (anything else is a separator).
bool
numbers_of(const char* text, bool strict, std::vector<int32>* numbers,
	std::vector<int32>* lengths)
{
	numbers->clear();
	lengths->clear();
	const char* p = text;
	while (*p != '\0') {
		unsigned char c = *p;
		if (isdigit(c)) {
			int32 value = 0;
			int32 length = 0;
			while (isdigit((unsigned char)*p)) {
				if (length < 9)
					value = value * 10 + (*p - '0');
				length++;
				p++;
			}
			numbers->push_back(value);
			lengths->push_back(length);
			continue;
		}
		if (strict && c < 0x80 && isalpha(c))
			return false;
		p++;
	}
	return true;
}


// The letters of text in lower case: everything but ASCII digits, white
// space and punctuation and the no-break spaces U+00A0 and U+202F (the
// Locale Kit writes the latter before AM and PM).
BString
marker_of(const char* text)
{
	BString marker;
	for (const char* p = text; *p != '\0'; p++) {
		unsigned char c = *p;
		if (c < 0x80 && (isdigit(c) || isspace(c) || ispunct(c)))
			continue;
		if (c == 0xc2 && (unsigned char)p[1] == 0xa0) {
			p++;
			continue;
		}
		if (c == 0xe2 && (unsigned char)p[1] == 0x80
			&& (unsigned char)p[2] == 0xaf) {
			p += 2;
			continue;
		}
		marker.Append((char)c, 1);
	}
	marker.ToLower();
	return marker;
}


// The weekday of an RRULE BYDAY item ("MO"), -1 for anything else (an
// ordinal such as "1MO" included).
int32
rrule_weekday(const BString& item)
{
	static const char* const kDays[7] = { "SU", "MO", "TU", "WE", "TH", "FR",
		"SA" };
	for (int32 i = 0; i < 7; i++) {
		if (item == kDays[i])
			return i;
	}
	return -1;
}


// The date and time of a pair of fields; an unreadable date is an invalid
// CalDate, an unreadable time hour -1, so that Validate names the field.
// When the fields still read as base, base itself (with its seconds).
CalDateTime
field_time(const CalLocale& locale, const BTextControl* dateField,
	const BTextControl* timeField, const CalDateTime& base, bool allDay)
{
	CalDate date;
	if (!CalParseDateField(locale, dateField->Text(), base.date, &date))
		date = CalDate(0, 0, 0);
	if (allDay)
		return CalDateTime(date, base.hour, base.minute, base.second);
	int32 hour;
	int32 minute;
	if (!CalParseTimeField(locale, timeField->Text(), &hour, &minute))
		return CalDateTime(date, -1, 0, 0);
	if (date == base.date && hour == base.hour && minute == base.minute)
		return base;
	return CalDateTime(date, hour, minute, 0);
}


}	// namespace


// #pragma mark - Field helpers


BString
CalFormatDateField(const CalLocale& locale, const CalDate& date)
{
	return locale.FormatDate(date, CAL_DATE_SHORT);
}


BString
CalFormatTimeField(const CalLocale& locale, int32 hour, int32 minute)
{
	return locale.FormatTime(hour, minute);
}


bool
CalParseDateField(const CalLocale& locale, const char* text,
	const CalDate& reference, CalDate* date)
{
	if (text == NULL || date == NULL)
		return false;
	std::vector<int32> numbers;
	std::vector<int32> lengths;
	if (!numbers_of(text, true, &numbers, &lengths) || numbers.size() != 3)
		return false;

	int32 yearAt = -1;
	int32 monthAt = -1;
	int32 dayAt = -1;
	if (lengths[0] >= 3) {
		// yyyy-mm-dd
		yearAt = 0;
		monthAt = 1;
		dayAt = 2;
	} else {
		// The order of the locale's short date, from a date whose fields
		// all differ.
		std::vector<int32> probe;
		std::vector<int32> probeLengths;
		BString sample = locale.FormatDate(CalDate(2033, 11, 22),
			CAL_DATE_SHORT);
		if (numbers_of(sample.String(), false, &probe, &probeLengths)
			&& probe.size() == 3) {
			for (int32 i = 0; i < 3; i++) {
				if (probe[i] == 2033 || probe[i] == 33)
					yearAt = i;
				else if (probe[i] == 11)
					monthAt = i;
				else if (probe[i] == 22)
					dayAt = i;
			}
		}
		if (yearAt < 0 || monthAt < 0 || dayAt < 0) {
			yearAt = 2;
			dayAt = locale.DayBeforeMonth() ? 0 : 1;
			monthAt = locale.DayBeforeMonth() ? 1 : 0;
		}
	}

	int32 year = numbers[yearAt];
	if (lengths[yearAt] <= 2) {
		int32 century = reference.year / 100 * 100;
		int32 best = century + year;
		for (int32 step = -100; step <= 100; step += 200) {
			int32 candidate = century + step + year;
			if (abs(candidate - reference.year) < abs(best - reference.year))
				best = candidate;
		}
		year = best;
	}
	CalDate result(year, numbers[monthAt], numbers[dayAt]);
	if (!result.IsValid())
		return false;
	*date = result;
	return true;
}


bool
CalParseTimeField(const CalLocale& locale, const char* text, int32* hour,
	int32* minute)
{
	if (text == NULL || hour == NULL || minute == NULL)
		return false;
	std::vector<int32> numbers;
	std::vector<int32> lengths;
	numbers_of(text, false, &numbers, &lengths);
	int32 h;
	int32 m;
	if (numbers.size() == 1) {
		if (lengths[0] <= 2) {
			h = numbers[0];
			m = 0;
		} else if (lengths[0] <= 4) {
			h = numbers[0] / 100;
			m = numbers[0] % 100;
		} else
			return false;
	} else if (numbers.size() == 2) {
		if (lengths[0] > 2 || lengths[1] != 2)
			return false;
		h = numbers[0];
		m = numbers[1];
	} else
		return false;

	BString marker = marker_of(text);
	if (!marker.IsEmpty()) {
		BString am = marker_of(locale.FormatTime(1, 0).String());
		BString pm = marker_of(locale.FormatTime(13, 0).String());
		bool localMarkers = !am.IsEmpty() && !pm.IsEmpty() && am != pm;
		bool isAm = marker == "am" || marker == "a"
			|| (localMarkers && marker == am);
		bool isPm = marker == "pm" || marker == "p"
			|| (localMarkers && marker == pm);
		if (!isAm && !isPm)
			return false;
		if (h < 1 || h > 12)
			return false;
		h = h % 12 + (isPm ? 12 : 0);
	}
	if (h < 0 || h > 23 || m < 0 || m > 59)
		return false;
	*hour = h;
	*minute = m;
	return true;
}


BString
CalDescribeRepeat(const CalLocale& locale, const char* rrule)
{
	BString fallback(B_TRANSLATE("Repeats"));
	if (rrule == NULL || rrule[0] == '\0')
		return fallback;

	BString rule(rrule);
	BString frequency;
	BString days;
	int32 interval = 1;
	int32 start = 0;
	while (start < rule.Length()) {
		int32 end = rule.FindFirst(';', start);
		if (end < 0)
			end = rule.Length();
		BString part;
		rule.CopyInto(part, start, end - start);
		start = end + 1;
		if (part.IsEmpty())
			continue;
		int32 equals = part.FindFirst('=');
		if (equals <= 0)
			return fallback;
		BString name;
		BString value;
		part.CopyInto(name, 0, equals);
		part.CopyInto(value, equals + 1, part.Length() - equals - 1);
		name.ToUpper();
		value.ToUpper();
		if (name == "FREQ")
			frequency = value;
		else if (name == "INTERVAL") {
			interval = atoi(value.String());
			if (interval < 1)
				return fallback;
		} else if (name == "BYDAY")
			days = value;
		else if (name != "UNTIL" && name != "COUNT" && name != "WKST") {
			// BYMONTHDAY, BYSETPOS, ...: more than this line can say.
			return fallback;
		}
	}

	BString text;
	if (frequency == "DAILY") {
		text = interval == 1 ? B_TRANSLATE("Repeats every day")
			: B_TRANSLATE("Repeats every %count% days");
	} else if (frequency == "WEEKLY") {
		text = interval == 1 ? B_TRANSLATE("Repeats every week")
			: B_TRANSLATE("Repeats every %count% weeks");
	} else if (frequency == "MONTHLY") {
		text = interval == 1 ? B_TRANSLATE("Repeats every month")
			: B_TRANSLATE("Repeats every %count% months");
	} else if (frequency == "YEARLY") {
		text = interval == 1 ? B_TRANSLATE("Repeats every year")
			: B_TRANSLATE("Repeats every %count% years");
	} else
		return fallback;
	BString count;
	count << interval;
	text.ReplaceFirst("%count%", count);

	if (!days.IsEmpty()) {
		if (frequency != "WEEKLY")
			return fallback;
		BString names;
		int32 from = 0;
		while (from <= days.Length()) {
			int32 comma = days.FindFirst(',', from);
			if (comma < 0)
				comma = days.Length();
			BString item;
			days.CopyInto(item, from, comma - from);
			from = comma + 1;
			int32 weekday = rrule_weekday(item);
			if (weekday < 0)
				return fallback;
			if (!names.IsEmpty())
				names << ", ";
			names << locale.WeekdayName(weekday, CAL_NAME_FULL);
		}
		BString on(B_TRANSLATE("%repeat% on %days%"));
		on.ReplaceFirst("%repeat%", text);
		on.ReplaceFirst("%days%", names);
		text = on;
	}
	return text;
}


BString
CalDraftProblemText(CalDraftProblem problem)
{
	switch (problem) {
		case CAL_DRAFT_VALID:
			return BString();
		case CAL_DRAFT_BAD_START:
			return BString(B_TRANSLATE(
				"The start is not a valid date and time."));
		case CAL_DRAFT_BAD_END:
			return BString(B_TRANSLATE(
				"The end is not a valid date and time."));
		case CAL_DRAFT_END_BEFORE_START:
			return BString(B_TRANSLATE("The event ends before it starts."));
		case CAL_DRAFT_LAST_DAY_BEFORE_FIRST:
			return BString(B_TRANSLATE(
				"The last day is before the first day."));
		case CAL_DRAFT_BAD_ALERT:
			return BString(B_TRANSLATE("The alert is not valid."));
	}
	return BString(B_TRANSLATE("The event is not valid."));
}


// #pragma mark - CalEventIo


CalEventIo::CalEventIo(CalEventWriter& writer, const CalZone& zone,
	CalSyncNudge* nudge, CalUndoStack* undo, const CalClock* clock)
	:
	BHandler("cal:io events"),
	fWriter(writer),
	fZone(zone),
	fNudge(nudge),
	fUndo(undo),
	fClock(clock),
	fPulseRunner(NULL)
{
}


CalEventIo::~CalEventIo()
{
	delete fPulseRunner;
}


void
CalEventIo::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kCalIoLoad:
			_Load(message);
			break;
		case kCalIoSave:
			_Save(message);
			break;
		case kCalIoCreate:
			_Create(message);
			break;
		case kCalIoDelete:
			_Delete(message);
			break;
		case kCalIoCheck:
			_Check(message);
			break;
		case kCalIoReadFile:
			_ReadFile(message);
			break;
		case kCalIoImport:
			_Import(message);
			break;
		case kCalIoPulse:
			_Pulse();
			break;
		default:
			BHandler::MessageReceived(message);
			break;
	}
}


/*static*/ void
CalEventIo::AddLoaded(BMessage* message, const CalLoadedEvent& loaded,
	const BString& content, const entry_ref& ref)
{
	message->AddString(kCalIoFieldContent, content);
	AddVersion(message, loaded.version);
	message->AddString(kSyncAccount, loaded.sync.account);
	message->AddString(kSyncHref, loaded.sync.href);
	message->AddString(kSyncEtag, loaded.sync.etag);
	message->AddString(kSyncError, loaded.sync.error);
	message->AddBool(kSyncReadonly, loaded.sync.readonly);
	message->AddBool(kSyncDirty, loaded.sync.dirty);
	message->AddBool(kSyncSynthesised, loaded.sync.synthesised);
	message->AddString(kCalIoFieldCalendarName, loaded.calendarName);
	message->AddRef(kCalIoFieldRef, &ref);
}


/*static*/ void
CalEventIo::AddVersion(BMessage* message, const CalPimEventVersion& version)
{
	message->AddString(kVersionHref, version.href);
	message->AddString(kVersionHash, version.hash);
	message->AddInt32(kVersionDevice, version.node.device);
	message->AddInt64(kVersionNode, version.node.node);
}


/*static*/ CalPimEventVersion
CalEventIo::GetVersion(const BMessage* message)
{
	CalPimEventVersion version;
	version.href = message->GetString(kVersionHref, "");
	version.hash = message->GetString(kVersionHash, "");
	version.node.device = message->GetInt32(kVersionDevice, -1);
	version.node.node = message->GetInt64(kVersionNode, -1);
	return version;
}


/*static*/ void
CalEventIo::GetSync(const BMessage* message, CalPimSyncAttributes* sync)
{
	*sync = CalPimSyncAttributes();
	sync->account = message->GetString(kSyncAccount, "");
	sync->href = message->GetString(kSyncHref, "");
	sync->etag = message->GetString(kSyncEtag, "");
	sync->error = message->GetString(kSyncError, "");
	sync->readonly = message->GetBool(kSyncReadonly, false);
	sync->dirty = message->GetBool(kSyncDirty, false);
	sync->synthesised = message->GetBool(kSyncSynthesised, false);
}


/*static*/ status_t
CalEventIo::AddDraft(BMessage* message, const CalEventDraft& draft,
	const CalZone& zone)
{
	int64 start;
	int64 end;
	status_t status = draft.GetTimes(zone, &start, &end);
	if (status != B_OK)
		return status;
	message->AddString(kDraftTitle, draft.title);
	message->AddString(kDraftLocation, draft.location);
	message->AddString(kDraftNotes, draft.notes);
	message->AddBool(kDraftAllDay, draft.allDay);
	message->AddInt64(kDraftStart, start);
	message->AddInt64(kDraftEnd, end);
	message->AddInt32(kDraftAlert, draft.alertMinutes);
	return B_OK;
}


/*static*/ status_t
CalEventIo::GetDraft(const BMessage* message, const CalZone& zone,
	CalEventDraft* draft)
{
	int64 start;
	int64 end;
	bool allDay;
	if (message->FindInt64(kDraftStart, &start) != B_OK
		|| message->FindInt64(kDraftEnd, &end) != B_OK
		|| message->FindBool(kDraftAllDay, &allDay) != B_OK)
		return B_BAD_VALUE;
	CalEventDraft result;
	result.SetTimes(start, end, allDay, zone);
	result.title = message->GetString(kDraftTitle, "");
	result.location = message->GetString(kDraftLocation, "");
	result.notes = message->GetString(kDraftNotes, "");
	result.alertMinutes = message->GetInt32(kDraftAlert, kCalAlertNone);
	*draft = result;
	return B_OK;
}


status_t
CalEventIo::_LoadText(const entry_ref& ref, CalLoadedEvent* loaded,
	BString* content, BString* error)
{
	status_t status = fWriter.Load(ref, loaded, error);
	if (status == B_OK)
		status = CalICalendar::Write(loaded->calendar, content, error);
	return status;
}


void
CalEventIo::_Load(BMessage* message)
{
	BMessage reply(kCalIoLoaded);
	reply.AddInt32(kCalIoFieldPurpose,
		message->GetInt32(kCalIoFieldPurpose, kPurposeOpen));
	entry_ref ref;
	CalLoadedEvent loaded;
	BString content;
	BString error;
	status_t status = message->FindRef(kCalIoFieldRef, &ref);
	if (status == B_OK)
		status = _LoadText(ref, &loaded, &content, &error);
	reply.AddInt32(kCalIoFieldStatus, status);
	reply.AddString(kCalIoFieldError, error);
	if (status == B_OK)
		AddLoaded(&reply, loaded, content, ref);
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


void
CalEventIo::_Save(BMessage* message)
{
	BMessage reply(kCalIoWritten);
	reply.AddInt32(kCalIoFieldKind, CAL_WRITE_EDIT);
	entry_ref ref;
	CalEventDraft draft;
	CalPimEventVersion version = GetVersion(message);
	BString base = message->GetString(kCalIoFieldContent, "");
	status_t status = message->FindRef(kCalIoFieldRef, &ref);
	if (status == B_OK)
		status = GetDraft(message, fZone, &draft);

	CalSource calendar;
	bool move = message->FindString(kCalIoFieldCalendarPath,
		&calendar.path) == B_OK;
	if (move) {
		calendar.key = message->GetString(kCalIoFieldCalendarKey, "");
		calendar.calendarName = message->GetString(kCalIoFieldCalendarName,
			"");
	}

	CalWriteResult result;
	if (status == B_OK) {
		status = fWriter.Update(ref, draft, version, &result,
			move ? &calendar : NULL);
	}
	if (status == B_MISMATCHED_VALUES) {
		// A pull or a push changed the file since the window loaded it. If
		// its content is still the one the window shows (only the sync
		// attributes moved on), the edit goes on top of it; otherwise the
		// window asks the user.
		CalLoadedEvent current;
		BString content;
		BString error;
		if (_LoadText(ref, &current, &content, &error) == B_OK) {
			if (content == base) {
				result = CalWriteResult();
				status = fWriter.Update(ref, draft, current.version,
					&result, move ? &calendar : NULL);
			}
			if (status == B_MISMATCHED_VALUES)
				AddLoaded(&reply, current, content, ref);
		}
	}
	reply.AddInt32(kCalIoFieldStatus, status);
	reply.AddString(kCalIoFieldError, result.error);
	if (status == B_OK) {
		reply.AddRef(kCalIoFieldRef, &result.ref);
		_Wrote(result);
	}
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


void
CalEventIo::_Create(BMessage* message)
{
	BMessage reply(kCalIoWritten);
	reply.AddInt32(kCalIoFieldKind, CAL_WRITE_CREATE);
	CalSource calendar;
	CalEventDraft draft;
	status_t status = message->FindString(kCalIoFieldCalendarPath,
		&calendar.path);
	calendar.key = message->GetString(kCalIoFieldCalendarKey, "");
	calendar.calendarName = message->GetString(kCalIoFieldCalendarName, "");
	if (status == B_OK)
		status = GetDraft(message, fZone, &draft);
	CalWriteResult result;
	if (status == B_OK)
		status = fWriter.Create(calendar, draft, &result);
	reply.AddInt32(kCalIoFieldStatus, status);
	reply.AddString(kCalIoFieldError, result.error);
	if (status == B_OK) {
		reply.AddRef(kCalIoFieldRef, &result.ref);
		_Wrote(result);
	}
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


void
CalEventIo::_Delete(BMessage* message)
{
	BMessage reply(kCalIoWritten);
	reply.AddInt32(kCalIoFieldKind, CAL_WRITE_DELETE);
	entry_ref ref;
	CalWriteResult result;
	status_t status = message->FindRef(kCalIoFieldRef, &ref);
	if (status == B_OK)
		status = fWriter.Delete(ref, &result);
	reply.AddInt32(kCalIoFieldStatus, status);
	reply.AddString(kCalIoFieldError, result.error);
	if (status == B_OK) {
		reply.AddRef(kCalIoFieldRef, &result.ref);
		_Wrote(result);
	}
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


void
CalEventIo::_Check(BMessage* message)
{
	BMessage reply(kCalIoChecked);
	entry_ref ref;
	CalPimEventVersion expected = GetVersion(message);
	BString base = message->GetString(kCalIoFieldContent, "");
	CalPimEventVersion current;
	status_t status = message->FindRef(kCalIoFieldRef, &ref);
	if (status == B_OK)
		status = CalPimStore::ReadEventVersion(ref, &current);
	bool changed = status == B_OK && (current.href != expected.href
		|| current.hash != expected.hash || current.node != expected.node);
	if (changed) {
		CalLoadedEvent loaded;
		BString content;
		BString error;
		status = _LoadText(ref, &loaded, &content, &error);
		if (status == B_OK) {
			reply.AddBool(kCalIoFieldSameContent, content == base);
			AddLoaded(&reply, loaded, content, ref);
		} else
			changed = false;
	}
	reply.AddInt32(kCalIoFieldStatus, status);
	reply.AddBool(kCalIoFieldChanged, changed);
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


void
CalEventIo::_ReadFile(BMessage* message)
{
	BMessage reply(kCalIoFileRead);
	entry_ref ref;
	BString content;
	status_t status = message->FindRef(kCalIoFieldRef, &ref);
	if (status == B_OK)
		status = CalImport::ReadFile(ref, &content);
	reply.AddInt32(kCalIoFieldStatus, status);
	if (status == B_OK)
		reply.AddString(kCalIoFieldContent, content);
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


// The items are parsed again from the text the window previewed, so what
// is added is what was shown even if the file changed since.
void
CalEventIo::_Import(BMessage* message)
{
	BMessage reply(kCalIoImported);
	CalSource calendar;
	BString content;
	status_t status = message->FindString(kCalIoFieldCalendarPath,
		&calendar.path);
	calendar.key = message->GetString(kCalIoFieldCalendarKey, "");
	calendar.calendarName = message->GetString(kCalIoFieldCalendarName, "");
	if (status == B_OK)
		status = message->FindString(kCalIoFieldContent, &content);
	std::vector<CalImportItem> items;
	BString error;
	if (status == B_OK) {
		status = CalImport::Parse(content.String(), content.Length(), fZone,
			&items, &error);
	}
	CalSystemClock systemClock;
	int64 now = fClock != NULL ? fClock->Now() : systemClock.Now();
	int32 index;
	for (int32 i = 0; status == B_OK
			&& message->FindInt32(kCalIoFieldIndex, i, &index) == B_OK;
			i++) {
		if (index < 0 || index >= (int32)items.size()) {
			status = B_BAD_INDEX;
			break;
		}
		CalWriteResult result;
		status = CalImport::Add(items[index], calendar, now, &result);
		if (status != B_OK) {
			error = result.error;
			break;
		}
		reply.AddInt32(kCalIoFieldIndex, index);
		reply.AddRef(kCalIoFieldRef, &result.ref);
		_Wrote(result);
	}
	reply.AddInt32(kCalIoFieldStatus, status);
	reply.AddString(kCalIoFieldError, error);
	message->SendReply(&reply, (BHandler*)NULL, kPostTimeout);
}


void
CalEventIo::_Pulse()
{
	delete fPulseRunner;
	fPulseRunner = NULL;
	if (fNudge == NULL)
		return;
	// A failed send (the daemon is not running) changes nothing: the next
	// write nudges again (section 4.3 item 4).
	fNudge->Pulse();
	if (fNudge->Pending()) {
		int64 delay = fNudge->DelayUntilDue();
		_SchedulePulse(delay > 0 ? delay : 1);
	}
}


void
CalEventIo::_Wrote(const CalWriteResult& result)
{
	if (fUndo != NULL)
		fUndo->Record(result);
	if (fNudge == NULL)
		return;
	int64 delay = fNudge->Wrote();
	if (delay > 0)
		_SchedulePulse(delay);
}


void
CalEventIo::_SchedulePulse(int64 seconds)
{
	if (fPulseRunner != NULL)
		return;
	BMessage pulse(kCalIoPulse);
	fPulseRunner = new BMessageRunner(BMessenger(this), &pulse,
		seconds * 1000000LL, 1);
	if (fPulseRunner->InitCheck() != B_OK) {
		delete fPulseRunner;
		fPulseRunner = NULL;
	}
}


// #pragma mark - EventWindow


EventWindowContext::EventWindowContext()
	:
	zone(NULL),
	locale(NULL),
	sources(NULL),
	store(NULL),
	confirmDeletes(true),
	accountCalendars(true)
{
}


EventWindow::EventWindow(const EventWindowContext& context, BRect frame,
	const entry_ref& ref)
	:
	BWindow(frame, B_TRANSLATE("Event"), B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE),
	fContext(context),
	fState(kEventWindowLoading),
	fIsNew(false),
	fViewOnly(false),
	fStale(false),
	fClosing(false),
	fCheckPending(false),
	fListening(false),
	fRef(ref),
	fHasSource(false)
{
	_Build();
	_UpdateControls();
	_StartLoad(kPurposeOpen);
}


EventWindow::EventWindow(const EventWindowContext& context, BRect frame,
	int64 start, int64 end, bool allDay)
	:
	BWindow(frame, B_TRANSLATE("New event"), B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE),
	fContext(context),
	fState(kEventWindowReady),
	fIsNew(true),
	fViewOnly(false),
	fStale(false),
	fClosing(false),
	fCheckPending(false),
	fListening(false),
	fHasSource(false)
{
	fBase.SetTimes(start, end, allDay, *fContext.zone);
	fBase.alertMinutes = kCalAlertNone;
	_Build();
	_BuildCalendarMenu();
	const CalSource* calendar = _ChosenCalendar();
	if (calendar != NULL)
		fBase.calendarKey = calendar->key;
	_ShowDraft();
	_UpdateNote();
	_UpdateInfo();
	_UpdateTitle();
	_UpdateControls();
	fTitle->MakeFocus(true);
}


EventWindow::~EventWindow()
{
	if (fListening)
		fContext.store->RemoveListener(BMessenger(this));
}


bool
EventWindow::QuitRequested()
{
	if (!fClosing && HasChanges()) {
		int32 answer = _Ask(kEventAlertDiscard,
			B_TRANSLATE("Discard the changes to this event?"));
		if (answer != 1)
			return false;
	}
	return true;
}


void
EventWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSave:
			_Save();
			break;

		case kMsgCancel:
			PostMessage(B_QUIT_REQUESTED);
			break;

		case kMsgDelete:
			_Delete();
			break;

		case kMsgAllDay:
			_UpdateTimeFields();
			break;

		case kMsgReload:
			if (fState == kEventWindowReady)
				_StartLoad(kPurposeReload);
			break;

		case kMsgKeep:
			if (fState == kEventWindowReady)
				_StartLoad(kPurposeKeep);
			break;

		case kMsgCalendar:
		case kMsgAlert:
			// The pop-up menus mark the item themselves.
			break;

		case kCalIoLoaded:
			_Loaded(message);
			break;

		case kCalIoWritten:
			_Written(message);
			break;

		case kCalIoChecked:
			_Checked(message);
			break;

		case kCalMsgEventsChanged:
			// A batch of the store: the file may have been replaced.
			if (message->GetBool(kCalFieldLive, false))
				_Check();
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
EventWindow::WindowActivated(bool active)
{
	BWindow::WindowActivated(active);
	if (active)
		_Check();
}


void
EventWindow::SetAlertFunction(AlertFunction function)
{
	fAlert = function;
}


CalEventDraft
EventWindow::CurrentDraft() const
{
	CalEventDraft draft = fBase;
	draft.title = fTitle->Text();
	draft.location = fLocation->Text();
	draft.notes = fNotes->Text();
	draft.allDay = fAllDay->Value() == B_CONTROL_ON;
	const CalSource* calendar = _ChosenCalendar();
	if (calendar != NULL)
		draft.calendarKey = calendar->key;
	BMenuItem* alert = fAlertMenu->FindMarked();
	if (alert != NULL && alert->Message() != NULL) {
		draft.alertMinutes = alert->Message()->GetInt32(kFieldMinutes,
			fBase.alertMinutes);
	}
	draft.start = field_time(*fContext.locale, fStartDate, fStartTime,
		fBase.start, draft.allDay);
	draft.end = field_time(*fContext.locale, fEndDate, fEndTime, fBase.end,
		draft.allDay);
	return draft;
}


bool
EventWindow::HasChanges() const
{
	if (fState == kEventWindowLoading || fState == kEventWindowFailed
		|| fViewOnly)
		return false;
	CalEventDraft draft = CurrentDraft();
	if (draft.title != fBase.title || draft.location != fBase.location
		|| draft.notes != fBase.notes || draft.allDay != fBase.allDay
		|| draft.alertMinutes != fBase.alertMinutes
		|| draft.calendarKey != fBase.calendarKey)
		return true;
	if (draft.allDay) {
		return draft.start.date != fBase.start.date
			|| draft.end.date != fBase.end.date;
	}
	return draft.start != fBase.start || draft.end != fBase.end;
}


void
EventWindow::_Build()
{
	SetName(kUiWindowEvent);
	if (!fContext.application.IsValid())
		fContext.application = be_app_messenger;

	fNote = info_text(kUiEventNote, true, B_PANEL_TEXT_COLOR);
	float spacing = be_control_look->DefaultItemSpacing();
	fNote->SetInsets(spacing, spacing / 2, spacing, spacing / 2);

	fStaleBar = new BView(kUiEventStale, 0);
	fStaleBar->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
	fStaleText = info_text(kUiEventStaleText, true, B_PANEL_TEXT_COLOR);
	fStaleText->SetText(B_TRANSLATE("This event was changed on the server."));
	fReloadButton = new BButton(kUiEventStaleReload, B_TRANSLATE("Reload"),
		new BMessage(kMsgReload));
	fKeepButton = new BButton(kUiEventStaleKeep,
		B_TRANSLATE("Keep my version"), new BMessage(kMsgKeep));
	BLayoutBuilder::Group<>(fStaleBar, B_HORIZONTAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING, B_USE_SMALL_SPACING)
		.Add(fStaleText, 1.0f)
		.Add(fReloadButton)
		.Add(fKeepButton);

	fTitle = new BTextControl(kUiEventTitle, B_TRANSLATE("Title:"), NULL,
		NULL);
	fCalendarMenu = new BPopUpMenu(kUiEventCalendar);
	fCalendarField = new BMenuField(kUiEventCalendar,
		B_TRANSLATE("Calendar:"), fCalendarMenu);
	fAllDay = new BCheckBox(kUiEventAllDay, B_TRANSLATE("All day"),
		new BMessage(kMsgAllDay));
	fStartDate = new BTextControl(kUiEventStartDate, NULL, NULL, NULL);
	fStartTime = new BTextControl(kUiEventStartTime, NULL, NULL, NULL);
	fEndDate = new BTextControl(kUiEventEndDate, NULL, NULL, NULL);
	fEndTime = new BTextControl(kUiEventEndTime, NULL, NULL, NULL);
	fLocation = new BTextControl(kUiEventLocation, B_TRANSLATE("Location:"),
		NULL, NULL);
	fAlertMenu = new BPopUpMenu(kUiEventAlert);
	fAlertField = new BMenuField(kUiEventAlert, B_TRANSLATE("Alert:"),
		fAlertMenu);
	fNotes = new BTextView(kUiEventNotes);
	fNotes->SetStylable(false);
	fNotes->SetWordWrap(true);
	BScrollView* notesScroll = new BScrollView(NULL, fNotes, 0, false, true);
	font_height metrics;
	be_plain_font->GetHeight(&metrics);
	float line = ceilf(metrics.ascent + metrics.descent + metrics.leading);
	notesScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, line * 5));

	BStringView* startLabel = new BStringView(NULL, B_TRANSLATE("Starts:"));
	BStringView* endLabel = new BStringView(NULL, B_TRANSLATE("Ends:"));
	BStringView* notesLabel = new BStringView(NULL, B_TRANSLATE("Notes:"));
	notesLabel->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));

	fPeople = info_text(kUiEventPeople, false, B_PANEL_TEXT_COLOR);
	fZone = new BStringView(kUiEventZone, NULL);
	fRepeat = new BStringView(kUiEventRepeat, NULL);
	fSyncLine = new BStringView(kUiEventSync, NULL);
	fError = info_text(kUiEventError, false, B_FAILURE_COLOR);

	fDeleteButton = new BButton(kUiEventDelete, B_TRANSLATE("Delete"),
		new BMessage(kMsgDelete));
	fCancelButton = new BButton(kUiEventCancel, B_TRANSLATE("Cancel"),
		new BMessage(kMsgCancel));
	fSaveButton = new BButton(kUiEventSave, B_TRANSLATE("Save"),
		new BMessage(kMsgSave));
	CalSetButtonIcon(fDeleteButton, kCalIconDelete, false);
	CalSetButtonIcon(fCancelButton, kCalIconCancel, false);
	CalSetButtonIcon(fSaveButton, kCalIconSave, false);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fNote)
		.Add(fStaleBar)
		.AddGroup(B_VERTICAL, B_USE_DEFAULT_SPACING)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGrid(B_USE_DEFAULT_SPACING, B_USE_SMALL_SPACING)
				.AddTextControl(fTitle, 0, 0)
				.AddMenuField(fCalendarField, 0, 1)
				.Add(fAllDay, 1, 2)
				.Add(startLabel, 0, 3)
				.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 3)
					.Add(fStartDate, 2.0f)
					.Add(fStartTime, 1.0f)
				.End()
				.Add(endLabel, 0, 4)
				.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 4)
					.Add(fEndDate, 2.0f)
					.Add(fEndTime, 1.0f)
				.End()
				.AddTextControl(fLocation, 0, 5)
				.AddMenuField(fAlertField, 0, 6)
				.Add(notesLabel, 0, 7)
				.Add(notesScroll, 1, 7)
			.End()
			.Add(fPeople)
			.Add(fZone)
			.Add(fRepeat)
			.Add(fSyncLine)
			.Add(fError)
			.AddGroup(B_HORIZONTAL)
				.Add(fDeleteButton)
				.AddGlue()
				.Add(fCancelButton)
				.Add(fSaveButton)
			.End()
		.End();

	SetDefaultButton(fSaveButton);
	AddShortcut('S', B_COMMAND_KEY, new BMessage(kMsgSave));
	AddShortcut(B_DELETE, B_COMMAND_KEY, new BMessage(kMsgDelete));

	set_visible(fNote, false);
	set_visible(fStaleBar, false);
	set_visible(fPeople, false);
	set_visible(fZone, false);
	set_visible(fRepeat, false);
	set_visible(fSyncLine, false);
	set_visible(fError, false);
	// Without account calendars there is only the local one to choose.
	set_visible(fCalendarField, fContext.accountCalendars);
	_BuildAlertMenu(kCalAlertNone);

	if (fContext.store != NULL) {
		fContext.store->AddListener(BMessenger(this));
		fListening = true;
	}
}


// The calendars the menu offers: for a new event and an event of a local
// calendar the enabled ones (and the event's own), for an event of a
// synced calendar only its own.
void
EventWindow::_BuildCalendarMenu()
{
	BString chosen;
	const CalSource* current = _ChosenCalendar();
	if (current != NULL)
		chosen = current->key;
	else if (fIsNew)
		chosen = fContext.defaultCalendar;
	else if (fHasSource)
		chosen = fSource.key;

	BMenuItem* item;
	while ((item = fCalendarMenu->RemoveItem((int32)0)) != NULL)
		delete item;
	fCalendars.clear();

	std::vector<CalSource> sources;
	fContext.sources->GetSources(&sources);
	bool movable = fIsNew || (fHasSource && fSource.IsLocal()
		&& fSync.account.IsEmpty() && fSync.href.IsEmpty());
	for (size_t i = 0; i < sources.size(); i++) {
		const CalSource& source = sources[i];
		bool own = fHasSource && source.key == fSource.key;
		if (own || (movable && source.enabled))
			fCalendars.push_back(source);
	}

	bool manyAccounts = false;
	for (size_t i = 1; i < fCalendars.size(); i++) {
		if (fCalendars[i].accountName != fCalendars[0].accountName)
			manyAccounts = true;
	}
	int32 marked = -1;
	for (size_t i = 0; i < fCalendars.size(); i++) {
		BString label(fCalendars[i].calendarName);
		if (manyAccounts) {
			label = B_TRANSLATE("%calendar% (%account%)");
			label.ReplaceFirst("%calendar%", fCalendars[i].calendarName);
			label.ReplaceFirst("%account%", fCalendars[i].accountName);
		}
		BMessage* message = new BMessage(kMsgCalendar);
		message->AddInt32(kFieldIndex, (int32)i);
		message->AddString(kFieldKey, fCalendars[i].key);
		fCalendarMenu->AddItem(new CalendarMenuItem(label.String(), message,
			CalCalendarStripeColour(CalColourIndex(fCalendars[i].key.String(),
				fCalendars[i].colourIndex))));
		if (fCalendars[i].key == chosen)
			marked = (int32)i;
	}
	if (marked < 0 && !fCalendars.empty())
		marked = 0;
	if (marked >= 0)
		fCalendarMenu->ItemAt(marked)->SetMarked(true);
	else if (!fIsNew) {
		// A file outside the calendars the app knows: its name, inert.
		BMenuItem* name = new BMenuItem(fCalendarName.String(), NULL);
		name->SetEnabled(false);
		fCalendarMenu->AddItem(name);
		name->SetMarked(true);
	}
}


void
EventWindow::_BuildAlertMenu(int32 minutes)
{
	BMenuItem* item;
	while ((item = fAlertMenu->RemoveItem((int32)0)) != NULL)
		delete item;
	bool found = false;
	int32 count = sizeof(kAlertChoices) / sizeof(kAlertChoices[0]);
	for (int32 i = 0; i < count; i++) {
		BMessage* message = new BMessage(kMsgAlert);
		message->AddInt32(kFieldMinutes, kAlertChoices[i]);
		BMenuItem* choice = new BMenuItem(
			alert_label(kAlertChoices[i]).String(), message);
		fAlertMenu->AddItem(choice);
		if (kAlertChoices[i] == minutes) {
			choice->SetMarked(true);
			found = true;
		}
	}
	if (!found) {
		// A custom alarm (left alone, shown disabled) or a time the menu
		// does not list.
		BMessage* message = new BMessage(kMsgAlert);
		message->AddInt32(kFieldMinutes, minutes);
		BMenuItem* other = new BMenuItem(alert_label(minutes).String(),
			message);
		other->SetEnabled(minutes != kCalAlertCustom);
		fAlertMenu->AddItem(other);
		other->SetMarked(true);
	}
}


void
EventWindow::_StartLoad(int32 purpose)
{
	BMessage request(kCalIoLoad);
	request.AddRef(kCalIoFieldRef, &fRef);
	request.AddInt32(kCalIoFieldPurpose, purpose);
	if (!_Send(&request)) {
		if (purpose == kPurposeOpen) {
			fState = kEventWindowFailed;
			_UpdateControls();
		}
		return;
	}
	if (purpose == kPurposeReload || purpose == kPurposeKeep) {
		fState = kEventWindowBusy;
		_UpdateControls();
	}
}


void
EventWindow::_Loaded(BMessage* reply)
{
	int32 purpose = reply->GetInt32(kCalIoFieldPurpose, kPurposeOpen);
	status_t status = reply->GetInt32(kCalIoFieldStatus, B_ERROR);
	BString detail = reply->GetString(kCalIoFieldError, "");

	if (purpose == kPurposeMaster) {
		CalICalComponent master;
		CalEventAttributes derived;
		BString content = reply->GetString(kCalIoFieldContent, "");
		BString error;
		if (status == B_OK
			&& CalICalendar::Parse(content.String(), content.Length(),
				&master, &error) == B_OK
			&& CalEventAttributes::Derive(master, "", &derived, &error)
				== B_OK) {
			fRrule = derived.rrule;
			_UpdateInfo();
		}
		return;
	}

	if (status != B_OK) {
		if (purpose == kPurposeOpen)
			fState = kEventWindowFailed;
		else
			fState = kEventWindowReady;
		_SetError(with_error(B_TRANSLATE("Could not read the event: %error%"),
			status, detail));
		_UpdateControls();
		return;
	}

	fState = kEventWindowReady;
	_SetError(BString());
	_Adopt(reply, purpose == kPurposeKeep);
	_SetStale(false);

	// The repeat rule of an occurrence is its master's (section 3.4).
	CalEventAttributes derived;
	BString error;
	if (purpose == kPurposeOpen && fContext.store != NULL
		&& CalEventAttributes::Derive(fCalendar, "", &derived, &error) == B_OK
		&& derived.hasRecurrenceId) {
		CalEvent master;
		if (fContext.store->FindEvent(CalKey(derived.uid.String()), &master)
			&& master.IsSeriesMaster()) {
			BMessage request(kCalIoLoad);
			request.AddRef(kCalIoFieldRef, &master.ref);
			request.AddInt32(kCalIoFieldPurpose, kPurposeMaster);
			_Send(&request);
		}
	}
}


// Takes the file of a reply (kCalIoLoaded, kCalIoChecked, a refused
// kCalIoWritten) as the window's base. With keepDraft the fields stay as
// the user left them.
void
EventWindow::_Adopt(const BMessage* reply, bool keepDraft)
{
	entry_ref ref;
	if (reply->FindRef(kCalIoFieldRef, &ref) == B_OK)
		fRef = ref;
	fVersion = CalEventIo::GetVersion(reply);
	CalEventIo::GetSync(reply, &fSync);
	fCalendarName = reply->GetString(kCalIoFieldCalendarName, "");
	fBaseContent = reply->GetString(kCalIoFieldContent, "");

	BString error;
	status_t status = CalICalendar::Parse(fBaseContent.String(),
		fBaseContent.Length(), &fCalendar, &error);
	CalEventDraft draft;
	if (status == B_OK)
		status = CalEventDraft::FromCalendar(fCalendar, *fContext.zone, &draft);
	if (status != B_OK) {
		// Load parsed the same text; this does not happen.
		fState = kEventWindowFailed;
		_SetError(with_error(B_TRANSLATE("Could not read the event: %error%"),
			status, error));
		return;
	}

	fHasSource = _FindSourceOfRef(&fSource);
	draft.calendarKey = fHasSource ? fSource.key : BString();
	fViewOnly = fSync.readonly;
	fBase = draft;
	_BuildCalendarMenu();
	if (!keepDraft)
		_ShowDraft();
	_UpdateNote();
	_UpdateInfo();
	_UpdateTitle();
}


void
EventWindow::_ShowDraft()
{
	const CalLocale& locale = *fContext.locale;
	fTitle->SetText(fBase.title.String());
	fLocation->SetText(fBase.location.String());
	fNotes->SetText(fBase.notes.String());
	fAllDay->SetValue(fBase.allDay ? B_CONTROL_ON : B_CONTROL_OFF);
	fStartDate->SetText(
		CalFormatDateField(locale, fBase.start.date).String());
	fEndDate->SetText(CalFormatDateField(locale, fBase.end.date).String());
	if (fBase.allDay) {
		fStartTime->SetText(
			CalFormatTimeField(locale, kDefaultStartHour, 0).String());
		fEndTime->SetText(
			CalFormatTimeField(locale, kDefaultEndHour, 0).String());
	} else {
		fStartTime->SetText(CalFormatTimeField(locale, fBase.start.hour,
			fBase.start.minute).String());
		fEndTime->SetText(CalFormatTimeField(locale, fBase.end.hour,
			fBase.end.minute).String());
	}
	_BuildAlertMenu(fBase.alertMinutes);
	_UpdateTimeFields();
}


void
EventWindow::_UpdateControls()
{
	bool ready = fState == kEventWindowReady;
	bool editable = ready && !fViewOnly;
	fTitle->SetEnabled(editable);
	fAllDay->SetEnabled(editable);
	fStartDate->SetEnabled(editable);
	fStartTime->SetEnabled(editable);
	fEndDate->SetEnabled(editable);
	fEndTime->SetEnabled(editable);
	fLocation->SetEnabled(editable);
	fNotes->MakeEditable(editable);
	bool movable = fIsNew || (fHasSource && fSource.IsLocal()
		&& fSync.account.IsEmpty() && fSync.href.IsEmpty());
	fCalendarField->SetEnabled(editable && movable && !fCalendars.empty());
	fAlertField->SetEnabled(editable
		&& fBase.alertMinutes != kCalAlertCustom);
	fSaveButton->SetEnabled(editable && !fStale
		&& (!fIsNew || !fCalendars.empty()));
	set_visible(fDeleteButton, !fIsNew);
	fDeleteButton->SetEnabled(editable && !fIsNew);
	fReloadButton->SetEnabled(ready);
	fKeepButton->SetEnabled(ready);
}


void
EventWindow::_UpdateNote()
{
	BString text;
	CalEventAttributes derived;
	BString error;
	bool hasDerived = !fIsNew
		&& CalEventAttributes::Derive(fCalendar, "", &derived, &error) == B_OK;
	if (fViewOnly) {
		text = B_TRANSLATE("This event repeats. Changes to repeating events "
			"are not supported yet; use Outlook on the web to change it.");
	} else if (hasDerived && !derived.rrule.IsEmpty()) {
		text = B_TRANSLATE("This calendar entry repeats; the repeats are not "
			"shown in this version.");
	}
	if (!fViewOnly && fSync.synthesised && !fBase.notes.IsEmpty()) {
		if (!text.IsEmpty())
			text << "\n";
		text << B_TRANSLATE("Saving sends the notes as plain text; "
			"formatting added on the server is replaced.");
	}
	if (fIsNew && fCalendars.empty()) {
		text = B_TRANSLATE("There is no calendar to add the event to yet. "
			"Calendars appear once an account has synchronised them.");
	}
	fNote->SetText(text.String());
	set_visible(fNote, !text.IsEmpty());
}


void
EventWindow::_UpdateInfo()
{
	CalEventAttributes derived;
	BString error;
	bool hasDerived = !fIsNew
		&& CalEventAttributes::Derive(fCalendar, "", &derived, &error) == B_OK;

	BString people;
	if (hasDerived && !derived.organizer.IsEmpty()) {
		people = B_TRANSLATE("Organiser: %name%");
		people.ReplaceFirst("%name%", derived.organizer);
	}
	if (hasDerived && !derived.attendees.IsEmpty()) {
		BString attendees(B_TRANSLATE("Attendees: %names%"));
		attendees.ReplaceFirst("%names%", derived.attendees);
		if (!people.IsEmpty())
			people << "\n";
		people << attendees;
	}
	fPeople->SetText(people.String());
	set_visible(fPeople, !people.IsEmpty());

	BString zone;
	if (hasDerived && !derived.tz.IsEmpty()
		&& derived.tz.ICompare("UTC") != 0
		&& derived.tz.ICompare("Etc/UTC") != 0) {
		zone = B_TRANSLATE("Created in %zone%");
		zone.ReplaceFirst("%zone%", derived.tz);
	}
	fZone->SetText(zone.String());
	set_visible(fZone, !zone.IsEmpty());

	BString repeat;
	if (hasDerived && derived.hasRecurrenceId && fViewOnly)
		repeat = CalDescribeRepeat(*fContext.locale, fRrule.String());
	else if (hasDerived && !derived.rrule.IsEmpty())
		repeat = CalDescribeRepeat(*fContext.locale, derived.rrule.String());
	fRepeat->SetText(repeat.String());
	set_visible(fRepeat, !repeat.IsEmpty());

	BString sync;
	if (!fIsNew) {
		bool local = fHasSource && fSource.IsLocal()
			&& fSync.account.IsEmpty() && fSync.href.IsEmpty();
		if (!fSync.error.IsEmpty()) {
			sync = B_TRANSLATE("Not synced: %error%");
			sync.ReplaceFirst("%error%", fSync.error);
		} else if (local)
			sync = B_TRANSLATE("Local calendar, not synced");
		else if (fSync.href.IsEmpty() || fSync.dirty)
			sync = B_TRANSLATE("Waiting to sync");
		else
			sync = B_TRANSLATE("Synced");
	}
	fSyncLine->SetText(sync.String());
	set_visible(fSyncLine, !sync.IsEmpty());
}


void
EventWindow::_UpdateTimeFields()
{
	bool allDay = fAllDay->Value() == B_CONTROL_ON;
	set_visible(fStartTime, !allDay);
	set_visible(fEndTime, !allDay);
}


void
EventWindow::_UpdateTitle()
{
	if (fIsNew)
		SetTitle(B_TRANSLATE("New event"));
	else if (fBase.title.IsEmpty())
		SetTitle(B_TRANSLATE("Untitled"));
	else
		SetTitle(fBase.title.String());
	// SetTitle also renames the looper ("w>" plus the title); the window
	// is found by its name.
	SetName(kUiWindowEvent);
}


void
EventWindow::_SetError(const BString& text)
{
	fError->SetText(text.String());
	set_visible(fError, !text.IsEmpty());
}


void
EventWindow::_SetStale(bool stale)
{
	fStale = stale;
	set_visible(fStaleBar, stale);
	_UpdateControls();
}


const CalSource*
EventWindow::_ChosenCalendar() const
{
	BMenuItem* item = fCalendarMenu->FindMarked();
	if (item == NULL || item->Message() == NULL)
		return NULL;
	int32 index = item->Message()->GetInt32(kFieldIndex, -1);
	if (index < 0 || index >= (int32)fCalendars.size())
		return NULL;
	return &fCalendars[index];
}


bool
EventWindow::_FindSourceOfRef(CalSource* source) const
{
	std::vector<CalSource> sources;
	fContext.sources->GetSources(&sources);
	for (size_t i = 0; i < sources.size(); i++) {
		if (sources[i].node.device == fRef.device
			&& sources[i].node.node == fRef.directory) {
			*source = sources[i];
			return true;
		}
	}
	return false;
}


void
EventWindow::_Save()
{
	if (fState != kEventWindowReady || fViewOnly || fStale)
		return;
	CalEventDraft draft = CurrentDraft();
	CalDraftProblem problem = draft.Validate();
	if (problem != CAL_DRAFT_VALID) {
		_SetError(CalDraftProblemText(problem));
		return;
	}

	BMessage request(fIsNew ? kCalIoCreate : kCalIoSave);
	status_t status = CalEventIo::AddDraft(&request, draft, *fContext.zone);
	if (status != B_OK) {
		_SetError(with_error(B_TRANSLATE("Could not save the event: %error%"),
			status, BString()));
		return;
	}
	const CalSource* calendar = _ChosenCalendar();
	if (fIsNew) {
		if (calendar == NULL) {
			_SetError(BString(B_TRANSLATE(
				"Choose a calendar for the event.")));
			return;
		}
	} else {
		request.AddRef(kCalIoFieldRef, &fRef);
		CalEventIo::AddVersion(&request, fVersion);
		request.AddString(kCalIoFieldContent, fBaseContent);
		// A move to another calendar (the menu offers one only for an
		// event of a local calendar).
		if (calendar != NULL && (!fHasSource || calendar->key == fSource.key))
			calendar = NULL;
	}
	if (calendar != NULL) {
		request.AddString(kCalIoFieldCalendarKey, calendar->key);
		request.AddString(kCalIoFieldCalendarPath, calendar->path);
		request.AddString(kCalIoFieldCalendarName, calendar->calendarName);
	}

	_SetError(BString());
	if (_Send(&request)) {
		fState = kEventWindowBusy;
		_UpdateControls();
	}
}


void
EventWindow::_Delete()
{
	if (fIsNew || fViewOnly || fState != kEventWindowReady)
		return;
	if (fContext.confirmDeletes) {
		BString text;
		if (!fSync.href.IsEmpty()) {
			text = B_TRANSLATE("The event is moved to the Trash and removed "
				"from the server at the next sync. The first removal after "
				"setting up the account has to be approved with emctl or "
				"Settings.");
		} else
			text = B_TRANSLATE("The event is moved to the Trash.");
		int32 answer = _Ask(kEventAlertDelete, text);
		if (answer != 1 && answer != 2)
			return;
		BMessage confirmed(kEventWindowMsgDeleteConfirmed);
		confirmed.AddBool(kFieldAskAgain, answer == 2);
		_PostToApplication(&confirmed);
		if (answer == 1)
			fContext.confirmDeletes = false;
	}

	BMessage request(kCalIoDelete);
	request.AddRef(kCalIoFieldRef, &fRef);
	_SetError(BString());
	if (_Send(&request)) {
		fState = kEventWindowBusy;
		_UpdateControls();
	}
}


void
EventWindow::_Written(BMessage* reply)
{
	status_t status = reply->GetInt32(kCalIoFieldStatus, B_ERROR);
	int32 kind = reply->GetInt32(kCalIoFieldKind, CAL_WRITE_EDIT);
	BString detail = reply->GetString(kCalIoFieldError, "");
	fState = kEventWindowReady;

	if (status == B_OK) {
		entry_ref ref;
		if (reply->FindRef(kCalIoFieldRef, &ref) == B_OK)
			fRef = ref;
		if (kind == CAL_WRITE_CREATE) {
			BMessage used(kEventWindowMsgCalendarUsed);
			const CalSource* calendar = _ChosenCalendar();
			used.AddString(kFieldKey, calendar != NULL ? calendar->key
				: BString());
			_PostToApplication(&used);
		}
		fClosing = true;
		PostMessage(B_QUIT_REQUESTED);
		_UpdateControls();
		return;
	}

	if (status == B_MISMATCHED_VALUES) {
		// Never written over: the user chooses (section 4.2).
		_SetStale(true);
		return;
	}

	BString text;
	if (status == B_NOT_ALLOWED) {
		text = kind == CAL_WRITE_DELETE
			? B_TRANSLATE("This event cannot be deleted here.")
			: B_TRANSLATE("This event cannot be changed here.");
		if (!detail.IsEmpty())
			text << "\n" << detail;
	} else if (kind == CAL_WRITE_DELETE) {
		text = with_error(B_TRANSLATE(
			"Could not move the event to the Trash: %error%"), status, detail);
	} else {
		text = with_error(B_TRANSLATE("Could not save the event: %error%"),
			status, detail);
	}
	_SetError(text);
	_UpdateControls();
}


void
EventWindow::_Check()
{
	if (fIsNew || fState != kEventWindowReady || fCheckPending)
		return;
	BMessage request(kCalIoCheck);
	request.AddRef(kCalIoFieldRef, &fRef);
	CalEventIo::AddVersion(&request, fVersion);
	request.AddString(kCalIoFieldContent, fBaseContent);
	fCheckPending = _Send(&request);
}


void
EventWindow::_Checked(BMessage* reply)
{
	fCheckPending = false;
	if (fState != kEventWindowReady
		|| !reply->GetBool(kCalIoFieldChanged, false))
		return;
	if (reply->GetBool(kCalIoFieldSameContent, false)) {
		// Only the sync attributes moved on (a push completed): the event
		// still reads as shown, and so do the fields.
		_Adopt(reply, true);
		_UpdateControls();
		return;
	}
	if (!HasChanges()) {
		_Adopt(reply, false);
		_UpdateControls();
		return;
	}
	_SetStale(true);
}


bool
EventWindow::_Send(BMessage* request)
{
	status_t status = fContext.io.SendMessage(request, this, kPostTimeout);
	if (status != B_OK) {
		_SetError(with_error(B_TRANSLATE(
			"Could not reach the calendar files: %error%"), status,
			BString()));
		return false;
	}
	return true;
}


int32
EventWindow::_Ask(EventAlertKind kind, const BString& text)
{
	if (fAlert)
		return fAlert(kind, text);
	BAlert* alert;
	if (kind == kEventAlertDelete) {
		alert = new BAlert(B_TRANSLATE("Delete event"), text.String(),
			B_TRANSLATE("Cancel"), B_TRANSLATE("Don't ask again"),
			B_TRANSLATE("Move to Trash"), B_WIDTH_AS_USUAL, B_OFFSET_SPACING,
			B_WARNING_ALERT);
	} else {
		alert = new BAlert(B_TRANSLATE("Discard changes"), text.String(),
			B_TRANSLATE("Keep editing"), B_TRANSLATE("Discard"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	}
	alert->SetShortcut(0, B_ESCAPE);
	return alert->Go();
}


void
EventWindow::_PostToApplication(BMessage* message)
{
	fContext.application.SendMessage(message, (BHandler*)NULL,
		kPostTimeout);
}


// #pragma mark - ImportWindow


ImportWindow::ImportWindow(const EventWindowContext& context, BRect frame,
	const entry_ref& ref)
	:
	BWindow(frame, B_TRANSLATE("Calendar file"), B_TITLED_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_CLOSE_ON_ESCAPE),
	fContext(context),
	fState(kImportWindowLoading),
	fRef(ref),
	fAddedCount(0),
	fHasFirst(false),
	fFirstStart(0),
	fFirstAllDay(false)
{
	if (ref.name != NULL)
		SetTitle(ref.name);
	_Build();
	_BuildCalendarMenu();
	_UpdateControls();

	BMessage request(kCalIoReadFile);
	request.AddRef(kCalIoFieldRef, &fRef);
	status_t status = fContext.io.SendMessage(&request, this, kPostTimeout);
	if (status != B_OK) {
		fState = kImportWindowFailed;
		_SetError(with_error(B_TRANSLATE(
			"Could not reach the calendar files: %error%"), status,
			BString()));
		_UpdateControls();
	}
}


void
ImportWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgImportAdd:
			_Add();
			break;
		case kMsgImportCancel:
			PostMessage(B_QUIT_REQUESTED);
			break;
		case kMsgImportCalendar:
			_UpdateControls();
			break;
		case kCalIoFileRead:
			_FileRead(message);
			break;
		case kCalIoImported:
			_Imported(message);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


/*static*/ BString
ImportWindow::DescribeItem(const CalImportItem& item, const CalZone& zone,
	const CalLocale& locale)
{
	BString line(item.summary.IsEmpty() ? BString(B_TRANSLATE("Untitled"))
		: item.summary);
	if (item.hasTimes) {
		BString when;
		if (item.allDay) {
			CalDate first = CalUtcFields(item.start).date;
			CalDate last = CalUtcFields(item.end).date.AddDays(-1);
			if (last < first)
				last = first;
			if (last == first) {
				when = B_TRANSLATE("%date%, all day");
				when.ReplaceFirst("%date%", CalFormatDateField(locale, first));
			} else {
				when = B_TRANSLATE("%first% to %last%, all day");
				when.ReplaceFirst("%first%",
					CalFormatDateField(locale, first));
				when.ReplaceFirst("%last%", CalFormatDateField(locale, last));
			}
		} else {
			CalDateTime start = zone.ToLocal(item.start);
			CalDateTime end = zone.ToLocal(item.end);
			if (start.date == end.date) {
				when = B_TRANSLATE("%date% %start% to %end%");
				when.ReplaceFirst("%date%",
					CalFormatDateField(locale, start.date));
			} else {
				when = B_TRANSLATE("%startdate% %start% to %enddate% %end%");
				when.ReplaceFirst("%startdate%",
					CalFormatDateField(locale, start.date));
				when.ReplaceFirst("%enddate%",
					CalFormatDateField(locale, end.date));
			}
			when.ReplaceFirst("%start%",
				CalFormatTimeField(locale, start.hour, start.minute));
			when.ReplaceFirst("%end%",
				CalFormatTimeField(locale, end.hour, end.minute));
		}
		BString both(B_TRANSLATE("%title%, %when%"));
		both.ReplaceFirst("%title%", line);
		both.ReplaceFirst("%when%", when);
		line = both;
	}
	BString text;
	switch (item.problem) {
		case CAL_IMPORT_REPEATING:
			text = B_TRANSLATE("%event% (repeats: repeating events cannot "
				"be added yet)");
			break;
		case CAL_IMPORT_UNUSABLE:
			text = item.error.IsEmpty()
				? BString(B_TRANSLATE("%event% (cannot be added)"))
				: BString(B_TRANSLATE("%event% (cannot be added: "
					"%reason%)"));
			text.ReplaceFirst("%reason%", item.error);
			break;
		default:
			text = "%event%";
			break;
	}
	text.ReplaceFirst("%event%", line);
	return text;
}


void
ImportWindow::_Build()
{
	SetName(kUiWindowImport);
	if (!fContext.application.IsValid())
		fContext.application = be_app_messenger;

	fNote = info_text(kUiImportNote, false, B_PANEL_TEXT_COLOR);
	fNote->SetText(B_TRANSLATE("Reading the file…"));
	fList = new BListView(kUiImportEvents, B_SINGLE_SELECTION_LIST);
	BScrollView* scroll = new BScrollView(NULL, fList, 0, false, true);
	font_height metrics;
	be_plain_font->GetHeight(&metrics);
	float line = ceilf(metrics.ascent + metrics.descent + metrics.leading);
	scroll->SetExplicitMinSize(BSize(line * 20, line * 6));

	fCalendarMenu = new BPopUpMenu(kUiImportCalendar);
	fCalendarField = new BMenuField(kUiImportCalendar,
		B_TRANSLATE("Add to:"), fCalendarMenu);
	fError = info_text(kUiImportError, false, B_FAILURE_COLOR);
	fCancelButton = new BButton(kUiImportCancel, B_TRANSLATE("Cancel"),
		new BMessage(kMsgImportCancel));
	CalSetButtonIcon(fCancelButton, kCalIconCancel, false);
	fAddButton = new BButton(kUiImportAdd, B_TRANSLATE("Add to calendar"),
		new BMessage(kMsgImportAdd));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fNote)
		.Add(scroll, 1.0f)
		.Add(fCalendarField)
		.Add(fError)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fCancelButton)
			.Add(fAddButton)
		.End();

	SetDefaultButton(fAddButton);
	set_visible(fError, false);
	set_visible(fCalendarField, fContext.accountCalendars);
}


// The enabled calendars, as for a new event; the default calendar (else
// the first) is marked.
void
ImportWindow::_BuildCalendarMenu()
{
	BMenuItem* item;
	while ((item = fCalendarMenu->RemoveItem((int32)0)) != NULL)
		delete item;
	fCalendars.clear();
	std::vector<CalSource> sources;
	if (fContext.sources != NULL)
		fContext.sources->GetSources(&sources);
	for (size_t i = 0; i < sources.size(); i++) {
		if (sources[i].enabled)
			fCalendars.push_back(sources[i]);
	}
	bool manyAccounts = false;
	for (size_t i = 1; i < fCalendars.size(); i++) {
		if (fCalendars[i].accountName != fCalendars[0].accountName)
			manyAccounts = true;
	}
	int32 marked = fCalendars.empty() ? -1 : 0;
	for (size_t i = 0; i < fCalendars.size(); i++) {
		BString label(fCalendars[i].calendarName);
		if (manyAccounts) {
			label = B_TRANSLATE("%calendar% (%account%)");
			label.ReplaceFirst("%calendar%", fCalendars[i].calendarName);
			label.ReplaceFirst("%account%", fCalendars[i].accountName);
		}
		BMessage* message = new BMessage(kMsgImportCalendar);
		message->AddInt32(kFieldIndex, (int32)i);
		message->AddString(kFieldKey, fCalendars[i].key);
		fCalendarMenu->AddItem(new CalendarMenuItem(label.String(), message,
			CalCalendarStripeColour(CalColourIndex(fCalendars[i].key.String(),
				fCalendars[i].colourIndex))));
		if (fCalendars[i].key == fContext.defaultCalendar)
			marked = (int32)i;
	}
	if (marked >= 0)
		fCalendarMenu->ItemAt(marked)->SetMarked(true);
}


const CalSource*
ImportWindow::_ChosenCalendar() const
{
	BMenuItem* marked = fCalendarMenu->FindMarked();
	if (marked == NULL || marked->Message() == NULL)
		return NULL;
	int32 index = marked->Message()->GetInt32(kFieldIndex, -1);
	if (index < 0 || index >= (int32)fCalendars.size())
		return NULL;
	return &fCalendars[index];
}


void
ImportWindow::_FileRead(BMessage* reply)
{
	status_t status = reply->GetInt32(kCalIoFieldStatus, B_ERROR);
	if (status == B_OK)
		status = reply->FindString(kCalIoFieldContent, &fContent);
	if (status != B_OK) {
		fState = kImportWindowFailed;
		if (status == B_BAD_VALUE)
			fNote->SetText(B_TRANSLATE("This is not a file."));
		else if (status == B_BUFFER_OVERFLOW) {
			fNote->SetText(B_TRANSLATE("The file is too large to be a "
				"calendar file."));
		} else {
			fNote->SetText(with_error(B_TRANSLATE(
				"The file could not be read: %error%"), status,
				BString()).String());
		}
		_UpdateControls();
		return;
	}

	BString error;
	status = CalImport::Parse(fContent.String(), fContent.Length(),
		*fContext.zone, &fItems, &error);
	if (status != B_OK) {
		fState = kImportWindowFailed;
		BString text(B_TRANSLATE("This is not a calendar file the Calendar "
			"can read."));
		if (!error.IsEmpty())
			text << "\n" << error;
		fNote->SetText(text.String());
		_UpdateControls();
		return;
	}
	fAdded.assign(fItems.size(), false);
	fState = kImportWindowReady;
	if (fItems.empty())
		fNote->SetText(B_TRANSLATE("This file has no events."));
	else if (CalImport::CountAddable(fItems) == 0) {
		fNote->SetText(B_TRANSLATE("None of the events of this file can be "
			"added."));
	} else {
		fNote->SetText(B_TRANSLATE("Add to calendar copies the events of "
			"this file into the calendar below as new events."));
	}
	_FillList();
	_UpdateControls();
}


void
ImportWindow::_FillList()
{
	while (fList->CountItems() > 0)
		delete fList->RemoveItem((int32)0);
	for (size_t i = 0; i < fItems.size(); i++) {
		BString line = DescribeItem(fItems[i], *fContext.zone,
			*fContext.locale);
		if (fAdded[i]) {
			BString added(B_TRANSLATE("%event% (added)"));
			added.ReplaceFirst("%event%", line);
			line = added;
		}
		fList->AddItem(new BStringItem(line.String()));
	}
}


void
ImportWindow::_Add()
{
	if (fState != kImportWindowReady)
		return;
	const CalSource* calendar = _ChosenCalendar();
	if (calendar == NULL)
		return;
	BMessage request(kCalIoImport);
	request.AddString(kCalIoFieldContent, fContent);
	request.AddString(kCalIoFieldCalendarPath, calendar->path);
	request.AddString(kCalIoFieldCalendarKey, calendar->key);
	request.AddString(kCalIoFieldCalendarName, calendar->calendarName);
	int32 count = 0;
	for (size_t i = 0; i < fItems.size(); i++) {
		if (fItems[i].problem == CAL_IMPORT_OK && !fAdded[i]) {
			request.AddInt32(kCalIoFieldIndex, (int32)i);
			count++;
		}
	}
	if (count == 0)
		return;
	_SetError(BString());
	status_t status = fContext.io.SendMessage(&request, this, kPostTimeout);
	if (status != B_OK) {
		_SetError(with_error(B_TRANSLATE(
			"Could not reach the calendar files: %error%"), status,
			BString()));
		return;
	}
	fState = kImportWindowBusy;
	_UpdateControls();
}


void
ImportWindow::_Imported(BMessage* reply)
{
	status_t status = reply->GetInt32(kCalIoFieldStatus, B_ERROR);
	int32 added = 0;
	int32 index;
	for (int32 i = 0; reply->FindInt32(kCalIoFieldIndex, i, &index) == B_OK;
			i++) {
		if (index < 0 || index >= (int32)fItems.size() || fAdded[index])
			continue;
		fAdded[index] = true;
		added++;
		if (!fHasFirst && fItems[index].hasTimes) {
			fHasFirst = true;
			fFirstStart = fItems[index].start;
			fFirstAllDay = fItems[index].allDay;
		}
	}
	fAddedCount += added;
	fState = kImportWindowReady;

	const CalSource* calendar = _ChosenCalendar();
	if (added > 0) {
		BMessage used(kEventWindowMsgCalendarUsed);
		used.AddString(kFieldKey, calendar != NULL ? calendar->key
			: BString());
		fContext.application.SendMessage(&used, (BHandler*)NULL,
			kPostTimeout);
		BMessage imported(kImportWindowMsgImported);
		imported.AddInt32("count", added);
		if (fHasFirst) {
			imported.AddInt64(kCalFieldStart, fFirstStart);
			imported.AddBool(kCalFieldAllDay, fFirstAllDay);
		}
		imported.AddString("calendar", calendar != NULL
			? calendar->calendarName : BString());
		fContext.application.SendMessage(&imported, (BHandler*)NULL,
			kPostTimeout);
	}

	if (status == B_OK) {
		PostMessage(B_QUIT_REQUESTED);
		_UpdateControls();
		return;
	}
	_FillList();
	_SetError(with_error(B_TRANSLATE(
		"Not every event could be added: %error%"), status,
		reply->GetString(kCalIoFieldError, "")));
	_UpdateControls();
}


void
ImportWindow::_UpdateControls()
{
	int32 pending = 0;
	for (size_t i = 0; i < fItems.size() && i < fAdded.size(); i++) {
		if (fItems[i].problem == CAL_IMPORT_OK && !fAdded[i])
			pending++;
	}
	bool ready = fState == kImportWindowReady;
	fAddButton->SetEnabled(ready && pending > 0
		&& _ChosenCalendar() != NULL);
	fCalendarField->SetEnabled(ready && pending > 0);
}


void
ImportWindow::_SetError(const BString& text)
{
	fError->SetText(text.String());
	set_visible(fError, !text.IsEmpty());
}
