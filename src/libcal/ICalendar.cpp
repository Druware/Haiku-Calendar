/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// iCalendar reader and writer (package P5-4b, sections 3.6 and 3.12 of
// docs/design/phase5.md), written from RFC 5545 sections 3.1 (content
// lines, folding), 3.2 (parameters), 3.3 (value types), 3.4 and 3.6
// (component structure).


#include <HaikuCalendar/ICalendar.h>

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <string>


namespace {


const size_t kMaxLine = 1024 * 1024;
const int32 kMaxDepth = 8;
const size_t kFoldOctets = 75;
const int64 kMaxDurationSeconds = 1000000000000LL;	// 10^12


std::string
upper(const char* text, size_t length)
{
	std::string result(text, length);
	for (size_t i = 0; i < result.size(); i++) {
		if (result[i] >= 'a' && result[i] <= 'z')
			result[i] = result[i] - 'a' + 'A';
	}
	return result;
}


bool
is_name_char(char c)
{
	return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
		|| (c >= '0' && c <= '9') || c == '-';
}


// iana-token or x-name (RFC 5545 3.1): one or more ALPHA, DIGIT or "-".
bool
is_valid_name(const char* name)
{
	if (name == NULL || name[0] == '\0')
		return false;
	for (const char* p = name; *p != '\0'; p++) {
		if (!is_name_char(*p))
			return false;
	}
	return true;
}


bool
is_control(unsigned char c)
{
	return (c < 0x20 && c != '\t') || c == 0x7f;
}


// RFC 3629 UTF-8: no overlong forms, no surrogates, at most U+10FFFF.
bool
is_valid_utf8(const char* text, size_t length)
{
	const unsigned char* p = (const unsigned char*)text;
	size_t i = 0;
	while (i < length) {
		unsigned char c = p[i];
		if (c < 0x80) {
			i++;
			continue;
		}
		size_t count;
		uint32 code;
		uint32 minimum;
		if ((c & 0xe0) == 0xc0) {
			count = 1;
			code = c & 0x1f;
			minimum = 0x80;
		} else if ((c & 0xf0) == 0xe0) {
			count = 2;
			code = c & 0x0f;
			minimum = 0x800;
		} else if ((c & 0xf8) == 0xf0) {
			count = 3;
			code = c & 0x07;
			minimum = 0x10000;
		} else
			return false;
		if (length - i <= count)
			return false;
		for (size_t k = 1; k <= count; k++) {
			if ((p[i + k] & 0xc0) != 0x80)
				return false;
			code = (code << 6) | (p[i + k] & 0x3f);
		}
		if (code < minimum || code > 0x10ffff
			|| (code >= 0xd800 && code <= 0xdfff))
			return false;
		i += count + 1;
	}
	return true;
}


bool
needs_quotes(const std::string& value)
{
	return value.find_first_of(":;,") != std::string::npos;
}


void
append_folded(std::string& out, const std::string& line)
{
	const char* p = line.data();
	size_t length = line.size();
	size_t start = 0;
	bool first = true;
	while (true) {
		size_t room = first ? kFoldOctets : kFoldOctets - 1;
		if (!first)
			out += ' ';
		if (length - start <= room) {
			out.append(p + start, length - start);
			out += "\r\n";
			return;
		}
		size_t cut = start + room;
		// Never cut inside a UTF-8 sequence: back up to a lead byte.
		while (cut > start && ((unsigned char)p[cut] & 0xc0) == 0x80)
			cut--;
		if (cut == start)
			cut = start + room;
		out.append(p + start, cut - start);
		out += "\r\n";
		start = cut;
		first = false;
	}
}


std::string
line_error(const char* what, size_t line)
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), " at line %zu", line);
	return std::string(what) + buffer;
}


// A logical (unfolded) content line and the physical line it began on.
struct Line {
	std::string	text;
	size_t		number;
};


struct ParsedLine {
	std::string	name;		// upper case
	std::vector<std::pair<std::string, std::vector<std::string> > >
				parameters;	// names upper case, values unquoted
	std::string	value;
};


// RFC 5545 3.1: contentline = name *(";" param) ":" value.
bool
parse_content_line(const std::string& text, ParsedLine* out,
	std::string* error)
{
	const char* p = text.c_str();
	size_t length = text.size();
	size_t i = 0;
	while (i < length && is_name_char(p[i]))
		i++;
	if (i == 0) {
		*error = "content line without a name";
		return false;
	}
	out->name = upper(p, i);
	out->parameters.clear();
	while (i < length && p[i] == ';') {
		i++;
		size_t nameStart = i;
		while (i < length && is_name_char(p[i]))
			i++;
		if (i == nameStart || i >= length || p[i] != '=') {
			*error = "bad parameter in " + out->name;
			return false;
		}
		std::pair<std::string, std::vector<std::string> > parameter;
		parameter.first = upper(p + nameStart, i - nameStart);
		i++;
		while (true) {
			std::string value;
			if (i < length && p[i] == '"') {
				size_t close = text.find('"', i + 1);
				if (close == std::string::npos) {
					*error = "unterminated quoted parameter value in "
						+ out->name;
					return false;
				}
				value.assign(p + i + 1, close - i - 1);
				i = close + 1;
			} else {
				size_t valueStart = i;
				while (i < length && p[i] != ',' && p[i] != ';'
					&& p[i] != ':') {
					if (p[i] == '"') {
						*error = "quote inside a parameter value in "
							+ out->name;
						return false;
					}
					i++;
				}
				value.assign(p + valueStart, i - valueStart);
			}
			parameter.second.push_back(value);
			if (i < length && p[i] == ',') {
				i++;
				continue;
			}
			break;
		}
		out->parameters.push_back(parameter);
	}
	if (i >= length || p[i] != ':') {
		*error = "no colon after the name of " + out->name;
		return false;
	}
	out->value.assign(p + i + 1, length - i - 1);
	return true;
}


bool
is_parsed_component(const std::string& name)
{
	return name == "VCALENDAR" || name == "VEVENT" || name == "VALARM";
}


bool
all_digits(const char* p, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		if (p[i] < '0' || p[i] > '9')
			return false;
	}
	return true;
}


int32
digits_value(const char* p, size_t count)
{
	int32 value = 0;
	for (size_t i = 0; i < count; i++)
		value = value * 10 + (p[i] - '0');
	return value;
}


bool
is_leap_year(int32 year)
{
	return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}


int32
days_in_month(int32 year, int32 month)
{
	static const int32 kDays[12]
		= { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
	if (month == 2 && is_leap_year(year))
		return 29;
	return kDays[month - 1];
}


// Days from 1970-01-01 to the given proleptic Gregorian date. Years are
// counted from March so the leap day is the last day of a year; a 400-year
// era has 146097 days.
int64
days_from_civil(int32 year, int32 month, int32 day)
{
	int64 y = year - (month <= 2 ? 1 : 0);
	int64 era = (y >= 0 ? y : y - 399) / 400;
	int64 yearOfEra = y - era * 400;
	int64 monthFromMarch = (month + 9) % 12;
	int64 dayOfYear = (153 * monthFromMarch + 2) / 5 + day - 1;
	int64 dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100
		+ dayOfYear;
	return era * 146097 + dayOfEra - 719468;
}


void
civil_from_days(int64 days, int32* year, int32* month, int32* day)
{
	int64 z = days + 719468;
	int64 era = (z >= 0 ? z : z - 146096) / 146097;
	int64 dayOfEra = z - era * 146097;
	int64 yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524
		- dayOfEra / 146096) / 365;
	int64 dayOfYear = dayOfEra
		- (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
	int64 monthFromMarch = (5 * dayOfYear + 2) / 153;
	*day = (int32)(dayOfYear - (153 * monthFromMarch + 2) / 5 + 1);
	*month = (int32)(monthFromMarch < 10 ? monthFromMarch + 3
		: monthFromMarch - 9);
	*year = (int32)(yearOfEra + era * 400 + (*month <= 2 ? 1 : 0));
}


bool
same_form(const CalICalDateTime& a, const CalICalDateTime& b)
{
	if (a.dateOnly != b.dateOnly)
		return false;
	if (a.dateOnly)
		return true;
	if (a.utc != b.utc)
		return false;
	return a.utc || a.tzid == b.tzid;
}


// Reads digits and a unit letter of a duration; false at the end or on
// anything else.
bool
duration_part(const char*& p, int64* value, char* unit)
{
	if (*p < '0' || *p > '9')
		return false;
	int64 number = 0;
	int count = 0;
	while (*p >= '0' && *p <= '9') {
		if (++count > 13)
			return false;
		number = number * 10 + (*p - '0');
		p++;
	}
	char c = *p;
	if (c >= 'a' && c <= 'z')
		c = c - 'a' + 'A';
	if (c != 'W' && c != 'D' && c != 'H' && c != 'M' && c != 'S')
		return false;
	p++;
	*value = number;
	*unit = c;
	return true;
}


}	// namespace


// #pragma mark - CalICalDateTime


CalICalDateTime::CalICalDateTime()
	:
	year(1970),
	month(1),
	day(1),
	hour(0),
	minute(0),
	second(0),
	dateOnly(false),
	utc(false)
{
}


bool
CalICalDateTime::IsFloating() const
{
	return !dateOnly && !utc && tzid.Length() == 0;
}


bool
CalICalDateTime::IsValid() const
{
	if (year < 0 || year > 9999 || month < 1 || month > 12 || day < 1
		|| day > days_in_month(year, month))
		return false;
	if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0
		|| second > 60)
		return false;
	if (dateOnly && (hour != 0 || minute != 0 || second != 0 || utc))
		return false;
	return true;
}


bool
CalICalDateTime::operator==(const CalICalDateTime& other) const
{
	return year == other.year && month == other.month && day == other.day
		&& hour == other.hour && minute == other.minute
		&& second == other.second && dateOnly == other.dateOnly
		&& utc == other.utc && tzid == other.tzid;
}


// #pragma mark - CalICalProperty


CalICalProperty::CalICalProperty()
{
}


CalICalProperty::CalICalProperty(const char* name, const char* value)
	:
	fValue(value)
{
	if (name != NULL) {
		std::string upperName = upper(name, strlen(name));
		fName.SetTo(upperName.c_str(), (int32)upperName.size());
	}
}


const BString&
CalICalProperty::Name() const
{
	return fName;
}


const BString&
CalICalProperty::Value() const
{
	return fValue;
}


void
CalICalProperty::SetValue(const char* value)
{
	fValue = value;
	fSource = "";
}


BString
CalICalProperty::Text() const
{
	return CalICalendar::UnescapeText(fValue.String());
}


void
CalICalProperty::SetText(const char* text)
{
	SetValue(CalICalendar::EscapeText(text).String());
}


std::vector<BString>
CalICalProperty::TextList() const
{
	std::vector<BString> items;
	const char* p = fValue.String();
	size_t length = fValue.Length();
	if (length == 0)
		return items;
	std::string item;
	for (size_t i = 0; i < length; i++) {
		if (p[i] == '\\' && i + 1 < length) {
			item += p[i];
			item += p[i + 1];
			i++;
		} else if (p[i] == ',') {
			items.push_back(CalICalendar::UnescapeText(item.c_str()));
			item.clear();
		} else
			item += p[i];
	}
	items.push_back(CalICalendar::UnescapeText(item.c_str()));
	return items;
}


void
CalICalProperty::SetTextList(const std::vector<BString>& items)
{
	BString value;
	for (size_t i = 0; i < items.size(); i++) {
		if (i > 0)
			value += ",";
		value += CalICalendar::EscapeText(items[i].String());
	}
	SetValue(value.String());
}


int32
CalICalProperty::CountParameters() const
{
	return (int32)fParameters.size();
}


const BString&
CalICalProperty::ParameterNameAt(int32 index) const
{
	return fParameters[index].name;
}


const std::vector<BString>&
CalICalProperty::ParameterValuesAt(int32 index) const
{
	return fParameters[index].values;
}


const char*
CalICalProperty::Parameter(const char* name) const
{
	if (name == NULL)
		return NULL;
	for (size_t i = 0; i < fParameters.size(); i++) {
		if (fParameters[i].name.ICompare(name) == 0) {
			if (fParameters[i].values.empty())
				return "";
			return fParameters[i].values[0].String();
		}
	}
	return NULL;
}


void
CalICalProperty::SetParameter(const char* name, const char* value)
{
	if (name == NULL)
		return;
	size_t insertAt = fParameters.size();
	for (size_t i = fParameters.size(); i-- > 0;) {
		if (fParameters[i].name.ICompare(name) == 0) {
			fParameters.erase(fParameters.begin() + i);
			insertAt = i;
		}
	}
	fSource = "";
	if (value == NULL)
		return;
	ParameterEntry entry;
	std::string upperName = upper(name, strlen(name));
	entry.name.SetTo(upperName.c_str(), (int32)upperName.size());
	entry.values.push_back(BString(value));
	fParameters.insert(fParameters.begin() + insertAt, entry);
}


void
CalICalProperty::AddParameter(const char* name,
	const std::vector<BString>& values)
{
	if (name == NULL)
		return;
	ParameterEntry entry;
	std::string upperName = upper(name, strlen(name));
	entry.name.SetTo(upperName.c_str(), (int32)upperName.size());
	entry.values = values;
	fParameters.push_back(entry);
	fSource = "";
}


const BString&
CalICalProperty::SourceLine() const
{
	return fSource;
}


// #pragma mark - CalICalComponent


CalICalComponent::CalICalComponent()
	:
	fRaw(false)
{
}


CalICalComponent::CalICalComponent(const char* name)
	:
	fRaw(false)
{
	SetName(name);
}


const BString&
CalICalComponent::Name() const
{
	return fName;
}


void
CalICalComponent::SetName(const char* name)
{
	if (name == NULL) {
		fName = "";
		return;
	}
	std::string upperName = upper(name, strlen(name));
	fName.SetTo(upperName.c_str(), (int32)upperName.size());
}


std::vector<CalICalProperty>&
CalICalComponent::Properties()
{
	return fProperties;
}


const std::vector<CalICalProperty>&
CalICalComponent::Properties() const
{
	return fProperties;
}


std::vector<CalICalComponent>&
CalICalComponent::Components()
{
	return fComponents;
}


const std::vector<CalICalComponent>&
CalICalComponent::Components() const
{
	return fComponents;
}


const CalICalProperty*
CalICalComponent::Property(const char* name) const
{
	if (name == NULL)
		return NULL;
	for (size_t i = 0; i < fProperties.size(); i++) {
		if (fProperties[i].Name().ICompare(name) == 0)
			return &fProperties[i];
	}
	return NULL;
}


CalICalProperty*
CalICalComponent::Property(const char* name)
{
	return const_cast<CalICalProperty*>(
		static_cast<const CalICalComponent*>(this)->Property(name));
}


std::vector<const CalICalProperty*>
CalICalComponent::PropertiesNamed(const char* name) const
{
	std::vector<const CalICalProperty*> result;
	if (name == NULL)
		return result;
	for (size_t i = 0; i < fProperties.size(); i++) {
		if (fProperties[i].Name().ICompare(name) == 0)
			result.push_back(&fProperties[i]);
	}
	return result;
}


CalICalProperty&
CalICalComponent::AddProperty(const CalICalProperty& property)
{
	fProperties.push_back(property);
	return fProperties.back();
}


CalICalProperty&
CalICalComponent::SetProperty(const CalICalProperty& property)
{
	size_t first = fProperties.size();
	for (size_t i = fProperties.size(); i-- > 0;) {
		if (fProperties[i].Name() == property.Name()) {
			if (first != fProperties.size())
				fProperties.erase(fProperties.begin() + first);
			first = i;
		}
	}
	if (first == fProperties.size()) {
		fProperties.push_back(property);
		return fProperties.back();
	}
	fProperties[first] = property;
	return fProperties[first];
}


int32
CalICalComponent::RemoveProperties(const char* name)
{
	int32 removed = 0;
	if (name == NULL)
		return 0;
	for (size_t i = fProperties.size(); i-- > 0;) {
		if (fProperties[i].Name().ICompare(name) == 0) {
			fProperties.erase(fProperties.begin() + i);
			removed++;
		}
	}
	return removed;
}


const CalICalComponent*
CalICalComponent::Component(const char* name) const
{
	if (name == NULL)
		return NULL;
	for (size_t i = 0; i < fComponents.size(); i++) {
		if (fComponents[i].Name().ICompare(name) == 0)
			return &fComponents[i];
	}
	return NULL;
}


std::vector<const CalICalComponent*>
CalICalComponent::ComponentsNamed(const char* name) const
{
	std::vector<const CalICalComponent*> result;
	if (name == NULL)
		return result;
	for (size_t i = 0; i < fComponents.size(); i++) {
		if (fComponents[i].Name().ICompare(name) == 0)
			result.push_back(&fComponents[i]);
	}
	return result;
}


CalICalComponent&
CalICalComponent::AddComponent(const CalICalComponent& component)
{
	fComponents.push_back(component);
	return fComponents.back();
}


bool
CalICalComponent::IsRaw() const
{
	return fRaw;
}


const std::vector<BString>&
CalICalComponent::RawLines() const
{
	return fRawLines;
}


void
CalICalComponent::SetRawLines(const std::vector<BString>& lines)
{
	fRaw = true;
	fRawLines = lines;
	fProperties.clear();
	fComponents.clear();
}


// #pragma mark - CalICalendar: parsing


namespace {


// Splits the input into unfolded logical lines (RFC 5545 3.1).
bool
unfold(const char* text, size_t length, size_t maxLines,
	std::vector<Line>* lines, std::string* error)
{
	size_t i = 0;
	if (length >= 3 && memcmp(text, "\xef\xbb\xbf", 3) == 0)
		i = 3;
	size_t number = 0;
	bool haveCurrent = false;
	while (i < length) {
		const char* end = (const char*)memchr(text + i, '\n', length - i);
		size_t lineEnd = end != NULL ? (size_t)(end - text) : length;
		size_t next = end != NULL ? lineEnd + 1 : length;
		size_t contentEnd = lineEnd;
		if (contentEnd > i && text[contentEnd - 1] == '\r')
			contentEnd--;
		number++;
		size_t contentLength = contentEnd - i;
		if (contentLength == 0) {
			haveCurrent = false;
		} else if (text[i] == ' ' || text[i] == '\t') {
			if (!haveCurrent) {
				*error = line_error("continuation line without a line before",
					number);
				return false;
			}
			std::string& current = lines->back().text;
			if (current.size() + contentLength - 1 > kMaxLine) {
				*error = line_error("line longer than 1 MiB",
					lines->back().number);
				return false;
			}
			current.append(text + i + 1, contentLength - 1);
		} else {
			if (lines->size() >= maxLines) {
				char what[64];
				snprintf(what, sizeof(what), "more than %zu lines", maxLines);
				*error = line_error(what, number);
				return false;
			}
			if (contentLength > kMaxLine) {
				*error = line_error("line longer than 1 MiB", number);
				return false;
			}
			Line line;
			line.text.assign(text + i, contentLength);
			line.number = number;
			lines->push_back(line);
			haveCurrent = true;
		}
		i = next;
	}
	return true;
}


struct OpenComponent {
	CalICalComponent*			component;
	std::vector<std::string>	rawNesting;	// open BEGINs inside a raw component
};


}	// namespace


status_t
CalICalendar::Parse(const char* text, size_t length,
	CalICalComponent* calendar, BString* error, const CalICalLimits& limits)
{
	if (calendar == NULL || error == NULL || (text == NULL && length != 0))
		return B_BAD_VALUE;
	*calendar = CalICalComponent("VCALENDAR");
	std::string message;
	status_t status = B_BAD_DATA;

	CalICalComponent root("VCALENDAR");
	std::vector<Line> lines;
	std::vector<OpenComponent> stack;
	bool closed = false;
	size_t index = 0;

	if (length > limits.maxInput) {
		char what[64];
		snprintf(what, sizeof(what), "input larger than %zu MiB",
			limits.maxInput / (1024 * 1024));
		message = what;
		goto failed;
	}
	if (!unfold(text, length, limits.maxLines, &lines, &message))
		goto failed;

	for (index = 0; index < lines.size(); index++) {
		const Line& line = lines[index];
		for (size_t k = 0; k < line.text.size(); k++) {
			if (is_control((unsigned char)line.text[k])) {
				message = line_error("control character", line.number);
				goto failed;
			}
		}
		if (!is_valid_utf8(line.text.data(), line.text.size())) {
			message = line_error("invalid UTF-8", line.number);
			goto failed;
		}
		ParsedLine parsed;
		std::string lineMessage;
		if (!parse_content_line(line.text, &parsed, &lineMessage)) {
			message = line_error(lineMessage.c_str(), line.number);
			goto failed;
		}
		if (closed) {
			message = line_error("content after END:VCALENDAR", line.number);
			goto failed;
		}
		bool isBegin = parsed.name == "BEGIN";
		bool isEnd = parsed.name == "END";
		std::string componentName;
		if (isBegin || isEnd) {
			if (!is_valid_name(parsed.value.c_str())) {
				message = line_error("bad component name", line.number);
				goto failed;
			}
			componentName = upper(parsed.value.data(), parsed.value.size());
		}

		if (stack.empty()) {
			if (!isBegin || componentName != "VCALENDAR") {
				message = line_error("expected BEGIN:VCALENDAR", line.number);
				goto failed;
			}
			OpenComponent open;
			open.component = &root;
			stack.push_back(open);
			continue;
		}

		OpenComponent& top = stack.back();
		if (top.component->IsRaw()) {
			if (isBegin) {
				if ((int32)(stack.size() + top.rawNesting.size())
						>= kMaxDepth) {
					message = line_error("components nested too deep",
						line.number);
					goto failed;
				}
				top.rawNesting.push_back(componentName);
			} else if (isEnd) {
				if (top.rawNesting.empty()) {
					if (componentName != top.component->Name().String()) {
						message = line_error("END does not match BEGIN",
							line.number);
						goto failed;
					}
					stack.pop_back();
					continue;
				}
				if (componentName != top.rawNesting.back()) {
					message = line_error("END does not match BEGIN",
						line.number);
					goto failed;
				}
				top.rawNesting.pop_back();
			}
			top.component->fRawLines.push_back(
				BString(line.text.c_str(), (int32)line.text.size()));
			continue;
		}

		if (isBegin) {
			if ((int32)stack.size() >= kMaxDepth) {
				message = line_error("components nested too deep",
					line.number);
				goto failed;
			}
			const BString& parent = top.component->Name();
			if (componentName == "VCALENDAR"
				|| (componentName == "VEVENT" && parent != "VCALENDAR")
				|| (componentName == "VALARM" && parent != "VEVENT")) {
				message = line_error(("BEGIN:" + componentName
					+ " not allowed here").c_str(), line.number);
				goto failed;
			}
			CalICalComponent child(componentName.c_str());
			child.fRaw = !is_parsed_component(componentName);
			top.component->fComponents.push_back(child);
			OpenComponent open;
			open.component = &top.component->fComponents.back();
			stack.push_back(open);
			continue;
		}
		if (isEnd) {
			if (componentName != top.component->Name().String()) {
				message = line_error("END does not match BEGIN", line.number);
				goto failed;
			}
			stack.pop_back();
			if (stack.empty())
				closed = true;
			continue;
		}

		CalICalProperty property;
		property.fName.SetTo(parsed.name.c_str(), (int32)parsed.name.size());
		property.fValue.SetTo(parsed.value.c_str(),
			(int32)parsed.value.size());
		for (size_t k = 0; k < parsed.parameters.size(); k++) {
			CalICalProperty::ParameterEntry entry;
			entry.name.SetTo(parsed.parameters[k].first.c_str(),
				(int32)parsed.parameters[k].first.size());
			for (size_t v = 0; v < parsed.parameters[k].second.size(); v++) {
				const std::string& value = parsed.parameters[k].second[v];
				entry.values.push_back(
					BString(value.c_str(), (int32)value.size()));
			}
			property.fParameters.push_back(entry);
		}
		property.fSource.SetTo(line.text.c_str(), (int32)line.text.size());
		top.component->fProperties.push_back(property);
	}

	if (!closed) {
		message = lines.empty() ? "no BEGIN:VCALENDAR"
			: "missing END:" + std::string(stack.empty() ? "VCALENDAR"
				: stack.back().component->Name().String());
		goto failed;
	}
	*calendar = root;
	return B_OK;

failed:
	error->SetTo(message.c_str(), (int32)message.size());
	return status;
}


// #pragma mark - CalICalendar: writing


namespace {


bool
write_property(const CalICalProperty& property, std::string& out,
	std::string* error)
{
	if (property.SourceLine().Length() > 0) {
		append_folded(out, std::string(property.SourceLine().String(),
			property.SourceLine().Length()));
		return true;
	}
	const char* name = property.Name().String();
	if (!is_valid_name(name) || property.Name() == "BEGIN"
		|| property.Name() == "END") {
		*error = std::string("bad property name '") + name + "'";
		return false;
	}
	std::string line = name;
	for (int32 i = 0; i < property.CountParameters(); i++) {
		const char* parameterName = property.ParameterNameAt(i).String();
		if (!is_valid_name(parameterName)) {
			*error = std::string("bad parameter name in ") + name;
			return false;
		}
		line += ';';
		line += parameterName;
		line += '=';
		const std::vector<BString>& values = property.ParameterValuesAt(i);
		for (size_t v = 0; v < values.size(); v++) {
			std::string value(values[v].String(), values[v].Length());
			for (size_t k = 0; k < value.size(); k++) {
				if (value[k] == '"' || is_control((unsigned char)value[k])) {
					*error = std::string("bad parameter value in ") + name;
					return false;
				}
			}
			if (v > 0)
				line += ',';
			if (needs_quotes(value))
				line += '"' + value + '"';
			else
				line += value;
		}
	}
	line += ':';
	const BString& value = property.Value();
	for (int32 k = 0; k < value.Length(); k++) {
		if (is_control((unsigned char)value.String()[k])) {
			*error = std::string("control character in the value of ")
				+ name;
			return false;
		}
	}
	line.append(value.String(), value.Length());
	append_folded(out, line);
	return true;
}


bool
write_component(const CalICalComponent& component, std::string& out,
	std::string* error, int32 depth)
{
	const char* name = component.Name().String();
	if (!is_valid_name(name)) {
		*error = std::string("bad component name '") + name + "'";
		return false;
	}
	if (depth >= kMaxDepth) {
		*error = "components nested too deep";
		return false;
	}
	append_folded(out, std::string("BEGIN:") + name);
	if (component.IsRaw()) {
		const std::vector<BString>& lines = component.RawLines();
		for (size_t i = 0; i < lines.size(); i++) {
			for (int32 k = 0; k < lines[i].Length(); k++) {
				if (is_control((unsigned char)lines[i].String()[k])) {
					*error = std::string("control character in a raw line of ")
						+ name;
					return false;
				}
			}
			if (lines[i].Length() == 0) {
				*error = std::string("empty raw line in ") + name;
				return false;
			}
			append_folded(out, std::string(lines[i].String(),
				lines[i].Length()));
		}
	} else {
		const std::vector<CalICalProperty>& properties = component.Properties();
		for (size_t i = 0; i < properties.size(); i++) {
			if (!write_property(properties[i], out, error))
				return false;
		}
		const std::vector<CalICalComponent>& children = component.Components();
		for (size_t i = 0; i < children.size(); i++) {
			if (!write_component(children[i], out, error, depth + 1))
				return false;
		}
	}
	append_folded(out, std::string("END:") + name);
	return true;
}


}	// namespace


status_t
CalICalendar::Write(const CalICalComponent& calendar, BString* out,
	BString* error)
{
	if (out == NULL)
		return B_BAD_VALUE;
	std::string text;
	std::string message;
	if (!write_component(calendar, text, &message, 0)) {
		if (error != NULL)
			error->SetTo(message.c_str(), (int32)message.size());
		return B_BAD_VALUE;
	}
	out->SetTo(text.c_str(), (int32)text.size());
	return B_OK;
}


void
CalICalendar::InitCalendar(CalICalComponent* calendar)
{
	if (calendar == NULL)
		return;
	*calendar = CalICalComponent("VCALENDAR");
	calendar->AddProperty(
		CalICalProperty("PRODID", "-//Druware//HaikuCalendar//EN"));
	calendar->AddProperty(CalICalProperty("VERSION", "2.0"));
}


namespace {


// The TZID parameter values of the event's properties.
void
zones_named(const CalICalComponent& event, std::vector<BString>* zones)
{
	const std::vector<CalICalProperty>& properties = event.Properties();
	for (size_t i = 0; i < properties.size(); i++) {
		const char* tzid = properties[i].Parameter("TZID");
		if (tzid == NULL || tzid[0] == '\0')
			continue;
		bool known = false;
		for (size_t j = 0; j < zones->size() && !known; j++)
			known = (*zones)[j] == tzid;
		if (!known)
			zones->push_back(tzid);
	}
}


// The TZID of a raw VTIMEZONE: its first line "TZID:<value>" or
// "TZID;<parameters>:<value>" outside a nested component.
BString
vtimezone_id(const CalICalComponent& component)
{
	const std::vector<BString>& lines = component.RawLines();
	int32 depth = 0;
	for (size_t i = 0; i < lines.size(); i++) {
		const BString& line = lines[i];
		if (line.IFindFirst("BEGIN:") == 0) {
			depth++;
			continue;
		}
		if (line.IFindFirst("END:") == 0) {
			depth--;
			continue;
		}
		if (depth != 0 || line.Length() < 5
			|| strncasecmp(line.String(), "TZID", 4) != 0
			|| (line[4] != ':' && line[4] != ';'))
			continue;
		int32 colon = line.FindFirst(':');
		if (colon < 0)
			return BString();
		BString value;
		line.CopyInto(value, colon + 1, line.Length() - colon - 1);
		return value;
	}
	return BString();
}


}	// namespace


void
CalICalendar::SplitEvent(const CalICalComponent& source,
	const CalICalComponent& event, CalICalComponent* calendar)
{
	if (calendar == NULL)
		return;
	std::vector<const CalICalComponent*> zones
		= source.ComponentsNamed("VTIMEZONE");
	std::vector<BString> named;
	zones_named(event, &named);
	for (size_t j = 0; j < zones.size(); j++) {
		BString id = vtimezone_id(*zones[j]);
		for (size_t k = 0; k < named.size(); k++) {
			if (!id.IsEmpty() && id == named[k]) {
				calendar->AddComponent(*zones[j]);
				break;
			}
		}
	}
	calendar->AddComponent(event);
}


// #pragma mark - CalICalendar: TEXT


BString
CalICalendar::EscapeText(const char* text)
{
	std::string out;
	if (text == NULL)
		return BString();
	for (const char* p = text; *p != '\0'; p++) {
		unsigned char c = *p;
		switch (c) {
			case '\\':
				out += "\\\\";
				break;
			case ';':
				out += "\\;";
				break;
			case ',':
				out += "\\,";
				break;
			case '\r':
				if (p[1] == '\n')
					p++;
				out += "\\n";
				break;
			case '\n':
				out += "\\n";
				break;
			default:
				if (!is_control(c))
					out += (char)c;
				break;
		}
	}
	return BString(out.c_str(), (int32)out.size());
}


BString
CalICalendar::UnescapeText(const char* value)
{
	std::string out;
	if (value == NULL)
		return BString();
	for (const char* p = value; *p != '\0'; p++) {
		if (*p != '\\') {
			out += *p;
			continue;
		}
		char next = p[1];
		if (next == '\0') {
			out += '\\';
			break;
		}
		p++;
		if (next == 'n' || next == 'N')
			out += '\n';
		else
			out += next;
	}
	return BString(out.c_str(), (int32)out.size());
}


// #pragma mark - CalICalendar: dates and times


status_t
CalICalendar::ParseDateTimeValue(const char* value, CalICalDateTime* out)
{
	if (value == NULL || out == NULL)
		return B_BAD_VALUE;
	size_t length = strlen(value);
	CalICalDateTime result;
	if (length != 8 && length != 15 && length != 16)
		return B_BAD_DATA;
	if (!all_digits(value, 8))
		return B_BAD_DATA;
	result.year = digits_value(value, 4);
	result.month = digits_value(value + 4, 2);
	result.day = digits_value(value + 6, 2);
	if (length == 8) {
		result.dateOnly = true;
	} else {
		if ((value[8] != 'T' && value[8] != 't') || !all_digits(value + 9, 6))
			return B_BAD_DATA;
		result.hour = digits_value(value + 9, 2);
		result.minute = digits_value(value + 11, 2);
		result.second = digits_value(value + 13, 2);
		if (length == 16) {
			if (value[15] != 'Z' && value[15] != 'z')
				return B_BAD_DATA;
			result.utc = true;
		}
	}
	if (!result.IsValid())
		return B_BAD_DATA;
	*out = result;
	return B_OK;
}


namespace {


status_t
parse_with_parameters(const CalICalProperty& property, const char* text,
	CalICalDateTime* out)
{
	CalICalDateTime value;
	status_t status = CalICalendar::ParseDateTimeValue(text, &value);
	if (status != B_OK)
		return status;
	const char* type = property.Parameter("VALUE");
	if (type != NULL) {
		if (strcasecmp(type, "DATE") == 0) {
			if (!value.dateOnly)
				return B_BAD_DATA;
		} else if (strcasecmp(type, "DATE-TIME") == 0) {
			if (value.dateOnly)
				return B_BAD_DATA;
		} else
			return B_BAD_DATA;
	}
	const char* tzid = property.Parameter("TZID");
	if (tzid != NULL && tzid[0] != '\0' && !value.utc && !value.dateOnly)
		value.tzid = tzid;
	*out = value;
	return B_OK;
}


}	// namespace


status_t
CalICalendar::ParseDateTime(const CalICalProperty& property,
	CalICalDateTime* out)
{
	if (out == NULL)
		return B_BAD_VALUE;
	return parse_with_parameters(property, property.Value().String(), out);
}


status_t
CalICalendar::ParseDateTimeList(const CalICalProperty& property,
	std::vector<CalICalDateTime>* out)
{
	if (out == NULL)
		return B_BAD_VALUE;
	std::vector<CalICalDateTime> result;
	std::string value(property.Value().String(), property.Value().Length());
	size_t start = 0;
	while (true) {
		size_t comma = value.find(',', start);
		std::string item = value.substr(start,
			comma == std::string::npos ? std::string::npos : comma - start);
		CalICalDateTime parsed;
		status_t status = parse_with_parameters(property, item.c_str(),
			&parsed);
		if (status != B_OK)
			return status;
		result.push_back(parsed);
		if (comma == std::string::npos)
			break;
		start = comma + 1;
	}
	*out = result;
	return B_OK;
}


BString
CalICalendar::FormatDateTime(const CalICalDateTime& value)
{
	char buffer[32];
	if (value.dateOnly) {
		snprintf(buffer, sizeof(buffer), "%04d%02d%02d", (int)value.year,
			(int)value.month, (int)value.day);
	} else {
		snprintf(buffer, sizeof(buffer), "%04d%02d%02dT%02d%02d%02d%s",
			(int)value.year, (int)value.month, (int)value.day,
			(int)value.hour, (int)value.minute, (int)value.second,
			value.utc ? "Z" : "");
	}
	return BString(buffer);
}


CalICalProperty
CalICalendar::DateTimeProperty(const char* name, const CalICalDateTime& value)
{
	CalICalProperty property(name, FormatDateTime(value).String());
	if (value.dateOnly)
		property.SetParameter("VALUE", "DATE");
	else if (!value.utc && value.tzid.Length() > 0)
		property.SetParameter("TZID", value.tzid.String());
	return property;
}


status_t
CalICalendar::DateTimeListProperty(const char* name,
	const std::vector<CalICalDateTime>& values, CalICalProperty* out)
{
	if (out == NULL || values.empty())
		return B_BAD_VALUE;
	BString text;
	for (size_t i = 0; i < values.size(); i++) {
		if (!values[i].IsValid() || !same_form(values[0], values[i]))
			return B_BAD_VALUE;
		if (i > 0)
			text += ",";
		text += FormatDateTime(values[i]);
	}
	CalICalProperty property = DateTimeProperty(name, values[0]);
	property.SetValue(text.String());
	*out = property;
	return B_OK;
}


status_t
CalICalendar::ToEpoch(const CalICalDateTime& value, int64* seconds)
{
	if (seconds == NULL || !value.IsValid())
		return B_BAD_VALUE;
	*seconds = days_from_civil(value.year, value.month, value.day) * 86400
		+ value.hour * 3600 + value.minute * 60 + value.second;
	return B_OK;
}


status_t
CalICalendar::FromEpoch(int64 seconds, CalICalDateTime* out)
{
	if (out == NULL)
		return B_BAD_VALUE;
	const int64 minimum = days_from_civil(0, 1, 1) * 86400;
	const int64 maximum = days_from_civil(9999, 12, 31) * 86400 + 86399;
	if (seconds < minimum || seconds > maximum)
		return B_BAD_VALUE;
	int64 days = seconds / 86400;
	int64 rest = seconds % 86400;
	if (rest < 0) {
		rest += 86400;
		days--;
	}
	CalICalDateTime result;
	civil_from_days(days, &result.year, &result.month, &result.day);
	result.hour = (int32)(rest / 3600);
	result.minute = (int32)(rest % 3600 / 60);
	result.second = (int32)(rest % 60);
	result.utc = true;
	*out = result;
	return B_OK;
}


// #pragma mark - CalICalendar: durations and alarms


status_t
CalICalendar::ParseDuration(const char* value, int64* seconds)
{
	if (value == NULL || seconds == NULL)
		return B_BAD_VALUE;
	const char* p = value;
	bool negative = false;
	if (*p == '+' || *p == '-') {
		negative = *p == '-';
		p++;
	}
	if (*p != 'P' && *p != 'p')
		return B_BAD_DATA;
	p++;

	int64 total = 0;
	int64 number;
	char unit;
	bool any = false;
	if (*p != 'T' && *p != 't') {
		if (!duration_part(p, &number, &unit))
			return B_BAD_DATA;
		if (unit == 'W') {
			if (*p != '\0')
				return B_BAD_DATA;
			total = number * 7 * 86400;
		} else if (unit == 'D')
			total = number * 86400;
		else
			return B_BAD_DATA;
		any = true;
	}
	if (*p == 'T' || *p == 't') {
		p++;
		// H, M and S, in that order, any subset, at least one.
		const char kOrder[] = { 'H', 'M', 'S' };
		const int64 kScale[] = { 3600, 60, 1 };
		int next = 0;
		bool anyTime = false;
		while (*p != '\0') {
			if (!duration_part(p, &number, &unit))
				return B_BAD_DATA;
			int k = next;
			while (k < 3 && kOrder[k] != unit)
				k++;
			if (k == 3)
				return B_BAD_DATA;
			total += number * kScale[k];
			next = k + 1;
			anyTime = true;
			if (total > kMaxDurationSeconds)
				return B_BAD_DATA;
		}
		if (!anyTime)
			return B_BAD_DATA;
		any = true;
	}
	if (!any || *p != '\0' || total > kMaxDurationSeconds)
		return B_BAD_DATA;
	*seconds = negative ? -total : total;
	return B_OK;
}


BString
CalICalendar::FormatDuration(int64 seconds)
{
	uint64 magnitude = seconds < 0 ? (uint64)0 - (uint64)seconds
		: (uint64)seconds;
	std::string text = seconds < 0 ? "-P" : "P";
	if (magnitude == 0)
		return BString("PT0S");
	char buffer[32];
	uint64 days = magnitude / 86400;
	uint64 rest = magnitude % 86400;
	if (days > 0) {
		snprintf(buffer, sizeof(buffer), "%lluD", (unsigned long long)days);
		text += buffer;
	}
	if (rest > 0) {
		text += 'T';
		if (rest / 3600 > 0) {
			snprintf(buffer, sizeof(buffer), "%lluH",
				(unsigned long long)(rest / 3600));
			text += buffer;
		}
		if (rest % 3600 / 60 > 0) {
			snprintf(buffer, sizeof(buffer), "%lluM",
				(unsigned long long)(rest % 3600 / 60));
			text += buffer;
		}
		if (rest % 60 > 0) {
			snprintf(buffer, sizeof(buffer), "%lluS",
				(unsigned long long)(rest % 60));
			text += buffer;
		}
	}
	return BString(text.c_str(), (int32)text.size());
}


status_t
CalICalendar::AlarmMinutesBefore(const CalICalComponent& event,
	int32* minutes)
{
	if (minutes == NULL)
		return B_BAD_VALUE;
	std::vector<const CalICalComponent*> alarms
		= event.ComponentsNamed("VALARM");
	for (size_t i = 0; i < alarms.size(); i++) {
		const CalICalProperty* trigger = alarms[i]->Property("TRIGGER");
		if (trigger == NULL)
			continue;
		const char* type = trigger->Parameter("VALUE");
		if (type != NULL && strcasecmp(type, "DURATION") != 0)
			continue;
		const char* related = trigger->Parameter("RELATED");
		if (related != NULL && strcasecmp(related, "START") != 0)
			continue;
		int64 seconds;
		if (ParseDuration(trigger->Value().String(), &seconds) != B_OK
			|| seconds > 0)
			continue;
		*minutes = (int32)(-seconds / 60);
		return B_OK;
	}
	return B_NAME_NOT_FOUND;
}
