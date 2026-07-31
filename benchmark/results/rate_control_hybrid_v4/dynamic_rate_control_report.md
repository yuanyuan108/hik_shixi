# Rate-control verification

| Metric | Value |
|---|---:|
| Frames | 175 |
| Detected frames | 75 |
| High-state frames | 88 |
| Detection-to-high recall | 98.67% |
| State switches | 2 |
| Switches/minute | 17.241 |
| Mean target bitrate/bps | 2254286 |
| Mean actual packet bitrate/bps | 1968105 |

The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.
