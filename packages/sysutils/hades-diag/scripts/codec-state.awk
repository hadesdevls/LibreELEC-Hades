# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
#
# Hades: what each node of an HD audio codec does, for the report (collect.sh): the PCM that it belongs to, the control
# of a pin, the stream and channel that a converter plays (stream=0: none), its digital control (Enabled, Non-Audio for
# what is not PCM), its power and what it is connected to, "*" the one in use. A sound that is lost shows here as a
# converter without its stream, an output that is off, a node that sleeps or a pin connected to another converter.
# input: /proc/asound/card*/codec#* (sound/hda/common/proc.c of the kernel); output: its lines, as they are, under the
# line of their node; nothing for a node without any of them
/^[^ ]/ { node = ""; list = 0 }
/^Codec: / { print; next }
/^(Node|State of AFG node) / { node = $0; next }
list && /^     / { print; next }
/^  (Device|Pin-ctls|Converter|Digital|IEC Coding Type|Power|Connection|In-driver Connection):/ {
  if (node != "") print node
  node = ""
  list = /Connection/
  print
}
