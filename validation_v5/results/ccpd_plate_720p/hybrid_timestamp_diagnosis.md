# Video cadence and timestamp diagnosis

Verdict: PASS: frame count, monotonic PTS and duration match.

| Item | Input | Output |
|---|---:|---:|
| Resolution | 1280x720 | 1280x720 |
| Frames | 250 | 250 |
| Duration/s | 10.000000 | 10.000000 |
| avg FPS | 25.000000 | 25.000000 |
| time_base | 1/12800 | 1/12800 |
| Median PTS delta/ms | 40.000 | 40.000 |
| P95 PTS delta/ms | 40.000 | 40.000 |
| Large gaps | 0 | 0 |
| Near-duplicate timestamps | 0 | 0 |
| Non-monotonic timestamps | 0 | 0 |

Slow processing changes wall-clock transcode time, not offline playback cadence. For a choppy output file, inspect PTS deltas, frame count and duration. For a choppy live preview, compare stage latency with the per-frame budget.
