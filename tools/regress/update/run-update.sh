#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-update.sh: the update channel of 2.0 on the tree at REGRESS_LE_REF: the policy of the root keys kept off line (the
# release keys, the lowest release that may be installed, the releases revoked), the signed list of releases, going
# back, and the copy of the settings before an update.
#   client   the client (resources/lib/hades_update.py of LibreELEC-settings: the archive of the recipe with the tree's
#            patches at --fuzz=0) with client_test.py, inside the system tree of the build folder (its Python and its
#            pycryptodome); and the other way: without LibreELEC-settings-9200 and 9201 (and 9610 and 9612, which change
#            what they add: the chain of the policy from the keys of the image, its anchor; the copy of the settings
#            before a restore; 9613, which changes texts of the seal next to texts that 9612 changes, so it applies
#            only after 9612; 9730, which changes how the client reads the folder of the trust; 9731, which changes
#            texts of 9613; and the patches made on top of these, which leave with them: 9720 (what the copy of the
#            settings before an update leaves out), 9740, 9790, 9791, 9795 and 9798 (texts and settings made on those of
#            9731), 9796 and 9797 (how the client fetches the policy and the list of releases, and keeps the list
#            taken) and 9867 (the Spanish texts written again next to those of 9798)) it must fail, and without 9730
#            alone too (9796 and 9797, made on top of it, leave with it), on a check of its own
#            (9870 to 9873, made on the client as these leave it, leave with them; 9873, made on 9797, with 9730
#            alone too; and 9910 to 9925, made on those pages and texts, with both, but 9923, which leaves only with
#            the first)
#   network  what the client takes from a server (network_test.py: an HTTPS server of its own on 127.0.0.1, with a
#            certificate that the openssl of the host makes for it, in a network namespace without any other): the
#            redirects, the answers cut, held back or of another file, the download that goes on from where it stopped,
#            each field of what is signed, and what a manifest gives; and mutations of the client, each caught
#   ui       Settings > LibreELEC > Updates (modules/updates.py) with ui_test.py, the same way; without 9200, 9201, 9610
#            and 9612 (and 9613, 9730, 9731 and the patches made on top of them) it must fail, and without 9923 alone too
#            (a policy of the root keys that the storage cannot keep), on its own checks
#   init     what the init of the initramfs adds to an update (init_test.sh, with the busybox of the initramfs of the
#            build folder and the hades-verity of the tree): every check, and each of its mutations caught; the init of
#            REGRESS_UPDATE_BEFORE must fail
#   channel  the root keys in the image (channel_test.sh on packages/sysutils/hades-update-channel); the package at
#            REGRESS_UPDATE_BEFORE must fail
#   compat   the clients of the published releases 1.2 to 1.3.2 (REGRESS_UPDATE_PUBLISHED: each rebuilt from the commit
#            of its release, the archive of the recipe and that commit's patches) and the client of the tree, on a
#            manifest as 2.0 publishes it and on the manifest of 1.3.2 as it was published (compat_test.py, ref/1.3.2),
#            inside the system tree; a manifest with a field more must be refused by each of them
#   restore  the copy of the settings that a restore keeps first, and undoing a restore (restore_test.py): LibreELEC's
#            restore (scripts/backup-restore of the tree) with the add-on of the tree, as at the start that restores, and
#            Settings > System > Backup, inside the system tree; without LibreELEC-settings-9612 (and 9613, which
#            applies only after it, 9731, which changes texts of 9613, 9740, 9790, 9791, 9795 and 9798, made on top of
#            9731, and 9867, made on top of 9798) and with the backup-restore of REGRESS_UPDATE_BEFORE it must fail
#            (and without 9872, made on top of 9612, which leaves with it)
# usage: run-update.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Settings: REGRESS_LE_BUILD (its image/system, with python3 and pycryptodome, and its initramfs/usr/bin/busybox),
# REGRESS_SOURCES (LibreELEC-settings-<version>.tar.gz of the recipe, checked against its PKG_SHA256),
# REGRESS_UPDATE_BEFORE (default a38852a: the tree before the update channel of 2.0), REGRESS_UPDATE_PUBLISHED (default:
# the commits of the releases 1.2 to 1.3.2, as <commit>=<version>).
# Writes only under $REGRESS_WORK/update.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init update
BEFORE=${REGRESS_UPDATE_BEFORE:-a38852a}
PUBLISHED=${REGRESS_UPDATE_PUBLISHED:-"f420c86=1.2 ffa3983=1.2.1 c81bbae=1.2.2 66d63c2=1.2.3 27cd21a=1.3 69118f4=1.3.1 7ec96f1=1.3.2"}
SP=packages/mediacenter/LibreELEC-settings
CH=packages/sysutils/hades-update-channel

# the system tree of the build folder, with its Python and pycryptodome: echoes it
system_tree() {
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"
  local s=$REGRESS_LE_BUILD/image/system
  [ -x "$s/usr/bin/python3" ] && [ -x "$s/usr/bin/busybox" ] && ls -d "$s"/usr/lib/python3.*/site-packages/Crypto > /dev/null 2>&1 ||
    { echo "no system tree with python3 and pycryptodome in $REGRESS_LE_BUILD/image/system" >&2; return 1; }
  for d in dev proc storage; do [ -d "$s/$d" ] || { echo "the system tree has no /$d" >&2; return 1; }; done
  echo "$s"
}
# in_image <folder with run.sh>: run.sh by the shell of the image, inside its system tree (a user and mount namespace of
# its own, no privilege; the tree read only, the folder at /storage)
in_image() {
  local s r rc
  s=$(system_tree) || return 2
  r=$(mktemp -d)
  unshare --user --map-root-user --mount bash -c '
    set -e
    mount --rbind "$1" "$3"
    mount --rbind /dev "$3/dev"
    mount --rbind /proc "$3/proc"
    mount --bind "$2" "$3/storage"
    mount -o remount,bind,ro "$3"
    exec chroot "$3" /bin/sh /storage/run.sh
  ' bash "$s" "$1" "$r"
  rc=$?
  rmdir "$r" 2> /dev/null
  return $rc
}
# texts_only <dest>: with patches left out, the texts that a later one adds after theirs do not find their place. Where
# those are all that was refused, and nothing is taken away, they go to the end of their file; anything else is a failure
texts_only() {
  local r
  [ -n "$(find "$1" -name '*.rej')" ] || return 1
  [ -z "$(find "$1" -name '*.rej' ! -name strings.po.rej)" ] || return 1
  while IFS= read -r r; do
    ! sed '1,2d' "$r" | grep -q '^-' || return 1
    sed -n '1,2d; s/^+//p' "$r" >> "${r%.rej}" && rm -- "$r" || return 1
  done < <(find "$1" -name strings.po.rej)
}
# settings_tree <dest> <commit> [<number of a patch left out>...]: LibreELEC-settings of the recipe at <commit> (its
# archive from REGRESS_SOURCES, checked against its PKG_SHA256) with that commit's patches at --fuzz=0
settings_tree() {
  local dest=$1 c=$2 mk ver sha tb p n skip
  shift 2
  mk=$(git -C "$REGRESS_LE_GIT" show "$c:$SP/package.mk") || { echo "no $SP at $c"; return 1; }
  ver=$(echo "$mk" | sed -n 's/^PKG_VERSION="\(.*\)"$/\1/p' | head -n 1)
  sha=$(echo "$mk" | sed -n 's/^PKG_SHA256="\(.*\)"$/\1/p' | head -n 1)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz") ||
    { echo "no LibreELEC-settings-$ver.tar.gz in REGRESS_SOURCES"; return 1; }
  [ -n "$sha" ] && [ "$(sha256sum "$tb" | cut -d' ' -f1)" = "$sha" ] ||
    { echo "$tb is not the archive of the recipe at $c (its SHA256)"; return 1; }
  mkdir -p "$dest" "$dest.p"
  tar -xzf "$tb" -C "$dest" --strip-components=1
  git -C "$REGRESS_LE_GIT" archive "$c" "$SP/patches" | tar -x -C "$dest.p"
  for p in $(ls "$dest.p/$SP/patches/"*.patch | sort); do
    skip=0
    for n in "$@"; do case $(basename "$p") in LibreELEC-settings-$n-*) skip=1 ;; esac; done
    [ $skip = 1 ] && continue
    n=$(patch -d "$dest" -p1 --fuzz=0 -s --no-backup-if-mismatch < "$p" 2>&1) || { [ $# != 0 ] && texts_only "$dest"; } ||
      { echo "$(basename "$p") does not apply at --fuzz=0 at $c: $n"; return 1; }
  done
  rg_rm "$dest.p"
}
# An unrelated Python exception or a failed setup must never satisfy
# a test of the add-on with selected patches left out.
must_fail() {
  local result
  if result=$(python3 -I -B "$HERE/negative.py" "$1" 2>&1); then
    echo "$result"
  else
    echo "FAILED expected checks did not run: $result"
  fi
}

# the add-on of the tree, with and without the patches of the channel (WITHOUT), and <test> inside the system tree on each
# (9613 changes texts of the seal next to texts that 9612 changes: it applies only after 9612, and leaves with it;
# 9730 changes the client of 9200, and 9731 texts of 9613; the patches made on top of these leave with them: 9720 (on
# 9200), 9740, 9790, 9791, 9795 and 9798 (on 9731), 9796 and 9797 (on 9730), and 9867 (on 9798))
# (and 9870 to 9873, 9907 and 9923, on the client as these leave it; 9910, 9911, 9913, 9921, 9922, 9924, 9925, 9927 to 9929,
# 9931, 9933, 9935, 9945, 9946, 9955 to 9957, 9965 to 9968 and 9970, on the pages and the texts of 9795, 9798 and 9893; 9944, on the Spanish of 9867;
# 9975 and 9978, on the wizard of 9945; 9979, on the messages of the service as 9931 leaves them; 9981 to 9988, the other languages, on the texts of all of them; 9989, on the service of 9931, and 9990 to 9993, on the texts;
# 9995 adds a manual choice to the menu in 9933 and appends its labels after the translations in 9990 to 9993;
# 9996, the version before, on the client, the pages and the texts of all of them; 9997 and 9998, on the pages and texts of 9996;
# 9999, the versions and the copies for a phone, on the client and the pages of 9996; 9963, the newest app for a phone, on the
# client of 9873)
WITHOUT="9200 9201 9610 9612 9613 9730 9731 9720 9740 9790 9791 9795 9796 9797 9798 9867 9870 9871 9872 9873 9893 9907 9910 9911 9913 9921
  9922 9923 9924 9925 9927 9928 9929 9931 9933 9935 9944 9945 9946 9955 9956 9957 9963 9965 9966 9967 9968 9970 9975 9978 9979
  9981 9982 9983 9984 9985 9986 9987 9988 9989 9990 9991 9992 9993 9995 9996 9997 9998 9999"
# (made on top of the pages and the texts of the patches that these tests leave out, and nothing that they look at)
LATER="9910 9911 9913 9921 9922 9924 9925 9927 9928 9929 9931 9933 9935 9944 9945 9946 9955 9956 9957 9963 9965 9966 9967 9968 9970 9975 9978 9979
  9981 9982 9983 9984 9985 9986 9987 9988 9989 9990 9991 9992 9993 9995 9996 9997 9998 9999"
# (a third argument: one patch more, which must fail alone too: <name>.without-<patch>; a fourth: the patches made on
# top of it, which leave with it; a fifth: the start of the names of its own checks, one of which must fail then)
addon_stage() {
  local name=$1 test=$2 alone=${3:-} along=${4:-} own=${5:-} T=$RG_W/$1 kind L v why
  rg_fresh "$T"
  for kind in with without ${alone:+alone}; do
    mkdir -p "$T/$kind"
    if [ $kind = with ]; then why=$(settings_tree "$T/$kind/addon" "$REGRESS_LE_REF")
    elif [ $kind = alone ]; then why=$(settings_tree "$T/$kind/addon" "$REGRESS_LE_REF" $alone $along)
    else why=$(settings_tree "$T/$kind/addon" "$REGRESS_LE_REF" $WITHOUT); fi ||
      { rg_item "$name" FAILED "$why"; rg_rm "$T"; return 1; }
    cp "$HERE/$test" "$T/$kind/"
    mkdir -p "$T/$kind/ref" && cp "$HERE/ref/1.3.2/"* "$T/$kind/ref/"
    echo "cd /storage && TMPDIR=/storage/tmp && mkdir -p \$TMPDIR && export TMPDIR && /usr/bin/python3 -I -B /storage/$test /storage/addon /storage/ref" > "$T/$kind/run.sh"
    rg_log "$RG_W/logs/$name-$kind.log" in_image "$T/$kind"
  done
  v=$(rg_pass "$RG_W/logs/$name-with.log" '^ALL PASSED$')
  rg_item "$name" "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$RG_W/logs/$name-with.log") checks"
  v=$(must_fail "$RG_W/logs/$name-without.log")
  rg_item "$name.without" "$(rg_say "$v")" "without LibreELEC-settings-$(echo $WITHOUT | sed 's/ /, /g'): $(rg_rest "$v")"
  if [ -n "$alone" ]; then
    v=$(must_fail "$RG_W/logs/$name-alone.log")
    if [ -n "$own" ] && [ "${v%% *}" = PASSED ] && ! grep -a -q "^FAIL: $own" "$RG_W/logs/$name-alone.log"; then
      v="FAILED it fails, but on no check of its own ($own): $(rg_last "$RG_W/logs/$name-alone.log")"
    fi
    rg_item "$name.without-$alone" "$(rg_say "$v")" \
      "without LibreELEC-settings-$alone alone${along:+ (and ${along// /, }, made on top of it)}: $(rg_rest "$v")"
  fi
  rg_rm "$T"
}
# (9730: the folder of the trust read and written only as a folder of its own; 9796, 9797, 9873 and 9907 are made on top
# of it, and 9910 to 9929, but 9923, on the texts of these)
stage_client() { addon_stage client client_test.py 9730 "9796 9797 9873 9893 9907 $LATER" 'trust folder: '; }
# (9923: a policy that the storage cannot keep; 9965: what is new in a version, for the page of a phone)
stage_ui() {
  local T=$RG_W/ui-notes v why
  addon_stage ui ui_test.py 9923 "" 'policy not kept: '
  rg_fresh "$T"
  why=$(settings_tree "$T/addon" "$REGRESS_LE_REF" 9965) || { rg_item ui.without-9965 FAILED "$why"; rg_rm "$T"; return 1; }
  mkdir -p "$T/ref" "$T/tmp" && cp "$HERE/ref/1.3.2/"* "$T/ref/" && cp "$HERE/ui_test.py" "$T/"
  echo 'export TMPDIR=/storage/tmp; exec /usr/bin/python3 -I -B /storage/ui_test.py /storage/addon /storage/ref' > "$T/run.sh"
  rg_log "$RG_W/logs/ui-notes.log" in_image "$T"
  v=$(must_fail "$RG_W/logs/ui-notes.log")
  rg_item ui.without-9965 "$(rg_say "$v")" "without LibreELEC-settings-9965 alone: $(rg_rest "$v")"
  rg_rm "$T"
  back_mutants
}

# (3.1) what the client and the page do with the version before, each with one rule changed: <name>|<test>|<file of lib>|<sed>.
# A check of its own must fail ("back: ", "went back: ", "kept here: ").
back_mutants() {
  local T=$RG_W/back m test file prog why L
  rg_fresh "$T"
  why=$(settings_tree "$T/addon" "$REGRESS_LE_REF") || { rg_item back FAILED "$why"; rg_rm "$T"; return 1; }
  while IFS='|' read -r m test file prog; do
    rg_fresh "$T/$m" && mkdir -p "$T/$m/ref" "$T/$m/tmp" && cp -a "$T/addon" "$T/$m/" && cp "$HERE/ref/1.3.2/"* "$T/$m/ref/" &&
      cp "$HERE/$test" "$T/$m/" && sed -i -e "$prog" "$T/$m/addon/resources/lib/$file"
    if cmp -s "$T/$m/addon/resources/lib/$file" "$T/addon/resources/lib/$file"; then
      rg_item "back.$m" FAILED "its text is no longer there"
      continue
    fi
    echo "export TMPDIR=/storage/tmp; exec /usr/bin/python3 -I -B /storage/$test /storage/addon /storage/ref" > "$T/$m/run.sh"
    L=$RG_W/logs/back-$m.log
    rg_log "$L" in_image "$T/$m"
    why=$(grep -a -m 1 -E '^FAIL: (back|went back|kept here|app): ' "$L")
    if [ -n "$why" ] && [ "$(rg_exit "$L")" = 1 ] && grep -a -q '^FAILED: [0-9]* checks$' "$L"; then
      rg_item "back.$m" PASSED "caught: $(echo "$why" | cut -c7-110)"
    else
      rg_item "back.$m" FAILED "not caught: $(rg_last "$L")"
    fi
    rg_rm "$T/$m"
  done <<'MUT'
withdrawn|client_test.py|hades_update.py|s/^    return f'release {serial} has been withdrawn' if withdrawn(t, serial) else ''$/    return ''/
note|client_test.py|hades_update.py|/^def check_back/,/^def secure_boot/s/^    if t.note:$/    if False:/
kept-withdrawn|client_test.py|hades_update.py|s/ or int(serial\[1\]) and withdrawn(trust, int(serial\[1\])):$/:/
kept-link|client_test.py|hades_update.py|s/^        if os.path.islink(copy) or not os.path.isfile(copy):$/        if not os.path.isfile(copy):/
kept-words|client_test.py|hades_update.py|s/r'^VERSION (\[0-9\]\[0-9A-Za-z.-\]{0,15})\$'/r'^VERSION (.*)$'/
app-any-key|client_test.py|hades_update.py|/^def fetch_app/,/^def taken_releases_list/s/^    _verify_one(.*$/    pass/
app-older|client_test.py|hades_update.py|/^def fetch_app/,/^def taken_releases_list/s/a\['serial'\] < taken or/False or/
app-other|client_test.py|hades_update.py|/^def fetch_app/,/^def taken_releases_list/s/ or (a\['serial'\] == taken and taken_digest != digest)//
app-any-page|client_test.py|hades_update.py|/^def fetch_app/,/^def taken_releases_list/s/if not https_url(app\['page'\]) or .*:$/if False:/
app-off|ui_test.py|modules/updates.py|s/^        if not os.path.exists(self.HADES_BROWSER):$/        if False:/
app-stays|ui_test.py|modules/updates.py|s/^            window.clearProperty(self.HADES_APP)$/            pass/
hold|ui_test.py|modules/updates.py|s/^                    hades_update.hold(megabytes, self.HADES_TRUST)$/                    pass/
names|ui_test.py|modules/updates.py|s/^            left, now = (said.split(', ') + \[''\])\[:2\]$/            now, left = (said.split(', ') + [''])[:2]/
words|ui_test.py|modules/updates.py|s/^            text = oe._(35211 if reason == hades_update.WENT_BACK\[0\] else 35212)$/            text = oe._(35211)/
offline|ui_test.py|modules/updates.py|s/^            if here:$/            if False:/
download|ui_test.py|modules/updates.py|s/^        if release is None or listed_here and .*$/        if release is None:/
sure|ui_test.py|modules/updates.py|/^    def hades_go_back_here/,/^    def hades_install_listed/s/DLG_YESNO_NO_BTN/DLG_YESNO_YES_BTN/
settings|ui_test.py|modules/updates.py|s/'before with settings' if restore else 'before'/'before'/
left|ui_test.py|modules/updates.py|/^    def hades_go_back_here/,/^    def hades_install_listed/s/^            if restore:$/            if False:/
MUT
  rg_rm "$T"
}

stage_network() {
  local T=$RG_W/network L v m prog why F=resources/lib/hades_update.py
  rg_fresh "$T"
  why=$(settings_tree "$T/addon" "$REGRESS_LE_REF") || { rg_item network FAILED "$why"; rg_rm "$T"; return 1; }
  network_run() {
    rg_log "$1" unshare -rn sh -c 'ip link set lo up && exec python3 -I -B "$1" "$2"' sh "$HERE/network_test.py" "$2/resources/lib"
  }
  L=$RG_W/logs/network.log
  network_run "$L" "$T/addon"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item network "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$L") checks"
  while IFS='|' read -r m prog; do
    rg_fresh "$T/mut" && cp -a "$T/addon/." "$T/mut/" && sed -i -e "$prog" "$T/mut/$F"
    if cmp -s "$T/mut/$F" "$T/addon/$F"; then rg_item "network.$m" FAILED "its text is no longer there"; continue; fi
    L=$RG_W/logs/network-$m.log
    network_run "$L" "$T/mut"
    v=$(rg_fails "$L" -)
    rg_item "network.$m" "$(rg_say "$v")" "$(rg_rest "$v")"
  done <<'MUT'
redirect|s/^        if not redirect_allowed(req.full_url, newurl):$/        if False:/
user|s/^    if p.username is not None or p.password is not None:$/    if False:/
limit|s/^    if len(data) > limit:$/    if False:/
range|s/^            if not _content_range_is(.*$/            if False:/
digest|s/^            if got.digest.hexdigest() == want and .*$/            if True:/
readback|s/ and _whole(out, size, want):$/:/
kept|s/^        if (st.st_dev, st.st_ino) != (kept.st_dev, kept.st_ino):$/        if False:/
link|/PART_NAME), os.O_RDWR/s/ | os.O_NOFOLLOW//
expired|s/^    if now >= m\['expires_time'\]:$/    if False:/
MUT
  rg_rm "$T"
}

stage_restore() {
  local T=$RG_W/restore kind why v
  rg_fresh "$T"
  for kind in with alone without; do
    mkdir -p "$T/$kind"
    if [ $kind != without ]; then
      why=$(settings_tree "$T/$kind/addon" "$REGRESS_LE_REF" $([ $kind = with ] || echo 9907 9929 9945 9955 9956 9975 9978 9981 9982 9983 9984 9985 9986 9987 9988 9989 9990 9992 9993 9996 9997 9998 9999)) &&
        git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:$SP/scripts/backup-restore" >"$T/$kind/backup-restore"
    else
      why=$(settings_tree "$T/$kind/addon" "$REGRESS_LE_REF" 9612 9613 9731 9740 9790 9791 9795 9798 9867 9872 9893 9907 $LATER) &&
        git -C "$REGRESS_LE_GIT" show "$BEFORE:$SP/scripts/backup-restore" >"$T/$kind/backup-restore"
    fi || { rg_item restore FAILED "${why:-backup-restore not read}"; rg_rm "$T"; return 1; }
    cp "$HERE/restore_test.py" "$T/$kind/"
    # (as at the start that restores: from /, as backup-restore.service runs it)
    echo "cd / && TMPDIR=/storage/tmp && mkdir -p \$TMPDIR && export TMPDIR && /usr/bin/python3 -I -B /storage/restore_test.py /storage/addon /storage/backup-restore" >"$T/$kind/run.sh"
    rg_log "$RG_W/logs/restore-$kind.log" in_image "$T/$kind"
  done
  v=$(rg_pass "$RG_W/logs/restore-with.log" '^ALL PASSED$')
  rg_item restore "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$RG_W/logs/restore-with.log") checks"
  v=$(must_fail "$RG_W/logs/restore-without.log")
  rg_item restore.without "$(rg_say "$v")" \
    "without LibreELEC-settings-9612, 9613, 9731, 9740, 9790, 9791, 9795, 9798, 9867, 9872, 9893, 9907, ${LATER// /, }, backup-restore of $BEFORE: $(rg_rest "$v")"
  v=$(must_fail "$RG_W/logs/restore-alone.log")
  rg_item restore.without-9907 "$(rg_say "$v")" "without LibreELEC-settings-9907 alone (and 9929, 9945, 9955, 9956, 9975, 9978, 9992, 9993 and 9996 to 9999, made on top of it): $(rg_rest "$v")"
  rg_rm "$T"
}

stage_init() {
  local T=$RG_W/init bb L v
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"
  bb=$REGRESS_LE_BUILD/initramfs/usr/bin/busybox
  [ -x "$bb" ] || { rg_item init FAILED "no busybox of the initramfs ($bb)"; return 1; }
  rg_le_tree "$T" packages/sysutils/busybox/scripts/init packages/sysutils/hades-verity/src
  gcc -O2 -std=gnu11 -Wall -Wextra -Werror -o "$T/hades-verity" "$T/packages/sysutils/hades-verity/src/hades-verity.c" ||
    { rg_item init FAILED "hades-verity does not compile"; return 1; }
  git -C "$REGRESS_LE_GIT" show "$BEFORE:packages/sysutils/busybox/scripts/init" > "$T/init.before" ||
    { rg_item init FAILED "no init at $BEFORE"; return 1; }
  L=$RG_W/logs/init.log
  rg_log "$L" bash "$HERE/init_test.sh" "$bb" "$T/packages/sysutils/busybox/scripts/init" "$T/hades-verity"
  v=$(rg_pass "$L" '^[1-9][0-9]* of [1-9][0-9]* mutations caught$' '^  FAIL|NOT caught|^INIT FAILED')
  rg_item init "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^  ok ' "$L") checks"
  L=$RG_W/logs/init-before.log
  rg_log "$L" bash "$HERE/init_test.sh" "$bb" "$T/init.before"
  v=$(rg_fails "$L" - '^  FAIL')
  rg_item init.before "$(rg_say "$v")" "the init of $BEFORE: $(rg_rest "$v")"
  rg_rm "$T"
}

# Use the recipe's add-on and the BusyBox of the initramfs. The test moves
# every path under a private temporary directory. No disk or VM is needed.
stage_other() {
  local T=$RG_W/other bb L v why I=packages/sysutils/busybox/scripts/init
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"
  bb=$REGRESS_LE_BUILD/initramfs/usr/bin/busybox
  [ -x "$bb" ] || { rg_item other FAILED "no busybox of the initramfs ($bb)"; return 1; }
  rg_le_tree "$T" "$I"
  why=$(settings_tree "$T/addon" "$REGRESS_LE_REF") ||
    { rg_item other FAILED "$why"; rg_rm "$T"; return 1; }
  L=$RG_W/logs/other.log
  rg_log "$L" python3 -I -B "$HERE/other_test.py" "$T/addon" "$T/$I" "$bb"
  v=$(rg_pass "$L" '^OK$' '^(FAIL|ERROR)')
  if [ "$(grep -ac '^test_.* \.\.\. ok$' "$L")" -ne 28 ]; then
    rg_item other FAILED "the 28 checks of the selected build did not all run"
  else
    rg_item other "$(rg_say "$v")" "$(rg_rest "$v")"
  fi
  # (3.0: a drive prepared for Secure Boot; each with one rule taken out must fail)
  local id file expr what
  while IFS='~' read -r id file expr where what; do
    cp "$T/$file" "$T/kept"
    sed -i "$expr" "$T/$file"
    L=$RG_W/logs/other.$id.log
    rg_log "$L" python3 -I -B "$HERE/other_test.py" "$T/addon" "$T/$I" "$bb"
    if cmp -s "$T/kept" "$T/$file"; then rg_item other.mut.$id FAILED "it changes nothing ($what)"
    elif grep -a -q "^FAIL: $where " "$L"; then rg_item other.mut.$id PASSED "$what: $where fails"
    else rg_item other.mut.$id FAILED "$where passes ($what)"; fi
    cp "$T/kept" "$T/$file"
  done << MUT
S1~$I~s/^  if \[ "\$HADES_DRIVE_SB" = yes \] && { ! hades_sb_installed .*; then\$/  if false; then/~test_prepared_for_secure_boot~a build that nothing could sign is asked about
S2~$I~s/^  \[ "\$HADES_DRIVE_SB" = yes \] || ! hades_sb_installed || facts=34677\$/  :/~test_prepared_for_secure_boot~what follows for Secure Boot is not said
S3~addon/resources/lib/hades_update.py~s/return 'secureboot=no' not in f.read().split()/return True/~test_secure_boot_is_the_start~Secure Boot off is not looked at
S4~addon/resources/lib/modules/updates.py~s/dialog.textviewer(title, oe._(34689))/pass/~test_dialog~the settings do not say what follows
MUT
  rg_rm "$T"
}

stage_channel() {
  local T=$RG_W/channel L v
  rg_le_tree "$T/now" "$CH"
  rg_fresh "$T/before"
  git -C "$REGRESS_LE_GIT" archive "$BEFORE" "$CH" | tar -x -C "$T/before" ||
    { rg_item channel FAILED "no $CH at $BEFORE"; return 1; }
  L=$RG_W/logs/channel.log
  rg_log "$L" bash "$HERE/channel_test.sh" "$T/now/$CH"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item channel "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$L") checks"
  L=$RG_W/logs/channel-before.log
  rg_log "$L" bash "$HERE/channel_test.sh" "$T/before/$CH"
  v=$(rg_fails "$L" -)
  rg_item channel.before "$(rg_say "$v")" "the package of $BEFORE: $(rg_rest "$v")"
  rg_rm "$T"
}

stage_compat() {
  local T=$RG_W/compat cv c v why L r
  rg_rm "$T"
  mkdir -p "$T/run/old" "$T/run/keys" "$T/run/ref"
  why=$(settings_tree "$T/run/addon" "$REGRESS_LE_REF") || { rg_item compat FAILED "$why"; rg_rm "$T"; return 1; }
  for cv in $PUBLISHED; do
    c=${cv%%=*}; v=${cv#*=}
    why=$(settings_tree "$T/src-$v" "$c") || { rg_item compat FAILED "$v ($c): $why"; rg_rm "$T"; return 1; }
    mkdir -p "$T/run/old/$v"
    cp "$T/src-$v/resources/lib/hades_update.py" "$T/run/old/$v/"
    rg_rm "$T/src-$v"
  done
  for r in hades-1.pub hades-2.pub; do
    git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:$CH/keys/$r" > "$T/run/keys/$r" || { rg_item compat FAILED "no $CH/keys/$r"; return 1; }
  done
  cp "$HERE/ref/1.3.2/"* "$T/run/ref/"
  cp "$HERE/compat_test.py" "$T/run/"
  echo 'cd /storage && TMPDIR=/storage/tmp && mkdir -p $TMPDIR && export TMPDIR && /usr/bin/python3 -I -B /storage/compat_test.py /storage/addon /storage/old /storage/ref /storage/keys' > "$T/run/run.sh"
  L=$RG_W/logs/compat.log
  rg_log "$L" in_image "$T/run"
  v=$(rg_pass "$L" '^ALL PASSED$')
  rg_item compat "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^ok: ' "$L") checks on $(echo $PUBLISHED | wc -w) published clients"
  rg_rm "$T"
}

rg_main "client network ui init other channel compat restore" "$@"
