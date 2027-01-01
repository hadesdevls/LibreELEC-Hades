# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# usage: validate_skin_mutants.py <Kodi tree> <work folder> <validate_skin.py>: every broken copy of the skin files
# must fail validate_skin.py (the other direction); the copies are made in the work folder, which is removed
import os, shutil, subprocess, sys

if len(sys.argv) < 4:
    sys.exit('usage: validate_skin_mutants.py <Kodi tree> <work folder> <validate_skin.py>')
SRC, TMP, VAL = [a if a.endswith('/') or a.endswith('.py') else a + '/' for a in sys.argv[1:4]]
FILES = ['addons/skin.estuary/xml/DialogPlayerProcessInfo.xml', 'addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml',
         'addons/skin.estuary/xml/Variables.xml', 'addons/skin.estuary/xml/Includes_Maps.xml',
         'addons/resource.language.en_gb/resources/strings.po',
         'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp', 'xbmc/windowing/gbm/WinSystem' + 'Gbm.cpp',
         'xbmc/dialogs/GUIDialogPlayerProcessInfo.cpp', 'xbmc/cores/VideoPlayer/DVDDemuxers/DoviL1Graph.cpp',
         'xbmc/utils/PlaybackWatch.cpp', 'xbmc/dialogs/HadesPanelActions.cpp',
         'xbmc/guilib/GUIHadesRoomControl.cpp', 'xbmc/utils/EngineNowText.cpp', 'xbmc/dialogs/GUIDialogHadesNext.cpp'] + \
        ['addons/skin.estuary/language/resource.language.%s/strings.po' % l for l in ('en_gb', 'es_es', 'es_ar', 'es_mx')]
# the variables of the skin of Hades, which has the same pages
HADES = os.path.join(os.path.dirname(os.path.abspath(VAL[:-1] if VAL.endswith('/') else VAL)),
                     '../../../packages/mediacenter/kodi-theme-Hades/overlay/xml/Variables.xml')
H = 'hades-variables.xml'


def fresh():
    if os.path.isdir(TMP):
        shutil.rmtree(TMP)
    for f in FILES:
        os.makedirs(os.path.dirname(TMP + f), exist_ok=True)
        shutil.copy(SRC + f, TMP + f)
    shutil.copy(HADES, TMP + H)


def edit(f, old, new, count=1):
    s = open(TMP + f, encoding='utf-8', newline='').read()
    if old not in s:
        sys.exit('mutant: %r not in %s' % (old[:50], f))
    open(TMP + f, 'w', encoding='utf-8', newline='').write(s.replace(old, new, count))


def run():
    r = subprocess.run([sys.executable, VAL, TMP], capture_output=True, text=True, env={**os.environ, 'HADES_SKIN_VARIABLES': TMP + H})
    return r.returncode, r.stdout


D = 'addons/skin.estuary/xml/DialogPlayerProcessInfo.xml'
I = 'addons/skin.estuary/xml/Includes_HadesPlayerInfo.xml'
V = 'addons/skin.estuary/xml/Variables.xml'
fresh()
rc, out = run()
print('unbroken copy: rc=%d %s' % (rc, out.strip().splitlines()[-1] if out.strip() else ''))
bad = 0 if rc == 0 else 1
mutants = [
    ('a file without its FEL layer told as a frame that waits for it',
     lambda: edit(V, 'fel_gone)">$LOCALIZE[67563]', 'fel_gone)">$ADDON[skin.estuary 52716]'),
     'Estuary does not explain a file without its FEL layer'),
    ('a decoded MEL with no residual counted as reconstructed',
     lambda: edit(V, 'MEL)">BL (MEL, $ADDON[skin.estuary 51962])', 'MEL)">BL + EL (MEL)'),
     "Estuary HadesDVLayersVar for 'MEL'"),
    ('MEL with a skipped layer counted as reconstructed',
     lambda: edit(V, 'MELSKIP)">BL (MEL, $ADDON[skin.estuary 51962])', 'MELSKIP)">BL + EL (FEL)'),
     "Estuary HadesDVLayersVar for 'MELSKIP'"),
    ('the full FEL gap label given a MEL explanation',
     lambda: edit(V, 'FELGAP)">BL (FEL, $ADDON[skin.estuary 51680])',
                     'FELGAP)">BL (FEL, $ADDON[skin.estuary 51962])'),
     "Estuary HadesDVLayersVar for 'FELGAP'"),
    ('the compact FEL gap label shown as complete',
     lambda: edit(V, 'FELGAP)">BL ($ADDON[skin.estuary 51861])', 'FELGAP)">BL + EL (FEL)'),
     "Estuary HadesDVLayersShortVar for 'FELGAP'"),
    ('the summary assumes a seek after any dropped residual',
     lambda: edit('addons/skin.estuary/language/resource.language.en_gb/strings.po',
                  'This frame shows the base picture without the extra detail from FEL.',
                  'The enhancement layer is catching up after a seek.'),
     'Estuary does not explain the missing FEL detail'),
    ('a fallback for empty and unknown layers claims a base layer',
     lambda: edit(V, 'layers),BL)">BL</value>', 'layers),BL)">BL</value><value>BL</value>'),
     "Estuary HadesDVLayersVar for 'unknown'"),
    ('no layer status on any page',
     lambda: edit(D, '$VAR[HadesDVLayersShortVar]', 'BL', 100),
     'Estuary does not show the layer status'),
    ('unrecognized interface reported as a missing mode',
     lambda: edit(V, 'hades.dv.reason),unread)">$ADDON[skin.estuary 61922]',
                     'hades.dv.reason),unread)">$ADDON[skin.estuary 51655]'),
     'Estuary assigns a mode to an unrecognized interface'),
    ('the version of the unrecognized block omitted',
     lambda: edit(V, 'hades.tv.dv),unread)">$ADDON[skin.estuary 61922]$INFO[Window(Home).Property(hades.tv.dvversion), (v,)]',
                     'hades.tv.dv),unread)">$ADDON[skin.estuary 61922]'),
     'Estuary omits the declaration or its block version'),
    ('the output button hidden for an unrecognized interface',
     lambda: edit(D, ' | String.IsEqual(Window(Home).Property(hades.dv.reason),unread)', '', -1),
     'Estuary hides the output button for an unrecognized interface'),
    ('the output button offered without a Dolby Vision source',
     lambda: edit(D, '!String.IsEmpty(Player.Process(videodvoutputchoice)) | [String.IsEqual(VideoPlayer.HdrType,dolbyvision)',
                     '!String.IsEmpty(Player.Process(videodvoutputchoice)) | String.IsEqual(Window(Home).Property(hades.dv.reason),unread) | [String.IsEqual(VideoPlayer.HdrType,dolbyvision)', -1),
     'Estuary shows the Dolby Vision button for unrelated video'),
    ('a string id that does not exist', lambda: edit(V, '$ADDON[skin.estuary 52700]', '$ADDON[skin.estuary 39999]')),
    ('a $LOCALIZE of an id of Estuary above 31999', lambda: edit(V, '$ADDON[skin.estuary 52700]', '$LOCALIZE[52700]')),
    ('a $LOCALIZE of an id of Estuary above 31999 in the dialog', lambda: edit(D, '$ADDON[skin.estuary 52741]', '$LOCALIZE[52741]')),
    ('a variable that does not exist', lambda: edit(D, '$VAR[HadesSumSubVar]', '$VAR[HadesSumNoSuchVar]')),
    ('a parameter that the include does not declare', lambda: edit(D, '<param name="name" value="$ADDON[skin.estuary 52741]"/>', '<param name="name" value="$ADDON[skin.estuary 52741]"/><param name="nonsense" value="1"/>')),
    ('a property that no one publishes', lambda: edit(D, 'hades.video.area', 'hades.video.nothing')),
    # (1.3: one that a publisher outside the window system no longer publishes)
    ('a property of the brightness graph that its reader no longer publishes',
     lambda: edit('xbmc/cores/VideoPlayer/DVDDemuxers/DoviL1Graph.cpp', '"hades.l1graph.peak"', '"hades.l1graph.top"', 2),
     'hades.l1graph.peak is read by the skin and published by no one'),
    ('the page the dialog opens on, no longer published',
     lambda: edit('xbmc/dialogs/GUIDialogPlayerProcessInfo.cpp', '"hades.info.open"', '"hades.info.opened"'),
     'hades.info.open is read by the skin and published by no one'),
    ('a value of the connection that no one publishes',
     lambda: edit('xbmc/utils/PlaybackWatch.cpp', '"hades.conn.takes"', '"hades.conn.taken"', 100),
     'hades.conn.takes is read by the skin and published by no one'),
    ('a flash key that is not lit', lambda: edit(D, '<param name="flash" value="dv.l1"/>', '<param name="flash" value="sys.cpu"/>')),
    ('a flash key that is not published', lambda: edit(D, '<param name="flash" value="dv.l1"/>', '<param name="flash" value="dv.l1nothing"/>')),
    ('a duplicate control id', lambda: edit(D, 'id="5559"', 'id="5558"')),
    ('a tab that does not set its page', lambda: edit(D, '<onfocus>SetProperty(PlayerInfoDialogFocus,5557,Home)</onfocus>', '')),
    ('a page without its group', lambda: edit(D, 'PlayerInfoDialogFocus),5559)</visible>', 'PlayerInfoDialogFocus),5599)</visible>')),
    ('a broken XML', lambda: edit(D, '</window>', '</windo>')),
    ('an include that does not exist', lambda: edit(D, '<include content="HadesPanelNote">', '<include content="HadesPanelNoNote">')),
    ('a Spanish string left out', lambda: edit('addons/skin.estuary/language/resource.language.es_es/strings.po', 'msgstr "Altavoces"', 'msgstr ""')),
    ('a Spanish string that writes vídeo for a Latin American one', lambda: edit('addons/skin.estuary/language/resource.language.es_mx/strings.po', 'msgstr "Bocinas"', 'msgstr "Bocinas del vídeo"')),
    ('English with a translation', lambda: edit('addons/skin.estuary/language/resource.language.en_gb/strings.po', 'msgid "Speakers"\nmsgstr ""', 'msgid "Speakers"\nmsgstr "x"')),
    ('a string that no file uses', lambda: edit(V, '$ADDON[skin.estuary 52811]', '$ADDON[skin.estuary 52810]')),
    # (issue #25: native Dolby Vision Low-Latency shown as TV-led; each must fail for that reason)
    ('the Output row without its line of Low-Latency', lambda: edit(V, '<value condition="String.IsEqual(Window(Home).Property(hades.dv.state),native) + String.IsEqual(Window(Home).Property(hades.dv.transport),lowlatency)">$ADDON[skin.estuary 52860]</value>', ''), 'Low-Latency $VAR[HadesOvDVOutVar] says'),
    ('the Signal row without its line of Low-Latency', lambda: edit(V, '<value condition="String.IsEqual(Window(Home).Property(hades.out.signal),dv) + String.IsEqual(Window(Home).Property(hades.dv.transport),lowlatency)">$ADDON[skin.estuary 52861]</value>', ''), 'Low-Latency $VAR[HadesOvSignalVar] says'),
    ('the Output row of Low-Latency given the text of Standard', lambda: edit(V, 'lowlatency)">$ADDON[skin.estuary 52860]</value>', 'lowlatency)">$ADDON[skin.estuary 52780]</value>'), 'Low-Latency $VAR[HadesOvDVOutVar] says'),
    # (issue #53: with music, the row Live bitrate said "Video 0.0 Mb/s")
    ('the video part of Live bitrate with music too', lambda: edit(D, '<param name="value" value="$VAR[HadesLiveBitrateVar]"/>', '<param name="value" value="$INFO[Player.Process(videolivebitrate),$LOCALIZE[291] ]$INFO[Player.Process(audiolivebitrate),  $LOCALIZE[292] ]"/>'), 'the row Live bitrate with music'),
    ('the video line of Live bitrate without its condition', lambda: edit(V, '<value condition="Player.HasVideo">$INFO[Player.Process(videolivebitrate)', '<value>$INFO[Player.Process(videolivebitrate)'), 'the row Live bitrate with music'),
    ('the row Live bitrate hidden with music', lambda: edit(D, 'value="!Player.HasVideo + !String.IsEmpty(Player.Process(audiolivebitrate))"/>', 'value="Player.HasVideo + !String.IsEmpty(Player.Process(audiolivebitrate))"/>'), 'the row Live bitrate with music: not shown'),
    ('the row Live bitrate with a video too', lambda: edit(D, 'value="!Player.HasVideo + !String.IsEmpty(Player.Process(audiolivebitrate))"/>', 'value="!String.IsEmpty(Player.Process(audiolivebitrate))"/>'), 'Estuary: the row Live bitrate is shown with a video'),
    ('the bitrate of the video of now without its row', lambda: edit(D, 'Property(hades.video.bitrate)', 'Property(hades.video.avgbitrate)', 100), 'Estuary: page 5557 does not show hades.video.bitrate'),
    ('the bitrate of the sound of now without its row', lambda: edit(D, 'Property(hades.audio.bitrate)', 'Property(hades.audio.rate)', 100), 'Estuary: page 5558 does not show hades.audio.bitrate'),
    ('the Output row of Standard without TV-led', lambda: edit(V, '<value condition="String.IsEqual(Window(Home).Property(hades.dv.state),native)">$ADDON[skin.estuary 52780]</value>', '<value condition="String.IsEqual(Window(Home).Property(hades.dv.state),native)">$ADDON[skin.estuary 52781]</value>'), 'the check of Low-Latency sees nothing'),
    # (the panel over Home: the codec of what a list has in focus, or nothing before the comma)
    ('the codec of what a list has in focus', lambda: edit(V, '<value>$VAR[HadesFilmCodecVar]$INFO', '<value>$VAR[VideoCodecVar]$INFO'), '$VAR[VideoCodecVar] asks ListItem.'),
    ('the codec of the subtitles over the video alone', lambda: edit(V, '$VAR[HadesFilmSubtitleCodecVar, (,)]', '$VAR[SubtitleCodecVar, (,)]', 2), '$VAR[SubtitleCodecVar] asks Window.IsActive(fullscreenvideo)'),
    ('the codec of what a list has in focus, in the skin of Hades', lambda: edit(H, '<value>$VAR[HadesFilmSoundCodecVar]</value>', '<value>$VAR[AudioCodecVar]</value>'), 'the skin of Hades: $VAR[AudioCodecVar] asks ListItem.'),
    ('the resolution of what a list has in focus, in the skin of Hades', lambda: edit(H, '$VAR[HadesFilmResolutionVar]', '$VAR[VideoResolutionTypeVar]', 2), 'the skin of Hades: $VAR[VideoResolutionTypeVar] asks'),
    ('the line of the film that begins with a comma', lambda: edit(V, 'VideoPlayer.VideoCodec)">$INFO[Window(Home).Property(hades.video.bitrate),, Mb/s]', 'VideoPlayer.VideoCodec)">$INFO[Window(Home).Property(hades.video.bitrate),$COMMA , Mb/s]'), 'begins with a comma'),
]
# (a mutant may name a text that its failure must have: it fails for that reason, not for another)
for name, fn, *reason in mutants:
    fresh()
    fn()
    rc, out = run()
    verdict = 'killed' if rc != 0 and all(r in out for r in reason) else 'SURVIVED'
    if verdict == 'SURVIVED':
        bad += 1
    print('mutant %-60s %s' % (name, verdict))
shutil.rmtree(TMP)
print('mutants that survived or an unbroken copy that failed: %d' % bad)
sys.exit(1 if bad else 0)
