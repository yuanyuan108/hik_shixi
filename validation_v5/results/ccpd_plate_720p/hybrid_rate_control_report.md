# Rate-control verification

| Metric | Value |
|---|---:|
| Frames | 250 |
| Detected frames | 220 |
| High-state frames | 220 |
| Detection-to-high recall | 100.00% |
| State switches | 23 |
| Switches/minute | 138.554 |
| Mean target bitrate/bps | 2820000 |
| Mean actual packet bitrate/bps | 2794692 |

The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.
