/*
 * Copyright 2026, Druware.
 * Distributed under the terms of the MIT License.
 */
#ifndef HAIKU_CALENDAR_SHA256_H
#define HAIKU_CALENDAR_SHA256_H


// SHA-256 (the Enhanced Mail kit's EmSha256 of OAuth.h), private to the
// library: CalPimStore::ContentHash only, which keeps PIM:hash as the
// daemon computes it while the apps still edit daemon-synced files.


#include <stddef.h>

#include <SupportDefs.h>


class CalSha256 {
public:
	static const size_t kDigestLength = 32;
							CalSha256();						// Reset()
			void			Reset();
			void			Update(const void*, size_t);
			void			Final(uint8 digest[32]);			// the object must be Reset() before it is used again
	static	void			Hash(const void*, size_t, uint8[32]);

private:
			uint32			fState[8];
			uint64			fLength;							// bytes hashed so far
			uint8			fBuffer[64];
			size_t			fBufferLength;
};


#endif	// HAIKU_CALENDAR_SHA256_H
