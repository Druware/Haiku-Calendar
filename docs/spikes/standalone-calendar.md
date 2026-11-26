# Spike: standalone Calendar phase 0 (U1 to U6 of docs/design/standalone-calendar.md)

Date: 2026-11-26. **Both boxes were used: arm64 first (the x86_64 box was down for the first 20 minutes), x86_64 later at its new address 192.168.68.44.** arm64: the Parallels VM "RenkuOS - Production" (`uname`: `Haiku shredder R1~beta6+development hrev60072+1146 Nov 21 2026 15:1 arm64 arm64 Haiku`, `getarch` arm64, gcc 13.3.0 `2023_08_10`, ICU 74, system date 2026-11-26, internet works). x86_64: the box `shredder` (`uname`: `Haiku shredder R1~beta6+development hrev60072+1188 Nov 21 2026 18:4 x86_64 x86_64 Haiku`, gcc 15.3.0 `2026_10_11`, 16 CPUs), scratch `/Data/Sources/build/spike-sc` (removed again). It was first tried at 192.168.68.50, which did not answer. **On x86_64 the netservices2 probe was stopped on request after it hung and crashed repeatedly, U3, U5 and U6 were not run there (they need a reboot of a box in use), and everything else below was run.** Nothing was installed and no system setting was changed on either box; the VM was stopped when I started and I started it, it stopped by itself once right after an aborting probe (cause not established), and I rebooted it twice with `shutdown -r` for U3; it is left running; the test job files are removed again and the scratch directory `/boot/home/spike-sc` on the VM is the only residue.

Questions (design section 14): U1 which HTTP client API is installed and usable on both architectures (netservices2 `BHttpSession` versus the legacy private `BHttpRequest` in `libnetservices.a` + `libshared.a`); U2 what each does about redirects, conditional requests, `Accept-Encoding`/gzip, the validator and `Retry-After` headers and strict TLS; U3 whether a `data/launch`-style job with `on initial_volumes_mounted` starts at login and its exact syntax; U4 `TZ=:<IANA>` + `tzset` + `localtime_r` from a non-main thread and `BTimeZone` with an unknown id; U5 whether `launch_daemon` restarts a job that exits; U6 `BRoster::Launch` of a `B_BACKGROUND_APP | B_SINGLE_LAUNCH` program twice. U7 and U8 are later phases and skipped.

Method: throw-away programs in `/boot/home/spike-sc` on the VM (sources in the appendix): `ns2` (BHttpSession), `legacy` (BHttpRequest through `BUrlProtocolRoster::MakeRequest`, listener whose `CertificateVerificationFailed` returns false), `tz`, `bg` + `launcher`. Targets: `https://www.officeholidays.com/ics/usa` (a public `text/calendar` feed, 42031 bytes, sends `Last-Modified`, answers `If-Modified-Since` with 304 and `http://` with a 301 to `https://`; it does not send `ETag` or gzip), `https://httpbin.org` (`/etag/abc`, `/response-headers?Retry-After=30&ETag=...`, `/status/503`, `/gzip`, `/deflate`, `/redirect/2`, `/headers`) and `*.badssl.com` (expired, self-signed, wrong host, untrusted root). Every request had `Accept: text/calendar, text/plain;q=0.5, */*;q=0.1` and a `User-Agent`. The results were compared with `curl` on the Mac for the expected answers.

## Result

**On arm64 both APIs do everything section 8.2 needs: strict TLS, 304 on `If-Modified-Since` and `If-None-Match`, `ETag`/`Last-Modified`/`Retry-After`/`Location` readable, redirects either not followed (so the add-on's own 5 hop loop works) or followed, gzip decoded without the caller asking. Neither is a public API: `netservices2` is also a private header directory and a static archive, there is no `libnetservices2.so` and no `os/netservices2` header directory. Three things in the design text are wrong or need care: section 6.2 and 7.3 assume a `service` is not restarted (it is, at once, even after a clean quit; a `job` is not), `Accept-Encoding` must never be set by the caller (netservices2 aborts the process), and TLS failure is reported differently by the two APIs.** The x86_64 half of U1 and U2 is open.

### U1: what is installed (arm64)

| Item | Finding |
|---|---|
| `/boot/system/develop/headers/os/netservices2` | Does not exist (`ls`: No such file). `headers/os` has no netservices directory at all; `NetKit.h`/`NetworkKit.h` only. |
| `/boot/system/develop/headers/private/netservices2` | `ErrorsExt.h ExclusiveBorrow.h HttpFields.h HttpRequest.h HttpResult.h HttpSession.h HttpTime.h NetServicesDefs.h`. Namespace `BPrivate::Network`. Needs `BUrl` from `headers/os/support`. |
| `/boot/system/develop/headers/private/netservices` | The legacy set: `HttpRequest.h HttpHeaders.h HttpResult.h UrlContext.h UrlProtocolListener.h UrlProtocolRoster.h ...` (21 files). `HttpRequest.h` also pulls `Certificate.h` and `NetworkAddress.h` from `headers/os`. |
| Libraries | `/boot/system/develop/lib/libnetservices2.a` (419274 bytes, 2026-11-17), `libnetservices.a` (473732), `libshared.a` (975322); all three, and the private headers, come from the `haiku_devel` package (`package list` shows `netservices2/`, `netservices/`, the three archives). No `libnetservices2.so` anywhere, and `nm -D /boot/system/lib/libbnetapi.so` has no `BHttpSession`. The runtime pieces (`BSecureSocket`, `BNetworkAddress`, `BNetBuffer`, `BUrl`) live in `libbnetapi.so`: linking without `-lbnetapi` fails with undefined references. |
| Link line, netservices2 | `g++ -std=c++17 ns2.cpp -I$P/netservices2 -I$P/shared -lnetservices2 -lbe -lbnetapi -lnetwork -lroot` (`P=/boot/system/develop/headers/private`). `NEEDED`: `libbe.so libbnetapi.so libnetwork.so libroot.so libstdc++.so.6 libgcc_s.so.1`. Needs C++17 (`std::optional`, `std::string_view`). |
| Link line, legacy | `g++ -std=c++17 legacy.cpp -I$P/netservices -I$P/shared -lnetservices -lshared -lbe -lbnetapi -lnetwork -lroot`. Same `NEEDED` set. (The mail spike S3 additionally wants `-Wl,--exclude-libs=libnetservices.a:libshared.a` for a shared object; not exercised here, this probe is an executable.) |
| x86_64 | Same files: `headers/private/netservices2` (same 8 headers), `libnetservices2.a` (427418 bytes), `libnetservices.a` (494900), `libshared.a` (1011550) in `/boot/system/develop/lib`; no `os/netservices2`, no `libnetservices2.so`. Both probes build with the same link lines and have the same `NEEDED` set (libbe, libbnetapi, libnetwork, libroot, libstdc++, libgcc_s), with gcc 15.3. |

### U2: behaviour of the two APIs (arm64, run 1)

| Question | netservices2 `BHttpSession` | legacy `BHttpRequest` |
|---|---|---|
| Plain `GET` of the https feed | 200, 42031 bytes, starts `BEGIN:VCALENDAR`; `Content-Type: text/calendar; charset=utf-8`, `last-modified` | same |
| Redirect not followed | `SetMaxRedirections(0)`: `http://www.officeholidays.com/ics/usa` gives 301 with `Location: https://www.officeholidays.com/ics/usa` readable; `/redirect/2` gives 302 with the relative `Location: /relative-redirect/1` (the add-on must resolve it itself) | `SetFollowLocation(false)` (which was also what the probe set, so the default is not shown): same 301 and 302 |
| Redirect followed | `SetMaxRedirections(5)`: the 301 and the two-hop `/redirect/2` end in 200 with the body | `SetFollowLocation(true)`, `SetMaxRedirections(5)`: same |
| `If-Modified-Since: <Last-Modified>` | 304, `last-modified` echoed, empty body | same |
| `If-None-Match: "abc"` (`/etag/abc`) | 304 with `etag: abc` (that server sends it unquoted on a 304; quotes are kept as sent on a 200: `etag: "abc"`) | same (`ETag: abc` / `ETag: "abc"`) |
| `Retry-After` | readable (`retry-after: 30` on a 200 from `/response-headers`); `/status/503` gives status 503 with text `HTTP/1.1 503 Service Unavailable` (text includes the version) | readable; 503 text is `Service Unavailable` |
| Header names | as the server sent them (lower case here; iterate and compare case-insensitively) | looked up by name through `BHttpHeaders::operator[]` (case-insensitive) |
| `Accept-Encoding` | **the session adds `Accept-Encoding: gzip` itself** (`/headers` echoes it) and decodes gzip and deflate (`/gzip`, `/deflate` return the decoded JSON, 274 and 277 bytes; the response still lists `content-encoding`). **If the caller adds an `Accept-Encoding` field (`gzip` or `identity`) the process dies:** `terminate called after throwing ... BHttpFields::InvalidInput` from the session's thread (not catchable around `Execute`), then `Abort` and a debugger prompt that hung the shell; the VM stopped itself soon after one of these aborts (cause not established). Never set it. | adds `Accept-Encoding: gzip` itself (`/headers`) and decodes (`/gzip` gives the 274 byte JSON); a caller-set `Accept-Encoding` is sent a second time (the echoed JSON grew by two bytes) but does no harm. Do not set it either. |
| Strict TLS, how it is refused | no observer needed: certificate errors fail the request. `Execute` or `Body()` throws `BPrivate::Network::BNetworkRequestError` ("Network error during operation", underlying `B_NOT_ALLOWED` -2147483633) for expired, self-signed, wrong host and untrusted root (`expired.badssl.com`, `self-signed.`, `wrong.host.`, `untrusted-root.`). A refused connection is the same class with `B_CONNECTION_REFUSED` (-2147454944), an unknown host "Cannot resolving hostname" (-1). So TLS refusal is recognised by the class plus the code `B_NOT_ALLOWED`, and the certificate's message text is not available without an observer (the `CertificateError` message to a `BMessenger` observer was not tried). | the listener's `CertificateVerificationFailed(request, cert, message)` is called with "certificate has expired", "self-signed certificate", "hostname mismatch", "self-signed certificate in certificate chain", the probe returns false; **the run then ends with `Run()` thread status B_OK, `StatusCode()` 0 and an empty body**, so the add-on must record the callback and treat status 0 as TLS (or network) failure, as the kit's `HttpClient.cpp` does. |
| Timeouts, cancel, max body size | `BHttpRequest::SetTimeout(bigtime_t)` exists; `BHttpSession::Cancel(result)`; the body goes to a `BDataIO` you supply, so a size cap is a `BDataIO` that fails on write. Not exercised. | `Stop()`, the kit's `cancelCheck`; not exercised. |
| API shape | exceptions (`BError` family), move-only request, `BExclusiveBorrow`/`BBorrow` for the output stream, the session owns a worker thread. About 35 lines of probe. | `BUrlProtocolRoster::MakeRequest`, listener class, `Run()` + `wait_for_thread`. About 45 lines of probe. |
| x86_64 | **Over https it mostly hangs and sometimes aborts.** `./ns2 https://httpbin.org/get 0` and the officeholidays https url: about 9 of 10 runs produced no output and no CPU use (still alive after 100 s, the request timeout of 30 s did not end it), about 1 in 10 completed with a correct 200, and some aborted with a double free (syslog below). Plain `http://` through the same probe worked 10 of 10 (301 with `Location`, 304 with `etag: abc`, gzip decoded) and the bad-certificate hosts were refused at once with the same `BNetworkRequestError` / `B_NOT_ALLOWED` (-2147483633) as on arm64 (connection refused -2147454944), so only a successful TLS connection is affected. The probe was stopped there at the coordinator's request and the rest of the netservices2 matrix was not run on x86_64. | Everything as on arm64, 16 of 16 https runs without a hang: 200 with the 42031 byte feed; 301 with `Location` and 302 with relative `Location` when not following; followed redirects end in 200; 304 for `If-Modified-Since` and for `If-None-Match` (`ETag: abc`); `ETag: "abc"` and `Retry-After: 30`; 503 `Service Unavailable`; sends `Accept-Encoding: gzip` itself and decodes `/gzip`; a caller-set `Accept-Encoding` is sent twice, harmless; `CertificateVerificationFailed` called with "certificate has expired", "self-signed certificate", "hostname mismatch", "self-signed certificate in certificate chain", then status 0 and `Run()` B_OK, as on arm64. |

**The x86_64 crash, from `/boot/system/var/log/syslog` (`./ns2 https://httpbin.org/get 0`, seen for three teams and one more thread, always the same stack, ending in the debugger prompt and `debug_server: Killing team`):**

```
KERN: 1566: DEBUGGER: double free 0xc7e65440f0
KERN: debug_server: Thread 1566 entered the debugger: Debugger call: `double free 0xc7e65440f0'
KERN:   libroot.so> ofree.constprop.0 + 0x777
KERN:   libroot.so> free + 0x79
KERN:   ns2> BPrivate::Network::BHttpSession::Request::~Request + 0x48
KERN:   ns2> BPrivate::Network::BHttpSession::Impl::~Impl + 0x7a
KERN:   ns2> BPrivate::Network::BHttpSession::~BHttpSession + 0x61
KERN:   ns2> main + 0x6c9
```

It happens in the session destructor at the end of `main`; the process only, not app_server and not the machine (no KDL). The hangs are probably the same fault; I did not diagnose it (a misuse in my probe is possible, but the identical probe ran 20 or more times on arm64 without a hang or a double free, and the legacy probe, written the same way, never failed on either box). The arm64 VM stopped itself once right after the `Accept-Encoding` abort described above; its syslog was not read, so whether that was the same fault is not established.

### U3: launch job at login (arm64)

The VM auto-logs-in, so a reboot (`shutdown -r`) is a complete `launch_daemon` user session start (Tracker, Deskbar and the existing user job `~/config/settings/launch/renkuos-clipboard` come up the same way). A file `~/config/settings/launch/spike-sc` with two jobs was in place before the reboot.

| Check | Finding |
|---|---|
| Syntax `job x-vnd.Druware-SpikeBg { launch /boot/home/spike-sc/bg / on initial_volumes_mounted / if file_exists /boot/home/spike-sc/bg / no_safemode }`, no `target` | The program was running in the new session within a second of boot (log timestamp 1795727454 is the boot, `ReadyToRun` 1 s later); `launch_roster list` showed `x-vnd.druware-spikebg  job  running  yes`. `launch_roster info` echoed `event = or [initial_volumes_mounted]`, `condition = and [not [safemode]]`. |
| The `if file_exists <missing path>` condition | A second job pointing at a missing file was listed `stopped` and never started: the condition is honoured. |
| `service` instead of `job` | Same start at boot (`launch_roster info`: `service = bool(true)`, a `port` is created). See U5 for the difference. |
| Job names | `launch_roster` lower-cases them (`x-vnd.druware-spikebg`); `launch_roster list` also shows an application started by a path with its signature as `application/x-vnd...` (the clipboard job). The design's name (the lower-cased signature without `application/`) is fine. |
| Top level, not in `target desktop` | The working user example (`renkuos-clipboard`, with the comment that `target desktop` only starts after FirstBootPrompt) and my test are both top level. The system file puts Tracker and Deskbar in `target desktop`, with `on initial_volumes_mounted`; not needed for a background app. |
| Absolute paths | Used `/boot/home/...` (no `~` in `launch`), works. |
| **Not tested** | The design installs the file from a package as `data/launch/haiku-calendar-sync`, which the package FS shows as `~/config/data/launch/` (U3 as written in section 6.2). On the VM `~/config/data` is read-only packagefs without that directory (`mkdir: Read-only file system`), so only the equivalent `~/config/settings/launch/` was tested; installing a package to test the `data/launch` location was out of bounds. Manual check for phase 9: install the `.hpkg` in the user location, reboot, `launch_roster list | grep calendar`. U3 on x86_64 is NOT RUN (needs a reboot); to be checked manually in phase 9 on the VM checklist. |

### U4: time zones (arm64, from a `pthread` worker, `tz` probe)

| Check | Finding |
|---|---|
| `setenv("TZ", ":Asia/Tokyo")`, `tzset()`, `localtime_r` on a worker thread | 2026-01-01T00:00:00Z is 09:00 `gmtoff=32400 isdst=0`; July likewise (no DST). Other zones right in the same run: America/New_York 19:00 -18000 (EST) in January and -14400 isdst=1 (EDT) in July, Australia/Lord_Howe +39600 isdst=1 in January, Asia/Kolkata +19800, Europe/London +3600 isdst=1 in July. |
| Switching zones | 20000 alternations Tokyo / New_York from the worker, every answer right (0 wrong). Switching back after an unknown name also right. |
| `TZ=:Not/AZone` | silently GMT, offset 0 (as in calendar-time.md). |
| `BTimeZone("Not/AZone")` | `InitCheck()` B_OK, `ID()` `Etc/Unknown`, name "GMT", offset 0. Same for `Nowhere/Invalid`. A valid id returns itself (`Asia/Tokyo` "Japan Time" 32400, `America/New_York` -18000, `Europe/Berlin` 3600). |
| `BTimeZone("Eastern Standard Time")` | `Etc/Unknown`: Windows names are not recognised, the mapping table of section 5.7 is needed. `BTimeZone("")` gives the system zone (`GMT` on the VM, `America/New_York` on the x86_64 box), not `Etc/Unknown`. |
| Gotcha | `tm_gmtoff` is a 32 bit `int` here: printing it with `%ld` printed garbage on arm64 (a probe bug, the comparison in the stress loop was right). |
| x86_64 | Same results: every zone and DST value the same, 20000 zone switches with 0 wrong, `Not/AZone` and `Nowhere/Invalid` and `Eastern Standard Time` all `Etc/Unknown`. **Difference: `BTimeZone("")` gives the system zone here (`America/New_York`, -18000), `GMT` on the VM (whose system zone is GMT)**: an empty id means "the system zone", so the resolver must reject an empty TZID itself on both. |

### U5 and U6: background single-launch app (arm64, `bg` + `launcher`)

`bg`: `BApplication` with rdef flags `B_SINGLE_LAUNCH | B_BACKGROUND_APP`, logs every start, `ReadyToRun`, `ArgvReceived`, `QuitRequested`; `--die N` makes a thread `_exit(1)` after N seconds. `launcher`: `BRoster::Launch(const entry_ref*, (BMessage*)NULL, &team)` twice.

| Check | Finding |
|---|---|
| U6, first `Launch` | `B_OK`, team set, 6 to 8 ms; `IsRunning(signature)` true and `BMessenger(signature)` valid immediately on return. |
| U6, second `Launch` | `B_ALREADY_RUNNING` (0x80002004), team -1, 0 ms; no second process (`ps`), the log has one `main start`. The Calendar must treat that status as success. |
| Arguments to a running instance | `launch_roster start` of the job while an instance runs delivers `ArgvReceived` to the running instance (no new process): harmless, but a "start" does not mean "new process". |
| U5, `job` that exits | `job x-vnd.Druware-SpikeBg2 { launch ... bg2 --die 10 ...}` started at boot, died by `_exit(1)` after 10 s, and was **not** restarted for the rest of the session (state `stopped`). Same after a clean `quit` of a job started by launch_daemon: stays down. |
| U5, `service` that exits | `service x-vnd.Druware-SpikeBg { launch ... bg --die 10 ...}` is **restarted immediately after every exit, `_exit(1)` and a clean `B_QUIT_REQUESTED` alike** (a new `main start` in the same second as `QuitRequested`, pids 415 to 428; one restart every 10 s for as long as I watched, over a minute, with no back-off). Only `launch_roster stop x-vnd.druware-spikebg` ends it (state `stopped`, enabled `no`, until the next login). So with a `service` the `quit ...CalendarSync` of `pre-uninstall.sh` would be undone at once, and a crashed server would be restarted forever. |
| Launch by the roster is not tracked by the daemon | A copy started with `BRoster::Launch` (not by `launch_daemon`) runs fine but `launch_roster list` keeps the job `stopped`/`idle`; so `launch_roster info` is no evidence that the server is up there, `BRoster::IsRunning` is. |
| x86_64 | NOT RUN (U3, U5 and U6 on x86_64): they need a reboot (launch_daemon reads job files once per session) of a box in use. To be checked manually in phase 9 on the VM checklist. |

## Decisions for the plan

1. **HTTP client (Q4): the legacy private client, `libnetservices.a` + `libshared.a`, settled.** The rule was netservices2 if it works on both architectures. It does not: on x86_64 a successful https request hangs about nine times in ten and sometimes aborts with a double free in `~BHttpSession` (quoted above), while on arm64 it works. The legacy client passed every check on both architectures (x86_64 also by the mail spike S3). Link line, add-on and its tests only, `P=$(HAIKU_PRIVATE_HEADERS)` (`/boot/system/develop/headers/private`): `-std=c++17 -isystem $P/netservices -isystem $P/shared -Wl,--exclude-libs=libnetservices.a:libshared.a -lnetservices -lshared -lbnetapi -lnetwork -lbe -lroot`. `-lbnetapi` is required (`BSecureSocket`, `BNetworkAddress` live there). The `--exclude-libs` flag is carried over from the mail spike (a shared object linking the archives) and is **still unexercised**: these probes are executables, so confirm it in the phase 7 build. The seam file of 8.2 keeps a later move to netservices2 to one file once its x86_64 fault is fixed upstream.
2. **Launch file (6.2).** Use `job`, not `service`:

   ```
   job x-vnd.Druware-CalendarSync {
   	launch /boot/home/config/apps/HaikuCalendar/calendar_sync
   	on initial_volumes_mounted
   	if file_exists /boot/home/config/apps/HaikuCalendar/calendar_sync
   	no_safemode
   }
   ```

   Verified on arm64: top level (no `target`), file in `~/config/settings/launch/`, started at the session start, `if file_exists` honoured, absolute path. U3, U5 and U6 are NOT RUN on x86_64 and the package location `~/config/data/launch/` is untested on both: to be checked manually in phase 9 on the VM checklist (install the `.hpkg` in the user location, reboot, `launch_roster list | grep calendar`, kill the server and see it stays down, `BRoster::Launch` twice).
3. **Spec amendments needed (not made):**
   - 8.2: netservices2 rejected (x86_64 hang/double free); the legacy client stays, with the link line above. Also delete the word "public" for netservices2 (8.2, Q4, 0): private headers and a static archive in `haiku_devel`, like the legacy pair, on both architectures.
   - 6.2 point 1: `service` becomes `job` (above); the sentence "a new job needs an event" holds (`on initial_volumes_mounted` works).
   - 6.2 point 4 and 7.3: with a `job` the statements "not restarted by launch_daemon until the next login" and the `_exit(1)` recovery by the Calendar's next message are correct; with `service` they are false (restarted at once, even after a clean quit). Add: `BRoster::Launch` returning `B_ALREADY_RUNNING` is success.
   - 8.2: delete the clause "`Accept-Encoding: gzip` is handled by the legacy client if it does so itself ... otherwise the add-on does not send it": the legacy client sends it and decodes gzip/deflate itself on both architectures; the add-on must never add the header (the legacy client would send it twice).
   - 8.2 redirects: `SetFollowLocation(false)` gives the 3xx with `Location`, including a relative one, on both architectures, so the add-on's own loop (5 hops, https to http refused, relative resolved) is implementable; the built-in following cannot refuse an https to http hop, so do not use it.
   - 8.2 TLS: the legacy client reports a refused certificate only through the listener callback and then ends with status 0 and `Run()` B_OK; say that a status 0 without a recorded callback is a network error, not a bad certificate.
   - 8.2 `ETag`: a server may send it unquoted on a 304 and quoted on a 200 (httpbin): the 200 sets the validator, a 304 changes nothing, as the design already does.
   - 5.7: U4 holds on both architectures (worker thread, 20000 zone switches); `BTimeZone("")` is the system zone (differs by box), so the resolver must reject an empty TZID itself; `tm_gmtoff` is an `int`.
   - 14: U1, U2 and U4 verified on both architectures (U1/U2 with the result above); U3, U5 and U6 verified on arm64 only (U5 refuted for `service`), x86_64 and the package `data/launch` path left to phase 9.

## Appendix: reproducing on x86_64

The probes were run on both boxes except where marked NOT RUN. Copy the sources below to a scratch directory and run (`P=/boot/system/develop/headers/private`):

```
g++ -std=c++17 -o ns2 ns2.cpp -I$P/netservices2 -lnetservices2 -lbe -lbnetapi -lnetwork -lroot
g++ -std=c++17 -o legacy legacy.cpp -I$P/netservices -I$P/shared -lnetservices -lshared -lbe -lbnetapi -lnetwork -lroot
g++ -o tz tz.cpp -lbe -lroot
g++ -o bg bg.cpp -lbe -lroot && printf 'resource app_signature "application/x-vnd.Druware-SpikeBg";\nresource app_flags B_SINGLE_LAUNCH | B_BACKGROUND_APP;\n' > bg.rdef && rc -o bg.rsrc bg.rdef && xres -o bg bg.rsrc && mimeset -f bg
g++ -o launcher launcher.cpp -lbe -lroot
```

The cases run were, for `ns2 <url> <maxredirects> [inm] [ims]` and `legacy <url> <follow 0|1> [inm] [ims]`: the officeholidays https url with 5/1 and with an `If-Modified-Since` of its `Last-Modified`; the `http://` url with 0 and 5/1; `https://httpbin.org/etag/abc` with `If-None-Match: "abc"`; `/response-headers?Retry-After=30&ETag=%22abc%22`; `/status/503`; `/gzip`; `/redirect/2`; `/headers` with `DUMP=1` to see what was sent; and the four badssl hosts. Do not pass a fifth argument (`Accept-Encoding`) to `ns2`: it aborts the process; and `ns2` over https hangs on x86_64 (see above), so run it with `timeout`. For the launch checks put the job text of "Decisions" 2 (with the `bg` path) in `~/config/settings/launch/`, reboot, read `bg.log`; remove the file afterwards.


### ns2.cpp

```cpp
// Probe: public-ish netservices2 (BHttpSession). usage: ns2 url maxredir [inm] [ims] [acceptenc]
#include <HttpSession.h>
#include <HttpRequest.h>
#include <HttpResult.h>
#include <HttpFields.h>
#include <ExclusiveBorrow.h>
#include <DataIO.h>
#include <Url.h>
#include <typeinfo>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
using namespace BPrivate::Network;

static const char* arg(int argc, char** argv, int i) { return (i < argc && argv[i][0]) ? argv[i] : NULL; }

int main(int argc, char** argv)
{
	if (argc < 3) return 2;
	BHttpRequest req{BUrl(argv[1], true)};
	req.SetMaxRedirections(atoi(argv[2]));
	req.SetTimeout(30000000);
	BHttpFields f;
	f.AddField("User-Agent", "HaikuCalendarProbe/0");
	f.AddField("Accept", "text/calendar, text/plain;q=0.5, */*;q=0.1");
	if (arg(argc, argv, 3)) f.AddField("If-None-Match", argv[3]);
	if (arg(argc, argv, 4)) f.AddField("If-Modified-Since", argv[4]);
	try { if (arg(argc, argv, 5)) f.AddField("Accept-Encoding", argv[5]); }
	catch (const BError& e) { printf("AddField(Accept-Encoding) BError: %s | %s\n", e.Message(), e.DebugMessage().String()); }
	req.SetFields(f);
	auto body = make_exclusive_borrow<BMallocIO>();
	BHttpSession session;
	try {
		BHttpResult r = session.Execute(std::move(req), BBorrow<BDataIO>(body));
		const BHttpStatus& st = r.Status();
		printf("status %d '%s'\n", st.code, st.text.String());
		const BHttpFields& hf = r.Fields();
		for (const auto& fld : hf) {
			BString n(fld.Name().operator std::string_view().data(), fld.Name().operator std::string_view().size());
			if (n.ICompare("etag") == 0 || n.ICompare("last-modified") == 0 || n.ICompare("retry-after") == 0
				|| n.ICompare("location") == 0 || n.ICompare("content-encoding") == 0 || n.ICompare("content-type") == 0)
				printf("  %s: %.*s\n", n.String(), (int)fld.Value().size(), fld.Value().data());
		}
		r.Body();  // wait for completion
		BMallocIO* io = &*body;
		if (getenv("DUMP")) printf("%s\n", (const char*)io->Buffer());
	printf("body %zd bytes, starts '%.15s'\n", (ssize_t)io->BufferLength(), (const char*)io->Buffer());
	} catch (const BError& e) {
		printf("BError(%s): %s | %s\n", typeid(e).name(), e.Message(), e.DebugMessage().String());
		return 1;
	} catch (const std::exception& e) {
		printf("exception: %s\n", e.what());
		return 1;
	}
	return 0;
}
```

### legacy.cpp

```cpp
// Probe: legacy private BHttpRequest. usage: legacy url follow(0|1) [inm] [ims] [acceptenc]
#include <HttpRequest.h>
#include <HttpHeaders.h>
#include <UrlContext.h>
#include <UrlProtocolListener.h>
#include <UrlProtocolRoster.h>
#include <Certificate.h>
#include <DataIO.h>
#include <Url.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
using namespace BPrivate::Network;

struct Strict : BUrlProtocolListener {
	bool CertificateVerificationFailed(BUrlRequest*, BCertificate&, const char* m) override
	{ printf("cert refused: %s\n", m); return false; }
};
static const char* arg(int argc, char** argv, int i) { return (i < argc && argv[i][0]) ? argv[i] : NULL; }

int main(int argc, char** argv)
{
	if (argc < 3) return 2;
	BUrl url(argv[1], true);
	BMallocIO body;
	BUrlContext ctx;
	Strict l;
	BUrlRequest* r = BUrlProtocolRoster::MakeRequest(url, &body, &l, &ctx);
	if (!r) { printf("no request\n"); return 1; }
	BHttpRequest* h = dynamic_cast<BHttpRequest*>(r);
	h->SetFollowLocation(atoi(argv[2]) != 0);
	h->SetMaxRedirections(5);
	h->SetUserAgent("HaikuCalendarProbe/0");
	BHttpHeaders hd;
	hd.AddHeader("Accept", "text/calendar, text/plain;q=0.5, */*;q=0.1");
	if (arg(argc, argv, 3)) hd.AddHeader("If-None-Match", argv[3]);
	if (arg(argc, argv, 4)) hd.AddHeader("If-Modified-Since", argv[4]);
	if (arg(argc, argv, 5)) hd.AddHeader("Accept-Encoding", argv[5]);
	h->SetHeaders(hd);
	thread_id t = r->Run();
	status_t ex = B_OK;
	wait_for_thread(t, &ex);
	const BHttpResult& res = static_cast<const BHttpResult&>(h->Result());
	printf("run=%s status %d '%s'\n", strerror(ex), res.StatusCode(), res.StatusText().String());
	const BHttpHeaders& rh = res.Headers();
	const char* names[] = {"ETag", "Last-Modified", "Retry-After", "Location", "Content-Encoding", "Content-Type"};
	for (const char* n : names) { const char* v = rh[n]; if (v) printf("  %s: %s\n", n, v); }
	if (getenv("DUMP")) printf("%s\n", (const char*)body.Buffer());
	printf("body %zd bytes, starts '%.15s'\n", (ssize_t)body.BufferLength(), (const char*)body.Buffer());
	delete r;
	return 0;
}
```

### tz.cpp

```cpp
// U4: TZ + tzset + localtime_r from a non-main thread; BTimeZone unknown id.
#include <TimeZone.h>
#include <String.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static void show(const char* tz, time_t t)
{
	setenv("TZ", tz, 1);
	tzset();
	struct tm tm;
	localtime_r(&t, &tm);
	printf("  TZ=%-22s t=%lld -> %04d-%02d-%02d %02d:%02d:%02d gmtoff=%ld isdst=%d zone=%s\n", tz, (long long)t,
		tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (long)tm.tm_gmtoff, tm.tm_isdst, tm.tm_zone ? tm.tm_zone : "?");
}

static void* work(void*)
{
	printf("worker thread:\n");
	time_t jan = 1767225600;  // 2026-01-01T00:00:00Z
	time_t jul = 1782864000;  // 2026-07-01T00:00:00Z
	show(":Asia/Tokyo", jan);
	show(":Asia/Tokyo", jul);
	show(":America/New_York", jan);
	show(":America/New_York", jul);
	show(":Australia/Lord_Howe", jan);
	show(":Asia/Kolkata", jan);
	show(":Europe/London", jul);
	show(":Not/AZone", jan);
	show(":Asia/Tokyo", jan);  // switch back after an unknown name
	// stress: alternate zones 20000 times, verify every answer
	int bad = 0;
	for (int i = 0; i < 20000; i++) {
		const char* tz = (i & 1) ? ":Asia/Tokyo" : ":America/New_York";
		long want = (i & 1) ? 32400 : -18000;
		setenv("TZ", tz, 1); tzset();
		struct tm tm; time_t t = jan; localtime_r(&t, &tm);
		if (tm.tm_gmtoff != want) bad++;
	}
	printf("  alternating-zone stress: %d wrong of 20000\n", bad);
	return NULL;
}

int main()
{
	const char* ids[] = {"Not/AZone", "Asia/Tokyo", "", "Nowhere/Invalid", "America/New_York", "Eastern Standard Time", "Europe/Berlin"};
	for (const char* id : ids) {
		BTimeZone z(id);
		printf("BTimeZone(\"%s\"): InitCheck=%d ID=\"%s\" name=\"%s\" offset=%d\n", id, (int)z.InitCheck(), z.ID().String(), z.Name().String(), (int)z.OffsetFromGMT());
	}
	pthread_t th;
	pthread_create(&th, NULL, work, NULL);
	pthread_join(th, NULL);
	return 0;
}
```

### bg.cpp

```cpp
// U5/U6 background single-launch app. Logs to /boot/home/spike-sc/bg.log. --die N: _exit(1) after N seconds.
#include <Application.h>
#include <OS.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

static void logf_(const char* fmt, ...)
{
	FILE* f = fopen("/boot/home/spike-sc/bg.log", "a");
	if (!f) return;
	fprintf(f, "%ld pid=%d ", (long)time(NULL), (int)getpid());
	va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
	fputc('\n', f); fclose(f);
}

static int32 dier(void* arg)
{
	snooze((bigtime_t)(intptr_t)arg * 1000000);
	logf_("dying with _exit(1)");
	_exit(1);
	return 0;
}

class App : public BApplication {
public:
	App(int die) : BApplication("application/x-vnd.Druware-SpikeBg"), fDie(die) {}
	void ReadyToRun() override
	{
		logf_("ReadyToRun die=%d", fDie);
		if (fDie > 0) resume_thread(spawn_thread(dier, "dier", B_NORMAL_PRIORITY, (void*)(intptr_t)fDie));
	}
	void ArgvReceived(int32 argc, char**) override { logf_("ArgvReceived argc=%d", (int)argc); }
	bool QuitRequested() override { logf_("QuitRequested"); return true; }
	int fDie;
};

int main(int argc, char** argv)
{
	int die = 0;
	for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--die")) die = atoi(argv[i + 1]);
	logf_("main start");
	App app(die);
	app.Run();
	logf_("main end");
	return 0;
}
```

### launcher.cpp

```cpp
// U6: BRoster::Launch twice; second must not start another instance.
#include <Application.h>
#include <Entry.h>
#include <Messenger.h>
#include <Roster.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <OS.h>

int main(int argc, char** argv)
{
	BApplication app("application/x-vnd.Druware-SpikeLauncher");
	entry_ref ref;
	if (get_ref_for_path(argv[1], &ref) != B_OK) { printf("bad path\n"); return 1; }
	for (int i = 1; i <= 2; i++) {
		team_id team = -1;
		bigtime_t t0 = system_time();
		status_t st = be_roster->Launch(&ref, (BMessage*)NULL, &team);
		printf("Launch #%d: %s (0x%x) team=%d took %lld ms; IsRunning=%d\n", i, strerror(st), (unsigned)st, (int)team,
			(long long)((system_time() - t0) / 1000), be_roster->IsRunning("application/x-vnd.Druware-SpikeBg"));
		BMessenger m("application/x-vnd.Druware-SpikeBg");
		printf("  messenger valid=%d team=%d\n", m.IsValid(), (int)m.Team());
	}
	return 0;
}
```

### run.sh

```sh
#!/bin/sh
# usage: run.sh <probe> ; second arg is redirect count for ns2 or follow flag for legacy
p=./$1; N=$2; Z=0
O=https://www.officeholidays.com/ics/usa
t() { echo "### $*"; timeout 60 "$@" 2>&1; echo "exit=$?"; }
t $p $O $N
t $p http://www.officeholidays.com/ics/usa 0
t $p http://www.officeholidays.com/ics/usa $N
t $p $O $N "" "Thu, 26 Nov 2026 14:08:29 GMT"
t $p https://httpbin.org/etag/abc $N '"abc"'
t $p "https://httpbin.org/response-headers?Retry-After=30&ETag=%22abc%22" $N
t $p https://httpbin.org/status/503 $N
t $p https://httpbin.org/gzip $N
t $p https://httpbin.org/redirect/2 $N
t $p https://expired.badssl.com/ $N
t $p https://self-signed.badssl.com/ $N
t $p https://wrong.host.badssl.com/ $N
```

### run2.sh

```sh
#!/bin/sh
p=./$1; N=$2
t() { echo "### $*"; timeout 40 "$@" 2>&1 | head -12; }
t $p https://httpbin.org/redirect/2 $N
t $p https://expired.badssl.com/ $N
t $p https://self-signed.badssl.com/ $N
t $p https://wrong.host.badssl.com/ $N
t $p https://untrusted-root.badssl.com/ $N
```
