/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */


// Localisation checks of the Calendar (section 5.8 of docs/design/
// calendar-app.md): no user-visible string literal outside B_TRANSLATE in
// the sources of src/calendar, and "make catkeys" writes the English key
// file. The checker is the one of the settings_shell area. And the text
// scan of standalone-calendar.md phase 2: no code (comments left out),
// resource definition or catkey of the Calendar and Event names the mail
// daemon, emctl or a server.


#include <ctype.h>

#include <Directory.h>
#include <Entry.h>

#include "UnitTest.h"

#include "ShellSupport.h"
#include "../../support/RunCommand.h"


namespace {


// Calls whose direct string-literal arguments are shown to the user (or
// are control names, which come from UiNames.h).
const char* const kCalls[] = {
	"SetText", "SetLabel", "SetToolTip", "BAlert", "BButton", "BMenuItem",
	"BCheckBox", "BStringView", "BTextControl", "BMenu", "BRadioButton"
};


// The source with comments, character literals and preprocessor lines
// blanked out, so that only code remains.
std::string
strip_comments(const std::string& source)
{
	std::string out(source);
	size_t i = 0;
	bool lineStart = true;
	while (i < out.size()) {
		char c = out[i];
		if (lineStart && c == '#') {
			while (i < out.size() && out[i] != '\n') {
				// Continued directives.
				if (out[i] == '\\' && i + 1 < out.size()
						&& out[i + 1] == '\n') {
					out[i] = ' ';
					i += 2;
					continue;
				}
				out[i++] = ' ';
			}
			continue;
		}
		if (c == '\n') {
			lineStart = true;
			i++;
			continue;
		}
		if (!isspace((unsigned char)c))
			lineStart = false;
		if (c == '/' && i + 1 < out.size() && out[i + 1] == '/') {
			while (i < out.size() && out[i] != '\n')
				out[i++] = ' ';
		} else if (c == '/' && i + 1 < out.size() && out[i + 1] == '*') {
			while (i < out.size()
					&& !(out[i] == '*' && i + 1 < out.size()
						&& out[i + 1] == '/')) {
				if (out[i] != '\n')
					out[i] = ' ';
				i++;
			}
			if (i < out.size())
				out[i++] = ' ';
			if (i < out.size())
				out[i++] = ' ';
		} else if (c == '"') {
			i++;
			while (i < out.size() && out[i] != '"') {
				if (out[i] == '\\')
					i++;
				i++;
			}
			i++;
		} else if (c == '\'') {
			out[i++] = ' ';
			while (i < out.size() && out[i] != '\'') {
				if (out[i] == '\\')
					out[i++] = ' ';
				out[i++] = ' ';
			}
			if (i < out.size())
				out[i++] = ' ';
		} else
			i++;
	}
	return out;
}


bool
is_identifier(char c)
{
	return isalnum((unsigned char)c) || c == '_';
}


// Every non-empty string literal that is a direct argument of one of
// kCalls. "file:line: call: literal" per finding.
std::vector<std::string>
find_literals(const std::string& name, const std::string& source)
{
	std::vector<std::string> findings;
	std::string code = strip_comments(source);
	for (size_t c = 0; c < sizeof(kCalls) / sizeof(kCalls[0]); c++) {
		std::string call = kCalls[c];
		size_t at = 0;
		while ((at = code.find(call, at)) != std::string::npos) {
			size_t end = at + call.size();
			bool whole = (at == 0 || !is_identifier(code[at - 1]))
				&& end < code.size() && !is_identifier(code[end]);
			at = end;
			if (!whole)
				continue;
			size_t i = end;
			while (i < code.size() && isspace((unsigned char)code[i]))
				i++;
			if (i >= code.size() || code[i] != '(')
				continue;
			int depth = 0;
			for (; i < code.size(); i++) {
				char ch = code[i];
				if (ch == '(') {
					depth++;
				} else if (ch == ')') {
					if (--depth == 0)
						break;
				} else if (ch == '"') {
					size_t start = i;
					i++;
					while (i < code.size() && code[i] != '"') {
						if (code[i] == '\\')
							i++;
						i++;
					}
					std::string literal = code.substr(start, i - start + 1);
					if (depth == 1 && literal != "\"\"") {
						int line = 1;
						for (size_t k = 0; k < start; k++)
							line += code[k] == '\n';
						char text[32];
						snprintf(text, sizeof(text), ":%d: ", line);
						findings.push_back(name + text + call + ": "
							+ literal);
					}
				}
			}
		}
	}
	return findings;
}


// The words no code, resource or catkey may contain (any case).
const char* const kForbiddenWords[] = {
	"emctl", "daemon", "mail daemon", "server"
};


// Each of kForbiddenWords that text contains: "name: word" per finding.
std::vector<std::string>
find_words(const std::string& name, const std::string& text)
{
	std::string lower(text);
	for (size_t i = 0; i < lower.size(); i++)
		lower[i] = tolower((unsigned char)lower[i]);
	std::vector<std::string> findings;
	for (size_t w = 0; w < sizeof(kForbiddenWords) / sizeof(kForbiddenWords[0]);
			w++) {
		if (lower.find(kForbiddenWords[w]) != std::string::npos)
			findings.push_back(name + ": " + kForbiddenWords[w]);
	}
	return findings;
}


// "make catkeys" of the application in src/<app> into output; the
// command's result.
CommandResult
make_catkeys(const char* app, const std::string& output)
{
	// A make of its own, not a child of the running make's job server.
	return run_command(
		"env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL make -C "
		+ shell_quote(std::string(EM_TOP_DIR) + "/src/" + app)
		+ " catkeys TOP=" + shell_quote(EM_TOP_DIR)
		+ " BUILD_DIR=" + shell_quote(EM_BUILD_DIR)
		+ " CATKEYS_OUT=" + shell_quote(output));
}


void
collect_sources(const std::string& directory, std::vector<std::string>* files)
{
	BDirectory dir(directory.c_str());
	BEntry entry;
	while (dir.GetNextEntry(&entry) == B_OK) {
		BPath path;
		if (entry.GetPath(&path) != B_OK)
			continue;
		std::string file = path.Path();
		if (entry.IsDirectory()) {
			collect_sources(file, files);
			continue;
		}
		size_t length = file.size();
		if ((length > 4 && file.compare(length - 4, 4, ".cpp") == 0)
				|| (length > 2 && file.compare(length - 2, 2, ".h") == 0))
			files->push_back(file);
	}
}


}	// namespace


TEST(CalendarLiteralCheckFindsUntranslatedStrings)
{
	std::vector<std::string> found = find_literals("sample.cpp",
		"BButton* a = new BButton(kName, B_TRANSLATE(\"OK\"), NULL);\n"
		"BStringView* b = new BStringView(\"raw.name\", \"Raw\");\n"
		"view->SetToolTip(\"Untranslated\");\n");
	CHECK_EQ(found.size(), (size_t)3);
	// In the order of the checker's list of calls.
	CHECK(found[0].find("sample.cpp:3: SetToolTip: \"Untranslated\"") == 0);
	CHECK(found[1].find("sample.cpp:2: BStringView: \"raw.name\"") == 0);
	CHECK(found[2].find("sample.cpp:2: BStringView: \"Raw\"") == 0);
}


TEST(CalendarSourcesHaveNoUntranslatedStrings)
{
	std::vector<std::string> files;
	std::string root = std::string(EM_TOP_DIR) + "/src/calendar";
	collect_sources(root, &files);
	CHECK(files.size() >= 40);
	std::vector<std::string> findings;
	for (size_t i = 0; i < files.size(); i++) {
		std::vector<std::string> found = find_literals(
			files[i].substr(root.size() + 1), shell_read_file(files[i]));
		findings.insert(findings.end(), found.begin(), found.end());
	}
	for (size_t i = 0; i < findings.size(); i++)
		fprintf(stderr, "untranslated: %s\n", findings[i].c_str());
	CHECK(findings.empty());
}


TEST(CalendarCatkeysTargetWritesTheEnglishKeys)
{
	std::string directory = shell_scratch_dir("catkeys");
	CHECK(!directory.empty());
	std::string output = directory + "/en.catkeys";
	CommandResult result = make_catkeys("calendar", output);
	if (result.exitCode != 0)
		fprintf(stderr, "%s\n", result.output.c_str());
	CHECK_EQ(result.exitCode, 0);
	CHECK(!result.Contains("Warning"));

	std::string keys = shell_read_file(output);
	CHECK(keys.find("1\tEnglish\tx-vnd.Druware-Calendar\t")
		== 0);
	CHECK(keys.find("\nCalendar\tMainWindow\t\tCalendar\n")
		!= std::string::npos);
	CHECK(keys.find("\nToday\tMainWindow\t\tToday\n")
		!= std::string::npos);
	CHECK(keys.find("\nShow only this calendar\tSidebarView\t\t"
		"Show only this calendar\n") != std::string::npos);
	// Strings of a call spread over several lines are collected too.
	CHECK(keys.find("\nSearching may be slow: the calendar index is not set "
		"up\tMainWindow\t") != std::string::npos);
	// The subscriptions (standalone-calendar.md 9), and the address
	// errors of libcal's IcalNormaliseUrl, marked for the catalog.
	CHECK(keys.find("\nSubscriptions…\tMainWindow\t\tSubscriptions…\n")
		!= std::string::npos);
	CHECK(keys.find("\nRefresh subscriptions\tMainWindow\t\t")
		!= std::string::npos);
	CHECK(keys.find("\nRefresh now\tSidebarView\t\tRefresh now\n")
		!= std::string::npos);
	CHECK(keys.find("\nRefresh every:\tSubscriptionsWindow\t\t")
		!= std::string::npos);
	CHECK(keys.find("\nThe address has no host name\tCalSubscriptionIo\t\t")
		!= std::string::npos);
}


TEST(CalendarTextsNameNoDaemonOrServer)
{
	CHECK(find_words("sample", "Sync with the Mail Daemon").size()
		== (size_t)2);
	CHECK(find_words("sample", "the SERVER").size() == (size_t)1);
	CHECK(find_words("sample", "Use Calendar for calendar files").empty());

	std::vector<std::string> findings;
	const char* const kApps[] = { "calendar", "event" };
	std::string directory = shell_scratch_dir("textscan");
	CHECK(!directory.empty());
	for (size_t a = 0; a < sizeof(kApps) / sizeof(kApps[0]); a++) {
		std::string root = std::string(EM_TOP_DIR) + "/src/" + kApps[a];
		std::vector<std::string> files;
		collect_sources(root, &files);
		CHECK(!files.empty());
		for (size_t i = 0; i < files.size(); i++) {
			std::vector<std::string> found = find_words(files[i],
				strip_comments(shell_read_file(files[i])));
			findings.insert(findings.end(), found.begin(), found.end());
		}
		std::string rdef = root + "/" + (a == 0 ? "Calendar" : "Event")
			+ ".rdef.in";
		std::string text = shell_read_file(rdef);
		CHECK(!text.empty());
		std::vector<std::string> found = find_words(rdef, text);
		findings.insert(findings.end(), found.begin(), found.end());

		std::string output = directory + "/" + kApps[a] + ".catkeys";
		CommandResult result = make_catkeys(kApps[a], output);
		if (result.exitCode != 0)
			fprintf(stderr, "%s\n", result.output.c_str());
		CHECK_EQ(result.exitCode, 0);
		std::string keys = shell_read_file(output);
		CHECK(!keys.empty());
		found = find_words(output, keys);
		findings.insert(findings.end(), found.begin(), found.end());
	}
	for (size_t i = 0; i < findings.size(); i++)
		fprintf(stderr, "forbidden: %s\n", findings[i].c_str());
	CHECK(findings.empty());
}
