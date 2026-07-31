# Rate-control verification

| Metric | Value |
|---|---:|
| Frames | 144 |
| Detected frames | 85 |
| High-state frames | 85 |
| Detection-to-high recall | 100.00% |
| State switches | 2 |
| Switches/minute | 10.070 |
| Mean target bitrate/bps | 2385417 |
| Mean actual packet bitrate/bps | 2528149 |

The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.
