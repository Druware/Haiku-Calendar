/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef MAIL_STORE_TEST_UTIL_H
#define MAIL_STORE_TEST_UTIL_H


// Shared helpers of the mailstore unit tests. Everything they write lives
// under EM_TEST_FIXTURE_DIR/scratch in the build tree.


#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include <Entry.h>
#include <File.h>
#include <Message.h>

#include <EnhancedMail/AddOnAbi.h>
#include <EnhancedMail/Logger.h>
#include <EnhancedMail/MailStore.h>


// The scratch directory of one test: EM_TEST_FIXTURE_DIR/scratch/<name>,
// removed and recreated empty.
std::string	reset_scratch(const char* name);
void		remove_scratch(const char* name);

// Path of tests/data/mail/<name>.
std::string	mail_data_path(const char* name);

// Reads a file; for the sample messages converts LF line ends to CRLF
// (messages on disk are raw RFC 822 with CRLF, ARCH section 4).
bool		read_text_file(const std::string& path, std::string* text);
std::string	to_crlf(const std::string& text);
bool		write_file(const std::string& path, const std::string& data);
bool		write_ref(const entry_ref& ref, const std::string& data);

std::string	path_of(const entry_ref& ref);
bool		path_exists(const std::string& path);
mode_t		mode_of(const std::string& path);

struct AttrValue {
	type_code			type;
	std::string			data;	// raw bytes, including a string's NUL
};
// Every attribute of the node at path.
bool		read_attributes(const std::string& path,
				std::map<std::string, AttrValue>* attributes);
bool		has_attribute(BNode& node, const char* name);
bool		read_string_attr(const std::string& path, const char* name,
				std::string* value);
bool		read_int32_attr(const std::string& path, const char* name,
				int32* value);

// localtime(when) as YYYYMMDDHHMMSS, as the format step builds file names.
std::string	local_date_string(time_t when);


// Captures log entries. Install with LogCapture::Guard.
class LogCapture : public EmLogSink {
public:
	virtual	void			Consume(EmLogEntry& entry);

			int32			Count(int32 level, const char* addOn = NULL,
								const char* substring = NULL);
			void			Print();

	struct Guard {
							Guard(LogCapture* capture);
							~Guard();
	};

private:
			std::mutex		fLock;
			std::vector<EmLogEntry> fEntries;
};


// A fake native filter. Each hook appends "<name>:<hook>" to the journal
// (if set) and then runs the matching callback (if set).
struct EmFilter {
	std::string						name;
	std::vector<std::string>*		journal = NULL;
	std::mutex*						journalLock = NULL;

	std::function<status_t(entry_ref*, BFile*, BMessage*, int32*)>
									onHeader;
	std::function<void(const entry_ref*, BFile*, BMessage*)> onBody;
	std::function<void(status_t)>	onSynchronized;
	std::function<void(const entry_ref*, BFile*)> onReadyToSend;
	std::function<void(const entry_ref*, BFile*)> onSent;
};

extern const EmFilterOps kFakeFilterOps;

void		init_fake_filter(EmFilter* filter, const char* name,
				std::vector<std::string>* journal);


#endif	// MAIL_STORE_TEST_UTIL_H
