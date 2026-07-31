# Rate-control verification

| Metric | Value |
|---|---:|
| Frames | 175 |
| Detected frames | 75 |
| High-state frames | 75 |
| Detection-to-high recall | 100.00% |
| State switches | 2 |
| Switches/minute | 17.241 |
| Mean target bitrate/bps | 2142857 |
| Mean actual packet bitrate/bps | 1746455 |

The target is a VBV window target, not an exact per-frame byte quota. Static content can undershoot when filler is disabled; GOP and forced keyframes can overshoot short windows.
