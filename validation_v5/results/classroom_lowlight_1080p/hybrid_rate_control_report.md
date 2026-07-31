# Rate-control verification

| Metric | Value |
|---|---:|
| Frames | 240 |
| Detected frames | 240 |
| High-state frames | 240 |
| Detection-to-high recall | 100.00% |
| State switches | 1 |
| Switches/minute | 7.531 |
| Mean target bitrate/bps | 8000000 |
| Mean actual packet bitrate/bps | 8597807 |

The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.
