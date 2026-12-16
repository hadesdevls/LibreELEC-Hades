# (guest) A Python add-on's thread that reads the playlists the way add-ons do, for the race checks
# of tools/regress/conc: the labels of the next entries (xbmc.getInfoLabel(), xbmc.getInfoImage())
# and listings of playlistvideo:// and playlistmusic:// (xbmcvfs.listdir()).
#   RunScript(/storage/pay/loop.py,<seconds>,<tag>)   writes the number of rounds to /storage/sv/loop-<tag>.txt
#   (as it goes, so that a Kodi that dies meanwhile leaves what was done; "<rounds> done" at the end). It ends
#   earlier when /storage/sv/stop-loop-<tag> exists.
import os
import sys
import time

import xbmc
import xbmcvfs

seconds = float(sys.argv[1]) if len(sys.argv) > 1 else 30
tag = sys.argv[2] if len(sys.argv) > 2 else 'x'
labels = ['VideoPlayer.Offset(1).Title', 'VideoPlayer.Offset(1).Cover', 'VideoPlayer.Position(2).Title',
          'VideoPlayer.Offset(2).Art(thumb)', 'MusicPlayer.Offset(1).Title', 'MusicPlayer.Offset(1).Artist',
          'MusicPlayer.Offset(1).Cover', 'MusicPlayer.Position(2).Title', 'MusicPlayer.Position(3).Cover']


def done(rounds, end=''):
    with open('/storage/sv/loop-%s.txt' % tag, 'w') as f:
        f.write('%d%s\n' % (rounds, end))


monitor = xbmc.Monitor()
end = time.time() + seconds
rounds = 0
while time.time() < end and not monitor.abortRequested() and not os.path.exists('/storage/sv/stop-loop-%s' % tag):
    for label in labels:
        xbmc.getInfoLabel(label)
    xbmc.getInfoImage('VideoPlayer.Offset(1).Cover')
    xbmc.getInfoImage('MusicPlayer.Offset(1).Cover')
    xbmcvfs.listdir('playlistvideo://')
    xbmcvfs.listdir('playlistmusic://')
    rounds += 1
    if rounds % 20 == 0:
        done(rounds)
    if monitor.waitForAbort(0.01):
        break
done(rounds, ' done')
