# Parallel mirrors and browser delivery acceptance

This increment independently extends MaskPilot's existing HTTP engine and browser
client. MDM's public `crates/engine/src/mirrors.rs`, planner and extension were
read as design references; no upstream source was copied or vendored.

## Deliberate boundaries

Source-specific strong ETags prevent a source changing during its own range
requests. Matching ETags across unrelated hosts do not prove content identity.
The existing mandatory user/manifest SHA-256 remains the shared identity and
publication gate. Sample equality would not prove the unsampled bytes, so this
implementation does not substitute samples for full verification. Bad sources
can waste traffic before rejection; no universal throughput improvement is claimed.

Parallel sources use the existing libcurl multi scheduler, durable extents,
selected proxy, dynamic task rate and shared payload budget. A failed origin is
retired for the current attempt. Disk/scanner/policy errors cannot authorize a
source switch. A failed shared hash invalidates combined checkpoint metadata;
ordered single-source recovery remains isolated by URL. Browser source authority,
POST, credentials and authenticated mirror scope are not broadened.

The browser changes focus on native-host discovery, previous-owner restoration,
explicit store IDs that survive Windows re-registration, reproducible unsigned
packages, generated PNG icons and complete reviewer sources. GET handoff retains
durable acknowledgement before cancellation; POST and unsupported login contexts
remain browser-owned. Store signing/approval, signed-copy acceptance, additional
browser brands and sandboxed-browser installation are separate release gates.

## Local development evidence

On the Windows development host, the updated native targets built successfully.
The affected CTest selection passed 34/34 in 211.91 seconds: mirrors, Metalink,
checkpoint layout, POST, ordinary/adaptive/bounded HTTP, response metadata, payload
budgets, completion scanning, POSIX registration policy and Windows registry
ownership. Final tightened restart/registration fixtures are rerun separately.
Extension tests passed 49/49 without skips; macOS CI-selection/session policy
checks passed 19/19; release-path and manifest checks passed 15/15 and 12/12.

Actual isolated Chromium and Firefox runs passed native delivery, durable prepare,
GET capture, POST retention, scoped Cookie handling, original-task recovery,
trusted resource selection and unavailable-host fallback. Native English/Chinese
mirror-editor screenshots were also rendered and inspected. These results are
developer-client evidence, not store-installed extension qualification.

A stale Qt DLL set in the old `tests/` build directory initially blocked
QApplication initialization. Moving those generated DLLs into a retained
diagnostic directory let the unchanged UI test pass. An early new mirror path
also failed the existing pre-network stop test; moving its stop gate before
parallel probing fixed it without weakening the assertions.

The initial `ab5633c` native cohort subsequently passed 477/477 local cases in
1717.51 seconds and scrubbed deployment/install/offline-update/rollback/uninstall.
Its frozen short preflight passed 2900 HTTP files/79 pause-resumes in 310.59 seconds;
the media-enabled short preflight passed 2500 files/66 pause-resumes and three local
MP4/HLS/DASH cycles in 308.15 seconds, including cleanup and before/after baselines.
These remain that cohort's results, not eight-hour acceptance.

Further review reproduced an unresponsive-standby startup problem on that native
executable: a valid primary could not finish while a standby withheld its probe
response, hitting an unchanged six-second fixture deadline. The correction bounds
alternative discovery to three seconds total/1.5 seconds per source across
redirects, begins with the first two eligible sources, and skips alternative
probes for small primary files. The expanded real-client fixture also rejects
parallel use of validators that fail ordinary recovery-layout policy. The final
bounded-discovery cohort passed the same 34 affected CTest cases in 215.73 seconds,
including five withheld standby responses, known/unknown small-file sizes and
invalid validator refusal. Renewed full regression and matching hosted CI remain
separate from the initial cohort's results.

Repeat from an initialized native build environment:

```powershell
ctest --test-dir out/build/windows-msvc-protocols --output-on-failure -R 'Mirrors|Metalink|HttpLayout|parallel_mirrors|metalink_product|browser_posix|browser_registration|adaptive_http|bounded_http|http_response_metadata|native_payload_budget|local_http_product|http_post_product|completion_scan_product'
npm --prefix browser_extension test
python browser_extension/scripts/package.py
```

`parallel_mirrors_product_path` uses two independently bound origins with distinct
ETags and nonperiodic content. It requires overlapping payload requests, tests
broken/changed/non-Range/wrong-size/corrupt sources and checks exact final bytes.
Its forced-process-exit case requires a subsequent request to start at an actual
saved extent-plus-prefix offset. It also covers authenticated HTTP/SOCKS5 routes,
filesystem conflicts, scanner refusal and exact budget exhaustion. It never
downloads from a public service.

Matching-commit Windows, Linux, macOS arm64/x86_64 hosted results must be recorded
after push. The macOS selector explicitly includes both new product/policy tests.
The Browser extension workflow builds/tests and uploads unsigned review artifacts.
None of these checks supplies a renewed eight-hour load qualification.
