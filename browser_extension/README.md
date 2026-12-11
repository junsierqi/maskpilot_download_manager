# MaskPilot browser integration

The same TypeScript client serves Chrome, Edge, Chromium, Brave, Vivaldi and Opera
through Chromium extension APIs, and Firefox through WebExtensions. Browser brands
are compatibility targets, not claims that each installed browser/version passed
an actual-machine test. Chrome/Firefox product fixtures record that evidence.
Safari is not supported: its integration and download API need a separate design.

Prerequisites: Node.js 22+, npm and Python 3. Install with `npm ci`, build with
`npm run build`, test with `npm test`, and package with
`python scripts/package.py`, from this directory. There are no global npm tools.
Builds produce `dist` and `dist-firefox`; unsigned store archives and complete
review sources go to `../out/browser-extension`, with SHA-256 inventory. ZIP
entries and timestamps are deterministic. Packaging neither signs nor publishes.

On Windows run the installed `scripts/register-browser.ps1 -InstallDirectory
<absolute-install-directory>`. It registers current-user Chrome, Edge, Chromium
and Firefox hosts, retaining previous registrations for uninstall. Brave, Vivaldi
and Opera use the Chrome host lookup; their actual browser tests remain separate.
Install the matching extension in your browser. Before store publication, use
Load unpacked with `dist` in Chromium browsers and Load Temporary Add-on with
`dist-firefox/manifest.json` in Firefox. Do not disable Firefox signature policy.

The development Chromium identity is `epdfgbhpbpkpephcfmemmadlblpodnfo`. A store
can assign another identity: retrieve its actual public ID/key from that store's
developer dashboard. Register the verified ID with
`-AdditionalChromiumExtensionId <32-letter-id>` and verify native messaging from
the store-installed copy. Host manifest and native-host allowlists must agree.
Never substitute a wildcard. Firefox uses `downloads@maskpilot.invalid`; retain
that stable ID for signed updates. Current minimums remain Chrome 127/Firefox 150;
older releases have not been qualified.

On Linux/macOS use `python3 scripts/register_browser.py --install-directory
<absolute-directory-containing-maskpilot-and-maskpilot_native_host> --browser
chrome --browser firefox`. Repeat `--browser` for `chromium`, `edge`, `brave`,
`vivaldi` or `opera`. This creates only the explicitly selected current-user host
manifests and a private restoration journal. Use `--unregister` with the same
installation to restore previous manifests; external edits are preserved.
Unregister before changing that installation's browser selection or store IDs.
The macOS directory is the app's actual `Contents/MacOS` directory, if packaged
that way. Sandboxed Flatpak/Snap browser host access needs separate qualification.

## Store review material

Single purpose: send user-selected downloads and supported page resources to the
local MaskPilot download manager, with optional automatic HTTP(S) GET capture.
The desktop application is required and installed separately. Both automatic
capture and Cookie forwarding default off. A paused native task must be durably
acknowledged before the browser download is cancelled. Unsupported/ambiguous
methods and private/partitioned contexts stay in the browser. A native failure
restores the browser download where possible and reports unresolved recovery.

Permission justifications:

| Permission | Use |
|---|---|
| activeTab, scripting | Inspect user-selected pages/resources and optional page panel |
| storage | Save local opt-ins, diagnostics and recovery receipts |
| contextMenus | Explicit send-link, send-media and resource-discovery actions |
| downloads | Pause/restore browser copies and complete acknowledged handoff |
| nativeMessaging | Communicate only with the registered local MaskPilot host |
| cookies | Optional login forwarding for the specific requested URL/context |
| webRequest | Observe method/response metadata; never collect POST bodies |
| HTTP(S) host access | Observe downloads and run the opt-in panel across sites |
| contextualIdentities (Firefox) | Keep container Cookie namespaces separate |

Privacy statement: the extension has no analytics, advertising, remote code or
remote telemetry endpoint. URLs, selected filenames and optional scoped Cookies
are sent to the local desktop application for the requested operation. Download
servers then receive the requests needed to transfer files. Cookies are not
written into task exports/databases; source URLs can persist in the desktop task
database. Browser preferences and recovery state remain in local extension
storage. Remove extension data through browser settings. This text can be
published as the privacy policy after the maintainer supplies a public support
and policy URL; packaging does not invent those URLs.

Firefox's built-in installation consent declares `browsingActivity`,
`websiteContent` and `websiteActivity` for the URLs, selected resources, optional
Cookies and download operations sent to the native application. Local native
messaging is data transmission under Mozilla's policy; absence of telemetry does
not justify declaring `none`. Firefox 150+ provides that browser consent before
installation, while automatic capture and Cookie forwarding still require their
separate local opt-ins. See Mozilla's [native messaging consent policy](https://extensionworkshop.com/documentation/publish/add-on-policies/#data-collection-and-transmission-disclosure-and-control)
and [data taxonomy](https://extensionworkshop.com/documentation/develop/firefox-builtin-data-consent/#taxonomy).

Submit the Chromium ZIP to Chrome Web Store/Edge Add-ons and Firefox ZIP plus
review-sources ZIP to Mozilla Add-ons. For Mozilla reviewers, reproduce generated
JavaScript with `npm ci && npm run build` from the source archive. Provide the
desktop package, install instructions and screenshots from actual browser runs.
Developer-account authentication, store declarations, policy URL, reviewer
approval and signed-package installation are external release steps. Unsigned
archives and local tests are not evidence that an extension is store-approved.
