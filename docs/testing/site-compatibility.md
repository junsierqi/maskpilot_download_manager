# Selected media-site qualification

This is a measured resource/tool/route record, not a promise about every URL on a
site. The existing optional trusted parser remains the site-adaptation boundary.
There is no general plugin ABI, third-party plugin loading or automatic plugin
catalog. Repeat real downloads before expanding this list; an inventory alone
does not establish compatibility.

## Reproducible cohort

The initial native Windows cohort ran on 2026-12-02 at `02a792e`, with parser
2026.10.26 (SHA-256
`f5389d3698ecde4ef06f4e6b1ce0294fe9ac1396228c8990b8d3416d6d177a7d`),
FFmpeg/ffprobe 8.1.1 and Node 25.0.0. Tools are optional, explicitly selected
local components. Routes below distinguish direct access from an explicit HTTP
CONNECT proxy; no private proxy endpoint, credentials or media payload is tracked.

| Resource | Route and selection | Independently observed result |
|---|---|---|
| [YouTube public test](https://www.youtube.com/watch?v=BZeKDYqsuj0) | Explicit proxy; video160 + audio139, MP4 | 16,124 bytes, H.264 256×144 + AAC, 2.136 seconds; full decode and expected magenta test frame passed. Direct inspection timed out after 60 seconds and is not qualified. |
| [Bilibili public video](https://www.bilibili.com/video/BV13x41117TL) | Direct; video30016 + audio30216, MP4 | 29,453,153 bytes, H.264 640×360 + AAC, 554.117 seconds; full decode passed. Public access only, without login/premium/DRM bypass. |
| [Wikimedia test video](https://commons.wikimedia.org/wiki/File:Test_Video.ogg) | Direct; format0, explicit Muxed/WebM | **Failed acceptance:** the old application reported Completed, but actual VP9 426×240 output had no audio. The parser advertised an absent audio track. A valid silent file does not satisfy an explicit audio/video request. |

YouTube output SHA-256:
`b7aab823e6706dc174f46eee29b9de9eb32c2ba413ee56cf25ea3cb0ecec4a2c`.
Bilibili output SHA-256:
`ed747dbef10f9a0cbddb60e76c4f0d43684c108dfc38c5e39ffa9fdee914de17`.
The rejected Commons qualification produced 100,921 bytes with SHA-256
`416b98f504792950e46bd0bd9113ff4492f3935fe0ed86dc3025525522050ec6`.
Its publisher describes a CC0 852×480 Theora source; missing source codec fields
also exposed an incorrect suffix-only audio classification.

## Repaired candidate results

The candidate based on `02a792e`, with native CLI SHA-256
`31d17e387cfc9331dc65a8094991b4c1289552faaf4d016d318116de6f83bcd2`,
repeated the public cohort using the same tools and routes:

- YouTube: 24.211 seconds, the same 16,124-byte H.264/AAC output and SHA-256.
- Bilibili: 43.400 seconds, the same 29,453,153-byte H.264/AAC output and SHA-256.
- Commons explicit `video`/`source`/MKV: 18.670 seconds, 1,678,425 bytes,
  actual Theora 852×480, no audio, 13.366 seconds. Output SHA-256:
  `ee9fa871b3f9a4fed6c47018189b880ebd989e8e6ae38af5fe7ce75e8a3b66ca`.
- Commons automatic/MKV: 11.722 seconds, 1,678,425 bytes with the same actual
  stream/dimensions/duration. Container SHA-256:
  `d5f28ee8c9193f8dc7bde8a560c576ce0616b4e0e556346d6c4eb00ff4f33bca`.
- Commons explicit Muxed/format0/WebM: correctly refused after 34.282 seconds;
  task state required attention, with no published destination. The diagnostic
  identified the actual stream-mode mismatch.

Independent ffprobe and complete FFmpeg decoding passed for all four successful
outputs. Container hashes can differ between remuxes; they are not a substitute
for actual stream/content checks. These are bounded public-resource results, not
long-duration or all-site certification. Original failed logs remain retained.

## Output and support boundaries

Reported positive dimensions preserve video classification when codec fields
are missing. Codecs remain unknown; explicit MP4/WebM still needs compatible
reported codecs. VideoOnly can provisionally select unknown audio metadata, but
actual local output must contain video and no audio. Known combined formats
remain ineligible for VideoOnly. Muxed and separate video/audio requests require
both actual streams. Automatic video selection may legitimately produce silent
video. Audio extraction must produce audio without temporal video; attached cover
art is excluded from temporal-video counts.

Before staging, scanning or publication, the application probes the owned local
result using the selected processor's companion ffprobe through the owned media
guard. Mode, container family and constrained codecs must agree; a mismatch leaves
the task requiring attention without publishing output. Probe execution is
cancellable, limited to 30 seconds, 256 KiB of metadata/diagnostics and 64 streams.
The guard restricts local inputs and protocols; this does not sandbox arbitrary
trusted executables. Matroska/WebM share a reported family; WebM additionally
requires compatible actual codecs, not a claimed independent EBML DocType audit.

Routine CI uses owned sources, including silent/mixed video counterexamples,
rather than depending on public sites. Public extraction can change with tools,
regional access, login and network conditions. Authenticated commercial sites,
all video qualities, playlists, DRM and universal extraction remain unqualified.
