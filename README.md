# MaskPilot Download Manager

A C++20/Qt 6 Widgets download manager with native Windows, Linux, and macOS builds. HTTP/HTTPS, FTP/FTPS, SFTP, standalone ED2K, native live recording, media adapters, and an independent BT engine share task scheduling and persistence across desktop, CLI, and browser entry points. See the [Linux guide](docs/testing/linux-acceptance.md) for the tested systems/libraries; support is not universal across distributions.

**Current `master`** contains completed increments, including browser-assisted link/login recovery, periodic site synchronization, rolling native-payload budgets, and optional completion scanning. Daily work uses current `master` and focused verified commits, not divergent long-lived feature branches. Frozen 0.2.0/0.3.0 packages remain separate: their long-run evidence does not qualify current development code. Local validation/candidate packages are the present scope; online updates and formal release are deferred. See [features and gaps](docs/product/feature-matrix.md).

Native macOS builds and core/platform tests pass on macOS 15 Apple Silicon and Intel; see the [qualified native cohort](docs/testing/current-acceptance.md#hosted-native-ci-qualified-cohort) for its exact commit and case counts. This qualifies selected native core paths, not visual behavior, optional media tools, real-browser installation or formal distribution. See [macOS acceptance](docs/testing/macos-acceptance.md) for prerequisites and remaining checks.

## Reading guide

Current development prioritizes the standalone downloader. Fingerprint-browser integration is deferred; existing browser interfaces remain available. Follow the [ordered standalone priorities](docs/product/feature-matrix.md#standalone-development-priorities) for remaining work and acceptance boundaries.

| Goal | Entry points |
|---|---|
| Usage and support | [Usage](#usage), [protocols and limits](docs/product/support-matrix.md), [features and gaps](docs/product/feature-matrix.md) |
| Build and development | [Source builds](#building-from-source), [current architecture](docs/architecture/overview.md), [blueprint](docs/DEVELOPMENT_BLUEPRINT.md), [contributing](CONTRIBUTING.md) |
| Validation and platforms | [Test scenarios](docs/testing/scenarios.md), [Linux](docs/testing/linux-acceptance.md), [macOS core qualification](docs/testing/macos-acceptance.md) |

## Language

The desktop defaults to **English**, including on a Chinese-language system when no preference is saved. Choose English or Simplified Chinese in **Settings → Language (restart)**, save, and restart. Existing saved choices remain in effect; upgrades do not reset Chinese preferences. Canonical repository documentation and contribution templates are English. This is two-language desktop support, not a claim that every language or diagnostic is localized.

## Usage

### ED2K file downloads

Paste an `ed2k://|file|...|/` link into **New download**. In the **ED2K** tab, enter index servers or direct sources, one `host:port` per line (up to 64 of each). The server field also accepts `ed2k://|server|HOST|PORT|/` links. Validated servers are remembered for new tasks; direct sources stay with the task. No public server list is installed or fetched automatically. Inline sources are also accepted. A file link without any configured source/server can be added paused.

The native engine discovers sources through configured TCP index servers, handles remote queues, verifies MD4 part/file identities and optional AICH/SHA-256, and resumes only verified cached parts after restart. It shares normal scheduling, proxy routes, speed limits, native payload budgets, completion scanning and no-replace publication. **Waiting for sources** and **Remote queue** remain active, pausable states. Import/export preserves public endpoints and creates paused tasks. Sources and servers can be edited while paused; changing the file hash or size requires a new task. ED2K is a standalone feature; browser profile/login grants do not extend to peers.

```powershell
maskpilot_cli.exe "ed2k://|file|example.bin|3|a448017aaf21d8525fc10ae87aa6729d|/" "D:\Downloads\example.bin" ".\ed2k-data" --ed2k-server "index.example:4661"
```

Repeat `--ed2k-server` or `--ed2k-source` for additional endpoints. Use trusted endpoints. File links are bounded to 3 MiB; very large inline part-hash lists should be imported from a task-list file because OS command-line/IPC limits still apply. Unsupported: inbound/low-ID callbacks, uploading/seeding, required encryption/obfuscation, IPv6 peer addresses and HTTP web-source fallback. Optional web-source metadata is preserved but never used for an unverified fallback. Availability depends on reachable TCP sources. Local native interoperability and deterministic product-path checks do not establish public-network or long-run qualification.

### Kad source discovery

The ED2K tab accepts explicit **Kad bootstrap** endpoints as `IPv4:UDP-port`.
Empty disables Kad. A local `nodes.dat` import supports version 1/2 and version 3
bootstrap editions (up to 5000 contacts/1 MiB), selecting at most 64 contacts and
showing the selected/available counts. Review the nodes before adding a task.
Validated bootstrap endpoints are remembered for new tasks, persisted in schema
21 and exported in task-list version 2. They contain no login material.

Kad performs bounded outbound IPv4 UDP discovery and feeds ordinary TCP peers;
all file proofs, recovery, scan, budget and no-overwrite gates still apply. It
requires a direct route: clear Kad nodes before choosing a proxy; UDP never
bypasses a selected proxy. CLI accepts repeated `--ed2k-kad IPv4:UDP_PORT`.
Lookup is not a full DHT hosting service: no publishing, uploading, incoming TCP
callbacks, required obfuscation, IPv6 or UDP proxy tunnelling. A task may wait
when no reachable direct TCP sources are returned. Bootstrap files and arbitrary
public peers are untrusted; metadata never proves file contents.
Bounded public TCP-index and Kad-only downloads have recorded matching file
proofs; see [acceptance evidence](docs/testing/current-acceptance.md#public-kad-source-discovery).
This covers the recorded resource and route, not arbitrary-source availability.

### Live recording

In a new download, choose a direct HLS, HTTP-FLV or clear fMP4 DASH URL on the live tab. HLS produces `.ts`, HTTP-FLV `.flv`, and DASH `.mp4` using the trusted local processor. Ordinary TS/FLV and non-DRM AES-128 TS need no helper. fMP4, discontinuities, and aligned separate audio require a trusted local processor under Media access. Defaults: 1 hour/1 GiB; bounds: 1 second–48 hours and 1 MiB–1 TiB. Finish/save an active recording from its context menu, or let the source end/a limit stop it. Only complete segments/FLV tags are saved, without transcoding.

Pause, cancellation, network errors, missing segments, or unsupported formats do not publish a final file. Resume records the current feed afresh, without joining old cache or recovering missed content. HLS starts at up to the last three segments and deduplicates by sequence. Each track retains at most 8192 complete segments, then finishes/saves. MPEG-TS, AES-128 CBC key rotation/explicit or sequence IVs, exact byte ranges, initialization maps/fMP4, discontinuities, and separate audio aligned by sequence/duration/discontinuity/PROGRAM-DATE-TIME are supported. Low-latency HLS falls back to complete segments; partial, delta/skip, DRM, SAMPLE-AES, and unaligned audio are rejected. Webpage live extraction and advanced DASH profiles described below remain unsupported. Native RTMP/RTMPS and RTSP/RTSPS support and their bounds are described below.

Redirects, playlists, keys, and segments stay on the initial protocol/host/effective port by default. Explicitly authorize additional origins under Media access; each has separate login material and never inherits another origin's credentials. Advanced Cookie/Authorization values remain in memory and need reentry after restart. Selected proxy, dynamic throttling, native-payload budget, final digest, pre-publication scan, and no-replace publication apply. Budget exhaustion causes policy waiting; later recording starts afresh and consumed bytes are not refunded. Metering includes media bytes that never form a final complete unit, excluding playlists/network framing.

```powershell
maskpilot_cli.exe "https://example.test/live/index.m3u8" "D:\Downloads\record.ts" ".\live-data" --live-hls --live-duration 1800 --live-max-bytes 1073741824
maskpilot_cli.exe "https://example.test/live/feed.flv" "D:\Downloads\record.flv" ".\flv-data" --live-flv --source-cookie-env LIVE_COOKIE --source-authorization-env LIVE_AUTH
```

Supply credential variables only as needed; never script real secrets. Run `ctest --test-dir out/build/windows-msvc-protocols -R 'Live|live_recording_product_path' --output-on-failure` for live checks. Real video fixtures need `ffmpeg`/`ffprobe` on the test PATH. Complex HLS is packaged locally; native code performs all network requests. `--live-muxer <absolute-path>` selects the processor; `--live-origins-env MASKPILOT_MEDIA_ACCESS` reads the origin JSON below.

### Files and site downloads

Static site projects handle public same-origin HTTP(S) pages and rewrite local references using libxml2 and a CSS tokenizer. Actual response types determine classification; absent/conflicting/unsafe types are not guessed from filenames. UTF-8, UTF-16, Latin-1/ASCII are supported. Scripts, forms, embedded frames, and external automatic loads are removed and restrictive content-security policy is applied. Dynamic apps, login sessions, and protected content are not reconstructed.

Extract a candidate ZIP and run `maskpilot.exe`, or use `Install.cmd` for current-user installation without administrator privileges. Exit installed programs before upgrading. Manual offline upgrades provide recovery records; `Uninstall.cmd` retains databases, settings, and downloads.

1. Choose New download, enter a URL/destination, and set advanced connections, digest, proxy, headers, task rate, or schedule as needed.
2. Use toolbar/context actions to pause, resume, reprioritize, redownload, or refresh links/login. Removing records preserves final files; cancellation cleans owned cache.
3. Settings control concurrency, global rates, category directories, English/Simplified Chinese, tray behavior, and completion actions. Exit/shutdown has a cancellable countdown.
4. Batch downloads previews HTTP(S), FTP(S), SFTP, magnets, ED2K and `torrent:` local sources, or expands `file{001..010}.zip` templates (at most 1000 unique sources). Edit individual requests to supply login, a trusted SFTP host pin, or distinct output names, then choose **Add ready paused**. Saved rows retain receipts; retry skips them. Closing waits for the current save and preserves remaining rows within this application session. **Start new batch** discards only the draft/receipts, preserving saved tasks. Attempted requests stay immutable for reliable retry; start a new batch to change them.
5. New download reads supported clipboard links; multiple links and multi-item drops open batch review. Local `.torrent` files can be dropped. Incoming links never overwrite an existing preview: finish/discard it, then submit them again. **Update URL** reports a durable save or an explicit failure and keeps the task paused; use **Edit request / sign-in** for POST bodies or login/SSH settings.
6. Task-list import separately previews paths/routes/authentication before adding paused independent tasks; failed saves allow retrying leftovers. See the [list format](docs/protocols/task-list.md).

HTTP byte resume requires verifiable strong resource identity and Range support; otherwise restart safely. Idle connections can split a sufficiently large remaining extent, up to 8 active connections and 256 durable extents per task. Small remainders stay unsplit; throughput improvement is not universal. Authentication headers/cookies are process-local. Signed original URLs persist in the local database/explicit exports; protect data directories and exported files.

## Static site projects

Create a static site project from Tools, choosing a public root, output directory, queue, depth, path prefix, and resource types. Creation makes no request. Preview fetches candidate pages/CSS, including stylesheet imports, to plan resources. Recognized images/fonts/media download only after explicit Start. Bounded inspection may identify other types; preview shows skipped reasons.

Children share queues, windows, daily budgets, rates, and recovery and appear in the ordinary task list. Project pause/restart requires explicit resume. Removed/cancelled/edited children are reconciled, not silently recreated. Project proxy passwords remain process-local and need reentry after restart; source cookies/login are not broadcast.

Completed exports are `<selected-directory>/site-<project-id>/r-<revision>/index.html`. Open verifies markers/hashes. Update fetches/previews anew and confirmation publishes a new revision; error/cancellation preserves the previous one. Old revisions, original downloads, and task records remain; deleting project history preserves files. Per-revision stored-body/output caps are not traffic/total-disk quotas.

After the first export, explicitly enable synchronization with 5–10080 minute intervals and 1–100 runs. This authorizes complete automatic revisions within the **saved scope**; other draft changes need a manual Update first. Next time is measured from successful completion; missed cycles coalesce into one and the finite count stops automatically. Old versions are retained even for unchanged sources, so allow disk space.

Synchronization runs only while the app is open. Completed projects retain waiting schedules across closure; interrupted revisions restart paused and need resume. Manual/project-child pause, cancellation, or failure disables cycles. Missing proxy credentials stop with an error, never direct fallback. A backward clock jump restarts the interval. Stop cycle affects future runs, while Pause stops current work. Waiting for a cycle blocks all-complete exit/shutdown.

The local verification client uses `maskpilot_cli.exe --project REQUEST_JSON DATA_DIRECTORY` with `create`, `preview`, `start`, `pause`, `resume`, `cancel`, `update`, `status`, `list`, `open`, and `remove`. Requests are bounded JSON; proxy secrets use named environment variables. UI/CLI share the data-directory lock and cannot concurrently open the same directory.

## Upgrade and recovery

Obtain the ZIP SHA-256 independently from a trusted channel, then use the updater from an already trusted installation or verified extraction:

```powershell
$expectedHash = 'REPLACE_WITH_INDEPENDENTLY_VERIFIED_64_HEX_SHA256'
./scripts/update.ps1 -Action Apply -Package D:/downloads/MaskPilot-0.3.0-windows-x64.zip -PackageSha256 $expectedHash -InstallDirectory D:/Apps/MaskPilot
./scripts/update.ps1 -Action Recover -InstallDirectory D:/Apps/MaskPilot
./scripts/update.ps1 -Action Rollback -InstallDirectory D:/Apps/MaskPilot
./scripts/update.ps1 -Action Finalize -InstallDirectory D:/Apps/MaskPilot
```

`Apply` hashes the ZIP through the same read-only handle, then checks extraction paths, full manifest, and prior ownership. Installed programs must exit first. Unknown conflicts, modifications, or junctions stop and retain evidence. The internal manifest checks consistency; the independently obtained external hash selects the trusted package.

`Recover` restores the old installation after interruption. Successful upgrades retain rollback material: `Finalize` cleans it after acceptance, or `Rollback` restores files. Resolve that record before the next upgrade. Settings, downloads, and old browser registration retain ownership rules.

Verifiable durable checkpoints support automatic recovery. Caught write failures clean only partial files exclusively created by that call. Unverifiable truncated staging/journals from termination/storage errors preserve installation, backup, and evidence for manual inspection, not guessed deletion. Register new browsers separately below.

`Rollback` restores installation files only. Older-program compatibility after migration is separate. Backups are `tasks.db.before-v<version>-<id>.db`; the updater never overwrites task databases or automatically rolls back downloads. Online discovery, signing, and store release remain separate work.

## Proxy and credentials

New/edit requests have a separate Proxy tab; URL-embedded credentials are forbidden. Files support HTTP/HTTPS/SOCKS5, proxy-side target DNS for SOCKS5, and certificate/hostname checks for HTTPS proxies. Empty means explicit direct. Selected proxies cannot be bypassed by environment `NO_PROXY`.

Credentials default to memory only. Explicit Remember proxy credentials uses current-user Windows Credential Manager/unlocked Linux Secret Service with no plaintext fallback. macOS Keychain reopen, binding, locked-access refusal, and interaction-state restoration pass isolated native core CI on both architectures. Databases/exports never contain passwords. Unsaved required credentials need reentry after restart/import and block transfer until supplied. Forget clears saved/in-memory username/password but retains the authentication-required flag. Negotiation follows the proxy protocol.

BT uses HTTP CONNECT/SOCKS5 with separate route/credential sessions. Proxied BT uses TCP and disables DHT, local discovery, automatic mapping, and uTP; UDP trackers/HTTPS proxies are unsupported. Proxy hostname resolution may be local; anonymity is not promised. Active FTP cannot use proxies. Authenticated HTTP/SOCKS5 media passes secrets/original URLs through private stdin, not helper arguments.

CLI `--proxy-user-env <name>`/`--proxy-password-env <name>` read process credentials. `--proxy-user`/`--proxy-password` also work but can appear in process inspection or shell history.

## Download queues (development code)

Manage named queues from Tools: create/edit/pause/enable/delete empty queues. Each admits 1–8 active tasks and download/BT-upload rates within global/task limits. Queue/profile filters are independent. New standalone downloads can choose queues; browser/profile tasks use Default. Move paused tasks without changing ownership, route, vault references, or cache. Move/remove records before deleting nonempty queues.

Queue pause preserves manual task intent. Enabling resumes only policy-waiting tasks, not manually paused, failed, or completed tasks. Media rates are reserved at startup; conflicting reductions require pausing, rather than pretending to update active helpers live.

Queues can set weekly weekdays/local start/end and explicit IANA zone, e.g. `Asia/Shanghai`. End at/before start crosses midnight; equal times mean 24 hours from selected dates. Outside windows, running intent waits; inside, schedules/retries/profile authority/manual pause still apply. Missing DST minutes do not run; repeated minutes both follow local windows. Unknown zones block, not system fallback. Windows do not recreate completed downloads; project cycles are separate.

Native-payload budget 0 disables it. Positive budgets allow HTTP/FTP/SFTP/native live. Window 0 means UTC day; 1–168 means conservative rolling hours. Admitted payload includes probes/retries/repeated data, not cached extents/hashing/assembly again. Exhaustion retains running intent for later credit; manual pause never auto-resumes. Pause all active queue tasks before edits. BT/magnet/helper media can use ordinary queues but strict budgets reject them before engine startup; local torrent import needs an ordinary queue.

This is not an ISP traffic meter: TLS/headers/socket buffers/overhead are excluded. UI separates confirmed, charged, and reserved/unverified bytes; confirmation can lag. Reservations persist first; normal completion refunds only unused credit, crashes do not refund unverifiable reservations. Removing history/moving tasks/editing configuration does not erase usage; clock rollback restores no old credit.

Rolling mode continuously counts active reservations. Confirmed payload remains charged for a window from **that attempt's end**; crash reservations remain for a window from recovery. Early bytes in long transfers can therefore expire later than byte-timestamp metering. Midnight does not reset rolling budgets, clock rollback adds no credit, and deleting history changes no usage.

## FTP / FTPS

Enter `ftp://`/`ftps://` and configure login, active mode, and private CA on FTP / FTPS. `ftp://` defaults to cleartext/passive; require explicit TLS for AUTH TLS. `ftps://` uses implicit TLS. Certificates/hostnames are always checked, without cleartext downgrade. Never embed login in URLs. Credentials are not saved; reenter after restart.

FTP uses one data connection. REST resume requires expected SHA-256 and matching URL/size/modification time/TLS mode, with final digest verification. Refused resume or insufficient identity restarts safely. File transfers remain single-stream; directory discovery is available through the desktop review flow below. No uploads or general remote file manager. Extension interception remains HTTP/HTTPS.

On Windows, an explicit 425/522 data-session resumption refusal before new payload permits one retry with verified TLS 1.2. Normal negotiation remains unchanged; generic errors, certificate failures, and partial payloads do not authorize this transition. REST restart and TLS compatibility are independent, with at most three local transfer negotiations; configured task retries still apply.

```powershell
maskpilot_cli ftp://example.test/file.zip C:/Downloads/file.zip C:/Downloads/state --ftp-user user --ftp-explicit-tls --sha256 <expected-sha256>
```

Prefer desktop password fields; command arguments may be visible in process listings/history.

### FTP directory review

Use **Tools > FTP directory downloads** to select an FTP/FTPS source directory and
the local root under which its contents should be saved. **Login, TLS and proxy
settings** opens the existing request editor. **List and review files** lists the
complete bounded tree without creating tasks or output directories. The next
batch window preserves relative paths and lets you edit requests before adding
ordinary paused tasks to the selected queue. Resume them through the task list.
Saved receipts and retries follow the normal batch flow; credentials are memory-only.
Choose the real local directory path: linked or non-directory output ancestors
are refused, including aliases that resolve through a symbolic link.

The server must support machine-readable `MLSD`; unsupported listings, links,
unsafe/conflicting names and incomplete traversal fail explicitly. Limits are
1000 files, 1024 directories, eight subdirectory levels, 1 MiB per listing,
8 MiB combined listings and two minutes for discovery. Empty directories are not
copied. Files complete independently; this is not atomic whole-directory publication.
Existing files are preserved by normal per-task destination reservation/publication.
No legacy `LIST` dialect guessing, FTP multi-connection segmentation or `ftpes://`
alias is added; use `ftp://` with explicit TLS or `ftps://` for implicit TLS.

## SFTP

Enter `sftp://`, a trusted SHA-256 server fingerprint, and password or explicit local private-key login. Common unpadded fingerprints accept optional `SHA256:`. Pins are checked before sending credentials; unknown hosts are never auto-trusted. Keys must be ordinary local files; encrypted-key passphrases work. No SSH agent, ambient keys, or interactive authentication.

The pin must identify the server key negotiated by this client. A server may offer several trusted host-key algorithms, and another SSH client's default selection may differ. Obtain the matching fingerprint through an independently trusted administrator/channel; a mismatch is not permission to disable verification.

Username/password/key passphrase remain in memory and need request/login editing after restart. Only method, fingerprint, and key path persist, not key contents. Single-stream resume needs expected file SHA-256 plus matching URL/pin/length/modification time/cache and final digest; otherwise restart from zero. Queues, rates, native budgets, and scanning apply. HTTP/HTTPS proxies must permit SSH-port CONNECT; SOCKS5 keeps proxy-side DNS, without direct fallback.

```powershell
$env:SFTP_LOGIN = 'example-user'
$env:SFTP_SECRET = 'example-password'
maskpilot_cli sftp://example.test/files/archive.zip C:/Downloads/archive.zip C:/Downloads/state --sftp-host-key 'SHA256:BASE64_FINGERPRINT' --sftp-user-env SFTP_LOGIN --sftp-password-env SFTP_SECRET
Remove-Item Env:SFTP_LOGIN, Env:SFTP_SECRET
```

Use `--sftp-private-key C:/Keys/download.pem` and optional `--sftp-key-passphrase-env NAME` for keys; `--sha256 DIGEST` permits verified resume. Replace sample fingerprints with independently trusted values. File download only: no remote browsing, upload, or recursive synchronization.

## BT / magnets

Tools opens local `.torrent` files or `magnet:?` links. The BT tab supports all files or metadata-first selection, seeding, and upload rate. Details expose selection/upload/connections; Settings controls global upload. Local real-transfer checks cover v1/v2/hybrid torrents, magnets, and tracker-only metadata. The 0.2.0 candidate includes FTP/FTPS/BT; see [acceptance](docs/releases/acceptance.md).

Each task owns a new destination directory, retaining torrent paths. Verified selected content publishes as a whole, never replacing existing same-name directories. Pause keeps cache; cancel removes owned unpublished cache while preserving final files. Seeding uses an active slot and can be paused/stopped. Resume rechecks pieces.

Metadata persists with tasks; deleting the original torrent does not block recovery. It may contain private tracker URLs/passkeys and **is included in explicit exports**; protect databases/lists. Local torrent sources must be on directly mounted disks, not network shares/devices/reparse paths. Copy them locally first if necessary.

Per-torrent metadata/file bounds are 16 MiB/20,000. Isolated HTTP CONNECT/SOCKS5 TCP routing follows the limits above; browser interception remains HTTP/HTTPS. Public reachability depends on network/OS ports/trackers/seeds; local fixtures do not prove every public torrent works.

```powershell
maskpilot_cli C:/Downloads/example.torrent C:/Downloads/example C:/Downloads/state --select-files 0,2 --upload-limit 65536
```

### Trackers, subscriptions and seeding limits

In **New download → BT / Magnet**, add HTTP/HTTPS/UDP Tracker URLs, one per
line. **Replace original Trackers** makes the configured list authoritative;
an empty replacement clears originals. Otherwise entries supplement metainfo.
Up to 256 unique Trackers may be active. **Tracker subscriptions** accepts up to
four HTTP(S) plain-text list URLs, refreshed on start and every 1–1440 minutes
(default 60). These are Tracker lists, not RSS feeds that create downloads.

Subscription requests use the task's route and proxy credentials, without origin
cookies or headers. Each list is limited to 64 KiB; refresh has a 15-second
aggregate deadline, requires HTTP 200 without redirects, and rejects invalid or
oversized lists without truncation. Initial failure requires retry or editing.
Failed active refresh keeps the accepted list. Restart fetches subscriptions
again; cached resume destinations are not trusted. Details shows effective
Trackers and refresh status. Pause an unfinished task and use **Edit request /
sign-in** to change its policy.

With **Continue seeding** selected, either enabled share-ratio or active-time
limit completes the task and releases its handle, preserving published files.
Zero disables each limit. Ratio is cumulative uploaded payload divided by selected
file bytes; active time excludes checking, pause and offline time. Normal pauses
preserve the observed counter. Running counters save approximately every five seconds, so a
crash may extend the limit by the unsaved interval. Schema 22 persists policy and
counters; exports contain configuration, not elapsed history.

Private metainfo refuses subscriptions. A magnet's private flag is unknown until
metadata arrives; use original Trackers without subscriptions for private
magnets. Tracker/subscription URLs and exports may contain private passkeys.
Existing BT TCP proxy boundaries apply; UDP proxy support is not added.

```powershell
maskpilot_cli.exe "example.torrent" "D:\Downloads\example" ".\bt-data" --seed --seed-ratio-permille 1500 --seed-seconds 3600 --tracker "https://tracker.example/announce"
```

Repeat `--tracker` or `--tracker-subscription`; `--replace-trackers` replaces
originals and `--tracker-refresh-minutes` selects the interval. Ratio 1500 means
1.5×. No public Tracker or subscription defaults are installed.

CLI is a bounded verification client; use desktop for sustained downloading/seeding. Ordinary non-live verification pauses unfinished tasks after 180 seconds; live tasks use recording bounds and finalization.

Native HTTP can cap stored payload and same-origin redirects, for example:

```powershell
maskpilot_cli https://example.test/docs C:/Downloads/page.html C:/Downloads/state --max-stored-bytes 1048576 --same-origin-redirects
```

`--max-stored-bytes 0` is unrestricted; positive values are checked against known total and writes. `--same-origin-redirects` requires original protocol/host/effective port; actual response URL is an observation. These are native-HTTP policies, not traffic/disk quotas. Lower caps preserve cache but block oversized publication. Site projects apply them to ordinary children.
Prefix `--bt-no-discovery` disables DHT/local discovery/automatic mapping; explicit trackers/peers remain enabled. This is not an offline switch.

## POST file downloads

HTTP/HTTPS proxies must allow source-port CONNECT and authenticate before POST. Proxy/tunnel failures never fall back direct; SOCKS5 keeps proxy-side DNS/authentication.

Choose POST on the request tab, enter already encoded form/JSON/other body and content type, and confirm one submission. Body cap is 1 MiB, memory only, never database/export/settings. Source/route/login/body edits revoke approval. CLI reads UTF-8 content from an environment variable:

```powershell
$env:DOWNLOAD_REQUEST = '{"format":"zip"}'
maskpilot_cli https://example.test/export C:/Downloads/export.zip C:/Downloads/state --post-body-env DOWNLOAD_REQUEST --post-content-type application/json
Remove-Item Env:DOWNLOAD_REQUEST
```

`--confirm-empty-post` explicitly submits empty content; `--post` only selects the method. No preliminary probe, segmentation, byte resume, or automatic retry. Same-origin 301/302/303 become bodyless GET; 307/308/cross-origin redirects fail. Pause/error/restart/redownload requires new body/approval: the server may already have processed the request and cancellation cannot undo it. Existing targets fail before submission. Digest/size/scan gates remain. Imports are paused/body-free. Only standalone HTTP(S) files support POST, not browser body interception, media, site projects, or context grants.

## Browser integration

Installation registers current-user Chrome/Edge/Chromium/Firefox channels. Other supported Chromium browsers use Chrome host discovery. For portable installations:

```powershell
./scripts/register-browser.ps1 -InstallDirectory 'C:/Apps/MaskPilot'
```

Enable Chrome/Edge developer mode and load packaged `browser_extension/`. Firefox 150+ temporarily loads `browser_extension_firefox/manifest.json` through `about:debugging#/runtime/this-firefox`, disappearing on browser restart. No signed store package is published. `npm --prefix browser_extension run build` generates `dist/` and `dist-firefox/`.

Send links by context menu or discover resources through the extension. Auto-interception, page panel, and Cookie forwarding are separately opt-in. Partial batches retain accepted requests; retrying leftovers avoids duplicates. Reload/navigation requires rediscovery.

Interception/recovery requires observed GET with matching URL/time/container. POST/other/conflicting/unknown records stay in-browser, never replayed as GET. `webRequest` observes bounded in-memory method/matching metadata, not bodies/headers, and never modifies requests. At most 256 observations live ten minutes; restart/eviction may require a new browser download. Confirmed recovery can continue/cancel. Private records are not auto-intercepted. Manual ordinary-link sending is explicit GET; configure POST on desktop.

Cookie queries use only selected URL/browser container. Private-window login, partitioned cookies, and first-party isolation are refused, retaining browser downloads rather than using defaults. Another partition's cookie for the same URL also causes refusal. Unregister restores only installation-owned values, preserving external edits. Both extensions use standalone downloads; see [protocol/fallback rules](docs/protocols/browser.md).

For expired/relogin standalone HTTP tasks, pause and start browser link/login recovery. Explicitly select the original desktop task, log in on the opened source tab, and trigger download again. Select the exact session record on the recovery page to preserve ID/destination. Enable Cookie forwarding if needed. Durable update acknowledgement precedes cancelling the browser duplicate, token validation, and resume. Cancel failure keeps desktop paused. Manually supplied links update but remain paused for review.

Recovery lives ten minutes in extension/desktop memory; browser restart requires a new session. Auto-interception pauses meanwhile. Cancelling recovery deletes neither original task nor final file. Only reacquirable HTTP(S) GET files are supported, not form/POST replay or arbitrary authenticated/media/context recovery. HTTP identity checks still decide cache reuse.

## Authenticated media and explicit origins

Standalone media can explicitly supply Cookie/Authorization/custom headers before inspection/selection. Secrets stay process-local and require reentry after restart, without anonymous downgrade. Refresh missing login material before resume.

Authenticated requests default to the initial protocol/host/effective port. Media access can explicitly approve up to 16 extra HTTP(S) origins for standalone on-demand/live tasks, each with independent Cookie/Authorization/headers or anonymous access. Redirects never inherit another origin's credentials. Origins/login requirements persist; secrets/approval do not, requiring review/approval/material after restart/import/URL edits. CLI `--media-origins-env MASKPILOT_MEDIA_ACCESS` (live: `--live-origins-env`) reads JSON such as `[{"origin":"https://cdn.example.com","authenticationRequired":false}]`; names start `MASKPILOT_MEDIA_`. Never script real secrets. Explicit on-demand mode permits GET/HEAD, rejects POST/other protocols/unapproved origins, and uses a bounded temporary gateway preserving proxy routes. HTTPS remains encrypted and helper-validated, without local root installation. HTTP proxies need target-port CONNECT. Ordinary public media retains multi-origin behavior. Browser auto-media does not expand exact-URL Cookie authority into whole-origin grants; configure on desktop. DRM, interactive login, and universal site extraction are unsupported.

With trusted test components, CMake registers `authenticated_media_product_path`/`media_origins_product_path`. Owned MP4/HLS/DASH and HTTP/SOCKS5 services test login, origin/redirect isolation, refusal, and output without real sites.

## Completion scanning (development core)

Optional external scanning checks staged HTTP/FTP/media files and BT directories after transfer/integrity checks, before publication. Off by default, without bundled antivirus. On Windows choose a trusted local command-line `.exe`; pass separate arguments with exactly one complete `{file}`, without shell/URL/login material. Scan actual staging instead of skipping temporary extensions. Exit 0 is the tool's reported pass, not a malware-free guarantee.

Scanner options precede the verification-client command, for example:

```powershell
maskpilot_cli.exe --scan-program 'C:/Tools/scanner.exe' --scan-arg '--check' --scan-arg '{file}' --scan-timeout 120 'https://example.test/file.zip' 'D:/Downloads/file.zip' 'D:/AppData/MaskPilot-test'
```

Timeout is 1–3600 seconds including before/after content checks; pause/cancel terminates the owned group. Rejection/crash/timeout/content mutation prevents completion/publication and retains recovery. Requirements/results persist; missing configuration waits for repair. `--waive-scan --resume TASK_ID DATA_DIRECTORY` records an explicit waiver for that stopped task, not a scan pass. Arguments are not exported.

Configure trusted scanner, one literal argument per line, and timeout through Tools. Exactly one line is `{file}`, without shell quotes; BT supplies a staging directory. Settings reload at startup. Pause active tasks before editing; a missing program remains repairable. Disabling global scanning does not waive prior requirements. Explicit waive/require actions keep stopped tasks paused for manual resume. Lists show progress and details/tooltips show result/UTC time. Exit 0 is not a safety guarantee. Published BT content is not rescanned externally.

Scanning is not retroactive for completed/published BT content. Previously scanned BT can seed after content checks. Unverifiable requirements on published content wait for an explicit decision instead of handing the user's final directory to a scanner again.

## Media

Tools selects trusted media components. Windows can also download checksum-verified parser/muxer binaries; Linux uses native system/user tools. Optional components are not bundled. Inspect actual audio/video formats and select exact IDs/compatible containers, or use automatic quality caps. MKV/MP4/WebM and M4A/MP3/Opus/FLAC depend on sources/components. Source/network edits invalidate inspection; download revalidates and fails explicitly if selections disappear.

Keep the default/MKV video container when the source reports unknown codecs. Explicit MP4/WebM selection requires compatible codec metadata; refusal leaves the task available for correction without publishing a file.

The complete processor tools must include companion `ffprobe` beside the selected
`ffmpeg`. Actual local streams/container are checked before staging or scanning;
a successful parser exit cannot publish an output missing the requested streams.
Unknown audio metadata permits provisional VideoOnly selection, with final checks
requiring video and no audio. See the measured [site qualification](docs/testing/site-compatibility.md)
for selected public resources, routes, tool versions and retained failures.

Inspection is asynchronous, cancellable, and bounded. The parser uses its native downloader; `media_guard/` limits FFmpeg/ffprobe to ordinary files in owned task directories, denying external-download fallback/disguised remote playlists. This is not a hostile-executable sandbox; tools must be trusted. Pause/resume/retry/rate changes redownload. Login follows the origin rules above. On-demand helpers do not record live; the native engine does. DRM is unsupported; site behavior depends on source/components. See [support limits](docs/product/support-matrix.md).

## Building from source

### Windows

Windows x64, Visual Studio 2022 C++ desktop tools/Windows SDK, CMake ≥3.25, Ninja, **Qt 6.11.3 MSVC x64**, vcpkg, Python 3, and Node ≥22 are required. Set these variables; repository scripts initialize compiler tools:

Full tests need `ffmpeg`/`ffprobe` on PATH for owned video fixtures. They are not ordinary TS/FLV runtime dependencies; complex HLS needs a trusted processor. Install Python dependencies before CMake, preferably in a venv. CI pins/checksums media tools in `.github/workflows/windows.yml`; optional login-media cases need a trusted parser. See [scenarios](docs/testing/scenarios.md).

```powershell
$env:QT_ROOT_DIR = '<Qt-installation>/6.11.3/msvc2022_64' # Replace with your absolute SDK path.
$env:VCPKG_ROOT = '<Vcpkg-installation>' # Replace with your absolute repository path.
python -m pip install -r tests/requirements.txt
./scripts/build.ps1 -Configuration Debug
./scripts/verify.ps1 -Configuration Release
npm.cmd --prefix browser_extension ci
npm.cmd --prefix browser_extension test
./scripts/dependency-sources.ps1
./scripts/package.ps1
./scripts/smoke.ps1 -PackageDirectory out/package/MaskPilot-0.3.0-windows-x64
```

Select existing Release output with `./scripts/package.ps1 -SkipBuild -BuildDirectory out/build/windows-msvc-portable`. Release uses `x64-windows-portable`/`out/dependencies-portable/`; Debug retains separate dependencies. Scripts check project/client/Qt/compiler versions and dependency configuration.

Release probes relative source-path mapping; private PDBs stay in builds. Packaging audits private paths, PE debug records, and manifests. Qt/MSVC bytes must match SDK/toolchain originals with valid signatures. Supplier build identifiers remain preserved/reported rather than modifying signed binaries. Required patches/licenses accompany packages.

Pinned Windows dependencies come from vcpkg; generated content stays in `out/`. Qt changes require matching source manifests/hashes; packaging refuses mismatch. Windows packages contain used Qt module sources/licenses. Original code is [MIT](LICENSE); dependencies are in [NOTICES](third_party/NOTICES.md). Linux uses system libraries and its own build/BT-license materials, not Windows version lists.

Scripts choose the newest installed MSVC toolset. After Qt/toolset changes, run `cmake --fresh --preset windows-msvc-release` in an initialized compiler environment and rebuild. Packaging checks actual Qt/compiler/Release configuration and refuses instrumented builds.

### Linux

Qualified userspace is Ubuntu 26.04 x64. Full helper protection needs Linux 6.9+; source requires Qt ≥6.8, libxml2 ≥2.14, zlib development headers, and HTTP/HTTPS/FTP/FTPS/SFTP curl. Prepare native SDK/test prerequisites as an ordinary user:

```sh
python3 -m venv out/python-linux
out/python-linux/bin/python -m pip install -r tests/requirements.txt yt-dlp==2026.10.26
export PATH="$PWD/out/python-linux/bin:$PATH"
export PYTHON="$PWD/out/python-linux/bin/python"
sh scripts/verify-linux.sh
```

This builds, tests extension/full CTest in private keyrings, and runs real media checks. Preset: `linux-gcc-release`. Package with `python scripts/package_linux.py --build-directory out/build/linux-gcc-release --output-directory out/package/MaskPilot-0.3.0-linux-x64-local`; existing output is refused. See [Linux](docs/testing/linux-acceptance.md) for runtime/source/browser prerequisites and qualification limits. Formal release is deferred.

### macOS (native core CI)

Use `macos-clang-release`; [macOS instructions](docs/testing/macos-acceptance.md) cover Xcode 26+, Qt/native dependencies, network runtime 8.22+, manual subsets, and dual-architecture core CI. Full CI uses a disposable keychain; never impersonate CI on a personal machine. Successful artifacts are inspection builds requiring native libraries, not standalone `.app`/DMG installers.

## Engineering and validation

`apps/` contains desktop/CLI/native-host/media-guard roots; `src/domain/` models; `src/application/` coordination; `src/infrastructure/` network/SQLite/media; `src/ui/` windows/models/dialogs; `browser_extension/` browser integration; `tests/` unit/fault/product cases; `packaging/` installation. Business logic does not depend on Qt UI/concrete network implementations.

See [architecture](docs/architecture/overview.md) for real paths/dependencies/flow, [blueprint](docs/DEVELOPMENT_BLUEPRINT.md) for goals/invariants, [scenarios](docs/testing/scenarios.md) for tests, and [acceptance](docs/releases/acceptance.md) for evidence/pending items. Unexecuted stress/clean-system/store qualification is not a pass.

The [historical Windows audit](docs/testing/repository-audit.md) records fixes/evidence at named commits, not full qualification of later code. Current matrices define support; regression passes do not deliver the original complete product goal.

Use C++20, four spaces, `.clang-format` (LLVM/110 columns), `PascalCase` types, and existing `camelCase` functions/locals. `.clang-tidy` is available but not automatically run by `verify.ps1`. GoogleTest uses `TEST(Suite, DescriptiveBehavior)`; prefer local fault services and explain new-behavior validation. Use imperative commits, describe behavior/issues/results in PRs, and attach UI screenshots. `AGENTS.md` stays unchanged by instruction; current guidance is here, in the blueprint, and [Contributing](CONTRIBUTING.md).

## Local context protocol (development code)

Current code has v1 standalone and v2 context interfaces for trusted local browser brokers. Admin authority configures directories/routes/short-lived source grants; ordinary clients get one context session without authority fallback. See [protocol](docs/protocols/browser.md). Profile/credential controls create/edit/revoke/reactivate profiles and retry cleanup. Filters limit list/new-task ownership; accepted tasks retain routes. Rebind applies only to inactive unfinished tasks. Profile creation supports HTTP/HTTPS/magnets; independent media stays standalone. Revocation stops work before vault cleanup; failures retain disabled state/retry requirements. Actual browser-side issuance needs separate browser-project acceptance.

## Metalink and verified mirrors

Tools > Metalink downloads reads local `.meta4`/`.metalink` files or an explicit HTTP(S) manifest. Review the resulting paths in the existing batch dialog before adding paused tasks. Each file requires a declared SHA-256; optional exact sizes are enforced. Manifest request login is never copied to file mirrors.

Parallel discovery selects the first two eligible reviewed sources. After the ordinary primary probe, alternative discovery has a three-second total budget and a 1.5-second limit per alternative, including its redirects. Slow standbys cannot hold that phase indefinitely; unselected sources remain available for ordered fallback. A valid primary file below 1 MiB skips alternative discovery. Ordinary download request timeouts are unchanged.

The new download dialog's Mirrors tab accepts up to 16 alternative HTTP(S) GET URLs and an optional exact byte count. These tasks require SHA-256 and anonymous sources. With at least two connections and two eligible sources, files of at least 1 MiB use parallel mirror ranges within the task's existing eight-connection limit. Each source needs valid Range responses, matching size and its own strong ETag; ETags are not compared across hosts. A source failure retires that source for the attempt and reassigns unfinished ranges. The whole output must match the declared SHA-256 before scanning/publication. A failed shared hash invalidates combined recovery metadata and falls back to ordered individual sources, each with separate caches. Disk/scanner failures, pause, cancellation and budget exhaustion never authorize fallback. HTTPS primaries cannot downgrade to HTTP. Use one connection for ordered single-source downloads.

```powershell
maskpilot_cli source.meta4 D:/Downloads/files D:/Downloads/state --inspect-metalink
maskpilot_cli source.meta4 D:/Downloads/files D:/Downloads/state --metalink --paused
maskpilot_cli https://primary.example/file.bin D:/Downloads/file.bin D:/Downloads/state --sha256 DIGEST --mirror https://mirror.example/file.bin --expected-bytes 1048576
```

Preview downloads only bounded metadata, not file payloads. Supported XML is UTF-8 Metalink v4 and legacy v3, up to 4 MiB/1000 files, with safe relative paths. HTTPS sources are preferred exclusively when present. HTTP response-header discovery, signatures, FTP/P2P mirrors and recursive metadata are outside this implementation. A digest verifies declared file identity; it does not authenticate the publisher. A dishonest source can waste traffic before the final hash rejects its bytes; equal lengths and source validators alone never prove cross-host content equality.

Browser host setup, supported browser paths, deterministic unsigned store packages,
review sources and permission/privacy declarations are documented in
[browser integration](browser_extension/README.md). Store approval and signed-copy
acceptance remain separate from native CI and developer-extension testing.

## DASH live recording

Select DASH on the Live recording tab and a trusted local processor under Media access, or use:

```powershell
maskpilot_cli https://media.example/live.mpd D:/Downloads/record.mp4 D:/Downloads/state --live-dash --live-muxer C:/Tools/ffmpeg.exe --live-duration 3600 --live-max-bytes 1073741824
```

The native engine refreshes bounded MPDs and downloads complete clear fMP4 units. Supported addressing includes inherited BaseURL/SegmentTemplate, Number/Time templates, SegmentTimeline (including bounded negative repeats), fixed durations and SegmentList/exact ranges. It selects stable initial representations, keeps aligned audio, and packages only owned local files into MP4. Origin approvals, login, proxy, rates, native received-byte quotas, finish/pause/cancel and scan/no-overwrite gates remain shared with other live tasks. Dynamic capture starts at up to the last three available main units; restart records the current stream anew. Keep the system clock accurate.

Limits: UTF-8 MPD: 1 MiB,20,000 nodes, depth 64, 128 representations, 8192 units per track, initialization 4 MiB, unit 32 MiB and aligned group 64 MiB. Audio must cover the video window within one 50 ms packet boundary tolerance. AVC/HEVC/AV1/MPEG4 and AAC/Opus MP4 families depend on the selected processor. WebM, DRM, partial/offset availability, SegmentBase/SIDX, MPD patches/XLink, changing/multiple periods, track resets/gaps and missing/unaligned audio are refused. Local processing retains its five-minute/output/diagnostic bounds.

Schema 24 backs up the original database before widening the live-format field. Older binaries reject the newer schema; use the original backup for an intentional data rollback rather than editing version numbers.

## RTMP and RTMPS recording

Select **RTMP / RTMPS (.flv)** on the Live recording tab or use:

```text
maskpilot_cli rtmps://stream.example/app/live recording.flv state --live-rtmp --live-duration 600
```

This native receive-only engine supports version3 simple handshakes, AMF0 playback and classic AVC video with AAC/MP3 audio. It writes complete FLV tags through the same limits, finish/save, fresh restart, hash, scan and exclusive publication workflow. Standard `app/stream?token=...` addresses are supported; embedded user/password and HTTP headers/cookies are refused. Protect token-bearing addresses like other private download links.

RTMPS verifies the server certificate and hostname. For an explicitly trusted private authority, set `MASKPILOT_STREAM_CA_BUNDLE` to an absolute regular PEM bundle for the application process; verification remains enabled. The setting is process configuration, not imported task authority. Selected HTTP/HTTPS CONNECT or SOCKS5 routes apply without direct fallback. RTMPE, RTMPT, proprietary challenge handshakes, publishing, DRM, enhanced RTMP codecs and aggregate messages are unsupported and fail explicitly. No media subprocess accesses the network.

## RTSP and RTSPS recording

Choose **RTSP / RTSPS (.flv)** on the Live recording tab, enter a direct camera/stream address and optional source username/password, or use:

```text
maskpilot_cli rtsp://camera.example/live recording.flv state --live-rtsp --live-duration 600 --rtsp-user USER --rtsp-password-env CAMERA_PASSWORD
```

Credentials stay in memory; saved/imported authenticated tasks require reentry before network contact. Basic and MD5/SHA-256 Digest authentication (including supported session variants and stale-nonce refresh) are supported. Embedded URL credentials, HTTP cookies/custom headers and redirected control origins are refused. RTSPS retains certificate/hostname verification; the optional private CA process configuration described above also applies.

The native engine requests TCP-interleaved RTP and saves classic H.264 with AAC-LC or mono 8 kHz G.711 PCMA/PCMU to FLV, including audio-only/video-only sources. H.264 requires SDP SPS/PPS and single-NAL/noninterleaved packetization; FU-A/STAP-A and complete AAC high-bitrate AU headers are supported. Two-track clocks must align through RTP-Info or RTCP sender reports. The engine waits for an initial keyframe, detects sequence gaps/clock resets, keeps sessions alive and applies the existing duration/size, finish/save, quota, scan and exclusive publication policies. No media helper accesses the network.

RTSP 2, UDP/multicast/HTTP-tunneled transport, SRTP (including RTSPS endpoints requiring SRTP), HEVC/other codecs, B-frame/reordered timestamps, fragmented AAC access units and multiple audio/video tracks are outside this initial profile and fail explicitly. Resume starts a fresh recording. A supported scheme alone does not establish compatibility with every camera/vendor.
