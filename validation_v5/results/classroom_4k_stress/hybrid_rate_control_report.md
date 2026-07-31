# Rate-control verification

| Metric | Value |
|---|---:|
| Frames | 120 |
| Detected frames | 120 |
| High-state frames | 120 |
| Detection-to-high recall | 100.00% |
| State switches | 1 |
| Switches/minute | 15.126 |
| Mean target bitrate/bps | 20000000 |
| Mean actual packet bitrate/bps | 20303580 |

The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.
