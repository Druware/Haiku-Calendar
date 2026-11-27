/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef CAL_SYNC_ADDON_LOADER_H
#define CAL_SYNC_ADDON_LOADER_H


// Finds and loads the source add-ons (standalone-calendar.md 7.4, 7.5).
// Scan lists every root (regular files only; a later root wins by add-on
// id, so the roots are tried from the last) and loads each file whose id
// is not loaded yet: load_add_on, the required symbols, the ABI version
// (the major must be the host's; a newer minor only if abi_min_host_minor
// is at most the host's minor), an info whose size covers every 1.0
// member, an id matching [a-z0-9][a-z0-9._-]{0,63} that equals the file
// name, then cal_source_init when the add-on has it. Any failure unloads
// the image and logs one WARNING naming the file (not its path). Loaded
// images stay loaded for the life of the process; a later Scan only adds
// ids not loaded yet. Worker thread only.


#include <atomic>
#include <map>
#include <vector>

#include <Path.h>
#include <String.h>
#include <image.h>

#include <HaikuCalendar/SourceAbi.h>


// The host side of one CalSourceHost (its cookie): log writes component
// addon.<id>, set_error keeps the text in error, cancel_requested reads
// cancel (never set for the global host).
struct CalSourceHostData {
			BString			subscriptionId;
			BString			addOnId;
			BString			component;
			BString			error;
			std::atomic<bool> cancel{false};
};

// Fills *host for data (subscriptionId "" gives a NULL subscription_id).
void		cal_source_host_init(CalSourceHost* host, CalSourceHostData* data);


struct CalSourceAddOn {
			image_id		image = -1;
			BString			id;
			BString			version;
			int32			minInterval = 0;
			cal_source_create_func create = NULL;
			CalSourceHost	globalHost;
			CalSourceHostData globalData;
};


class CalAddOnLoader {
public:
							CalAddOnLoader(const std::vector<BPath>& roots);
							~CalAddOnLoader();

			void			Scan();
			const CalSourceAddOn* Find(const char* id) const;	// NULL when not loaded

	// [a-z0-9][a-z0-9._-]{0,63}.
	static	bool			IsValidId(const char* id);

private:
			bool			_Load(const char* path, const char* leaf);

			std::vector<BPath> fRoots;
			std::map<BString, CalSourceAddOn*> fAddOns;
};


#endif	// CAL_SYNC_ADDON_LOADER_H
