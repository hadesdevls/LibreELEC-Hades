# (guest) A Python add-on's thread that shows and hides the subtitles without a pause, for the race
# checks of tools/regress/conc: each change reads the player's item (the playlist it plays from, for
# the announcement) while the player's thread may give that item another file.
#   RunScript(/storage/pay/sub.py,<seconds>,<tag>)   writes the number of changes to /storage/sv/sub-<tag>.txt
#   (as it goes; "<changes> done" at the end). It ends earlier when /storage/sv/stop-sub-<tag> exists.
import os
import sys
import time

import xbmc

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30
tag = sys.argv[2] if len(sys.argv) > 2 else 'x'


def done(changes, end=''):
    with open('/storage/sv/sub-%s.txt' % tag, 'w') as f:
        f.write('%d%s\n' % (changes, end))


player = xbmc.Player()
monitor = xbmc.Monitor()
end = time.time() + seconds
changes = 0
while time.time() < end and not monitor.abortRequested() and not os.path.exists('/storage/sv/stop-sub-%s' % tag):
    player.showSubtitles(changes % 2 == 0)
    changes += 1
    if changes % 200 == 0:
        done(changes)
    time.sleep(0.002)
done(changes, ' done')
