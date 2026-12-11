# Current-runtime acceptance

This record qualifies a local validation candidate, not a formal release. Historical 0.2.0/0.3.0 packages keep their original evidence; they do not qualify newer code.

The 2026-12-10 parallel-mirror/browser-delivery increment has its own
[implementation boundaries and local evidence](parallel-mirrors.md). Matching-commit
hosted acceptance is tracked separately from the historical cohorts below.

Status on 2026-12-02 (UTC): standalone workflow repairs at `02ba1cc`/`ddafb96` have focused Windows evidence (35 and 43 CTest cases respectively, plus native UI checks). The historical four-job native cohort below is `ab6b1f5`; it does not qualify subsequent native changes. The failed fresh long run remains unaccepted. Fingerprint-browser integration, online updates and formal release are deferred.

The pre-MIME-repair standalone local cohort passed 397/398 in 1293.45 seconds, with unchanged hashes for 310 source inputs and four binaries. Its existing desktop recovery/restart case exited before readiness on the second startup. The unchanged original case then passed five consecutive runs; three isolated diagnostic runs also passed. The original exit cause remains unproven and the failed record is retained. Final MIME/queue-display changes have separate focused/native checks and require their matching-source full regression/hosted results; later passes do not explain this earlier failure.

## Hosted native CI qualified cohort

All four hosted jobs completed successfully for exact commit `ab6b1f5b9f6d2675d80df75d0dbb8bea7fb148af` on 2026-11-27. Cached job logs and frozen source SHA-256 values were checked against that commit before reconciling this record.

| Environment | Native cases | Successful job |
|---|---:|---|
| Windows x64 | 374/374 | [Windows](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/46010734311/job/140545259533) |
| Linux x64 | 363/363 | [Linux](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/46010734045/job/140545258959) |
| macOS 15 arm64 | 354/354 plus six prerequisites | [ARM](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/46010734539/job/140545261195) |
| macOS 15 x86_64 | 354/354 plus six prerequisites | [Intel](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/46010734539/job/140545260742) |

This cohort includes the bounded ED2K peer/unified paths, readiness-token repairs and adaptive-tail fixture correction. It is automated native/core qualification, not public-network, physical macOS UI/deployment, formal release or renewed eight-hour acceptance. Subsequent native changes need their own matching jobs; [Actions](https://github.com/junsierqi/maskpilot_download_manager/actions) records per-commit outcomes.

## Hosted CI repair history (resolved at ab6b1f5)

The following failures and pending statements record each intermediate stage before the successful cohort above. They are retained evidence, not the current status.

The `e84d09f` hosted builds compiled successfully on all four architectures. Linux passed; Windows failed its final-report failure fixture at the initial native handshake, and both macOS jobs failed the concurrent ED2K product case. These failures are not successful platform qualification.

A controlled local exclusive-database lock reproduced premature `ipc.token` publication in the original desktop. The repair stages secure token writes early and publishes them only after storage, services and IPC callbacks are ready. The unchanged report failure case, existing native/scoped bridge checks and extended actual-startup regression all passed locally (4/4, 74.03 seconds). This is the local startup-repair snapshot, not a hosted pass. Hosted qualification for a follow-up commit is determined by its complete Windows, Linux and both macOS workflow jobs.

The ED2K loop also slept after every bounded read, imposing an artificial throughput cap. Its repair preserves the 16 KiB read/frame/quota/rate bounds, yields on receive progress and sleeps only when idle. Verified parts report progress immediately so fast transfers retain pause control. Original 25-second deadlines, byte/hash checks and exclusive-source assertions are unchanged; safe task-state diagnostics and phase timings are emitted by the fixture. The dual 9,728,001-byte service case improved from 20.55 to 2.84 seconds locally, and the combined original ED2K/startup/bridge/report selection passed 37/37 in 52.69 seconds. These local results are evidence for the repair, not a substitute for hosted platform results; see the repository's [Actions](https://github.com/junsierqi/maskpilot_download_manager/actions) for the matching commit.

The first repair commit (`3f5faf9`) passed Linux and macOS ARM64, including ED2K product acceptance, but Windows exposed two additional startup races. Native-host connection now waits for atomic token publication inside its original 9.5-second startup budget and still rejects malformed tokens. Scanner startup acceptance requires both persisted policy state and the desktop readiness token within its original 20-second deadline. Actual desktop delayed-token and invalid-token checks supplement the existing autostart test. Final four-platform qualification remains pending until all jobs for the follow-up commit complete successfully.

Commit `56f9a0d` subsequently passed Windows (374/374), Linux (363/363) and macOS ARM64 (6 prerequisites plus 354/354). Intel passed ED2K but failed one adaptive HTTP fixture: its first observed layout split another unfinished extent before the designated slow tail. The fixture now waits for the intended tail child in a committed layout within the original 15-second limit, retaining all final digest, request-order, detachment and connection-bound assertions. This corrects the observation race; final matching-commit hosted results remain required.

Commit `1971654` passed Windows, Linux and macOS ARM64 with the original case counts; Intel passed adaptive HTTP and ED2K but failed the scoped bridge restart handshake. The desktop still retained prior-process token files during initialization. A controlled locked-database startup regression fails on that actual desktop because stale tokens remain visible. Startup now retires those transient tokens only after acquiring the instance lock and staging both secure replacements, then publishes new tokens after readiness. Failure to retire a token fails closed; blocked-token and database-preservation checks remain required. Scoped fixture failures now report the public error without credentials. Final matching-commit four-platform results remain required.

Commit `735c015` passed Windows (374/374), Linux (363/363) and macOS ARM64 (6 prerequisites plus 354/354), including restart authentication. Intel exposed the remaining adaptive fixture assumption: the designated tail could finish before rebalancing on a busy runner. The owned origin now stalls only the designated initial response after one block until an actual child Range arrives, with a bounded 10-second wait and unchanged 15-second observation limit. Cleanup releases owned waiters; digest, detachment, child-request order, concurrency and recovery checks remain intact. The complete original local HTTP fixture passed in 48.60 seconds. A controlled faster-initial-tail case reproduced the same completed-file failure on the prior actual-client fixture in 4.73 seconds; the corrected full fixture passed that condition in 54.88 seconds. Final exact-commit hosted qualification remains required.

## ED2K development cohort

Native ED2K is now integrated with standalone Qt/CLI tasks, schema 20 storage and strict version 2 task-list endpoint arrays. The actual native engine downloaded legal 3-byte, 9,728,001-byte and 19,456,001-byte payloads from an isolated independent peer; the largest paused after one verified part and resumed in a new process with exact bytes and independently generated auxiliary hashes. Public CLI direct/index discovery, two concurrent unified-service downloads sharing endpoint arbitration, native quota exhaustion, safe removal, upgrade/backup and Qt controls/import-export have local Windows evidence. See [ED2K scenarios](scenarios.md#native-ed2k).

Windows validation: the initial full run passed 370 of 376 cases in 461.49 seconds. Its six failures were stale historical-schema fixtures/expected-version assertions; their corrected inputs and original assertions all passed on rerun. The final build passed 46 focused checks in 29.53 seconds, including 31 native ED2K cases, both protocol/product fixtures, all six migration cases and affected request/UI paths. One added file-identity edit regression brings discovery to 377 cases. These are a full run plus focused final reruns, not a fresh 377-case single-cohort pass.

This initial development cohort used Qt 6.11.3/MSVC 14.44 on Windows. Later four-platform bounded native acceptance is recorded at `ab6b1f5` above; the earlier hosted/core records below do not qualify the new engine. Configuration alone is never a passing run. Kad, low-ID callbacks, uploading, required encryption, IPv6, web-source fallback, a complete >4-GiB ED2K transfer, public-network compatibility and long-duration acceptance remain unqualified or unsupported as documented. The prior failed long run is retained below, and no eight-hour pass is claimed.

## Latest repair cohort and retained long-run failure

Commit `f722441d4735212eead941b9f52fdff1b8f7f806`, before the HTTP cache repair, passed 344/344 local cases in 1260.46 seconds and the expanded FTP/FTPS fixture in 226.79 seconds. Its hosted checks all passed:

| Environment | Native cases | Extension cases | Hosted job |
|---|---:|---:|---|
| Windows x64 | 341/341 | 48/48 | [Windows](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45745854635/job/139661612432) |
| Linux x64 | 330/330 | 48/48 | [Linux](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45745854592/job/139661612649) |
| macOS arm64 | 321/321 plus 6 prerequisites | 48/48 | [ARM](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45745854613/job/139661613275) |
| macOS x86_64 | 321/321 plus 6 prerequisites | 48/48 | [Intel](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45745854613/job/139661612972) |

Its fresh ZIP SHA-256 was `0b9bae3b701e11bdebd1b8f9e11f5c3331bfbe7084e52f7d3724ed5e023713ff`. Scrubbed deployment/offline recovery, isolated Chromium/Firefox, legacy migration, public HTTPS/FTP/FTPS/media, authorized SFTP and an actual 4,294,967,553-byte transfer passed. The five-minute preflight also passed with before/after baseline and cleanup checks.

The subsequent long run **failed after 9,456.09 seconds**, when cycle 283 exceeded its unchanged 180-second deadline. It had verified 28,200 files, completed 849 pause/resume operations and 29 media cycles, and reached eight active tasks. Owned processes were cleaned; failed workload files, database and thread dump were deliberately retained. The after-cleanup baseline gate did not pass, and this run is not eight-hour qualification.

All eight remaining worker stacks were inside the HTTP reset loop's filesystem deletion calls, although their private cache directories were empty. That loop checked 1,024 possible numeric artifact paths per reset. The exact cause of the unusually slow OS calls is unproven. A new real-client empty-file regression independently fails on the old native binary: three startup-normalized I/O deltas were 1,298, 1,308 and 1,305, above its broad 768-operation bound.

The narrow repair enumerates present canonical owned artifacts before replacing identity and checks pause/cancel between operations. Its rebuilt Windows native passed 344/344 cases in 1239.41 seconds, including the expanded adaptive fixture in 48.23 seconds; extension units passed 48/48 with none skipped. Source and CLI hashes were unchanged throughout validation. The new empty-cache I/O deltas were 284, 280 and 274, below the unchanged 768-operation bound. Locked/high-ID temporary files, unrelated names and platform case behavior passed. Current-repair hosted CI and renewed eight-hour qualification remain pending; the preserved run above remains failed. No benchmark deadline, resource threshold, route or integrity check is relaxed.

The following sections retain the original cohort's historical evidence and boundaries; they do not qualify this changed native code.

## Original native cohort and verified scope

Native source is bound to commit d36b711112e852989e535878d800574d8dfd9ab1. The Windows Release uses Qt 6.11.3, MSVC 14.44, and portable x64 dependencies. The candidate ZIP SHA-256 is c796703bdcdd26c2b6779f6562ae42eea499746b3d9e69d2ad294be9b4097fb5.

- Full local regression: 344/344 passed in 1041.80 seconds without Qt plugin-path overrides. Subsequent fixture-only relocation repair passed the original native bridge case and actual scrubbed deployment test; application binaries were unchanged.
- Actual deployment: desktop/CLI/native handoff, installation, reinstallation, offline apply/rollback/finalize and uninstall passed with developer PATH removed and downloaded content preserved.
- Real Chromium and Firefox: durable prepare before interception, scoped Cookie forwarding, recovery, unavailable-host fallback and trusted panel checks passed using isolated profiles. Prior host registration defaults were restored. These are standalone extension paths, not fingerprint-browser v2 issuance.
- Public HTTPS: immutable repository document downloaded directly and through a redirect with expected SHA-256. A deliberately wrong digest failed without publishing the final destination.
- Public media: a [public documentation sample](https://developer.mozilla.org/en-US/docs/Web/HTML/Reference/Elements/video) passed deployed media inspection, explicit source selection and default MKV output. Independently fetched MP4 reference and output had identical decoded video and audio hashes; container bytes differed as expected. Forcing MP4 with unknown codec metadata correctly refused publication; the original diagnostic failure is retained. This covers one public file, not login or streaming sites.
- Legacy data: a frozen 0.2.0 executable created completed and durable partial tasks. Current migration from schema 4 to 19 preserved task identities/specifications and backup rows, made no automatic origin request, and restored partial work paused. Explicit resume used nonzero Range and verified the final hash. Original data/package/completed bytes remained unchanged.
- Public FTP/FTPS: the deployed client completed a small read-only demo file over FTP, explicit FTPS and implicit FTPS with the independent trusted-TLS reference hash. Wrong-digest FTPS did not publish the final file. The service required TLS data-session resumption; both modes also passed the strengthened local receiver policy, whose non-resuming control received 425 with zero payload.
- Remote SFTP: an existing trusted SSH identity and password-only reference authenticated to the authorized QA host. The client downloaded an existing QA license with the same hash, rejected a wrong pin, preserved remote bytes and left no plaintext password in the checked local logs/data. The native client selected another server-approved host-key algorithm than the reference; a pin must match this client's negotiated key. This qualifies one real server, not universal account or host-key compatibility.
- Large file: 4,294,967,553 bytes downloaded and hashed, exercising actual 64-bit filesystem and transfer behavior.

## Long-duration acceptance

The original native cohort completed 28,803.07 seconds of local HTTP and periodic synthetic MP4/HLS/DASH load after its five-minute preflight. All original thresholds passed:

| Observation | Actual result |
|---|---:|
| Verified files / transfer cycles | 93,900 / 939 |
| Pause/resume operations | 2,811 |
| Peak active tasks / segment layouts checked | 8 / 93,900 |
| Media cycles / resource samples | 94 / 26,215 |
| Private / working memory peaks | 29.48 / 52.18 MiB |
| Private-memory quarter drift | 2.93 MiB; limit below 64 MiB |
| IPC latency p95 | 18.63 ms; limit below 200 ms |
| Maximum sample gap | 13.34 s; limit 30 s |

All 23 mapped runtime modules were checked before and after load. The source/runtime/helper baseline verified before launch and after cleanup; the owned process exited and temporary workload files were removed. The coordinator exited successfully. Native source is the exact `d36b711` cohort above; later test/document commits did not change those application inputs. This qualifies the bounded HTTP/synthetic-media workload, not long-running FTPS, all public sites or a future repaired binary. A native repair requires its own candidate baseline and acceptance.

## Boundaries and retained failures

The Linux test server's Docker storage is read-only. A resource-limit update was rejected before container startup; original stopped state/limits were independently confirmed unchanged. The successful hosted jobs below qualify commit `2b85802`, whose application/build inputs match the frozen native cohort. Later `b3c2d9d` strengthens the FTPS fixture only: Linux and both Mac architectures passed; Windows passed 340/341 but failed the first strict explicit-FTPS transfer with network code 18. Local controls, including the same Python 3.13.17 TLS runtime and 20 fixed secure transfers, passed both modes.

Diagnostic commit `09baeb6` again passed Linux and both Mac architectures. Windows passed 339/341: the strict FTPS receiver recorded four TLS 1.3 data connections without session resumption, rejected each before sending payload, and completed TLS shutdown. The cause of missing resumption remains unproven. The second failure was HTTP recovery's nonzero-Range assertion. A controlled real-client counterexample confirmed that the test observer could accept a temporary `offset-0.new` before any checkpoint was committed. Commit `fc175ad` restricts observation to committed checkpoint names and matching part lengths; the original complete recovery test passed locally, preserving its Range and integrity assertions. This does not prove the exact observer state in the earlier CI failure.

Commit `c8d177d` adds bounded, certificate-verified system-client controls only after the original strict FTPS assertion fails. Linux passed 330 native and 48 extension cases; both Mac architectures passed 321 native cases, six prerequisites and 48 extension cases. The [Intel run](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45624538807/job/139241134913) completed its main selection in 1032.47 seconds. Windows passed 340/341 in 743.41 seconds: HTTP recovery passed, while strict FTPS still failed. On that Windows Server 2022 host (build 20348), the native client and independent system client both negotiated TLS 1.3 without data-session resumption and received zero payload. The system client's default and minimum-TLS-1.2 cases failed; exactly TLS 1.2 resumed successfully and transferred all 8,388,864 bytes with certificate verification. This establishes a shared interoperability failure in the tested configuration, not its precise underlying cause.

A separate mandatory native TLS 1.2 matrix now precedes the unchanged default-negotiation cases. Both explicit and implicit modes retain exact content, session resumption, unknown-CA refusal and hostname refusal. The complete expanded fixture passed locally in 43.21 seconds using Python 3.13.17. Its hosted result is pending. A passing compatibility case cannot qualify a failing default-negotiation transfer; no application TLS policy, trust check, retry limit or deadline has changed.

A subsequent native repair candidate adds Windows-only compatibility negotiation after an affirmative 425/522 session-resumption refusal with no new payload. It permits one verified TLS 1.2 transition and one independent REST restart, capped at three local negotiations, while retaining configured task retries and integrity checks. The complete local FTP/FTPS fixture passed in 167.58 seconds, including nonzero REST recovery in both TLS modes, both restart/compatibility orders without scheduler retries, and trust/length/hash rejection. An intermediate repair failed combined recovery because ignoring FTP size also bypassed the library's REST step; explicit REST with a required 350 confirmation fixes that path. Failed evidence is retained. Extension tests passed 48/48. Full local regression passed **344/344 in 1214.04 seconds** with Qt plugin overrides removed and adapter/CLI hashes unchanged throughout. Hosted results and fresh deployed long-duration qualification remain pending. The completed eight-hour run above qualifies the original native binaries and must not be used to qualify this repair.

Follow-up review found that a negated reply containing `is required` could still trigger compatibility. A real-client counterexample confirmed the transition; explicit negative-phrase handling now prevents it. The expanded FTP/FTPS fixture passed in 226.79 seconds within its unchanged 300-second limit, and the updated native binaries passed **344/344 in 1260.46 seconds** with unchanged source/CLI hashes and no Qt plugin overrides. A first deployment attempt was rejected because the qualification helper added `CMakeCache.txt` to the package-shaped runtime before inventory verification. Comparison found that single extra file, with no missing or modified package members. The next qualification keeps deployment verification ahead of adding build metadata; hosted and deployed long-duration results remain pending.

| Environment | Native cases | Extension cases | Successful hosted job |
|---|---:|---:|---|
| Windows x64 | 341/341 | 48/48 | [Windows](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45583364436/job/139098681354) |
| Linux x64 | 330/330 | 48/48 | [Linux](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45583364370/job/139098681222) |
| macOS arm64 | 321/321 plus 6 prerequisites | 48/48 | [ARM](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45583364558/job/139098681994) |
| macOS x86_64 | 321/321 plus 6 prerequisites | 48/48 | [Intel](https://github.com/junsierqi/maskpilot_download_manager/actions/runs/45583364558/job/139098682514) |

The preceding Intel attempt hit its 90-minute job ceiling after about 65 minutes of SDK setup and five prerequisites; it never qualified the full selection. The successful replacement used a 150-minute outer Intel job allowance, with native operation deadlines, assertions and test selection unchanged. The interrupted evidence remains retained.

Physical macOS UI/deployment, clean Windows machines, general public FTP compatibility and public BT peers, authenticated commercial media sites, extension production distribution and fingerprint-browser integration are unverified by this acceptance.

Initial failed regression/deployment logs remain evidence. Confirmed repairs isolate scanner Qt dependencies, prevent unattended startup dialogs, give eight-connection fixtures adequate server backlog and preserve deployed Qt plugin layout in relocation tests. Sporadic original startup/acknowledgement timeouts have no proven attribution; later passing runs do not establish their cause.


Twenty additional isolated real desktop/native-host startups passed with the original 15-second token and 25-second request deadlines. All tracked desktop and auto-start processes were released, and the successful private test directory was removed. An earlier diagnostic attempt received all replies but failed cleanup; its evidence is retained separately. This startup diagnostic does not establish graceful GUI shutdown or explain the original acknowledgement timeout.

## Public ED2K baseline before Kad

At `70b1ba3` on 2026-12-02, the compiled native probe used four currently
published public index endpoints to discover direct TCP sources for a publicly
shared 2,907,254-byte archive. The initial 60-second run reached a remote queue
and received 1,105,920 incomplete-part bytes before its configured cancellation;
this was not a passing download or durable partial-byte resume claim. A subsequent
run with the same task identity and a 240-second bound completed in 138.136 seconds,
verified the full MD4 `e8c636d0c0486378bf61e6a3000d0fb7`, and published without
replacement. Output SHA-256 was
`1dfb6900a0ce6b8b9b0cc9ece35d3a9b44ade8608d589e2a352f0468e6c9feb1`.
The downloaded content was not executed. This qualifies that public TCP cohort,
not every index, source or protocol extension. A separate bounded UDP experiment
received six expected replies from twelve supplied contacts, including compressed
responses; that experiment alone is not product Kad implementation acceptance.

## Public Kad source discovery

On 2026-12-02 the native Kad client completed two direct-route downloads of the
same public archive, using only an explicitly imported version-2 bootstrap file:
no TCP index endpoints or direct peer hints were configured. The first build
completed in 59.858 seconds. After repairing overlapping routing/source reply
matching, the second completed in 110.536 seconds; its probe SHA-256 was
`6c89fd0cb054e6450ff36a99413e0d86877da23d282fa61ad08fc62b70d1b44f`.
Both published 2,907,254 bytes with the preceding MD4 and SHA-256, within a
240-second deadline and 16 MiB native payload allowance. Neither payload was
executed. This demonstrates public Kad-to-verified-TCP interoperability for that
resource and bootstrap cohort, without qualifying arbitrary peers, low-ID
callbacks, publishing, encryption, UDP proxies or long-duration stability.

## BT administration local acceptance

On 2026-12-02 the Windows native candidate passed 152/152 affected CTest cases
in 445.57 seconds, including existing BT/proxy/ED2K/Kad/store/task-list and
native-budget/scan regressions. All 43 declared candidate file hashes remained
unchanged throughout that run. The real subscription case observed two one-minute
intervals: a failed refresh retained the accepted list, then a successful refresh
changed the Tracker and completed verified file bytes in 124.66 seconds.
HTTP CONNECT and SOCKS5 carried actual feed/Tracker/peer traffic, with no direct
UDP datagrams reaching an owned guard. Magnet handoff preserved original metainfo
sources. Actual upload-ratio completion released the seed and preserved output;
normal pause/service reopen retained the observed active seed counter and reached
its configured limit. Schema21-to22 backup and older migration consumers passed.

Native Windows Qt passed its bilingual editor/store test separately (1/1 in
3.26 seconds); English/Chinese normal and narrow screenshots were inspected.
An initial functional run failed only an incorrect fixed proxy-byte test floor;
the assertion now derives the minimum from the independent fixture payload, and
both proxy cases passed the affected run. The failed log remains retained.
Documentation then recorded these measured results and reconciled the older FTP
matrix wording; compiled source/test hashes remained unchanged. This is local
acceptance with controlled peers, not public BT or long-duration qualification.
The next portable gate must include the new Kad product fixture in the macOS
selection, in addition to the already selected native uppercase test cases.

## Selected public media resources

The 2026-12-02 [site qualification](site-compatibility.md) records actual YouTube,
Bilibili and Wikimedia resources, trusted tool versions/hashes and direct versus
explicit-proxy routes. Independent full decoding confirmed the first two A/V
outputs. Commons initially exposed a false Completed result: its actual file had
no audio despite parser metadata advertising one. That explicit Muxed result is
withdrawn and retained as a failure, not counted as success.

The repaired Windows candidate independently verified actual local output before
staging/scanning/publication. Repeated YouTube/Bilibili downloads produced the same
bytes/hashes; Commons original Theora video completed in explicit VideoOnly and
automatic modes, while the false Muxed choice correctly required attention without
publishing. All successful new outputs passed independent stream and full-decode
checks. Candidate binary identity and individual measurements are in the linked
record. Direct YouTube inspection remains unqualified; authenticated commercial
sites and universal extraction remain outside these results.

The same native candidate passed 53/53 focused CTest cases in 210.58 seconds,
including actual authenticated media (73.30 seconds), origin restrictions
(103.75 seconds), all requested container/audio conversions, owned local guards,
silent-Muxed/mixed-VideoOnly refusal, Qt controls and macOS selection regression.
The macOS script now includes the lowercase Kad product fixture. This focused
local result is separate from whole-suite, hosted-platform or long-run evidence.

## Combined portable-gate findings

At `bbaafca`, Windows local full CTest passed 435/435 in 1512.11 seconds, with all
413 frozen files unchanged. Linux hosted CI passed 421/421 in 768.80 seconds,
48 extension tests, and the additional real media/Qt/output/scan/guard script.
The first macOS ARM preflight passed 6/6, but its full native selection failed
6 of 412 cases: FTP directory fixtures used linked temporary-directory aliases,
violating the deliberate no-linked-output contract before actual enumeration.
Those failures remain retained and are not passing macOS qualification.

The portable repair resolves only fixture-owned existing temporary roots before
deriving new destinations. Production path validation and original deadlines
remain intact; native POSIX coverage creates actual linked and non-directory
ancestors and requires refusal. Matching-source hosted reruns qualify the repair;
the preceding local/Linux results retain their original commit boundaries.

Windows affected FTP/selection checks passed 10/10 in 13.97 seconds after fixture
repair. The compiled product CLI retained the exact site-qualified SHA-256 above;
only tests and these explanatory records changed. Actual directory-symlink
qualification is POSIX-specific and runs on the native Linux/macOS jobs.

## Metalink and verified mirrors

The Metalink increment adds schema23, standalone mirror identity policy, bounded
UTF-8 v4/v3 inspection, and the existing retained paused-batch review path. Its
focused selection is `Mirrors|Metalink|metalink_product_path|FtpDirectory|Migrat|TransferConstraintsStorage|ResponseContentTypeStorage|SiteProjectStorage|macos_ci_fixture`.
The owned CLI fixture checks local/remote metadata, paused restart, interrupted
source-specific resume, 404/invalid-Range/hash/size failover, actual response
metadata, scanner/disk/budget refusal, authenticated HTTP/SOCKS5 with proxy-side
DNS, selected-route refusal and no manifest Cookie forwarding to file mirrors.
Native Qt checks cover both languages, narrow dialogs, editing, cancellation,
retained queue receipts and Details; original migration assertions remain.

Deterministic loopback acceptance does not qualify public mirror uptime, publisher
authenticity or formal release. HTTP header discovery, FTP/P2P mirrors, recursive
metadata and signatures remain outside scope. Earlier hosted results above do
not qualify this increment; matching-source full regression and hosted checks
are required for the combined four-format delivery.

## Bounded DASH increment

DASH adds schema 24, a shared private native live session, bounded MPD interpretation/refresh and local-only MP4 assembly. Its acceptance requires actual AVC/AAC MP4 probe AND full decode, selected origins/proxies, complete-unit control/scan/budget refusal, original23 backup/failed-migration rollback, stable named field projections and Qt configuration. Existing HLS/FLV/Metalink cases are refreshed after shared code changes. Hosted qualification is determined by matching commits and completed native jobs; earlier cohorts above do not qualify this increment. Broader DASH profiles remain explicitly unsupported.

## Native RTMP/RTMPS increment

RTMP/RTMPS adds a bounded private native wire/recording coordinator over the selected curl-managed TCP/TLS route, reusing format1 and schema24. Acceptance requires actual AVC/AAC FLV probe/decode, native TLS trust/refusal, proxy/no-bypass, received-media accounting and controls, plus the affected HLS/FLV/DASH/Metalink and persistence paths. Source-level checks or old platform cohorts do not qualify this increment; record current test/commit evidence before declaring completion.

## Native RTSP/RTSPS and common stream-policy increment

RTSP adds private SDP/RTP/RTCP/auth/session modules and shares native stream controls/received credits/rates with RTMP. Qualification requires actual decoded H264/AAC/G711 output, supported track clocks and initialization, private login/reentry, selected TLS/proxy/no-bypass, and complete-unit policy/control/publication counterexamples. The retained native RTMP tests detected a constructor callback observing uninitialized deadline state during extraction; callback-observed members now precede the connection member, and both actual protocols must regress together. Full/current four-platform qualification remains required; old cohorts alone do not qualify this increment.
