# (guest) A Python add-on's thread that seeks the player without a pause, for the race checks of
# tools/regress/conc: a seek holds a copy of the player until the player's thread has taken it, or
# up to 100 ms after the player was told to stop, so that a player let go of meanwhile (a stop) can be
# last held by this thread.
# Seek checks IsPlaying first and stops taking the player just as it closes. Query the
# current subtitle too: this reads the track while a player exists, even as playback ends.
#   RunScript(/storage/pay/hold.py,<seconds>,<tag>)   writes the number of seeks to /storage/sv/hold-<tag>.txt
#   (as it goes; "<seeks> <subtitle reads> done" at the end). It ends earlier when /storage/sv/stop-hold-<tag> exists.
import os
import sys
import time

import xbmc

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30
tag = sys.argv[2] if len(sys.argv) > 2 else 'x'


def done(seeks, end=''):
    with open('/storage/sv/hold-%s.txt' % tag, 'w') as f:
        f.write('%d %d%s\n' % (seeks, reads, end))


player = xbmc.Player()
monitor = xbmc.Monitor()
end = time.time() + seconds
seeks = tries = reads = 0
playing = False
while time.time() < end and not monitor.abortRequested() and not os.path.exists('/storage/sv/stop-hold-%s' % tag):
    tries += 1
    try:
        player.seekTime(1.0 + 2.0 * (tries % 2))
        seeks += 1
        playing = True
    except Exception:
        if playing:
            playing = False
            # Keep reading across the transition, without a busy loop between files.
            for _ in range(500):
                player.getSubtitles()
                reads += 1
        else:
            time.sleep(0.002)  # (nothing plays)
    if tries % 200 == 0:
        done(seeks)
done(seeks, ' done')
