# TrackCore 003.10 benchmark

Run `./Scripts/Benchmark-TrackCore.ps1` in x64 MSVC developer PowerShell. Windows 10.0.26300, Ryzen 7 5700X, standalone C++20 /O2 /EHsc /fp:precise /W4 /WX, single timing thread, no affinity or frequency lock. Other build work may compete for CPU. This is a standalone release-optimized measurement, not an Unreal timing.

Synthetic 20 m elements repeat straight, transition, arc, transition with alternating bend sign (peak 0.001/m), 1% grade and linear 0 to 50 mm cant. Random stations use MT19937 seed 310. Each query row uses 1,000 warm-up calls then 1,000 batches of 1,000. Build includes report and alignment destruction, with one warm-up and 100 single builds. Checksums including warm-up escape through printf. Clock, input indexing and status checks remain included. Quantiles describe batch averages, not individual latency. Timing never gates correctness.

Global scans the 200 km route for a foot on its first straight. Single and near use an on-curve clothoid foot with 9 and 20 m half-windows and check convergence within 1e-8 m. Reject limits plan distance to 1 m at 5 m offset. Ambiguous retains both equidistant hairpin candidates. These are end-to-end costs, without internal iteration or AABB hit counters.

Ordinary global C++ new/delete instrumentation counts requested payload, excluding allocator overhead, stack, aligned allocations and engine resources. Retained bytes exclude input descriptors and reports. Cache payload follows from two 40-byte knots per transition (0.02 rad budget usage, one panel), hence 400,000 bytes for 5,000 transitions. Allocation instrumentation adds overhead during builds.

## Results

Columns after the operation give mean, median, P95, P99 and maximum in ns/op, operations/s, allocation count and checksum.

```text
MSVC 194435230
Global recovery passed
horizontal/knot/profile/cant 144 40 48 32
50 elements 9763 bytes
lookup 70.13 68.80 84.00 119.00 302.80 14258237 0 2.449731e+07
build_release 16629.00 15000.00 23900.00 40900.00 45300.00 60136 9600 101000
500 elements 95155 bytes
lookup 94.64 89.60 115.50 146.10 688.90 10566379 0 2.494789e+08
build_release 185098.00 147350.00 275000.00 636300.00 659800.00 5403 78300 1010000
2500 elements 474738 bytes
lookup 130.16 130.90 166.20 242.40 370.80 7682799 0 1.249395e+09
build_release 1404538.00 1400450.00 2062400.00 2743900.00 3210800.00 712 379200 5050000
5000 elements 941930 bytes
lookup 146.11 148.00 195.20 285.90 467.70 6844112 0 2.499289e+09
build_release 2783387.00 2767550.00 3553100.00 3985000.00 5009200.00 359 754500 1.01e+07
10000 elements 1888902 bytes
lookup 155.54 152.20 196.90 249.60 595.00 6429028 0 4.99908e+09
build_release 5950508.00 6047150.00 7231700.00 8025200.00 9578300.00 168 1504900 2.02e+07
straight 491.76 504.20 559.80 669.10 936.30 2033509 0 9999160
clothoid 710.32 677.60 890.20 1585.90 5529.40 1407822 0 3.001913e+07
arc 558.02 533.80 817.40 1149.30 1417.40 1792064 0 5.003746e+07
cursor 664.18 623.20 964.00 1251.00 1753.40 1505618 0 9.996742e+10
sequential 671.10 649.60 950.30 1178.00 1541.90 1490084 0 9.996742e+10
random 913.27 891.45 1228.30 1450.30 2090.50 1094967 0 9.995903e+10
boundary 94.19 96.20 124.80 290.20 421.10 10616681 0 5e+09
profile 37.32 35.80 44.40 96.40 253.80 26797869 0 1e+09
cant 57.71 54.20 69.90 213.20 693.60 17327269 0 22731.19
left 657.91 654.45 892.10 1117.10 1591.00 1519961 0 9.996743e+10
right 656.05 651.80 877.70 1036.20 2040.10 1524273 0 9.996741e+10
distance 41.53 40.60 48.40 84.00 337.40 24081182 0 1.00005e+11
inverse 47.63 47.00 54.60 88.90 137.50 20994378 0 9.9995e+10
single 5505.32 5428.40 6474.50 7089.20 7952.50 181642 0 3.003e+07
near 5564.62 5294.10 6951.80 10022.80 28517.80 179707 0 3.003e+07
reject 64.02 59.00 95.50 118.20 132.00 15620485 0 0
ambiguous 924.33 811.55 1281.60 2236.40 7047.30 1081863 0 2.130447e+08
Stability passed
```

The supplemental run above used `quick` to omit the global timed loop while the full measurement ran separately. It validated station recovery to 1e-8 m at all 10,000 element midpoints. After timing, one serial and two concurrent passes with independent cursors returned equal checksums over 1 million sequential frames each, with inverse errors below 1e-9 m. This checks repeatability for this binary only. Outstanding payload returned to baseline after each size series. No ordinary new calls were observed during timed queries.

Against ARCHITECTURE section 11 the supplemental medians miss straight and arc (150 ns), clothoid (400 ns), random lookup (100 ns), and hinted projection (2 microseconds). Both distance conversions meet 200/500 ns on constant grade. Build including release meets 20 ms over 100 samples. One million builds were not timed. Record sizes meet 160/64/48 bytes for horizontal/profile/cant, but each knot exceeds 32 bytes by 8. Profile the frame and projection paths on an idle machine before changing algorithms.

## Full timing run
```text
MSVC 194435230
global 161988.18 148865.55 227812.50 290479.00 527583.50 6173 0 9509420
horizontal/knot/profile/cant 144 40 48 32
50 elements 9763 bytes
lookup 96.36 78.10 160.10 406.10 1063.20 10378213 0 2.449731e+07
build_release 24653.00 25100.00 35600.00 50900.00 81800.00 40563 9600 101000
500 elements 95155 bytes
lookup 119.92 105.60 187.30 421.60 1291.70 8339233 0 2.494789e+08
build_release 246142.00 236650.00 389800.00 574900.00 879200.00 4063 78300 1010000
2500 elements 474738 bytes
lookup 156.50 138.15 255.70 447.70 1529.30 6389956 0 1.249395e+09
build_release 1665530.00 1542750.00 2483100.00 4744100.00 6107100.00 600 379200 5050000
5000 elements 941930 bytes
lookup 131.22 135.20 154.00 183.40 206.20 7620668 0 2.499289e+09
build_release 2738528.00 2830200.00 3291600.00 3538600.00 3774200.00 365 754500 1.01e+07
10000 elements 1888902 bytes
lookup 151.93 152.70 179.80 238.20 346.70 6581779 0 4.99908e+09
build_release 11615396.00 8162000.00 31630000.00 50914500.00 72159200.00 86 1504900 2.02e+07
straight 595.13 533.50 802.90 1621.50 7746.20 1680316 0 9999160
clothoid 708.17 687.25 897.90 1154.20 2178.60 1412096 0 3.001913e+07
arc 531.92 534.75 615.70 879.90 2589.30 1879966 0 5.003746e+07
cursor 592.91 584.80 726.10 947.40 2197.80 1686599 0 9.996742e+10
sequential 650.46 652.10 775.10 957.40 1513.00 1537385 0 9.996742e+10
random 1029.08 959.75 1455.10 2312.80 3681.20 971739 0 9.995903e+10
boundary 96.21 102.20 118.40 156.10 362.20 10394373 0 5e+09
profile 37.52 36.60 43.90 54.80 158.80 26650889 0 1e+09
cant 55.98 52.90 65.90 100.60 1336.30 17863108 0 22731.19
left 644.06 652.55 723.80 818.00 1622.70 1552652 0 9.996743e+10
right 718.88 661.60 802.60 2364.90 11486.40 1391054 0 9.996741e+10
distance 39.94 41.10 45.60 55.90 143.40 25037556 0 1.00005e+11
inverse 47.44 47.20 53.70 66.50 135.10 21078769 0 9.9995e+10
single 5461.56 5304.10 6185.60 10597.40 29483.70 183098 0 3.003e+07
near 5548.27 5565.15 6075.90 6415.90 8520.80 180236 0 3.003e+07
reject 92.96 105.65 131.40 177.60 447.60 10757500 0 0
ambiguous 1002.63 1012.35 1211.80 1366.40 10889.30 997375 0 2.130447e+08
Stability passed
```

Global projection meets the 200 microsecond median target at 148.87 microseconds. P95 exceeds 200 microseconds. This first run preceded the added midpoint recovery check and allocation overflow guard. Timing loops were unchanged.

## Mixed projection follow-up

After QA review the benchmark also precomputes the 10,000 element midpoint positions and verifies every recovered station within 1e-8 m. This supplemental global_mixed row uses ten warm-up queries then 1,000 batches of ten. It does not replace the million-call global measurement. Same columns and units as above.

```
During shader compilation
global_mixed 276555.39 264335.00 369890.00 486740.00 794180.00 3616 0 1.000001e+09
After packaging and stopping the offscreen process
global_mixed 131666.43 124645.00 183160.00 220890.00 329460.00 7595 0 1.000001e+09
```

The mixed median crossed the 200 µs budget under load. In the post-cook quick rerun straight/arc/clothoid frames still took 348.1/352.5/480.4 ns, lookup 111.3 ns and hinted projection 4.552 µs (medians). These remain above target. Both reruns passed stability checks. Background activity was uncontrolled.
