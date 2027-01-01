# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
#
# Hades: one graphics output in a line, for the report (collect.sh, "sound of the graphics outputs"): whether its driver
# sees something connected there, the name of that display, sound bar or AV receiver, whether it takes sound by its EDID
# and whether the output is on. The driver gives the sound of an output (its ELD) only while the output is on, so with
# one report it can be told apart whether a receiver that is not in the list of Kodi is on an output that is off, or is
# not seen by the driver at all.
# input: the bytes of its EDID in decimal, as "od -An -v -tu1" writes them (nothing where there is none); variables:
# output, status and enabled, as /sys/class/drm says them; output: one line
{ for (i = 1; i <= NF; i++) b[n++] = $i + 0 }
END {
  if (status != "connected") {
    print output ": the driver sees nothing connected" (status == "disconnected" ? "" : " (" (status == "" ? "it does not say" : status) ")")
    exit
  }
  # the name (the descriptor 0xFC of the base block), printable ASCII only
  for (d = 54; d <= 108 && name == ""; d += 18)
    if (n >= 128 && !b[d] && !b[d + 1] && b[d + 3] == 252)
      for (i = d + 5; i < d + 18 && b[i] != 10; i++) if (b[i] >= 32 && b[i] < 127) name = name sprintf("%c", b[i])
  sub(/ +$/, "", name)
  # sound: "basic audio" of a CTA-861 extension, or a sound format in it
  for (x = 128; x + 128 <= n; x += 128) {
    if (b[x] != 2) continue
    if (b[x + 1] >= 2 && int(b[x + 3] / 64) % 2) sound = 1
    for (i = 4; b[x + 1] >= 3 && i < b[x + 2] && i < 128; i += 1 + b[x + i] % 32)
      if (int(b[x + i] / 32) == 1 && b[x + i] % 32 >= 3) sound = 1
  }
  print output ": " (n < 128 ? "connected, without an EDID" : (name == "" ? "a display without a name" : name)) \
    (n < 128 ? "" : sound ? ", takes sound" : ", takes no sound by its EDID") ", " (enabled == "enabled" ? "on" : "off")
}
