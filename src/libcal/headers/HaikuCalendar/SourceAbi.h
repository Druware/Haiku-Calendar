/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_SOURCE_ABI_H
#define HAIKU_CALENDAR_SOURCE_ABI_H


// The source add-on API of the sync server calendar_sync
// (standalone-calendar.md section 7). Header only. A source add-on is a
// shared object in a HaikuCalendar/sources add-on directory whose file name
// is its id; it turns one subscription's settings into one iCalendar text.
//
// Rules for every struct below: the first member is uint32 size = sizeof
// the struct as built by the producer. Fields are only ever appended in
// minor versions. A consumer reads a member only if size covers it
// (CAL_HAS(ptr, member)). A major mismatch refuses the add-on; an add-on of
// a newer minor than the host is accepted if its abi_min_host_minor is at
// most the host's minor, and the host table it sees is then sized to the
// host's minor (the size rule).
//
// Threading and lifetime. cal_source_init once after the load;
// cal_source_create per refresh run, then one fetch, then destroy (an
// instance is never kept between runs); cal_source_fini is never called
// (no unloading in 1.0). Every call comes from the server's one worker
// thread except CalSourceOps::cancel and the host callbacks, which any
// thread may call. Pointers passed in are valid only during the call unless
// stated otherwise.
//
// Errors. The server wraps every call in try/catch: an exception, or a
// status or outcome other than the ones documented here, makes the refresh
// a failure ("The add-on '<id>' failed unexpectedly"). Nothing protects the
// server from a crash; a fetch that ignores both cancel and the deadline is
// abandoned 10 s after the deadline by exiting the server.
//
// Texts. Every text an add-on gives the host (log messages, set_error,
// CalFetchResult::text) is UTF-8 and never holds a URL, a path, a secret, a
// header value or an event's text: the log and the user see them.
//
// Build. -fPIC -fvisibility=hidden, the entry points below under the
// visibility pragma, linked -shared.


#include <stddef.h>

#include <OS.h>
#include <SupportDefs.h>


class BMessage;
class BString;


#define CAL_SOURCE_ABI_MAJOR	1
#define CAL_SOURCE_ABI_MINOR	0
#define CAL_SOURCE_ABI_VERSION	((CAL_SOURCE_ABI_MAJOR << 16) | CAL_SOURCE_ABI_MINOR)

#define CAL_SOURCE_ABI_VERSION_MAJOR(version)	((uint32)(version) >> 16)
#define CAL_SOURCE_ABI_VERSION_MINOR(version)	((uint32)(version) & 0xffff)

// True when the struct at p, of the size its producer gave, holds member.
#define CAL_HAS(p, member)	((p)->size >= offsetof(__typeof__(*(p)), member) + sizeof((p)->member))


// CalSourceInfo::capabilities. None are defined in 1.0 (reserved, for
// example for a push or an authentication capability).
enum CalSourceCapability {
	CAL_SOURCE_CAP_NONE = 0
};

// The level of CalSourceHost::log, the same values as CalLogLevel.
enum {
	CAL_SOURCE_LOG_DEBUG = 0,
	CAL_SOURCE_LOG_INFO,
	CAL_SOURCE_LOG_WARNING,
	CAL_SOURCE_LOG_ERROR
};

// CalFetchResult::outcome when fetch returns B_OK.
enum {
	CAL_FETCH_OK = 0,			// calendar holds the text
	CAL_FETCH_NOT_MODIFIED		// the validators still match: nothing changed
};

// CalFetchResult::error_class when fetch fails.
enum {
	CAL_ERR_NONE = 0,
	CAL_ERR_NETWORK,			// no connection, name not resolved, reset
	CAL_ERR_TIMEOUT,			// the deadline or a timeout passed
	CAL_ERR_TLS,				// certificate or handshake refused
	CAL_ERR_HTTP,				// an HTTP status that is not success
	CAL_ERR_TOO_LARGE,			// over max_bytes
	CAL_ERR_FORMAT,				// the answer is not iCalendar
	CAL_ERR_CONFIG,				// the settings cannot be used
	CAL_ERR_CANCELLED,			// cancel was called
	CAL_ERR_LOCAL				// a local file or resource failed
};


// What an add-on is; static storage, from cal_source_info.
struct CalSourceInfo {
	uint32			size;
	uint32			abi_major;				// the version the add-on was built against
	uint32			abi_minor;
	uint32			abi_min_host_minor;		// the lowest host minor it works with
	uint32			capabilities;			// CalSourceCapability bits, 0 in 1.0
	const char*		id;						// [a-z0-9][a-z0-9._-]{0,63}, equals the file name, e.g. "ical"
	const char*		display_name;			// shown in the dialog's Type menu when more than one exists
	const char*		version;
	const char*		copyright;				// optional, may be NULL
	const char*		schemes;				// comma-separated URL schemes it handles, "http,https,webcal,webcals,file"; "" for a source without URLs
	const char*		file_types;				// comma-separated MIME types and extensions, "text/calendar,.ics"; may be ""
	int32			min_interval;			// seconds; the server never refreshes faster (ical: 900)
};


// The host as one instance (or, for cal_source_init, the add-on as a
// whole) sees it; valid until destroy (or for the life of the process)
// returns.
struct CalSourceHost {
	uint32			size;
	uint32			abi_version;			// the host's CAL_SOURCE_ABI_VERSION
	const char*		subscription_id;		// NULL in the global host of cal_source_init
	const char*		addon_id;
	void*			cookie;					// host-private
	// Any thread. Written to the server's log as component addon.<id>.
	void			(*log)(const CalSourceHost* host, int32 level, const char* message);
	// The user-visible reason cal_source_create refuses the settings.
	void			(*set_error)(const CalSourceHost* host, const char* text);
	// Any thread, cheap: true once the host wants the running call to end.
	bool			(*cancel_requested)(const CalSourceHost* host);
};


// One fetch.
struct CalFetchRequest {
	uint32			size;
	const char*		etag;					// validators of the last 200 answer, "" when none
	const char*		last_modified;
	uint32			max_bytes;				// the answer limit chosen by the host: 16 MiB
	bigtime_t		deadline;				// system_time() after which the fetch must give up
};


// What a fetch answered; the host clears it and sets size and calendar
// before the call.
struct CalFetchResult {
	uint32			size;
	int32			outcome;				// CAL_FETCH_OK or CAL_FETCH_NOT_MODIFIED (when fetch returns B_OK)
	BString*		calendar;				// CAL_FETCH_OK: one iCalendar text, possibly many VEVENTs and VTIMEZONEs; owned by the host
	char			etag[256];				// the new validators (CAL_FETCH_OK); empty keeps none
	char			last_modified[64];
	int32			retry_after;			// seconds, 0 if none; a hint after a failure (HTTP Retry-After)
	int32			error_class;			// on failure: one of CAL_ERR_*
	char			text[200];				// on failure: the reason, for the user (see Texts)
};


struct CalSourceInstance;	// add-on private


struct CalSourceOps {
	uint32			size;
	// Synchronous, worker thread. B_OK with outcome set, else an error
	// status with error_class and text set; B_CANCELED after cancel.
	status_t		(*fetch)(CalSourceInstance* instance, const CalFetchRequest* request, CalFetchResult* result);
	// Any thread, non-blocking: makes a running fetch return B_CANCELED soon.
	void			(*cancel)(CalSourceInstance* instance);
	void			(*destroy)(CalSourceInstance* instance);
};


// The entry points, looked up by these names (B_SYMBOL_TYPE_TEXT).
#define CAL_SOURCE_SYMBOL_ABI_VERSION	"cal_source_abi_version"
#define CAL_SOURCE_SYMBOL_INFO			"cal_source_info"
#define CAL_SOURCE_SYMBOL_INIT			"cal_source_init"
#define CAL_SOURCE_SYMBOL_FINI			"cal_source_fini"
#define CAL_SOURCE_SYMBOL_CREATE		"cal_source_create"

typedef uint32					(*cal_source_abi_version_func)(void);
typedef const CalSourceInfo*	(*cal_source_info_func)(void);
typedef status_t				(*cal_source_init_func)(const CalSourceHost* globalHost);
typedef void					(*cal_source_fini_func)(void);
typedef status_t				(*cal_source_create_func)(const CalSourceHost* host, const BMessage* settings, CalSourceInstance** instance, const CalSourceOps** ops);


#pragma GCC visibility push(default)
extern "C" {

// Required, called first: CAL_SOURCE_ABI_VERSION as the add-on was built.
uint32				cal_source_abi_version(void);
// Required: static storage.
const CalSourceInfo* cal_source_info(void);
// Optional: once after the load; an error refuses the add-on.
status_t			cal_source_init(const CalSourceHost* globalHost);
// Optional: never called in 1.0.
void				cal_source_fini(void);
// Required. Checks the settings (the subscription's "settings" message)
// and makes an instance: B_OK with *instance and *ops set, or B_BAD_VALUE
// after host->set_error(host, text). No network I/O; returns within 1 s.
status_t			cal_source_create(const CalSourceHost* host,
						const BMessage* settings, CalSourceInstance** instance,
						const CalSourceOps** ops);

}
#pragma GCC visibility pop


#endif	// HAIKU_CALENDAR_SOURCE_ABI_H
