#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-hades-web.sh: the page for a phone, on Kodi's side (xbmc/network/hadesweb), built with the address and undefined
# behaviour sanitizers against the OpenSSL of the image:
#   core      the key agreement, the handshakes, the orders, the table of what each permission may do in each window
#             (every window of WindowIDs.h has to be in it), the end of a permission, the file of the phones, the keys
#             for home automation, the hours of the moments, what is undone, and the settings that a phone may change
#             (every one of Hades in system/settings/settings.xml has to be in it, or said why not:
#             tests/core_test.cpp); and the places of Kodi where what has no window is refused (tests/guards_check.py)
#   contract  docs/phone-protocol.md, what somebody who writes a client goes by: its tables are those of the source, and no
#             order of 3.0 is another one now (tests/contract_check.py)
#   json      what comes in as JSON, and what the phones are told, with Kodi's own reader and writer: how deep, how long,
#             names that are not text (tests/json_test.cpp)
#   trial     the values that are only tried in the film that plays, and how they are kept: Kodi's own functions, with
#             the files and the player of ../kodi-host/profiles/filmfiles_test.cpp (tests/trial_test.inc)
#   numbers   what the video analyser gives a phone: its graphs as numbers and the picture, small (tests/numbers_test.cpp)
#   sound     the correction of the room, with the files that a phone brings, and the speakers: WebRoom.cpp and
#             WebSpeakers.cpp over Kodi's own sound engine (tests/sound_test.cpp), also with texts and files made to do
#             harm. It needs the FFmpeg of lib/regress.sh
#   channel   Kodi's service on its local socket against phones of another reading of the protocol, written with
#             python3-cryptography (tests/phone.py): letting one in and all that has to go wrong with it, orders, what
#             is played back or changed, a phone taken off (tests/channel_test.py)
#   fuzz      packets of real phones, changed, cut, mixed and twice, and noise (tests/fuzz_test.cpp)
#   remote    Kodi's own remote control (JSON-RPC), which the page does not use but is in the same house: its servers, as
#             they are, against programs, browsers with a page of Kodi, and browsers with a page of another site: what is
#             carried out, and what is read of what is not JSON, or does not end (tests/remote_test.py)
#   wire      what nobody would send, to those servers and (in the stage of the porter) to the porter: good requests that are
#             changed, cut, mixed, in any pieces and left half way (tests/wire_test.py)
#   readers   the files that a phone may send, read by Hades: calibrations, filters of the equalizer, profiles of the
#             picture and names: good ones, ones cut short, ones changed at random (tests/readers_test.cpp)
#   subtitles the same for subtitles, with Kodi's own readers, that run on the thread of the player: none of them may
#             end it or keep it waiting (tests/subtitles_test.cpp)
#   impostor  what Hades asks of a projector, against something else at its address that says whatever it likes: changed,
#             cut, late, without an end (tests/impostor_test.cpp)
#   porter    the program that answers the browsers (packages/mediacenter/hades-web) in a network of its own, between
#             Kodi's service and phones: who is answered, what is served, packed or not, the limits (tests/porter_test.py);
#             with the sanitizers, and as the product, with its filter
#   confine   what that program could still do if somebody took it over: nothing (tests/confine_test.py); and the same of
#             who answers the phones while Kodi does not (tests/rescue_confine_test.py)
#   page      the files of the page: its texts in every language, nothing that its own policy would refuse or that makes
#             a page out of a text (tests/page/page_check.py); its library, made of its author's files
#             (tests/page/noble_check.py); what it says of the signal, word by word as the TV does, and what it may
#             ask for, as Kodi has it (signal_words.py, page_check.py)
#   client    a client of docs/phone-protocol.md, as an app would be (tests/client.py): it finds Hades by its announcement,
#             is let in, takes the files of the page with their SHA-256, is not taken in by who lies in the network, comes
#             back after a silence and knows when it was taken off (tests/client_test.py)
#   far       leaves in $REGRESS_WORK/hades-web/far what tests/page/page_test.mjs needs to use the page in a browser,
#             which the bench does not have (below)
#   rescue    who answers the phones while Kodi does not (xbmc/network/hadesweb/rescue), with the phones that Kodi let
#             in: that it does what is in its list and nothing else, and the script that does it to the system, with
#             stand-ins of the programs of the system (tests/rescue_test.py); with the sanitizers, and with its filter
#   key       the key with which one phone that nobody let in gets to it: how the init takes it from the boot partition, who
#             counts its time, and who answers that phone (tests/key_test.py); the same two ways
#   units     the units of systemd: systemd-analyze reads them without a word, and what they leave open
# and each with the mutants of mutants.py, which must fail.
# usage: run-hades-web.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh; REGRESS_LE_BUILD: OpenSSL)
# Nothing of it listens in a network. Writes only under $REGRESS_WORK/hades-web.
#
# Not a stage: the page in a browser, against the porter and Kodi's service that the stage far left built, from any
# machine with Node.js 22 or later and Edge, Chrome or Chromium that can start a command here:
#   node tests/page/crypto_test.mjs <noble.js>        (its functions with the vectors of the documents,
#   node tests/page/openssl_test.mjs <noble.js>        and against OpenSSL: noble.js is in .../hades-web/far/page)
#   node tests/page/page_test.mjs <browser> <folder for its pictures> [mutants] [<name>...] -- <command that runs here>
#     unshare -rn python3 -B <this folder>/tests/page/far.py $REGRESS_WORK/hades-web/far
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
: "${REGRESS_KODI_GIT:?set REGRESS_KODI_GIT}" "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD}"
rg_init hades-web
. "$RG_LIB/each.sh"
K=$RG_W/kodi
S=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr
ROUNDS=${REGRESS_WEB_ROUNDS:-200000}
H=xbmc/network/hadesweb
SUBTITLES=xbmc/cores/VideoPlayer/DVDSubtitles

# Kodi's side at the ref, and OpenSSL's headers alone (not the others of the sysroot)
prepare() {
  rg_fresh "$K" "$RG_W/ssl"
  # shellcheck disable=SC2046
  git -C "$REGRESS_KODI_GIT" archive "$REGRESS_KODI_REF" $H xbmc/guilib/WindowIDs.h system/settings/settings.xml \
    xbmc/settings/{Settings,HadesSafeSignal}.h xbmc/settings/DisplaySettings.cpp xbmc/windowing/gbm/WinSystemGbm.cpp \
    xbmc/cores/AudioEngine/Utils xbmc/platform/posix/utils/FileHandle.h xbmc/utils/ScopeGuard.h xbmc/utils/Variant.{h,cpp} \
    xbmc/settings/Hades{Room,Speakers}.h xbmc/windowing/ScreenShape.h xbmc/video/HadesSceneLoop.h \
    system/hades/HadesIncludes.xml addons/skin.estuary/language addons/resource.language.en_gb system/language-overlay \
    xbmc/cores/VideoPlayer/VideoRenderers/HadesScopes{,Draw,Numbers,Frames,Room}.h xbmc/utils/LimitedRange.h \
    xbmc/utils/{Variant,JSONVariantParser,JSONVariantWriter}.{cpp,h} xbmc/interfaces/json-rpc xbmc/interfaces/IAnnouncer.h \
    xbmc/network/{TCPServer,WebServer}.{cpp,h} xbmc/network/{websocket,httprequesthandler} \
    xbmc/utils/{HttpParser,HttpResponse,HttpRangeUtils,Base64,Digest}.{cpp,h} xbmc/utils/{LogPrivacy,LogAddress,EndianSwap}.h \
    $(git -C "$REGRESS_KODI_GIT" ls-tree --name-only "$REGRESS_KODI_REF" xbmc/network/ | grep '/WebOrigin\.\|/Projector') \
    tools/dvbridge/dvbridge_{lut,clf}.{c,h} xbmc/windowing/gbm/DisplayLutMatrix.h xbmc/settings/HadesProfiles{,File}.h \
    xbmc/cores/AudioEngine/Utils/{AEPeqDesign.cpp,AEPeqImport.cpp,AEPeqImport.h} \
    $SUBTITLES xbmc/cores/VideoPlayer/Interface/TimingConstants.h xbmc/utils/Map.h \
    xbmc/utils/{RegExp,HTMLUtil,CSSUtils,CharArrayParser,Utf8Utils,ColorUtils}.{cpp,h} \
    $($RG_PY "$HERE/tests/guards_check.py" - files) $($RG_PY "$HERE/tests/trial_gen.py" files) | tar -x -C "$K" &&
    cp -r "$S/include/openssl" "$S/include/nlohmann" "$RG_W/ssl/" && cp "$S/lib/libcrypto.a" "$RG_W/ssl/"
}

# build <tree> <out> <test>...: the objects of a tree and the programs of the tests
build() {
  local T=$1 O=$2 f t
  shift 2
  mkdir -p "$O"
  local F="-std=c++20 -g -O1 -Wall -Wextra -Wshadow -Wno-maybe-uninitialized -DHAS_OPTICAL_DRIVE=1 -I$T/xbmc -I$RG_W/ssl
           -I$T/xbmc/cores/VideoPlayer/VideoRenderers
           -fsanitize=address,undefined -fno-sanitize-recover=undefined"
  local alone= more=
  # (these are not of the channel: they need nothing of it)
  [[ "$*" = trial_test || "$*" = numbers_test || "$*" = json_test || "$*" = impostor_test ]] && alone=1
  # (Kodi's own: their warnings are not ours to read)
  case "$*" in wire_test) build_remote "$T" "$O" "$F"; return ;; remote_test | readers_test | subtitles_test) "build_${1%_test}" "$T" "$O" "$F"; return ;; esac
  if [ "$*" = json_test ]; then
    more="$O/Variant.o $O/JSONVariantParser.o $O/JSONVariantWriter.o"
    # shellcheck disable=SC2086
    printf '%s\n' Variant JSONVariantParser JSONVariantWriter |
      xargs -P "$RG_JOBS" -I{} g++ $F -DNDEBUG -w -c "$T/xbmc/utils/{}.cpp" -o "$O/{}.o" || return 1
  fi
  if [ "$*" = impostor_test ]; then
    more="$O/ProjectorLink.o $O/ProjectorPanel.o"
    # shellcheck disable=SC2086
    printf '%s\n' ProjectorLink ProjectorPanel | xargs -P "$RG_JOBS" -I{} g++ $F -c "$T/xbmc/network/{}.cpp" -o "$O/{}.o" || return 1
  fi
  [ "$*" = trial_test ] && { $RG_PY "$HERE/tests/trial_gen.py" "$T" "$O/trial_test.cpp" || return 1; }
  [ "$*" = sound_test ] && { build_sound "$T" "$O"; return; }
  # shellcheck disable=SC2086
  {
    [ $alone ] || for f in Noise Phones Channel Service Live; do echo "$T/$H/$f.cpp $O/$f.o"; done
    for t in "$@"; do [ -f "$O/$t.cpp" ] && echo "$O/$t.cpp $O/$t.o" || echo "$HERE/tests/$t.cpp $O/$t.o"; done
  } | xargs -P "$RG_JOBS" -n 2 sh -c 'g++ '"$(echo $F)"' -c "$0" -o "$1"' || return 1
  for t in "$@"; do
    # shellcheck disable=SC2086
    if [ $alone ]; then g++ $F "$O/$t.o" $more -o "$O/$t"; else
      g++ $F "$O/$t.o" "$O"/{Noise,Phones,Channel,Service,Live}.o "$RG_W/ssl/libcrypto.a" -o "$O/$t"; fi || return 1
  done
}

# The room and the speakers: the parts of the page over the sound engine, which is built once with the test (no mutant is
# of them: those of the engine are in ../kodi-host, cefix-ae)
build_sound() {
  local T=$1 O=$2 E=$RG_W/sound-engine U=xbmc/cores/AudioEngine/Utils FF f
  FF=$(rg_ff_bridge) || return 1
  local F="-std=c++20 -g -O1 -Wall -Wextra -Wshadow -Wno-unused-parameter -DNDEBUG -DHAVE_SSE=1 -DTARGET_POSIX -DTARGET_LINUX
           -fsanitize=address,undefined -fno-sanitize-recover=undefined -isystem $FF/include -I$RG_W/ssl"
  if [ "$T" = "$K" ]; then
    rg_fresh "$E"
    # shellcheck disable=SC2086
    for f in xbmc/utils/Variant $H/Noise $H/Phones \
      $U/AE{RoomFile,RoomDesign,RoomConvolver,RoomProcessor,Speakers,PeqDesign,PeqImport,PeqProcessor,ChannelInfo,PcmFile}; do
      echo "$T/$f.cpp $E/${f##*/}.o"
    done | xargs -P "$RG_JOBS" -n 2 sh -c 'g++ '"$(echo $F -I"$T"/xbmc -I"$T"/xbmc/platform/posix)"' -c "$0" -o "$1"' &&
      g++ $F -I"$HERE/tests/sound" -I"$T/$H" -I"$T/xbmc" -c "$HERE/tests/sound_test.cpp" -o "$E/sound_test.o" || return 1
  fi
  # shellcheck disable=SC2086
  for f in WebRoom WebSpeakers; do
    echo "$T/$H/$f.cpp $O/$f.o"
  done | xargs -P "$RG_JOBS" -n 2 sh -c 'g++ '"$(echo $F -I"$HERE"/tests/sound -I"$T/$H" -I"$T"/xbmc)"' -c "$0" -o "$1"' || return 1
  # shellcheck disable=SC2086
  g++ $F "$O"/{WebRoom,WebSpeakers}.o "$E"/*.o "$FF"/lib/lib{swresample,avutil}.a "$RG_W/ssl/libcrypto.a" -lm -lpthread -o "$O/sound_test"
}

# build_remote <tree> <out> <flags>: Kodi's servers of JSON-RPC, with the library of the web server of the recipe
REMOTE="ServiceBroker XBDateTime CompileInfo URL Util PlatformDefs StringUtils filesystem/File interfaces/AnnouncementManager
        interfaces/json-rpc/JSONRPC interfaces/json-rpc/JSONServiceDescription messaging/ApplicationMessenger network/Network
        settings/AdvancedSettings settings/Settings settings/SettingsComponent threads/CriticalSection threads/Event threads/Thread
        utils/FileUtils utils/Mime utils/StringUtils utils/URIUtils utils/log utils/logtypes"
REMOTE_OF_KODI="network/TCPServer network/WebServer network/WebOrigin network/websocket/WebSocket network/websocket/WebSocketManager
        network/websocket/WebSocketV8 network/websocket/WebSocketV13 network/httprequesthandler/HTTPJsonRpcHandler
        network/httprequesthandler/HTTPRequestHandlerUtils network/httprequesthandler/IHTTPRequestHandler
        utils/HttpParser utils/HttpResponse utils/HttpRangeUtils utils/Base64 utils/Digest
        utils/Variant utils/JSONVariantParser utils/JSONVariantWriter"
build_remote() {
  local T=$1 O=$2 F=$3 f
  mkdir -p "$O/stand-ins"
  for f in $REMOTE; do
    mkdir -p "$O/stand-ins/$(dirname "$f")"
    echo '#include "remote_stand_ins.h"' > "$O/stand-ins/$f.h"
  done
  F="-I$O/stand-ins -I$HERE/tests $F -I$MHD-full/src/include -DTARGET_LINUX -DTARGET_POSIX -DHAS_WEB_SERVER"
  # shellcheck disable=SC2086
  {
    for f in $REMOTE_OF_KODI; do [ -f "$T/xbmc/$f.cpp" ] && echo "-w $T/xbmc/$f.cpp $O/$(basename "$f").o"; done
    echo "-w $HERE/tests/remote_test.cpp $O/remote_test.o"
  } | xargs -P "$RG_JOBS" -n 3 sh -c 'g++ '"$(echo $F)"' "$0" -c "$1" -o "$2"' &&
    g++ $F "$O"/*.o "$MHD-full/src/microhttpd/.libs/libmicrohttpd.a" "$RG_W/ssl/libcrypto.a" -lpthread -o "$O/remote_test"
}

# build_readers <tree> <out> <flags>: Hades' own, with libplacebo's headers (what it would draw, the test keeps)
build_readers() {
  local T=$1 O=$2 F="$3 -fsanitize=float-cast-overflow -I$HERE/tests -I$T/tools/dvbridge" f
  mkdir -p "$O/pl" && cp -r "$S/include/libplacebo" "$O/pl/" || return 1
  # shellcheck disable=SC2086
  gcc ${F/-std=c++20/-std=gnu17} -Wno-format-truncation -I"$O/pl" -c "$T/tools/dvbridge/dvbridge_lut.c" -o "$O/dvbridge_lut.o" &&
    gcc ${F/-std=c++20/-std=gnu17} -I"$O/pl" -c "$T/tools/dvbridge/dvbridge_clf.c" -o "$O/dvbridge_clf.o" &&
    for f in "$T"/xbmc/cores/AudioEngine/Utils/AEPeq{Design,Import}.cpp "$HERE/tests/readers_test.cpp"; do echo "$f $O/$(basename "$f" .cpp).o"; done |
    xargs -P "$RG_JOBS" -n 2 sh -c 'g++ '"$(echo $F)"' -I'"$O"'/pl -c "$0" -o "$1"' && g++ $F "$O"/*.o -o "$O/readers_test"
}

# build_subtitles <tree> <out> <flags>: Kodi's readers of subtitles, without libass. A number of too many digits goes
# round in some of the old ones, which gives a wrong time and no more: the sanitizer does not stop there
SUBTITLES_ASK="ServiceBroker DVDStreamInfo DVDCodecs/Overlay/DVDOverlay DVDCodecs/Overlay/DVDOverlaySSA filesystem/SpecialProtocol
        guilib/GUIColorManager settings/SettingsComponent settings/SubtitlesSettings utils/CharsetConverter utils/StringUtils
        utils/URIUtils utils/log"
build_subtitles() {
  local T=$1 O=$2 F=$3 f
  mkdir -p "$O/stand-ins"
  for f in $SUBTITLES_ASK; do
    mkdir -p "$O/stand-ins/$(dirname "$f")"
    echo '#include "subtitles_stand_ins.h"' > "$O/stand-ins/$f.h"
  done
  mkdir -p "$T/xbmc/cores/VideoPlayer/DVDCodecs/Overlay"
  echo '#include "subtitles_stand_ins.h"' | tee "$T/$SUBTITLES/DVDSubtitlesLibass.h" "$T"/xbmc/cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlay{,SSA}.h > /dev/null
  F="-I$O/stand-ins -I$O/stand-ins/utils -I$HERE/tests -I$PCRE2/src $F -fno-sanitize=signed-integer-overflow -I$T/xbmc/cores/VideoPlayer"
  # shellcheck disable=SC2086
  {
    for f in DVDFactorySubtitle DVDSubtitleLineCollection DVDSubtitleParser{MicroDVD,MPL2,Sami,Subrip,Vplayer} DVDSubtitleTag{MicroDVD,Sami} \
      SubtitleParserWebVTT webvtt/WebVTTHandler; do echo "$T/$SUBTITLES/$f.cpp $O/$(basename $f).o"; done
    for f in RegExp HTMLUtil CSSUtils CharArrayParser Utf8Utils ColorUtils; do echo "$T/xbmc/utils/$f.cpp $O/$f.o"; done
    echo "$HERE/tests/subtitles_test.cpp $O/subtitles_test.o"
  } | xargs -P "$RG_JOBS" -n 2 sh -c 'g++ '"$(echo $F)"' -w -c "$0" -o "$1"' && g++ $F "$O"/*.o "$PCRE2/.libs/libpcre2-8.a" -o "$O/subtitles_test"
}

# one <test> <built folder> <tree>: runs it
one() {
  case $1 in
    core) python3 "$HERE/tests/settings_table.py" "$3" > "$2/settings" &&
      "$2/core_test" "$3/xbmc/guilib/WindowIDs.h" "$2/settings" ;;
    channel) rg_fresh "$2/run" && unshare -rn python3 -B "$HERE/tests/channel_test.py" "$2/phone_stand_in" "$2/run" ;;
    fuzz) "$2/fuzz_test" "$ROUNDS" ;;
    json) "$2/json_test" $((ROUNDS / 5)) 1 "$3"/xbmc/interfaces/json-rpc/schema/*.json ;;
    trial | sound) "$2/$1_test" ;;
    numbers) "$2/numbers_test" "$HERE/tests/page" ;;
    readers) "$2/readers_test" $((ROUNDS / 20)) ;;
    impostor) unshare -rn sh -c 'ip link set lo up; exec "$@"' - "$2/impostor_test" $((ROUNDS / 1000)) ;;
    subtitles) "$2/subtitles_test" $((ROUNDS / 50)) ;;
    remote) unshare -rn python3 -B "$HERE/tests/remote_test.py" "$2/remote_test" ;;
    wire) unshare -rn python3 -B "$HERE/tests/wire_test.py" "$2/remote_test" $((ROUNDS / 20)) ;;
  esac
}
program() { case $1 in core) echo core_test ;; channel) echo phone_stand_in ;; fuzz) echo fuzz_test ;; *) echo "$1_test" ;; esac; }

# check <test>: on the tree under test, and on each mutant
check() {
  local t=$1 L m O own v
  prepare || { rg_item "$t" FAILED "no $H at $REGRESS_KODI_REF, or no OpenSSL in $S"; return 1; }
  O=$RG_W/$t
  rg_fresh "$O"
  L=$RG_W/logs/$t.log
  if ! rg_log "$L.build" build "$K" "$O/bin" "$(program "$t")" || grep -a -q 'warning:' "$L.build"; then
    rg_item "$t" FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  rg_log "$L" timeout 900 bash -c "$(declare -f one rg_fresh rg_rm); HERE='$HERE' REGRESS_WORK='$REGRESS_WORK' ROUNDS=$ROUNDS; one $t '$O/bin' '$K'"
  # shellcheck disable=SC2046
  rg_item "$t" $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list "$t"); do
    rg_each_slot
    (
      RG_JOBS=2
      rg_fresh "$O/$m"
      cp -r "$K/." "$O/$m/tree"
      L=$RG_W/logs/$t-$m.log
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$O/$m/tree" > "$L.build" 2>&1 ||
        ! rg_log "$L.build" build "$O/$m/tree" "$O/$m/bin" "$(program "$t")"; then
        rg_item "$t.$m" FAILED "the mutant cannot be made: $(tail -n 2 "$L.build" | head -n 1 | cut -c1-200)"
        exit 0
      fi
      rg_log "$L" timeout 900 bash -c "$(declare -f one rg_fresh rg_rm); HERE='$HERE' REGRESS_WORK='$REGRESS_WORK' ROUNDS=$ROUNDS; one $t '$O/$m/bin' '$O/$m/tree'"
      own=$($RG_PY "$HERE/mutants.py" own "$m")
      if [ "$own" = SANITIZER ]; then
        v="FAILED no report of a sanitizer: $(rg_last "$L")"
        [ "$(rg_san "$L")" -gt 0 ] && v="PASSED a sanitizer finds it: $(grep -a -m1 -E 'ERROR: |runtime error' "$L" | cut -c1-120)"
      else
        v=$(rg_fails "$L" - '^FAIL:' "$own")
      fi
      # shellcheck disable=SC2086
      rg_item "$t.$m" $v
      rg_rm "$O/$m"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
  rg_rm "$O"
}

# The porter: libmicrohttpd of the recipe, for the build host, with the sanitizers and without
PORTER=packages/mediacenter/hades-web
prepare_porter() {
  local ver sha tb k flags
  local off="--disable-shared --enable-static --disable-doc --disable-examples --disable-curl --disable-https --disable-postprocessor
             --disable-dauth --disable-bauth --disable-httpupgrade --disable-tools"
  rg_fresh "$RG_W/porter-tree"
  rg_le_tree "$RG_W/porter-tree" $PORTER packages/web/libmicrohttpd packages/mediacenter/kodi/brand/src || return 1
  [ "${1:-}" = full ] && off="--disable-shared --enable-static --disable-doc --disable-examples --disable-curl --disable-https --disable-tools"
  ver=$(rg_pkgvar packages/web/libmicrohttpd PKG_VERSION)
  sha=$(rg_pkgvar packages/web/libmicrohttpd PKG_SHA256)
  tb=$(rg_source libmicrohttpd "libmicrohttpd-$ver.tar.gz") || return 1
  [ -n "$sha" ] && [ "$(sha256sum "$tb" | cut -d' ' -f1)" = "$sha" ] || return 1
  for k in ${1:-plain asan}; do
    [ -f "$RG_W/mhd-$ver-$k/done" ] && continue
    rg_fresh "$RG_W/mhd-$ver-$k"
    tar -xzf "$tb" -C "$RG_W/mhd-$ver-$k" --strip-components=1 || return 1
    flags="-g -O2"; [ $k != plain ] && flags="-g -O1 -fsanitize=address,undefined"
    # shellcheck disable=SC2086
    ( cd "$RG_W/mhd-$ver-$k" && CFLAGS=$flags ./configure $off && make -j "$RG_JOBS" -C src/microhttpd libmicrohttpd.la ) \
      > "$RG_W/logs/mhd-$k.log" 2>&1 && touch "$RG_W/mhd-$ver-$k/done" || return 1
  done
  MHD=$RG_W/mhd-$ver
  [ "${1:-}" = full ] && return
  # the library of the page: the packages of the recipes
  rg_fresh "$RG_W/noble"
  for k in curves ciphers hashes; do
    ver=$(rg_pkgvar packages/web/noble-$k PKG_VERSION)
    sha=$(rg_pkgvar packages/web/noble-$k PKG_SHA256)
    tb=$(rg_source "noble-$k" "noble-$k-$ver.tgz") && [ -n "$sha" ] && [ "$(sha256sum "$tb" | cut -d' ' -f1)" = "$sha" ] || return 1
    mkdir "$RG_W/noble/$k" && tar -xzf "$tb" -C "$RG_W/noble/$k" --strip-components=1 || return 1
  done
  # the page, as the package installs it
  rg_fresh "$RG_W/page"
  cp -r "$RG_W/porter-tree/$PORTER"/page/. "$RG_W/page/" 2> /dev/null
  cp "$RG_W/porter-tree/packages/mediacenter/kodi/brand/src/Jost-VariableFont_wght.ttf" "$RG_W/page/jost.ttf"
  mkdir -p "$RG_W/page/lang"
  $RG_PY "$RG_W/porter-tree/$PORTER/noble.py" "$RG_W/noble/curves" "$RG_W/noble/ciphers" "$RG_W/noble/hashes" "$RG_W/page/noble.js" || return 1
  [ -f "$RG_W/page/lang/sr_rs@latin.json" ] || echo '{}' > "$RG_W/page/lang/sr_rs@latin.json"
  find "$RG_W/page" -type f -exec gzip -9 -n -k {} +
  $RG_PY "$RG_W/porter-tree/$PORTER/page-list.py" "$RG_W/page" "$RG_W/page.list"
}
# porter_build <hades-web.c> <out> asan|plain|probe
porter_build() {
  local flags="-std=gnu17 -g -D_GNU_SOURCE -Wall -Wextra -Wshadow -Wformat=2 -Wconversion -Wno-sign-conversion -I$MHD-plain/src/include"
  local from=$1 lib=$MHD-plain/src/microhttpd/.libs/libmicrohttpd.a more="-O2 -lseccomp"
  [ "$3" = asan ] && lib=$MHD-asan/src/microhttpd/.libs/libmicrohttpd.a more="-O1 -fsanitize=address,undefined -DHADES_WEB_TEST_NO_FILTER"
  [ "$3" = probe ] && flags="$flags -Wno-conversion -DHADES_WEB_C=\"$1\"" from=$HERE/tests/confine_probe.c
  # shellcheck disable=SC2086
  gcc $flags -DHADES_WEB_TEST_CARD='"web"' "$from" "$lib" $more -lpthread -o "$2"
}
porter_run() { # <test> <program> <log> [filter]
  local O=${PORTER_RUN:-$RG_W/porter-run}
  rg_fresh "$O"
  rg_log "$3" timeout 300 unshare -rn python3 -B "$HERE/tests/${1}_test.py" "$2" "$RG_W/porter-kodi/phone_stand_in" "$RG_W/page" "$O" ${4:-}
}
check_porter() { # porter | confine
  local t=$1 kind=asan m own v L=$RG_W/logs/$1.log
  [ "$t" = confine ] && kind=probe
  prepare && prepare_porter || { rg_item "$t" FAILED "no $PORTER, libmicrohttpd or $H"; return 1; }
  build "$K" "$RG_W/porter-kodi" phone_stand_in > "$L.build" 2>&1 || { rg_item "$t" FAILED "phone_stand_in does not build"; return 1; }
  if ! rg_log "$L.build" porter_build "$RG_W/porter-tree/$PORTER/sources/hades-web.c" "$RG_W/porter-bin" $kind || grep -q warning: "$L.build"; then
    rg_item "$t" FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  porter_run "$t" "$RG_W/porter-bin" "$L"
  # shellcheck disable=SC2046
  rg_item "$t" $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  if [ "$t" = porter ]; then
    L=$RG_W/logs/porter-wire.log
    porter_run wire "$RG_W/porter-bin" "$L" $((ROUNDS / 20))
    # shellcheck disable=SC2046
    rg_item porter-wire $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
    L=$RG_W/logs/porter-filter.log
    porter_build "$RG_W/porter-tree/$PORTER/sources/hades-web.c" "$RG_W/porter-bin" plain > "$L.build" 2>&1
    porter_run "$t" "$RG_W/porter-bin" "$L" filter
    # shellcheck disable=SC2046
    rg_item porter-filter $(rg_pass "$L" '^PASSED: 0 failed of [1-9]') "($(grep -a -m1 '^memory' "$L"))"
  fi
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list "$t"); do
    rg_each_slot
    (
      RG_JOBS=2
      rg_fresh "$RG_W/porter-mutant.$m"
      cp "$RG_W/porter-tree/$PORTER/sources/hades-web.c" "$RG_W/porter-mutant.$m/"
      L=$RG_W/logs/$t-$m.log
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$RG_W/porter-mutant.$m" > "$L.build" 2>&1 ||
        ! porter_build "$RG_W/porter-mutant.$m/hades-web.c" "$RG_W/porter-mutant.$m/bin" $kind > "$L.build" 2>&1; then
        rg_item "$t.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L.build" | cut -c1-200)"
        exit 0
      fi
      PORTER_RUN=$RG_W/run.$RG_EACH_N porter_run "$t" "$RG_W/porter-mutant.$m/bin" "$L"
      own=$($RG_PY "$HERE/mutants.py" own "$m")
      if [ "$own" = SANITIZER ]; then
        v="FAILED no report of a sanitizer: $(rg_last "$L")"
        cat "$RG_W/run.$RG_EACH_N/porter.log" >> "$L" 2> /dev/null
        [ "$(rg_san "$L")" -gt 0 ] && v="PASSED a sanitizer finds it: $(grep -a -m1 -E 'ERROR: |runtime error' "$L" | cut -c1-120)"
      else
        v=$(rg_fails "$L" - '^FAIL:' "$own")
      fi
      # shellcheck disable=SC2086
      rg_item "$t.$m" $v
      rg_rm "$RG_W/porter-mutant.$m" "$RG_W/run.$RG_EACH_N"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
  rg_rm "$RG_W/porter-run" "$RG_W/porter-kodi" "$RG_W/porter-bin"
}

# what tests/page/page_test.mjs needs, for a browser somewhere else
stage_far() {
  local L=$RG_W/logs/page-far.log
  prepare && prepare_porter || { rg_item far FAILED "no $PORTER, libmicrohttpd or $H"; return 1; }
  rg_fresh "$RG_W/far"
  if build "$K" "$RG_W/porter-kodi" phone_stand_in > "$L" 2>&1 && cp "$RG_W/porter-kodi/phone_stand_in" "$RG_W/far/" &&
    porter_build "$RG_W/porter-tree/$PORTER/sources/hades-web.c" "$RG_W/far/hades-web" plain >> "$L" 2>&1 && cp -r "$RG_W/page" "$RG_W/far/" &&
    find "$RG_W/far/page" -name '*.gz' -delete; then # (it changes the files, and packs them itself where that is what it looks at)
    rg_item far PASSED "built for tests/page/page_test.mjs"
  else
    rg_item far FAILED "$(tail -n 1 "$L" | cut -c1-200)"
  fi
  rg_rm "$RG_W/porter-kodi"
}
stage_page() {
  local L=$RG_W/logs/page.log m own
  prepare && prepare_porter || { rg_item page FAILED "no $PORTER, libmicrohttpd or $H"; return 1; }
  rg_log "$L" $RG_PY "$HERE/tests/page/page_check.py" "$RG_W/porter-tree/$PORTER/page" "$K"
  # shellcheck disable=SC2046
  rg_item page $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  L=$RG_W/logs/page-words.log
  rg_log "$L" $RG_PY "$HERE/signal_words.py" "$K" "$RG_W/porter-tree/$PORTER/page"
  # shellcheck disable=SC2046
  rg_item page.words $(rg_pass "$L" '^PASSED: signal: 0 failed of [1-9]')
  L=$RG_W/logs/page-noble.log
  rg_fresh "$RG_W/noble-check"
  rg_log "$L" $RG_PY "$HERE/tests/page/noble_check.py" "$RG_W/porter-tree/$PORTER/noble.py" "$RG_W/noble/curves" \
    "$RG_W/noble/ciphers" "$RG_W/noble/hashes" "$RG_W/noble-check"
  # shellcheck disable=SC2046
  rg_item page.noble $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  rg_rm "$RG_W/noble-check"
  for m in $($RG_PY "$HERE/mutants.py" list page); do
    rg_fresh "$RG_W/page-mutant"
    cp -r "$RG_W/porter-tree/$PORTER/page/." "$RG_W/page-mutant/"
    L=$RG_W/logs/page-$m.log
    if ! $RG_PY "$HERE/mutants.py" apply "$m" "$RG_W/page-mutant" > "$L.build" 2>&1; then
      rg_item "page.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L.build" | cut -c1-200)"
      continue
    fi
    rg_log "$L" bash -c 'n=0; $4 "$1/tests/page/page_check.py" "$2" "$3" || n=1; $4 "$1/signal_words.py" "$3" "$2" || n=1
      exit $n' - "$HERE" "$RG_W/page-mutant" "$K" "$RG_PY"
    own=$($RG_PY "$HERE/mutants.py" own "$m")
    # shellcheck disable=SC2046
    rg_item "page.$m" $(rg_fails "$L" - '^FAIL:' "$own")
  done
  rg_rm "$RG_W/page-mutant"
}

# A client of docs/phone-protocol.md, from finding Hades to being taken off
stage_client() {
  local L=$RG_W/logs/client.log
  prepare && prepare_porter || { rg_item client FAILED "no $PORTER, libmicrohttpd or $H"; return 1; }
  rg_fresh "$RG_W/client"
  if ! build "$K" "$RG_W/porter-kodi" phone_stand_in > "$L" 2>&1 ||
    ! porter_build "$RG_W/porter-tree/$PORTER/sources/hades-web.c" "$RG_W/client/hades-web" plain >> "$L" 2>&1; then
    rg_item client FAILED "it does not build: $(grep -a -m1 error "$L" | cut -c1-200)"
    return 1
  fi
  rg_log "$L" timeout 300 unshare -rn python3 -B "$HERE/tests/client_test.py" "$RG_W/client/hades-web" "$RG_W/porter-kodi/phone_stand_in" \
    "$RG_W/page" "$RG_W/page.list" "$RG_W/client"
  # shellcheck disable=SC2046
  rg_item client $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  rg_rm "$RG_W/porter-kodi" "$RG_W/client"
}
stage_units() {
  local U=$RG_W/units L=$RG_W/logs/units.log
  local P=$RG_W/porter-tree/$PORTER
  prepare_porter || { rg_item units FAILED "no $PORTER"; return 1; }
  rg_fresh "$U"
  cp "$RG_W/porter-tree/$PORTER"/system.d/* "$U/"
  # (its program and user are of the image: something of this host in their place, to read the rest)
  sed -i 's|^ExecStart=.*|ExecStart=/bin/true|; s|^User=.*|User=daemon|; s|^Group=.*|Group=daemon|; s|^Socket\(User\|Group\)=.*|Socket\1=daemon|' "$U"/hades-*
  printf '[Unit]\nDescription=stand-in\n[Service]\nExecStart=/bin/true\n' > "$U/kodi.service"
  rg_log "$L" env SYSTEMD_UNIT_PATH="$U:" systemd-analyze verify --man=no "$U"/hades-web.{socket,service} "$U"/hades-rescue.{socket,service} \
    "$U/hades-rescue-do.socket" "$U/hades-rescue-do@one.service" "$U"/hades-key.service "$U"/hades-key-{web,rescue}.{socket,service} \
    "$U/hades-key-do.socket" "$U/hades-key-do@one.service"
  if [ "$(rg_exit "$L")" = 0 ] && ! grep -a -E "hades-(web|rescue|key)" "$L" | grep -q -v '^== '; then
    rg_item units PASSED "systemd-analyze says nothing of them"
  else
    rg_item units FAILED "$(grep -a -v '^== ' "$L" | grep -a -m1 hades- | cut -c1-200)"
  fi
  # nothing starts with the system but the port, and it only where the player left written that it is on; and the time of a
  # key, only where there is one. Its sockets are of nobody else
  if [ "$(cd "$P/system.d" && grep -l -E '^\[Install\]' ./* | tr '\n' ' ')" = "./hades-key.service ./hades-web.socket " ] &&
    [ "$(grep -o 'enable_service .*' "$P/package.mk" | tr '\n' ' ')" = "enable_service hades-web.socket enable_service hades-key.service " ] &&
    [ "$(cd "$P/system.d" && grep -L -x 'ConditionPathExists=/storage/.cache/hades-web/on' ./*.socket | tr '\n' ' ')" = \
      "./hades-key-do.socket ./hades-key-rescue.socket ./hades-key-web.socket " ] &&
    [ -z "$(grep -L -x 'BindsTo=hades-key.service' "$P"/system.d/hades-key-*.socket)" ] &&
    grep -q -x 'ConditionPathExists=/storage/.hades-key/lock' "$P/system.d/hades-key.service"; then
    rg_item units.off PASSED "with the page off and no key there is no port: only what the player wrote, or a key, starts it"
  else
    rg_item units.off FAILED "a port could be on without the setting of the player and without a key"
  fi
  # those of a phone with a key are those of the page, but for what is said here of each
  L=$RG_W/logs/units-same.log
  rg_log "$L" $RG_PY "$HERE/tests/units_check.py" "$P"
  # shellcheck disable=SC2046
  rg_item units.same $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
}

# rescue_build <tree of Kodi> <folder with the objects of the channel>: the program, as packages/mediacenter/kodi builds it.
# With the sanitizers it is without its filter, that they would not get through
rescue_build() {
  g++ -std=c++20 -g -O1 -Wall -Wextra -Wshadow -I"$1/xbmc" -I"$RG_W/ssl" -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -DHADES_RESCUE_TEST -DHADES_RESCUE_TEST_NO_FILTER "$1/$H/rescue/Rescue.cpp" "$2"/{Noise,Phones,Channel,Service}.o \
    "$RG_W/ssl/libcrypto.a" -o "$2/hades-rescue"
}
# rescue_plain <tree of Kodi> <out> [probe]: as the product, with its filter; or what somebody who took it would try
rescue_plain() {
  local f from=$1/$H/rescue/Rescue.cpp F="-std=c++20 -g -O2 -Wall -Wextra -Wshadow -I$1/xbmc -I$RG_W/ssl -DHADES_RESCUE_TEST"
  [ "${3:-}" = probe ] && from=$HERE/tests/rescue_probe.cpp F="$F -DHADES_RESCUE_CPP=\"$1/$H/rescue/Rescue.cpp\""
  mkdir -p "$RG_W/rescue-plain"
  # (the channel is not what the mutants of this change)
  if [ ! -f "$RG_W/rescue-plain/done" ]; then
    # shellcheck disable=SC2086
    for f in Noise Phones Channel Service; do echo "$1/$H/$f.cpp $RG_W/rescue-plain/$f.o"; done |
      xargs -P "$RG_JOBS" -n 2 sh -c 'g++ '"$(echo $F | sed 's/ -DHADES_RESCUE_CPP.*//')"' -c "$0" -o "$1"' && touch "$RG_W/rescue-plain/done" || return 1
  fi
  # shellcheck disable=SC2086
  g++ $F "$from" "$RG_W"/rescue-plain/{Noise,Phones,Channel,Service}.o "$RG_W/ssl/libcrypto.a" -lseccomp -o "$2"
}
# rescue_one <tree of Kodi> <rescue-do> <log> [<another build of it>]
rescue_one() {
  local O=${RESCUE_RUN:-$RG_W/rescue-run}
  rg_fresh "$O"
  rg_log "$3" timeout 300 unshare -rn python3 -B "$HERE/tests/rescue_test.py" "$1/bin/phone_stand_in" "${4:-$1/bin/hades-rescue}" "$2" "$BB" "$O"
}
# key_one <hades-rescue> <folder with rescue-key and init> <log>
key_one() {
  local O=${KEY_RUN:-$RG_W/key-run}
  rg_fresh "$O"
  rg_log "$3" timeout 300 unshare -rn python3 -B "$HERE/tests/key_test.py" "$1" "$2/rescue-key" "$2/init" "$BB" "$O"
}
stage_key() {
  local L=$RG_W/logs/key.log m own T=$RG_W/rescue-tree D=$RG_W/key-scripts
  prepare && rg_fresh "$RG_W/porter-tree" "$RG_W/rescue-plain" "$D" "$T" && rg_le_tree "$RG_W/porter-tree" $PORTER packages/sysutils/busybox/scripts/init ||
    { rg_item key FAILED "no $PORTER or $H"; return 1; }
  cp "$RG_W/porter-tree/$PORTER/scripts/rescue-key" "$RG_W/porter-tree/packages/sysutils/busybox/scripts/init" "$D/"
  BB=$(ls -d "$REGRESS_LE_BUILD"/install_pkg/busybox-*/usr/bin/busybox 2> /dev/null | head -n 1)
  [ -x "$BB" ] || { rg_item key FAILED "no busybox in $REGRESS_LE_BUILD"; return 1; }
  cp -r "$K/." "$T/"
  if ! rg_log "$L.build" build "$T" "$T/bin" || ! rescue_build "$T" "$T/bin" >> "$L.build" 2>&1 ||
    ! rescue_plain "$T" "$T/bin/hades-rescue-plain" >> "$L.build" 2>&1 || grep -a -q 'warning:' "$L.build"; then
    rg_item key FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  key_one "$T/bin/hades-rescue" "$D" "$L"
  # shellcheck disable=SC2046
  rg_item key $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  L=$RG_W/logs/key-filter.log
  key_one "$T/bin/hades-rescue-plain" "$D" "$L"
  # shellcheck disable=SC2046
  rg_item key-filter $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list key); do
    rg_each_slot
    (
      RG_JOBS=2
      M=$RG_W/key-mutant.$m KEY_RUN=$RG_W/run.$RG_EACH_N
      rg_fresh "$M"
      cp -r "$K/." "$M/"
      cp "$D"/* "$M/"
      L=$RG_W/logs/key-$m.log
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$M" > "$L.build" 2>&1 || ! rg_log "$L.build" key_mutant; then
        rg_item "key.$m" FAILED "the mutant cannot be made: $(tail -n 2 "$L.build" | head -n 1 | cut -c1-200)"
        exit 0
      fi
      key_one "$M/bin/hades-rescue" "$M" "$L"
      own=$($RG_PY "$HERE/mutants.py" own "$m")
      # shellcheck disable=SC2046
      rg_item "key.$m" $(rg_fails "$L" - '^FAIL:' "$own")
      rg_rm "$M" "$KEY_RUN"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
  rg_rm "$RG_W/key-run" "$D" "$T" "$RG_W/rescue-plain"
}
key_mutant() {
  local T=$RG_W/rescue-tree
  mkdir -p "$M/bin" && cp "$T"/bin/{Noise,Phones,Channel,Service}.o "$T/bin/hades-rescue" "$M/bin/" || return 1
  if [ -n "$(diff -rq -x rescue "$T/$H" "$M/$H")" ]; then
    build "$M" "$M/bin" && rescue_build "$M" "$M/bin"
  else
    diff -rq "$T/$H/rescue" "$M/$H/rescue" > /dev/null || rescue_build "$M" "$M/bin"
  fi
}
stage_rescue() {
  local L=$RG_W/logs/rescue.log m own T=$RG_W/rescue-tree D
  prepare && rg_fresh "$RG_W/porter-tree" && rg_le_tree "$RG_W/porter-tree" $PORTER || { rg_item rescue FAILED "no $PORTER or $H"; return 1; }
  D=$RG_W/porter-tree/$PORTER/scripts/rescue-do
  BB=$(ls -d "$REGRESS_LE_BUILD"/install_pkg/busybox-*/usr/bin/busybox 2> /dev/null | head -n 1)
  [ -x "$BB" ] || { rg_item rescue FAILED "no busybox in $REGRESS_LE_BUILD"; return 1; }
  rg_fresh "$T"
  cp -r "$K/." "$T/"
  if ! rg_log "$L.build" build "$T" "$T/bin" phone_stand_in || ! rescue_build "$T" "$T/bin" >> "$L.build" 2>&1 || grep -a -q 'warning:' "$L.build"; then
    rg_item rescue FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  rescue_one "$T" "$D" "$L"
  # shellcheck disable=SC2046
  rg_item rescue $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  L=$RG_W/logs/rescue-filter.log
  rg_fresh "$RG_W/rescue-plain"
  if rg_log "$L.build" rescue_plain "$T" "$T/bin/hades-rescue-plain" && ! grep -a -q 'warning:' "$L.build"; then
    rescue_one "$T" "$D" "$L" "$T/bin/hades-rescue-plain"
    # shellcheck disable=SC2046
    rg_item rescue-filter $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  else
    rg_item rescue-filter FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
  fi
  rg_rm "$RG_W/rescue-plain"
  L=$RG_W/logs/rescue-safe.log
  rg_log "$L" $RG_PY "$HERE/tests/safe_signal_check.py" "$K"
  # shellcheck disable=SC2046
  rg_item rescue.safe $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  rg_each_start
  for m in $($RG_PY "$HERE/mutants.py" list rescue); do
    rg_each_slot
    (
      RG_JOBS=2
      M=$RG_W/rescue-mutant.$m RESCUE_RUN=$RG_W/run.$RG_EACH_N
      rg_fresh "$M"
      cp -r "$K/." "$M/"
      cp "$D" "$M/"
      L=$RG_W/logs/$m.log
      # (the objects that the edit does not change are those of before)
      if ! $RG_PY "$HERE/mutants.py" apply "$m" "$M" > "$L.build" 2>&1 || ! rg_log "$L.build" rescue_mutant; then
        rg_item "rescue.$m" FAILED "the mutant cannot be made: $(tail -n 2 "$L.build" | head -n 1 | cut -c1-200)"
        exit 0
      fi
      if cmp -s "$T/xbmc/settings/HadesSafeSignal.h" "$M/xbmc/settings/HadesSafeSignal.h"; then
        rescue_one "$M" "$M/rescue-do" "$L"
      else
        rg_log "$L" $RG_PY "$HERE/tests/safe_signal_check.py" "$M"
      fi
      own=$($RG_PY "$HERE/mutants.py" own "$m")
      # shellcheck disable=SC2046
      rg_item "rescue.$m" $(rg_fails "$L" - '^FAIL:' "$own")
      rg_rm "$M" "$RESCUE_RUN"
    ) > "$RG_EACH_OUT" 2>&1 &
  done
  rg_each_end
  rg_rm "$RG_W/rescue-run" "$T"
}
rescue_mutant() {
  local T=$RG_W/rescue-tree
  # (what is of its own alone needs no more than itself built again)
  if [ -n "$(diff -rq -x rescue "$T/$H" "$M/$H")" ]; then
    build "$M" "$M/bin" phone_stand_in && rescue_build "$M" "$M/bin"
  else
    cp -r "$T/bin" "$M/bin"
    diff -rq "$T/$H/rescue" "$M/$H/rescue" > /dev/null || rescue_build "$M" "$M/bin"
  fi
}

stage_porter() { check_porter porter; }
stage_confine() {
  check_porter confine
  # and who answers the phones while Kodi does not
  local L=$RG_W/logs/confine-rescue.log m own M=$RG_W/rescue-mutant
  rg_fresh "$RG_W/rescue-plain"
  if ! rg_log "$L.build" rescue_plain "$K" "$RG_W/rescue-plain/probe" probe || grep -a -q 'warning:' "$L.build"; then
    rg_item confine-rescue FAILED "it does not build without a warning: $(grep -a -m1 -E 'error|warning' "$L.build" | cut -c1-200)"
    return 1
  fi
  probe_one "$L"
  # shellcheck disable=SC2046
  rg_item confine-rescue $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  for m in $($RG_PY "$HERE/mutants.py" list confine-rescue); do
    rg_fresh "$M"
    cp -r "$K/." "$M/"
    L=$RG_W/logs/confine-$m.log
    if ! $RG_PY "$HERE/mutants.py" apply "$m" "$M" > "$L.build" 2>&1 || ! rescue_plain "$M" "$RG_W/rescue-plain/probe" probe > "$L.build" 2>&1; then
      rg_item "confine-rescue.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L.build" | cut -c1-200)"
      continue
    fi
    probe_one "$L"
    own=$($RG_PY "$HERE/mutants.py" own "$m")
    # shellcheck disable=SC2046
    rg_item "confine-rescue.$m" $(rg_fails "$L" - '^FAIL:' "$own")
  done
  rg_rm "$M" "$RG_W/rescue-plain" "$RG_W/rescue-run"
}
probe_one() {
  rg_fresh "$RG_W/rescue-run"
  rg_log "$1" timeout 300 unshare -rn python3 -B "$HERE/tests/rescue_confine_test.py" "$RG_W/rescue-plain/probe" "$RG_W/rescue-run"
}
stage_core() {
  local L=$RG_W/logs/guards.log m own
  check core || return 1
  rg_log "$L" $RG_PY "$HERE/tests/guards_check.py" "$K"
  # shellcheck disable=SC2046
  rg_item guards $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  for m in $($RG_PY "$HERE/mutants.py" list guards); do
    rg_fresh "$RG_W/guards-mutant"
    cp -r "$K/xbmc" "$RG_W/guards-mutant/"
    L=$RG_W/logs/guards-$m.log
    if ! $RG_PY "$HERE/mutants.py" apply "$m" "$RG_W/guards-mutant" > "$L.build" 2>&1; then
      rg_item "guards.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L.build" | cut -c1-200)"
      continue
    fi
    rg_log "$L" $RG_PY "$HERE/tests/guards_check.py" "$RG_W/guards-mutant"
    own=$($RG_PY "$HERE/mutants.py" own "$m")
    # shellcheck disable=SC2046
    rg_item "guards.$m" $(rg_fails "$L" - '^FAIL:' "$own")
  done
  rg_rm "$RG_W/guards-mutant"
}
# docs/phone-protocol.md, which is what who writes a client goes by, against the source
contract() { $RG_PY "$HERE/tests/contract_check.py" "$1" "$RG_W/contract/$PORTER/sources/hades-web.c" "$RG_W/contract/docs/phone-protocol.md"; }
stage_contract() {
  local L=$RG_W/logs/contract.log m own
  prepare && rg_fresh "$RG_W/contract" && rg_le_tree "$RG_W/contract" docs $PORTER/sources || { rg_item contract FAILED "no $H, docs or $PORTER"; return 1; }
  rg_log "$L" contract "$K"
  # shellcheck disable=SC2046
  rg_item contract $(rg_pass "$L" '^PASSED: 0 failed of [1-9]')
  for m in $($RG_PY "$HERE/mutants.py" list contract); do
    rg_fresh "$RG_W/contract-mutant"
    mkdir -p "$RG_W/contract-mutant/$H" && cp "$K/$H"/*.{cpp,h} "$RG_W/contract-mutant/$H/"
    L=$RG_W/logs/contract-$m.log
    if ! $RG_PY "$HERE/mutants.py" apply "$m" "$RG_W/contract-mutant" > "$L.build" 2>&1; then
      rg_item "contract.$m" FAILED "the mutant cannot be made: $(tail -n 1 "$L.build" | cut -c1-200)"
      continue
    fi
    rg_log "$L" contract "$RG_W/contract-mutant"
    own=$($RG_PY "$HERE/mutants.py" own "$m")
    # shellcheck disable=SC2046
    rg_item "contract.$m" $(rg_fails "$L" - '^FAIL:' "$own")
  done
  rg_rm "$RG_W/contract-mutant"
}
stage_channel() { check channel; }
stage_json() { check json; }
stage_trial() { check trial; }
stage_numbers() { check numbers; }
stage_sound() { check sound; }
stage_fuzz() { check fuzz; }
stage_readers() { check readers; }
stage_impostor() { check impostor; }
stage_subtitles() {
  local ver sha tb
  ver=$(rg_pkgvar packages/devel/pcre2 PKG_VERSION)
  sha=$(rg_pkgvar packages/devel/pcre2 PKG_SHA256)
  tb=$(rg_source pcre2 "pcre2-$ver.tar.bz2") && [ -n "$sha" ] && [ "$(sha256sum "$tb" | cut -d' ' -f1)" = "$sha" ] ||
    { rg_item subtitles FAILED "no pcre2"; return 1; }
  PCRE2=$RG_W/pcre2-$ver
  if [ ! -f "$PCRE2/done" ]; then
    rg_fresh "$PCRE2"
    tar -xjf "$tb" -C "$PCRE2" --strip-components=1 &&
      ( cd "$PCRE2" && CFLAGS="-g -O2" ./configure --disable-shared --enable-static --enable-jit &&
        make -j "$RG_JOBS" src/pcre2.h libpcre2-8.la ) > "$RG_W/logs/pcre2.log" 2>&1 && touch "$PCRE2/done" ||
      { rg_item subtitles FAILED "pcre2 does not build"; return 1; }
  fi
  check subtitles
}
stage_remote() {
  prepare_porter full || { rg_item remote FAILED "no libmicrohttpd"; return 1; }
  check remote
}
stage_wire() {
  prepare_porter full || { rg_item wire FAILED "no libmicrohttpd"; return 1; }
  check wire
}

rg_main "core contract json trial numbers sound channel fuzz remote wire readers subtitles impostor porter confine rescue key page client far units" "$@"
