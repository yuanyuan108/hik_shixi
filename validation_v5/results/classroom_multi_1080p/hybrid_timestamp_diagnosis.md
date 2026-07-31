# Video cadence and timestamp diagnosis

Verdict: PASS: frame count, monotonic PTS and duration match.

| Item | Input | Output |
|---|---:|---:|
| Resolution | 1920x1080 | 1920x1080 |
| Frames | 240 | 240 |
| Duration/s | 8.000000 | 8.000000 |
| avg FPS | 30.000000 | 30.000000 |
| time_base | 1/15360 | 1/15360 |
| Median PTS delta/ms | 33.333 | 33.333 |
| P95 PTS delta/ms | 33.334 | 33.334 |
| Large gaps | 0 | 0 |
| Near-duplicate timestamps | 0 | 0 |
| Non-monotonic timestamps | 0 | 0 |

Slow processing changes wall-clock transcode time, not offline playback cadence. For a choppy output file, inspect PTS deltas, frame count and duration. For a choppy live preview, compare stage latency with the per-frame budget.
