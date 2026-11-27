/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_ICALENDAR_H
#define HAIKU_CALENDAR_ICALENDAR_H


// iCalendar reader and writer written from RFC 5545: sections 3.6 and 3.12
// of docs/design/phase5.md (package P5-4b). Implemented in src/libcal.
// Pure code: no file system, no time zone database, no global state; every
// function is safe to call from any thread on objects it owns.
//
// Model. An object is a tree of CalICalComponent ("VCALENDAR" at the root).
// VCALENDAR, VEVENT and VALARM are parsed into properties and child
// components. Every other component (VTIMEZONE, VTODO, VJOURNAL,
// VFREEBUSY, X- components, and anything inside them) is kept raw: its
// unfolded content lines between its BEGIN and END are stored as they were
// read and written back unchanged. A parsed property keeps its unfolded
// source line too, and is written back from it until it is changed, so
// unknown properties and parameters round-trip byte for byte (apart from
// line ends and folding).
//
// Reader (Parse). Accepts CRLF or LF line ends, folded and unfolded long
// lines (a line starting with a space or a tab continues the previous one),
// a leading UTF-8 BOM and blank lines. Names of properties, parameters and
// components are case-insensitive and stored in upper case; values are
// kept as written. Refused with B_BAD_DATA and a message naming the line:
// invalid UTF-8, control characters other than a tab, a line without a
// name or a colon, a bad parameter, unbalanced BEGIN/END, anything before
// BEGIN:VCALENDAR or after its END, and the limits (by default 4 MiB of
// input and 20000 content lines, CalICalLimits; 1 MiB per unfolded line
// and nesting depth 8 always).
//
// Writer (Write). CRLF line ends, lines folded at 75 octets (never inside
// a UTF-8 sequence), parameter values quoted when they contain ':', ';' or
// ','. Refuses (B_BAD_VALUE) a name that is not an iana-token or x-name, a
// parameter value with a DQUOTE or a control character and a value with a
// control character other than a tab: TEXT values must go through
// SetText(), which escapes them.


#include <stddef.h>

#include <vector>

#include <String.h>
#include <SupportDefs.h>


// #pragma mark - CalICalDateTime


// A DATE or DATE-TIME value (RFC 5545 3.3.4, 3.3.5). Exactly one of three
// forms for a DATE-TIME: UTC (utc), with a zone (tzid not empty) or
// floating (neither). A DATE has dateOnly set and no zone.
struct CalICalDateTime {
							CalICalDateTime();

			int32			year;			// 0 .. 9999
			int32			month;			// 1 .. 12
			int32			day;			// 1 .. days of the month
			int32			hour;			// 0 .. 23; 0 for a DATE
			int32			minute;			// 0 .. 59
			int32			second;			// 0 .. 60 (a leap second is kept)
			bool			dateOnly;		// VALUE=DATE
			bool			utc;			// a trailing "Z"
			BString			tzid;			// the TZID parameter, as written

			bool			IsFloating() const;	// a DATE-TIME without Z or TZID
			bool			IsValid() const;	// fields in range
			bool			operator==(const CalICalDateTime& other) const;
};


// #pragma mark - CalICalProperty


class CalICalProperty {
public:
							CalICalProperty();
							CalICalProperty(const char* name,
								const char* value);	// value in its written (escaped) form

			const BString&	Name() const;			// upper case
			const BString&	Value() const;			// as written: TEXT is still escaped
			void			SetValue(const char* value);

			// TEXT values (RFC 5545 3.3.11).
			BString			Text() const;			// the value unescaped
			void			SetText(const char* text);	// escapes \ ; , and line ends (CRLF, CR, LF become \n); other control characters are dropped
			std::vector<BString> TextList() const;	// split at unescaped commas, each unescaped (CATEGORIES)
			void			SetTextList(const std::vector<BString>& items);

			// Parameters, in document order; names upper case, values
			// without their quotes.
			int32			CountParameters() const;
			const BString&	ParameterNameAt(int32 index) const;
			const std::vector<BString>&	ParameterValuesAt(int32 index) const;
			const char*		Parameter(const char* name) const;	// the first value of the first parameter of that name (case-insensitive); NULL if absent
			void			SetParameter(const char* name, const char* value);	// replaces every parameter of that name with one value; NULL removes them
			void			AddParameter(const char* name,
								const std::vector<BString>& values);	// appended, even if the name exists

			const BString&	SourceLine() const;	// the unfolded line as read; empty once the property was changed or for one built in code

private:
	friend	class CalICalendar;

			struct ParameterEntry {
				BString					name;
				std::vector<BString>	values;
			};

			BString			fName;
			BString			fValue;
			std::vector<ParameterEntry>	fParameters;
			BString			fSource;
};


// #pragma mark - CalICalComponent


class CalICalComponent {
public:
							CalICalComponent();
	explicit				CalICalComponent(const char* name);

			const BString&	Name() const;				// upper case
			void			SetName(const char* name);

			// Parsed components (VCALENDAR, VEVENT, VALARM).
			std::vector<CalICalProperty>&		Properties();
			const std::vector<CalICalProperty>&	Properties() const;
			std::vector<CalICalComponent>&		Components();
			const std::vector<CalICalComponent>&	Components() const;

			const CalICalProperty*	Property(const char* name) const;	// the first of that name (case-insensitive), NULL if none
			CalICalProperty*		Property(const char* name);
			std::vector<const CalICalProperty*>	PropertiesNamed(const char* name) const;
			CalICalProperty&		AddProperty(const CalICalProperty& property);	// appended; returns the stored copy
			CalICalProperty&		SetProperty(const CalICalProperty& property);	// replaces the first of its name and removes the others, or appends
			int32				RemoveProperties(const char* name);	// returns the number removed

			const CalICalComponent*	Component(const char* name) const;	// the first child of that name, NULL if none
			std::vector<const CalICalComponent*>	ComponentsNamed(const char* name) const;
			CalICalComponent&	AddComponent(const CalICalComponent& component);

			// Raw components (every name but VCALENDAR, VEVENT and VALARM):
			// the unfolded lines between BEGIN and END, nested BEGIN and END
			// lines included. Empty for a parsed component.
			bool				IsRaw() const;
			const std::vector<BString>&	RawLines() const;
			void				SetRawLines(const std::vector<BString>& lines);	// makes the component raw; the lines are checked by Write()

private:
	friend	class CalICalendar;

			BString			fName;
			std::vector<CalICalProperty>		fProperties;
			std::vector<CalICalComponent>	fComponents;
			std::vector<BString>			fRawLines;
			bool			fRaw;
};


// #pragma mark - CalICalendar


// The input limits of Parse. The defaults suit one event file or an
// import; the sync server raises them for a feed (standalone-calendar.md
// 5.2).
struct CalICalLimits {
			size_t			maxInput = 4 * 1024 * 1024;	// bytes
			size_t			maxLines = 20000;			// content lines, unfolded
};


class CalICalendar {
public:
	static	status_t		Parse(const char* text, size_t length,
								CalICalComponent* calendar, BString* error,
								const CalICalLimits& limits = CalICalLimits());
								// B_OK with the VCALENDAR root; B_BAD_DATA with a message ("... at line 12", the physical line) and *calendar reset to an empty VCALENDAR; B_BAD_VALUE for NULL arguments (text may be NULL when length is 0, which is B_BAD_DATA: no VCALENDAR)
	static	status_t		Write(const CalICalComponent& calendar,
								BString* out, BString* error = NULL);
								// B_OK and *out replaced; B_BAD_VALUE with a message naming the property and *out untouched
	static	void			InitCalendar(CalICalComponent* calendar);
								// an empty VCALENDAR with PRODID:-//Druware//HaikuCalendar//EN and VERSION:2.0
	// One event of a calendar on its own (an import, a feed): appends to
	// *calendar the VTIMEZONE components of source whose TZID one of
	// event's TZID parameters names (in source order), then event.
	static	void			SplitEvent(const CalICalComponent& source,
								const CalICalComponent& event,
								CalICalComponent* calendar);

	// TEXT escaping (RFC 5545 3.3.11). Unescape turns \\ \; \, \n \N into
	// their characters, drops the backslash of any other escape and keeps a
	// final lone backslash.
	static	BString			EscapeText(const char* text);
	static	BString			UnescapeText(const char* value);

	// DATE and DATE-TIME. ParseDateTime reads a property's value with its
	// VALUE and TZID parameters: the form follows the value (8 digits is a
	// DATE, also without VALUE=DATE); VALUE=DATE with a time, or
	// VALUE=DATE-TIME with a date only, is B_BAD_DATA; TZID is ignored on a
	// UTC value and on a DATE. ParseDateTimeList reads a comma-separated
	// list (EXDATE, RDATE; PERIOD values are B_BAD_DATA).
	static	status_t		ParseDateTime(const CalICalProperty& property,
								CalICalDateTime* out);
	static	status_t		ParseDateTimeList(const CalICalProperty& property,
								std::vector<CalICalDateTime>* out);
	static	status_t		ParseDateTimeValue(const char* value,
								CalICalDateTime* out);	// no parameters: DATE, floating or UTC
	static	BString			FormatDateTime(const CalICalDateTime& value);	// the value text: 20261110, 20261110T093000 or 20261110T093000Z
	static	CalICalProperty	DateTimeProperty(const char* name,
								const CalICalDateTime& value);	// with VALUE=DATE or TZID as the value needs; value must be IsValid()
	static	status_t		DateTimeListProperty(const char* name,
								const std::vector<CalICalDateTime>& values,
								CalICalProperty* out);	// B_BAD_VALUE if values is empty, one is invalid or they do not share one form (DATE, UTC, floating or the same TZID)

	// Epoch seconds. ToEpoch reads the fields as UTC (a DATE as midnight)
	// whatever the form; zones are resolved by CalEventZones. FromEpoch gives
	// a UTC DATE-TIME. Range: years 0 to 9999.
	static	status_t		ToEpoch(const CalICalDateTime& value, int64* seconds);
	static	status_t		FromEpoch(int64 seconds, CalICalDateTime* out);

	// DURATION (RFC 5545 3.3.6): [+|-]P(nW | nD[T...] | T(nH)(nM)(nS)) with
	// at least one part; parts in that order, any subset. At most 10^12 s.
	static	status_t		ParseDuration(const char* value, int64* seconds);
	static	BString			FormatDuration(int64 seconds);	// PnW is never written: P2D, -PT15M, PT1H30M, PT0S

	// The minutes before the start of the first VALARM of event whose
	// TRIGGER is a duration related to the start (the default RELATED) and
	// not after it; B_NAME_NOT_FOUND if there is none.
	static	status_t		AlarmMinutesBefore(const CalICalComponent& event,
								int32* minutes);
};


#endif	// HAIKU_CALENDAR_ICALENDAR_H
