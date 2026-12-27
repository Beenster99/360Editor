#!/usr/bin/env python3
"""Turns OpenOSV's D-Log M .cube (65 points a side) into src/color/dlogm.bin (33 points, 16 bits a value).

    python tools/make_log_table.py OpenOSV/luts/Rec709/DJI_Osmo_DLogM_to_Rec709_DJI_Look.cube src/color/dlogm.bin

Every second point of 65 is a point of 33, so nothing is blended.
"""
import sys
import numpy as np

rows = [line.split() for line in open(sys.argv[1]) if line[:1] in "0123456789"]
cube = np.array(rows, dtype=np.float64).reshape(65, 65, 65, 3)[::2, ::2, ::2]
(np.clip(cube, 0, 1) * 65535 + 0.5).astype("<u2").tofile(sys.argv[2])
