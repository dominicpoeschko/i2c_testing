# Engine feature matrix

Written by `scripts/matrix.py` from `engine-matrix.csv` - do not edit by hand. One row per combination
of the port's engine features (`src/matrix/Features.hpp`; mask bit n = feature n off, 0 = everything
on). Sizes in bytes; `engine` = symbols of `Kvasir::I2C`; cycles of `bus.turn()` per loop turn
(min = a turn with nothing to do) and its share of the core over the ~20 s window, on the Feather's
RP2350 (clk_sys in the MATRIX|start line).

`n` = runs of the image (`--repeat`); with n > 1 the cycle figures are means, `±` their standard
deviation. `layout`: flash as always, pad<n> the same code n bytes further on, ram a RAM-only image.
XIP miss = accesses not served by the XIP cache, ppm of all XIP accesses over the window.

| mask | variant | layout | off | .text | .data | .bss | engine flash | engine RAM | Bus RAM | pass/fail/skip | UB | n | turn min | turn mean | turn max | bus ppm | isr mean | XIP miss ppm | date |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | release_log | flash | - | 33328 | 1120 | 3488 | 22301 | 2865 | 3608 | 8/0/0 |  | 5 | 621 | 630 | 15394 | 636715 | 456 ± 0.5 | 41 | 2026-10-02 |
| 0 | sanitize | flash | - | 53636 | 1120 | 3496 | 33219 | 2865 | 3608 | 8/0/0 | 0 | 3 | 1307 | 1396 | 61788 | 534240 | 1990 ± 2.3 | 822 ± 5.8 | 2026-10-02 |
| 1 | sanitize | flash | switchable | 50844 | 1120 | 3496 | 31092 | 2865 | 3552 | 7/0/1 | 0 | 3 | 1074 | 1146 | 53383 | 490445 | 1768 ± 1.0 | 613 ± 2.1 | 2026-10-02 |
| 2 | sanitize | flash | presence | 52144 | 1120 | 3496 | 31902 | 2865 | 3048 | 7/0/1 | 0 | 3 | 1488 | 1848 ± 0.6 | 61430 | 532184 | 2252 ± 0.6 | 9342 ± 0.6 | 2026-10-02 |
| 3 | sanitize | flash | switchable+presence | 48884 | 1096 | 3508 | 29576 | 2856 | 3128 | 6/0/2 | 0 | 1 | 1139 | 1359 | 56675 | 503983 | 2125 |  | 2026-09-30 |
| 4 | sanitize | flash | inFlightNet | 53256 | 1120 | 3496 | 33014 | 2865 | 3552 | 8/0/0 | 0 | 3 | 1309 | 1395 | 60324 | 533665 | 1962 ± 0.6 | 808 ± 0.6 | 2026-10-02 |
| 5 | sanitize | flash | switchable+inFlightNet | 49772 | 1096 | 3508 | 30420 | 2856 | 3632 | 7/0/1 | 0 | 1 | 1166 | 1238 | 51477 | 464359 | 1924 |  | 2026-09-30 |
| 6 | sanitize | flash | presence+inFlightNet | 51244 | 1096 | 3508 | 31556 | 2856 | 3128 | 7/0/1 | 0 | 1 | 1477 | 1776 | 49625 | 561295 | 2214 |  | 2026-09-30 |
| 7 | sanitize | flash | switchable+presence+inFlightNet | 48396 | 1096 | 3508 | 29247 | 2856 | 3072 | 6/0/2 | 0 | 1 | 1146 | 1312 | 52318 | 498077 | 1685 |  | 2026-09-30 |
| 8 | sanitize | flash | timestamps | 53036 | 1120 | 3496 | 32726 | 2865 | 3472 | 7/0/1 | 0 | 3 | 1306 | 1384 ± 0.6 | 55054 | 534131 | 1400 ± 1.0 | 618 ± 6.4 | 2026-10-02 |
| 9 | sanitize | flash | switchable+timestamps | 49452 | 1096 | 3508 | 30208 | 2856 | 3552 | 6/0/2 | 0 | 1 | 1157 | 1233 | 50560 | 490271 | 1542 |  | 2026-09-30 |
| 10 | sanitize | flash | presence+timestamps | 50876 | 1096 | 3508 | 31052 | 2856 | 3048 | 6/0/2 | 0 | 1 | 1347 | 1597 | 51421 | 527735 | 1744 |  | 2026-09-30 |
| 11 | sanitize | flash | switchable+presence+timestamps | 47980 | 1096 | 3508 | 28785 | 2856 | 2992 | 5/0/3 | 0 | 1 | 1133 | 1294 | 47876 | 493487 | 1617 |  | 2026-09-30 |
| 12 | sanitize | flash | inFlightNet+timestamps | 51748 | 1096 | 3508 | 31960 | 2856 | 3552 | 7/0/1 | 0 | 1 | 1381 | 1502 | 52740 | 516558 | 1402 |  | 2026-09-30 |
| 13 | sanitize | flash | switchable+inFlightNet+timestamps | 49060 | 1096 | 3508 | 29887 | 2856 | 3496 | 6/0/2 | 0 | 1 | 1156 | 1220 | 46130 | 499007 | 1318 |  | 2026-09-30 |
| 14 | sanitize | flash | presence+inFlightNet+timestamps | 50436 | 1096 | 3508 | 30817 | 2856 | 2992 | 6/0/2 | 0 | 1 | 1357 | 1622 | 52586 | 524101 | 1466 |  | 2026-09-30 |
| 15 | sanitize | flash | switchable+presence+inFlightNet+timestamps | 47508 | 1096 | 3508 | 28498 | 2856 | 2936 | 5/0/3 | 0 | 1 | 1141 | 1286 | 45485 | 489350 | 1751 |  | 2026-09-30 |
| 16 | sanitize | flash | stats | 53164 | 1120 | 3496 | 32900 | 2865 | 3552 | 7/0/1 | 0 | 3 | 1307 | 1402 ± 0.6 | 54730 | 539556 | 1807 ± 0.6 | 777 ± 4.9 | 2026-10-02 |
| 17 | sanitize | flash | switchable+stats | 49628 | 1096 | 3508 | 30290 | 2856 | 3632 | 6/0/2 | 0 | 1 | 1155 | 1234 | 49119 | 502353 | 1688 |  | 2026-09-30 |
| 18 | sanitize | flash | presence+stats | 51124 | 1096 | 3508 | 31302 | 2856 | 3128 | 6/0/2 | 0 | 1 | 1335 | 1758 | 52290 | 551875 | 2354 |  | 2026-09-30 |
| 19 | sanitize | flash | switchable+presence+stats | 48316 | 1096 | 3508 | 29211 | 2856 | 3016 | 5/0/3 | 0 | 1 | 1141 | 1333 | 47971 | 501968 | 1720 |  | 2026-09-30 |
| 20 | sanitize | flash | inFlightNet+stats | 51924 | 1096 | 3508 | 32064 | 2856 | 3632 | 7/0/1 | 0 | 1 | 1383 | 1485 | 52983 | 536968 | 1748 |  | 2026-09-30 |
| 21 | sanitize | flash | switchable+inFlightNet+stats | 49204 | 1096 | 3508 | 29983 | 2856 | 3576 | 6/0/2 | 0 | 1 | 1163 | 1228 | 54639 | 494063 | 1710 |  | 2026-09-30 |
| 22 | sanitize | flash | presence+inFlightNet+stats | 50676 | 1096 | 3508 | 31063 | 2856 | 3072 | 6/0/2 | 0 | 1 | 1350 | 1554 | 54060 | 540617 | 1982 |  | 2026-09-30 |
| 23 | sanitize | flash | switchable+presence+inFlightNet+stats | 47836 | 1096 | 3508 | 28874 | 2856 | 2960 | 5/0/3 | 0 | 1 | 1139 | 1291 | 51342 | 492962 | 1724 |  | 2026-09-30 |
| 24 | sanitize | flash | timestamps+stats | 51628 | 1096 | 3508 | 31762 | 2856 | 3496 | 6/0/2 | 0 | 1 | 1369 | 1522 | 50291 | 532093 | 1972 |  | 2026-09-30 |
| 25 | sanitize | flash | switchable+timestamps+stats | 48836 | 1096 | 3508 | 29673 | 2856 | 3440 | 5/0/3 | 0 | 1 | 1172 | 1243 | 44840 | 508105 | 1472 |  | 2026-09-30 |
| 26 | sanitize | flash | presence+timestamps+stats | 50292 | 1096 | 3508 | 30611 | 2856 | 2936 | 5/0/3 | 0 | 1 | 1345 | 1632 | 57233 | 533104 | 1560 |  | 2026-09-30 |
| 27 | sanitize | flash | switchable+presence+timestamps+stats | 47428 | 1096 | 3508 | 28394 | 2856 | 2880 | 4/0/4 | 0 | 1 | 1140 | 1309 | 54300 | 495973 | 1668 |  | 2026-09-30 |
| 28 | sanitize | flash | inFlightNet+timestamps+stats | 51132 | 1096 | 3508 | 31439 | 2856 | 3440 | 6/0/2 | 0 | 1 | 1439 | 1551 | 51255 | 532015 | 1478 |  | 2026-09-30 |
| 29 | sanitize | flash | switchable+inFlightNet+timestamps+stats | 48412 | 1096 | 3508 | 29354 | 2856 | 3384 | 5/0/3 | 0 | 1 | 1160 | 1219 | 50145 | 495088 | 1207 |  | 2026-09-30 |
| 30 | sanitize | flash | presence+inFlightNet+timestamps+stats | 49868 | 1096 | 3508 | 30404 | 2856 | 2880 | 5/0/3 | 0 | 1 | 1481 | 1821 | 47788 | 537102 | 1644 |  | 2026-09-30 |
| 31 | sanitize | flash | switchable+presence+inFlightNet+timestamps+stats | 46948 | 1096 | 3508 | 28049 | 2856 | 2824 | 4/0/4 | 0 | 1 | 1141 | 1280 | 43878 | 488879 | 1405 |  | 2026-09-30 |
| 64 | sanitize | flash | runtimePeriod | 52884 | 1120 | 3496 | 32700 | 2865 | 3576 | 7/0/1 | 0 | 3 | 1308 | 1394 | 56043 | 532100 | 1615 ± 0.6 | 683 ± 2.9 | 2026-10-02 |
| 95 | sanitize | flash | switchable+presence+inFlightNet+timestamps+stats+runtimePeriod | 46132 | 1104 | 3508 | 27428 | 2861 | 2784 | 3/0/5 | 0 | 1 | 1129 | 1284 | 47449 | 490955 | 1322 |  | 2026-09-30 |
| 128 | sanitize | flash | faultBackoff | 53488 | 1120 | 3496 | 33119 | 2865 | 3552 | 8/0/0 | 0 | 3 | 1279 | 1379 ± 6.4 | 58882 | 521455 | 2160 ± 1.0 | 1228 ± 287.8 | 2026-10-02 |
| 256 | sanitize | flash | rest | 52116 | 1120 | 3496 | 31877 | 2865 | 3520 | 8/0/0 | 0 | 3 | 4873 ± 13.6 | 6763 ± 35.2 | 55768 | 841735 | 2181 ± 1.5 | 1994 ± 202.4 | 2026-10-02 |
| 479 | sanitize | flash | switchable+presence+inFlightNet+timestamps+stats+runtimePeriod+faultBackoff+rest | 45212 | 1120 | 3496 | 26311 | 2865 | 2480 | 3/0/5 | 0 | 3 | 4198 ± 42.3 | 6508 ± 0.6 | 47915 | 806553 | 1373 ± 0.6 | 3615 ± 1.5 | 2026-10-02 |
| 0 | sanitize | pad0 | - | 53640 | 1120 | 3496 | 33219 | 2865 | 3608 | 8/0/0 | 0 | 5 | 1307 | 1401 ± 11.1 | 66711 | 532648 | 1990 ± 4.6 | 1096 ± 622.4 | 2026-10-02 |
| 0 | sanitize | pad1024 | - | 54668 | 1120 | 3496 | 33219 | 2865 | 3608 | 8/0/0 | 0 | 5 | 1307 | 1401 ± 11.2 | 62293 | 533807 | 1990 ± 4.0 | 1093 ± 623.9 | 2026-10-02 |
| 0 | sanitize | pad256 | - | 53900 | 1120 | 3496 | 33219 | 2865 | 3608 | 8/0/0 | 0 | 5 | 1307 | 1401 ± 11.1 | 60031 | 532636 | 1991 ± 3.4 | 1096 ± 622.4 | 2026-10-02 |
| 0 | sanitize | pad4096 | - | 57740 | 1120 | 3496 | 33219 | 2865 | 3608 | 8/0/0 | 0 | 5 | 1307 | 1406 ± 13.7 | 64096 | 529460 | 1989 ± 3.1 | 1373 ± 764.4 | 2026-10-02 |
| 0 | sanitize | pad64 | - | 53704 | 1120 | 3496 | 33219 | 2865 | 3608 | 8/0/0 | 0 | 5 | 1307 | 1396 ± 0.5 | 65783 | 534675 | 1992 ± 1.1 | 821 ± 5.6 | 2026-10-02 |
| 0 | sanitize | ram | - | 53608 | 1108 | 3496 | 47 | 36037 | 3608 | 8/0/0 | 0 | 5 | 1307 | 1347 ± 0.4 | 22918 | 528198 | 1088 | 0 | 2026-10-02 |
| 1 | sanitize | ram | switchable | 50816 | 1108 | 3496 | 42 | 33915 | 3552 | 7/0/1 | 0 | 3 | 1074 | 1110 ± 0.6 | 25105 | 483511 | 1079 | 0 | 2026-10-02 |
| 2 | sanitize | ram | presence | 52116 | 1108 | 3496 | 44 | 34723 | 3048 | 7/0/1 | 0 | 3 | 1298 | 1390 | 21851 | 513014 | 1181 | 0 | 2026-10-02 |
| 4 | sanitize | ram | inFlightNet | 53228 | 1108 | 3496 | 46 | 35833 | 3552 | 8/0/0 | 0 | 3 | 1309 | 1343 | 24009 | 529228 | 1088 | 0 | 2026-10-02 |
| 8 | sanitize | ram | timestamps | 53008 | 1108 | 3496 | 46 | 35545 | 3472 | 7/0/1 | 0 | 3 | 1304 | 1343 | 21628 | 522162 | 904 | 0 | 2026-10-02 |
| 16 | sanitize | ram | stats | 53136 | 1108 | 3496 | 46 | 35719 | 3552 | 7/0/1 | 0 | 3 | 1303 | 1342 ± 0.6 | 21944 | 532077 | 1077 ± 0.6 | 0 | 2026-10-02 |
| 64 | sanitize | ram | runtimePeriod | 52856 | 1108 | 3496 | 46 | 35519 | 3576 | 7/0/1 | 0 | 3 | 1309 | 1349 ± 0.6 | 22083 | 526240 | 1085 ± 0.6 | 0 | 2026-10-02 |
| 128 | sanitize | ram | faultBackoff | 53460 | 1108 | 3496 | 47 | 35937 | 3552 | 8/0/0 | 0 | 3 | 1279 | 1318 ± 0.6 | 24361 | 523244 | 1085 ± 0.6 | 0 | 2026-10-02 |
| 256 | sanitize | ram | rest | 52088 | 1108 | 3496 | 47 | 34695 | 3520 | 8/0/0 | 0 | 3 | 3972 | 6231 | 26059 | 840125 | 1087 | 0 | 2026-10-02 |
| 479 | sanitize | ram | switchable+presence+inFlightNet+timestamps+stats+runtimePeriod+faultBackoff+rest | 45184 | 1108 | 3496 | 35 | 29141 | 2480 | 3/0/5 | 0 | 3 | 3916 | 5717 | 24440 | 813865 | 986 | 0 | 2026-10-02 |

Feature bits: 0 `switchable`, 1 `presence`, 2 `inFlightNet`, 3 `timestamps`, 4 `stats`, 5 `answers`, 6 `runtimePeriod`, 7 `faultBackoff`, 8 `rest`
