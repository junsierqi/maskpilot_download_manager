# Synthetic media test inputs

`dash-live.h264` is an owned synthetic 160x90, 10 fps, four-second AVC Annex-B test pattern with one keyframe per second. It contains no captured site content. Tests copy this stream into temporary DASH/other local fixtures, so native qualification does not require an external AVC encoder.

Generated with the optional FFmpeg 8.1.1 test tool:

```text
ffmpeg -f lavfi -i testsrc=size=160x90:rate=10 -t 4 -c:v libx264 -pix_fmt yuv420p -preset ultrafast -g 10 -keyint_min 10 -sc_threshold 0 -f h264 dash-live.h264
```

The checked-in stream was extracted losslessly from the same generated MP4 using `-c copy -bsf:v h264_mp4toannexb -f h264`. Its SHA-256 is `9191dbaff32f18f94d663565fecd23ab09516711e78973501ad84a08a9bdcc2c`. Generated manifests, segments, recordings and tool builds belong in owned temporary directories or ignored `out/`, never beside repository sources.
