#!/bin/bash
# unit.sh <kodi tree> <work folder>: TestBlurayPip.cpp, TestBlurayPipClip.cpp and TestDiscPip.cpp with address and
# undefined sanitizers, and the same files against broken copies of the headers, each of which has to fail. Reads the
# build folder for googletest.
# REGRESS_LE_BUILD: the build folder of LibreELEC
set -u
K=$1 D=$2; mkdir -p "$D"
GT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/test/gtest | sort | tail -n 1)
CXX="g++ -std=c++20 -O1 -g -pthread -Wall -Wextra -DTARGET_POSIX -DTARGET_LINUX -fsanitize=address,undefined -fno-sanitize-recover=all"
[ -f "$D/gtest.o" ] || g++ -std=c++20 -O1 -pthread -w -I"$GT" -c "$GT/gmock-gtest-all.cc" -o "$D/gtest.o" || exit 2
printf '#include <gtest/gtest.h>\nint main(int c, char** v)\n{\n  testing::InitGoogleTest(&c, v);\n  return RUN_ALL_TESTS();\n}\n' > "$D/main.cpp"
HEADERS="DVDInputStreams/BlurayPip.h DVDInputStreams/BlurayPipTail.h DVDInputStreams/BlurayPipPackets.h
  DVDInputStreams/BlurayPipClip.h DiscPipLevels.h DiscPipFilm.h DiscPipCope.h DiscPipClock.h"
one() { # <name> <test>: the test with the headers of $D/<name>
  $CXX -I"$D/$1" -I"$K/xbmc" -isystem "$GT" "$K/xbmc/cores/VideoPlayer/test/$2.cpp" "$K/xbmc/platform/posix/threads/RecursiveMutex.cpp" \
    "$D/main.cpp" "$D/gtest.o" -o "$D/$1.t" 2> "$D/$1.build" || { echo "$1: does not compile"; head -5 "$D/$1.build"; return 2; }
  "$D/$1.t" > "$D/$1.log" 2>&1
}
copy() { mkdir -p "$D/$1/cores/VideoPlayer/DVDInputStreams"; for h in $HEADERS; do cp "$K/xbmc/cores/VideoPlayer/$h" "$D/$1/cores/VideoPlayer/$h"; done; }
bad=0
for t in TestBlurayPip TestBlurayPipClip TestDiscPip; do
  copy good; one good $t; r=$?; echo "$t: $(grep -E 'PASSED|FAILED' "$D/good.log" | head -1)"; [ $r = 0 ] || bad=1
done
mutant() { # <name> <test> <header> <text> <what it becomes>
  copy "$1"
  python3 -I - "$D/$1/cores/VideoPlayer/$3" "$4" "$5" <<'P' || { bad=1; return; }
import sys
p, a, b = sys.argv[1:]
s = open(p).read()
if s.count(a) != 1:
    sys.exit('the text of the mutant is there %d times: %s' % (s.count(a), a))
open(p, 'w').write(s.replace(a, b))
P
  one "$1" "$2"; r=$?
  if [ $r = 1 ]; then echo "$1: seen ($(grep -cE '^\[  FAILED  \] Test.*ms' "$D/$1.log") tests, $(grep -c 'Sanitizer\|runtime error' "$D/$1.log") reports)"; else echo "$1: NOT SEEN ($r)"; bad=1; fi
}
P=DVDInputStreams/BlurayPip.h T=DVDInputStreams/BlurayPipTail.h L=DiscPipLevels.h F=DiscPipFilm.h
C=DVDInputStreams/BlurayPipClip.h R=DVDInputStreams/BlurayPipPackets.h O=DiscPipClock.h
mutant own_file TestBlurayPip $P 'return s.readable ? &s : nullptr;' 'return &s;'
mutant block_head TestBlurayPip $P '      b.lumaKey = static_cast<uint8_t>(luma);
    r.Skip(2);' '      b.lumaKey = static_cast<uint8_t>(luma);
    r.Skip(4);'
mutant place_late TestBlurayPip $P 'if (p.time <= time)' 'if (p.time < time)'
mutant no_bounds TestBlurayPip $P 'if (!m_ok || m_data.size() - m_pos < bytes)' 'if (!m_ok)'
mutant sub_clip TestBlurayPip $P '    s.subClip = static_cast<uint8_t>(r.Get(1));
' ''
mutant clock_of_its_window TestBlurayPip $P 'block && block->timeline == TIMELINE_MAIN' 'block && false'
mutant parts_from_the_start TestBlurayPip $P '+ item.syncTime - with.in;' '+ item.syncTime;'
mutant parts_at_once TestBlurayPip $P 'item.in, item.out, end};' 'item.in, item.out, 0};'
mutant text_of_the_film TestBlurayPip $P 'number -= static_cast<unsigned int>(item.filmText.size());' 'number -= 0;'
mutant there_when_over TestBlurayPip $P 'add(from, own ? to : from);' 'add(from, to);'
mutant there_between_parts TestBlurayPip $P 'add(std::max(from, segment.at), std::min(to, segment.End()));' 'add(from, to);'
mutant first_sound_only TestBlurayPip $P 'if (soundAlone && ' 'if (offers.empty() && '
mutant tail_half_a_picture TestDiscPip $T 'return since > QUIET && since < ARRIVAL_MASK / 2;' 'return since < ARRIVAL_MASK;'
mutant tail_waits TestDiscPip $T 'last.filled = Filled(packet);' ''
mutant tail_whole_reads TestDiscPip $R '    m_rest.assign(data.begin(), data.end());
' ''
mutant unit_past_its_end TestBlurayPipClip $C '      payload = payload.first(std::min(payload.size(), *open->missing));
' ''
mutant unit_of_two_places TestBlurayPipClip $C '      open.reset();
    m_packets.Clear();' '      (void)open;
    m_packets.Clear();'
mutant unit_with_no_time TestBlurayPipClip $R 'if (payload[7] & 0x40 && more >= 10)' 'if (false)'
mutant index_low_bit_twice TestBlurayPipClip $C '0x3FFE) << 18' '0x3FFF) << 18'
mutant index_after_its_time TestBlurayPipClip $C 'if (entry.time <= time)' 'if (entry.time < time)'
mutant index_over_and_over TestBlurayPipClip $C 'std::max(begun, static_cast<size_t>(*entry >> 46))' 'static_cast<size_t>(*entry >> 46)'
mutant headers_without_the_first TestBlurayPipClip $C 'what == 0x0F && !from' 'what == 0x0E && !from'
mutant last_frame_gone TestDiscPip $F '!sound->Mix(frame, m_planes)' '!sound->Mix(frame, *std::make_unique<std::vector<std::vector<uint8_t>>>())'
mutant own_clock_at_once TestDiscPip $O 'm_base = now + LEAD - m_path;' 'm_base = now - m_path;'
mutant own_clock_before_its_file TestDiscPip $O 'if (goes && ready)' 'if (goes)'
mutant own_clock_goes_back TestDiscPip $O 'if (now < m_last - BACK || now > m_last + JUMP)' 'if (now > m_last + JUMP)'
mutant swapped_scales TestDiscPip $L 'set.film.fill(DETAIL::Scale(b.Get(6)));' 'levels.commentary = DETAIL::Scale(b.Get(6));'
mutant dts_two_db TestDiscPip $L 'code <= 31 ? n - 46.0f' 'code <= 31 ? 2.0f * n - 62.0f'
mutant dts_left_and_right TestDiscPip $L 'PAIRS{0xAE66}' 'PAIRS{0xAE64}'
mutant dts_first_set TestDiscPip $L 'if (!best || fits > most)' 'if (!best)'
mutant dts_as_mixed TestDiscPip $L 'gain *= all;' 'gain *= 1.0f;'
mutant dts_all_of_the_map TestDiscPip $L 'if (mask >> n & 1)' 'if (n < 8)'
mutant dts_range_of_two TestDiscPip $L '  if (range && stereo)
    b.Skip(8);
' ''
mutant behind_the_other_way TestDiscPip $L 'points[n].angle == 30.0f ? 150.0f : 210.0f' 'points[n].angle == 30.0f ? 210.0f : 150.0f'
mutant surround_near TestDiscPip $L 'return 109.5f;' 'return 110.0f;'
mutant back_is_no_side TestDiscPip $L 'std::ranges::replace(film, AE_CH_BR, AE_CH_SR);' ''
mutant levels_at_once TestDiscPip $L 'now.film = Towards(now.film, target, step);' 'now.film = target;'
mutant place_at_once TestDiscPip $L 'gain = Towards(gain, gains[c].commentary[side], step);' 'gain = gains[c].commentary[side];'
mutant levels_at_once_first TestDiscPip $L 'bool m_jump{false};' 'bool m_jump{true};'
mutant no_limit TestDiscPip $L '    Limit(film.first(channels), frames, rate);
' ''
mutant limit_steps TestDiscPip $L 'std::max(m_ahead[n], m_limit - attack)' 'm_ahead[n]'
mutant next_film_decoded TestDiscPip $F 'm_sound && !m_sound->Leaving() && ' 'm_sound && '
mutant next_film_lowered TestDiscPip $F '    if (m_sound && m_sound->Leaving())
      m_sound.reset();
' ''
mutant off_between TestDiscPip $F 'm_any = m_sound || decoded;' 'm_any = m_sound != nullptr;'
mutant opened_decoded TestDiscPip $F '    m_decoded = decoded;
' ''
mutant copes_with_all TestDiscPip DiscPipCope.h '        2 * static_cast<size_t>(std::ranges' '        static_cast<size_t>(std::ranges'
mutant skips_always TestDiscPip DiscPipCope.h '(EveryPictureFits(film) ? skipped : 0)' 'skipped'
mutant blames_the_window TestDiscPip DiscPipCope.h 'film.covered ? 0 : ' ''
mutant before_the_window TestDiscPip DiscPipCope.h '!m_last || now < m_from || now - *m_last > APART' 'now < m_from'
[ $bad = 0 ] && echo "unit: PASS" || echo "unit: FAIL"
exit $bad
