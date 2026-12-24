# NekoFPS benchmark report

- generated: 2026-12-23T08:36:56Z
- host: nyannyan
- os: Debian GNU/Linux 13 (trixie)
- kernel: 6.12.121+deb13-amd64
- cpu: Intel(R) Core(TM) i5-2520M CPU @ 2.50GHz
- gl driver: Mesa Intel(R) HD Graphics 3000 (SNB GT2)
- profiles: faithful, balanced, performance, extreme, workstation
- resolutions: 640x360, 854x480, 1280x720, 1366x768, 1920x1080
- runs per cell: 2, frames per run: 180, shaders: 10, contexts: 5

Values are medians across runs of the benchmark harness. `fps` is computed from
mean frame time, `1% low` from p99 frame time, and `correct` verifies a
centre-pixel read-back against the expected shader output.

| profile | resolution | fps | 1% low | mean ms | p50 ms | p95 ms | p99 ms | cpu ms | shader ms | ctx ms | rss KB | correct | runs |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- | ---: |
| faithful | 640x360 | 2969.81 | 260.40 | 0.362 | 0.219 | 1.311 | 3.922 | 0.0062 | 1.51 | 3.23 | 75196 | yes | 2/2 |
| faithful | 854x480 | 2251.03 | 283.44 | 0.444 | 0.280 | 2.295 | 3.528 | 0.0049 | 1.50 | 3.32 | 75198 | yes | 2/2 |
| faithful | 1280x720 | 1021.24 | 206.81 | 1.059 | 0.692 | 3.832 | 5.212 | 0.0092 | 1.36 | 3.61 | 75240 | yes | 2/2 |
| faithful | 1366x768 | 924.08 | 200.76 | 1.083 | 0.695 | 3.675 | 5.025 | 0.0100 | 1.78 | 4.42 | 75174 | yes | 2/2 |
| faithful | 1920x1080 | 634.54 | 239.02 | 1.576 | 1.090 | 4.074 | 4.184 | 0.0087 | 1.37 | 4.28 | 75278 | yes | 2/2 |
| balanced | 640x360 | 1234.50 | 170.21 | 0.819 | 0.390 | 4.962 | 5.875 | 0.0107 | 1.65 | 3.02 | 75442 | yes | 2/2 |
| balanced | 854x480 | 2815.51 | 275.53 | 0.357 | 0.248 | 0.705 | 3.629 | 0.0041 | 2.23 | 4.07 | 75348 | yes | 2/2 |
| balanced | 1280x720 | 1211.57 | 220.71 | 0.827 | 0.534 | 3.458 | 4.780 | 0.0066 | 1.74 | 3.92 | 75452 | yes | 2/2 |
| balanced | 1366x768 | 1126.22 | 256.51 | 0.888 | 0.602 | 3.557 | 3.905 | 0.0065 | 1.71 | 3.72 | 75462 | yes | 2/2 |
| balanced | 1920x1080 | 582.88 | 187.53 | 1.716 | 1.212 | 4.232 | 5.550 | 0.0115 | 2.16 | 4.64 | 75370 | yes | 2/2 |
| performance | 640x360 | 1664.64 | 173.09 | 0.666 | 0.356 | 2.983 | 5.785 | 0.0104 | 1.74 | 2.75 | 75342 | yes | 2/2 |
| performance | 854x480 | 1377.59 | 172.32 | 0.739 | 0.338 | 3.844 | 5.803 | 0.0086 | 2.05 | 3.62 | 75486 | yes | 2/2 |
| performance | 1280x720 | 1125.83 | 224.16 | 0.898 | 0.553 | 3.539 | 4.761 | 0.0066 | 1.61 | 3.79 | 75430 | yes | 2/2 |
| performance | 1366x768 | 1068.58 | 254.38 | 0.941 | 0.635 | 3.566 | 3.936 | 0.0089 | 1.61 | 3.95 | 75378 | yes | 2/2 |
| performance | 1920x1080 | 571.59 | 212.82 | 1.750 | 1.263 | 4.243 | 4.710 | 0.0119 | 2.21 | 5.10 | 75456 | yes | 2/2 |
| extreme | 640x360 | 1064.89 | 167.03 | 0.946 | 0.448 | 5.581 | 5.987 | 0.0126 | 1.67 | 2.98 | 75434 | yes | 2/2 |
| extreme | 854x480 | 1717.49 | 231.90 | 0.598 | 0.363 | 2.918 | 4.418 | 0.0075 | 2.05 | 3.51 | 75420 | yes | 2/2 |
| extreme | 1280x720 | 1317.96 | 259.90 | 0.759 | 0.526 | 2.808 | 3.848 | 0.0057 | 1.76 | 3.85 | 75482 | yes | 2/2 |
| extreme | 1366x768 | 1143.01 | 251.84 | 0.876 | 0.588 | 3.528 | 3.991 | 0.0065 | 1.79 | 3.82 | 75406 | yes | 2/2 |
| extreme | 1920x1080 | 580.26 | 198.30 | 1.724 | 1.236 | 4.115 | 5.224 | 0.0116 | 1.79 | 4.62 | 75412 | yes | 2/2 |
| workstation | 640x360 | 2295.07 | 224.14 | 0.643 | 0.334 | 3.122 | 4.819 | 0.0092 | 1.79 | 3.32 | 75398 | yes | 2/2 |
| workstation | 854x480 | 2132.03 | 266.93 | 0.473 | 0.299 | 2.319 | 3.769 | 0.0053 | 1.64 | 2.99 | 75464 | yes | 2/2 |
| workstation | 1280x720 | 1030.91 | 209.61 | 1.025 | 0.609 | 3.748 | 5.306 | 0.0092 | 1.69 | 4.17 | 75418 | yes | 2/2 |
| workstation | 1366x768 | 1065.02 | 185.14 | 0.942 | 0.611 | 3.567 | 5.402 | 0.0075 | 1.60 | 3.62 | 75448 | yes | 2/2 |
| workstation | 1920x1080 | 574.01 | 213.07 | 1.743 | 1.246 | 4.165 | 4.754 | 0.0113 | 1.82 | 4.27 | 75494 | yes | 2/2 |

Notes:
- Measured locally; numbers vary with CPU frequency scaling, desktop compositor and background load.
- `faithful` runs native GL 3.3 Core without the shim. The other profiles run GL 4.5 requests translated by libneko_gl45.so.
- HD Graphic 3000 is fill-rate bound at higher resolutions; 1920x1080 is expected to drop sharply versus 640x360.
- Single-frame p99 spikes at low frame counts can distort 1% low; use more frames for stability.
