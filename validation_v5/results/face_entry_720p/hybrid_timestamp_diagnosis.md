# Video cadence and timestamp diagnosis

Verdict: PASS: frame count, monotonic PTS and duration match.

| Item | Input | Output |
|---|---:|---:|
| Resolution | 1280x720 | 1280x720 |
| Frames | 144 | 144 |
| Duration/s | 12.000000 | 12.000000 |
| avg FPS | 12.000000 | 12.000000 |
| time_base | 1/12288 | 1/12288 |
| Median PTS delta/ms | 83.333 | 83.333 |
| P95 PTS delta/ms | 83.334 | 83.334 |
| Large gaps | 0 | 0 |
| Near-duplicate timestamps | 0 | 0 |
| Non-monotonic timestamps | 0 | 0 |

Slow processing changes wall-clock transcode time, not offline playback cadence. For a choppy output file, inspect PTS deltas, frame count and duration. For a choppy live preview, compare stage latency with the per-frame budget.
