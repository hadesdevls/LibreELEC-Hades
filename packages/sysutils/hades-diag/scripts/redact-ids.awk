# SPDX-License-Identifier: GPL-2.0-or-later
# Hades diagnostics: what tells who someone is, where they live or which machine this is, in what the system
# says of itself, replaced by a marker (busybox awk, LC_ALL=C; run by redact.sh, which says where each file
# goes). A marker names what was there and is the same for the same value everywhere on this system: a
# secret of this system (KEYFILE) and the value give it, through SHA-256, and without that secret it cannot
# be turned back. Two lines that name the same address name the same marker; nothing in it is the address.
#   - IPv4 addresses, with the class of address in the marker (lan-ip, linklocal-ip, cgnat-ip, ip) and two
#     parts: the first the same for every address of one /24 network, the second for the address itself.
#     Left as they are: 0.0.0.0/8, loopback, multicast, 240/4 and 255.x (netmasks, broadcast), and a few
#     public resolvers (they tell which DNS is set, and nobody by it).
#   - IPv6 addresses likewise (the first part for the /64 network), but ::, ::1 and multicast.
#   - MAC and Bluetooth addresses (also with "-" between the groups, as a MAC typed for Kodi's Wake-on-LAN may
#     be, in the names connman gives its services, and in the names BlueZ gives its devices,
#     dev_AA_BB_CC_DD_EE_FF), but all-zero, broadcast and the group addresses of IPv4 and IPv6 multicast and
#     of IEEE 802.1 (01:00:5e, 33:33, 01:80:c2).
#   - UUIDs (partitions, the graphics card), and the serial numbers of FAT and NTFS volumes where a UUID
#     goes (also the one that GRUB's menu looks for, search --fs-uuid); the Bluetooth base UUIDs stay (they
#     name profiles, not devices).
#   - Serial numbers that hardware reports (displays, graphics cards, USB devices), the GPU PDI of NVIDIA,
#     and in an EDID that is printed as rows of hex, its serial number and serial string (see edid()); also as
#     lsusb -v ("iSerial <index> <string>"), lspci -vvv ("Device Serial Number <eight groups>") and the kernel's
#     list of input devices ("U: Uniq=", a USB device's serial number) print them (hwserials()).
#   - SSH fingerprints, public keys and the "randomart" of a key.
#   - Network names (SSID) as iwd, connman and wpa_supplicant write them, and in the column of names of
#     connmanctl services (cmrow()).
#   - Names of computers of the home network in addresses (no dot, or .local, .lan, .home and the like),
#     and the name of this system (HOST): where a line names it as such (host()), and, where it is a name of
#     its own and no word that the logs use, wherever it stands as a word, in any letter case (hostword()).
#   - The names of the Bluetooth devices that BlueZ keeps (NAMES), [bt-name-...]: macOS names the keyboard of
#     a Mac "Magic Keyboard de Juan", and the kernel, systemd-logind and Kodi write that name in their logs.
#     Each is found by its bytes, never as a regular expression, as a word of its own, the longest first. One
#     that would take ordinary words of the logs with it (shorter than 6 bytes, or one word of the letters A to
#     Z alone, such as "TV", "K" or "Keyboard"), or that a marker could hold, is taken only where a line names
#     an input device (btctx()).
#   - The names of the profiles of Kodi (NAMES too, each after a byte 001), which people give after themselves:
#     found as those are, with the marker that the folder of the profile has, [name-...]; one that is short, or one
#     plain word, only where the line says "profile".
#   - Each name in a path of a drive, of a media folder of /storage and of a share of the network, and the
#     labels of drives: [volume-...], [share-...] and [name-...], with the extension of a file kept. A drive
#     is often named after its owner, and the folder of a film after the film (mpaths()). So are the share of
#     a drive in the configuration of Samba ("[<name>]" over "path = /media/<name>", smbsec()) and the folder
#     of a profile of Kodi (profiles/<name>, profiles()).
#   - Names that nothing in their form tells, by the words around them (said()): a computer that is not found, a
#     client of the event server, a profile of Kodi, who tried to come in over SSH, a path of an NFS share with no
#     address; the title of a film and a search in the JSON or the Python of an add-on, and who somebody is and where
#     in the data of an account (titles(), account()); a share that is mounted, with its user and domain (netmount(),
#     [user-...]), or written with no kind of address, "//NAS/Films" (netpath()); the serial number of a disk in
#     /dev/disk/by-id (byid()); and the user of an account, a torrent and a place on the map (rest()).
# What stays, because it says what the machine is and not whose: makes and models, the names that devices
# and drivers give themselves, public server names, ports, prefix lengths, and the time zone.
# Variables: KEYFILE (its first line is the secret; without it a marker has no second part), TMP (a file
# for the hashing, that nobody else writes), HOST (this system's network name), NAMES (a file with the names
# of the Bluetooth devices, one a line, as MODE "btlist" prints them, and those of the profiles of Kodi, each
# after a byte 001), MODE ("edid": the input is an EDID as
# `od -An -v -tx1` prints it, and what comes out is that EDID without its serial numbers, as octal escapes
# for printf; "btlist": the input is files of BlueZ, and what comes out is the names in them, one a line;
# "btmark": the same, as "Name: <marker>" and "Alias: <marker>").
# The time stays linear in the length of a line: each rule looks for its next match after the last one.
# A line of 32767 characters or more is left out, as redact.sed leaves it out (and says so in its place).

BEGIN {
	KEY = ""
	if (KEYFILE != "" && (getline KEY < KEYFILE) <= 0) KEY = ""
	if (KEYFILE != "") close(KEYFILE)
	if (KEY !~ /^[0-9a-f]+$/ || TMP == "") KEY = ""
	if (HOST !~ /^[A-Za-z0-9][A-Za-z0-9.-]*$/ || tolower(HOST) == "libreelec" || tolower(HOST) == "localhost" || length(HOST) < 2) HOST = ""
	for (i = 0; i < 256; i++) HX[sprintf("%02x", i)] = i
	for (i = 1; i < 256; i++) ORD[sprintf("%c", i)] = i
	split("82 69 68 65 67 84 69 68", RED, " ")
	# (public resolvers: which DNS is set is worth knowing, and it says nothing of anybody)
	split("1.1.1.1 1.0.0.1 8.8.8.8 8.8.4.4 9.9.9.9 149.112.112.112 208.67.222.222 208.67.220.220", P4, " ")
	for (i in P4) KEEP4[P4[i]] = 1
	NROWS = 0; NB = 0; ND = 0
	# (the names in paths that are kept as they are: those that the structure of a Blu-ray, a DVD or an HD DVD
	# gives its folders and files, and the folders of /storage that the system makes and names)
	split("bdmv playlist stream clipinf jar backup bdjo auxdata meta ssif tn dl certificate aacs bdsvm duplicate makemkv video_ts audio_ts hvdvd_ts adv_obj", T, " ")
	for (i in T) DISCDIR[T[i]] = 1
	split("index.bdmv movieobject.bdmv id.bdmv sound.bdmv app.discroot.crt bu.discroot.crt unit_key_ro.inf mkb_ro.inf contentrevocation.lst", T, " ")
	for (i in T) DISCFILE[T[i]] = 1
	split("videos music pictures tvshows movies downloads recordings emulators roms picons backup screenshots", T, " ")
	for (i in T) STOREDIR[T[i]] = 1
	split("logfiles lost+found", T, " ")
	for (i in T) STOREKEEP[T[i]] = 1
	# (the labels of the partitions of LibreELEC and the ones that Windows and its tools give: no one's name)
	split("libreelec|storage|system|efi|esp|boot|recovery|winre_drv|windows re|efi system partition|basic data partition|microsoft reserved partition", T, "|")
	for (i in T) LABELKEEP[T[i]] = 1
	# (the extensions that a name keeps, those of subtitles, and the languages before one of them; the classes and
	# words of the markers, see ismarker(). Looked up in arrays: busybox awk compiles a regular expression that is
	# held in a string each time it is used, 150 us for one this long)
	split("mkv mk3d mka mp4 m4v m4a mov avi wmv asf flv webm ts m2ts mts m2t tp trp mpg mpeg vob ifo bup iso img bdmv mpls clpi bdjo jar crt inf cer tbl lst evo divx ogv ogm ogg rmvb 3gp wtv strm mp3 flac aac ac3 eac3 dts thd opus wav wma ape wv dsf dff srt ass ssa sub idx sup vtt smi jpg jpeg png gif bmp tbn webp nfo cue m3u m3u8 pls xsp zip rar 7z xml txt bin properties otf ttf fnt json log tar gz xz zst", T, " ")
	for (i in T) EXT[T[i]] = 1
	split("srt ass ssa sub idx sup vtt smi", T, " ")
	for (i in T) SUBX[T[i]] = 1
	split("en eng es spa fr fre fra de ger deu it ita pt por pb nl dut nld sv swe no nor nb nob da dan fi fin pl pol ru rus ja jpn zh chi zho ko kor ar ara he heb hu hun cs cze ces el gre ell tr tur ro rum ron hi hin th tha vi vie id ind ms may msa uk ukr bg bul hr hrv sr srp sk slo slk sl slv et est lv lav lt lit fa per fas ca cat eu baq eus gl glg is ice isl und forced sdh cc default", T, " ")
	for (i in T) LANG[T[i]] = 1
	split("lan-ip linklocal-ip cgnat-ip ip ip6 ula-ip6 linklocal-ip6 mac uuid serial ssid ssh-key lan-name bt-name volume share name user", T, " ")
	for (i in T) MKCLS[T[i]] = 1
	split("hostname randomart redacted redacted-long redacted-line email", T, " ")
	for (i in T) MKWORD[T[i]] = 1
	# (Hades: the words that the logs use themselves, and that a system can be named as well: such a name is taken
	# only where a line names it as the name of the system (host()), never as any word (hostword()). The words of
	# four characters or more of 18 diagnostics of 17 PCs that name a computer too, and desktop and htpc)
	split("arch audio black bluetooth cinema client computer control daemon data default delta desktop display empty ethernet false family game generic hades home host htpc input intel kernel kodi libreelec linux local localhost machine main master media monitor multimedia network node none null nvidia output player plex public radeon remote root router samsung screen server service share sound storage stream system test titan true unknown user video white wifi windows xbmc", T, " ")
	for (i in T) HOSTKEEP[T[i]] = 1
	HOSTWORD = hostname_word(HOST)
	phrases()
	# (the digests: made in batches where markers can wait for them, and kept across the files of one run)
	DEFER = (MODE == "log" || MODE == ""); NQ = 0; NBUF = 0; PHN = 0; NDP = 0
	if (DGFILE != "" && KEY != "") dgload()
	# (the names of Bluetooth devices: 256 at most, of which 64 are looked for in every line)
	NBC = 0; NBS = 0; NBW = 0; NPW = 0
	if (NAMES != "") {
		while (NBC < 256 && (getline v < NAMES) > 0) btadd(v)
		close(NAMES)
		btsort()
	}
}

# ---- markers
# The first 8 hex digits of SHA-256 of the secret, the class and the value; "" without the secret. They are made
# in batches, not with a process each: in a log (MODE "log") or a file of the system (MODE ""), a value seen for
# the first time gets a placeholder, "\034<number>:", the lines that come out are held (emit()), and once 256
# values wait, or 4096 lines, one sha256sum hashes them all and the digests take the places of the placeholders
# (flushq()). The digests made are kept for the other files of the same run of redact.sh (DGFILE). Two budgets,
# each of 20000 new values a run of awk: the names in paths (volume, share, name), and all the rest; past it, a
# marker has no second part. In the modes that print a marker at once (btmark), a value is hashed by itself.
function digest(cls, v,   k, p) {
	k = cls SUBSEP v
	if (k in DG) return DG[k]
	if (KEY == "") return ""
	p = (cls == "volume" || cls == "share" || cls == "name")
	if (p ? NDP >= 20000 : ND >= 20000) return ""
	if (p) NDP++; else ND++
	NDG++
	if (!DEFER) return DG[k] = hashnow(cls, v)
	PHN++; NQ++
	QI[NQ] = PHN; PK[PHN] = k
	printf "%s\n%s\n%s\n", KEY, cls, v > (TMP "." NQ)
	close(TMP "." NQ)
	return DG[k] = "\034" PHN ":"
}
function hashnow(cls, v,   c, h) {
	printf "%s\n%s\n%s\n", KEY, cls, v > TMP
	close(TMP)
	c = "sha256sum " TMP
	h = ""
	c | getline h
	close(c)
	h = substr(h, 1, 8)
	return (h ~ /^[0-9a-f]{8}$/) ? h : ""
}
# The first n digits of a digest, or the place of them while it waits: "\034<number>:<n>\034"
function part(h, n) { return (substr(h, 1, 1) == "\034") ? h n "\034" : substr(h, 1, n) }
function mark(cls, v, n,   h) {
	h = digest(cls, v)
	return "[" cls (h == "" ? "" : "-" part(h, n)) "]"
}
# An address: [class-NNNN.HHHH], NNNN the same for its whole network, HHHH its own.
function pair(cls, net, a,   h1, h2) {
	h1 = digest(cls "/net", net)
	h2 = digest(cls, a)
	if (h1 == "" || h2 == "") return "[" cls "]"
	return "[" cls "-" part(h1, 4) "." part(h2, 4) "]"
}
# The values that wait, hashed by one sha256sum (a file each, TMP.1 to TMP.NQ), and the held lines, with the
# digests in the places of their placeholders, printed. A digest that could not be made is "x" (no hex digit:
# it cannot be taken for one).
function flushq(   i, c, line, f, id, files, nf) {
	if (NQ) {
		files = ""
		for (i = 1; i <= NQ; i++) files = files " " TMP "." i
		c = "sha256sum" files
		while ((c | getline line) > 0) {
			f = line; sub(/^[0-9a-f]+  /, "", f)
			i = substr(f, length(TMP) + 2) + 0
			if (substr(f, 1, length(TMP) + 1) == TMP "." && i >= 1 && i <= NQ && line ~ /^[0-9a-f]{64}  /) {
				id = QI[i]; PH[id] = substr(line, 1, 8); DG[PK[id]] = PH[id]; NEW[PK[id]] = 1
			}
		}
		close(c)
		nf = 0
		for (i = 1; i <= NQ; i++) if (!(QI[i] in PH)) { PH[QI[i]] = "failedfa"; DG[PK[QI[i]]] = PH[QI[i]]; nf++ }
		# (the lines of this batch say "failed" where a digest was to be: one line before them says why. It is the
		# only line that the filter adds, and shutdown.sh, which counts the lines of the filter, knows it)
		if (nf) { out1("[the filter could not make " nf " digests: sha256sum gave none for them; their markers say failed]"); NFAIL += nf }
		NQ = 0
	}
	for (i = 1; i <= NBUF; i++) out1(index(BUF[i], "\034") ? resolve(BUF[i]) : BUF[i])
	NBUF = 0; HBY = 0
}
function resolve(s,   out, t, j) {
	out = ""
	while (match(s, /\034[0-9]+:[0-9]+\034/)) {
		t = substr(s, RSTART + 1, RLENGTH - 2); j = index(t, ":")
		out = out substr(s, 1, RSTART - 1) substr(PH[substr(t, 1, j - 1)], 1, substr(t, j + 1) + 0)
		s = substr(s, RSTART + RLENGTH)
	}
	return out s
}
# What the files before this one in the same run of redact.sh worked out, and what this one adds for those after
# it, a line each: "D<class and value>\035<digest>" and "P<key of PNC>\035<the result of the name>" (a key with a
# line end or a byte 035 in it is not kept; the file is in the folder of the run, readable by root only, in RAM)
function dgload(   line, i, k) {
	while ((getline line < DGFILE) > 0) {
		if (!(i = index(line, "\035"))) continue
		k = substr(line, 2, i - 2)
		if (substr(line, 1, 1) == "D") { if (substr(line, i + 1) ~ /^[0-9a-f]{8}$/) DG[k] = substr(line, i + 1) }
		else if (substr(line, 1, 1) == "P" && NPNC < 50000) { NPNC++; PNC[k] = substr(line, i + 1) }
	}
	close(DGFILE)
}
function dgsave(   k, r) {
	for (k in NEW) if (DG[k] ~ /^[0-9a-f]{8}$/ && !index(k, "\n") && !index(k, "\035")) print "D" k "\035" DG[k] >> DGFILE
	for (k in NEWP) {
		r = index(PNC[k], "\034") ? resolve(PNC[k]) : PNC[k]
		if (!index(k, "\n") && !index(k, "\035") && !index(r, "\n") && r !~ /-fail(ed)?[].]/) print "P" k "\035" r >> DGFILE
	}
	close(DGFILE)
}
# Each rule looks at a line again from where its last match ended, and each look costs the length of what
# is left: a line with thousands of matches would cost their number times its length. After 1024 matches in
# one line, the line is left out (and says so in its place): no log line of a system has that many
# addresses, and the time stays within the length of the line times 1024.
function more() {
	if (++NM <= 1024) return 1
	TOOMANY = 1
	return 0
}
# The names in the paths of a line count apart, 4096 at most, more than the 1024 matches of more(): a path of
# thousands of names ("/var/media/USB/a b/a b/...") was marked to the last of them, 8 such lines in 7 s, to be left
# out after for its length; a line with a few hundred paths of a few names each stays as it was. Past them the line
# is left out, and says so in its place.
function mname() {
	if (++NMN <= 4096) return 1
	TOOMANY = 2
	return 0
}
# Whether v is a marker of this filter (or a redaction of redact.sed), in the very form that they write it: it is
# not marked again. A class of theirs with a digest of 6 hex digits, or of 4 and 4, or with none (or the
# placeholder of a digest), and the words that redact.sed and the rules write. A name of a folder such as
# "[juan]" or "[4k]" is no marker.
function ismarker(v,   t) {
	if (substr(v, 1, 1) != "[" || v !~ /^\[[a-z0-9.:\034-]+\]$/) return 0
	t = substr(v, 2, length(v) - 2)
	if ((t in MKWORD) || (t in MKCLS)) return 1
	if (!match(t, /-[^-]*$/)) return 0
	return (substr(t, 1, RSTART - 1) in MKCLS) && substr(t, RSTART + 1) ~ /^([0-9a-f]{6}|failed|\034[0-9]+:6\034|([0-9a-f]{4}|fail|\034[0-9]+:4\034)\.([0-9a-f]{4}|fail|\034[0-9]+:4\034))$/
}
function lastc(s) { return substr(s, length(s), 1) }
function hexof(v,   i, r) {
	r = ""
	for (i = 1; i <= length(v); i++) r = r sprintf("%02x", ORD[substr(v, i, 1)])
	return r
}

# ---- IPv4
function ip4(s,   out, m, prv, nxt, n, P, i, ok) {
	if (s !~ /[0-9]\.[0-9]+\.[0-9]+\.[0-9]/) return s
	out = ""
	while (more() && match(s, /[0-9]+(\.[0-9]+)+/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		prv = lastc(out); nxt = substr(s, 1, 1)
		# (a version: "v1.2.3.4", "alsa-lib-1.2.15.1", or five parts)
		if (prv ~ /[A-Za-z0-9_.-]/ || nxt ~ /[A-Za-z_]/ || split(m, P, "[.]") != 4) { out = out m; continue }
		ok = 1
		for (i = 1; i <= 4; i++) if (length(P[i]) > 3 || P[i] + 0 > 255) ok = 0
		out = out (ok ? ip4mark(m, P) : m)
	}
	return out s
}
function ip4mark(a, P,   x, y, c) {
	x = P[1] + 0; y = P[2] + 0
	if (x == 0 || x == 127 || x >= 224 || (a in KEEP4)) return a
	if (x == 10 || (x == 172 && y >= 16 && y <= 31) || (x == 192 && y == 168)) c = "lan-ip"
	else if (x == 169 && y == 254) c = "linklocal-ip"
	else if (x == 100 && y >= 64 && y <= 127) c = "cgnat-ip"
	else c = "ip"
	return pair(c, (P[1] + 0) "." (P[2] + 0) "." (P[3] + 0), (P[1] + 0) "." (P[2] + 0) "." (P[3] + 0) "." (P[4] + 0))
}

# ---- IPv6
function ip6(s,   out, m, prv, nxt) {
	if (s !~ /::|[0-9A-Fa-f]:[0-9A-Fa-f]+:[0-9A-Fa-f]+:[0-9A-Fa-f]+:[0-9A-Fa-f]+:[0-9A-Fa-f]+:[0-9A-Fa-f]+:[0-9A-Fa-f]/) return s
	out = ""
	while (more() && match(s, /[0-9A-Fa-f]*:[0-9A-Fa-f:.]*:[0-9A-Fa-f:.]*(%[A-Za-z0-9_.-]+)?/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		prv = lastc(out); nxt = substr(s, 1, 1)
		# (not a word that ends in "::" or goes on after the address: C++ names, labels)
		if (prv ~ /[A-Za-z0-9_]/ || nxt ~ /[A-Za-z0-9_]/) out = out m
		else out = out ip6tok(m)
	}
	return out s
}
# An address as netstat or ip prints it: with a zone after "%", or a port after the last colon.
function ip6tok(t,   z, i, r, a, p) {
	z = ""
	if ((i = index(t, "%")) > 0) { z = substr(t, i); t = substr(t, 1, i - 1) }
	if (substr(t, 1, 3) == ":::") return t z
	# (netstat writes the port after the address with a colon: there, a last group of digits is the port
	# where what is before it is an address; elsewhere, it is a part of the address where that makes one)
	if (NETSTAT && match(t, /:[0-9]+$/)) {
		a = substr(t, 1, RSTART - 1); p = substr(t, RSTART)
		r = ip6val(a)
		if (r != "") return r p z
	}
	r = ip6val(t)
	if (r != "") return r z
	if (match(t, /:[0-9]+$/)) {
		a = substr(t, 1, RSTART - 1); p = substr(t, RSTART)
		r = ip6val(a)
		if (r != "") return r p z
	}
	return t z
}
# The marker of an IPv6 address, the address itself where it stays, or "" when t is none.
function ip6val(t,   n, G, i, g, dbl, full, E, k, f, v4, P, z) {
	if (t ~ /:::/ || t ~ /^:[^:]/ || t ~ /[^:]:$/) return ""
	if (index(t, ".")) {
		if (tolower(substr(t, 1, 7)) != "::ffff:") return ""
		v4 = substr(t, 8)
		if (v4 !~ /^[0-9]+\.[0-9]+\.[0-9]+\.[0-9]+$/ || split(v4, P, "[.]") != 4) return ""
		for (i = 1; i <= 4; i++) if (length(P[i]) > 3 || P[i] + 0 > 255) return ""
		return substr(t, 1, 7) ip4mark(v4, P)
	}
	dbl = 0
	for (i = 1; i < length(t); i++) if (substr(t, i, 2) == "::") dbl++
	if (dbl > 1) return ""
	n = split(t, G, ":")
	g = 0
	for (i = 1; i <= n; i++) {
		if (G[i] == "") continue
		if (G[i] !~ /^[0-9A-Fa-f]+$/ || length(G[i]) > 4) return ""
		g++
	}
	if (dbl == 0 && (n != 8 || g != 8)) return ""
	if (dbl == 1 && g > 7) return ""
	# the eight groups, as numbers ("::" stands for as many zero groups as are missing)
	k = 0; z = 0
	for (i = 1; i <= n; i++) {
		if (G[i] == "") {
			if (!z) for (f = 0; f < 8 - g; f++) E[++k] = 0
			z = 1
		} else E[++k] = ("0x" G[i]) + 0
	}
	if (k != 8) return ""
	full = ""
	for (i = 1; i <= 8; i++) full = full (i > 1 ? ":" : "") sprintf("%x", E[i])
	# (unspecified, loopback, multicast, and fe80:: itself: the prefix of every link-local address)
	if (full == "0:0:0:0:0:0:0:0" || full == "0:0:0:0:0:0:0:1" || E[1] >= 65280 || full == "fe80:0:0:0:0:0:0:0") return t
	if (E[1] >= 65152 && E[1] <= 65215) return mark("linklocal-ip6", full, 6)
	return pair((E[1] >= 64512 && E[1] <= 65023) ? "ula-ip6" : "ip6", sprintf("%x:%x:%x:%x", E[1], E[2], E[3], E[4]), full)
}

# ---- MAC and Bluetooth addresses: six groups of two hex digits, not a part of a longer such run
function macs(s,   out, m, prv, left, right, n, w, j) {
	if (s !~ /[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:[0-9A-Fa-f][0-9A-Fa-f]:/) return s
	out = ""
	# (a run of groups of two hex digits, as long as it goes to the right)
	while (more() && match(s, /[0-9A-Fa-f][0-9A-Fa-f](:[0-9A-Fa-f][0-9A-Fa-f])+/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		prv = lastc(out)
		left = 0
		if (prv ~ /[A-Za-z0-9_]/) {
			# its first two digits end a word, as in "mac:aa:bb:...": they stay
			out = out substr(m, 1, 3)
			m = substr(m, 4)
		} else if (prv == ":") {
			# a group of hex digits before it that the run did not take: an IPv6 address
			# ("2001:db8:aa:bb:cc:dd:ee:ff"), a key, a dump. A word before it, as in "bssid:aa:...", has a
			# letter that is no hex digit.
			w = ""
			for (j = length(out) - 1; j > 0 && length(w) < 6 && substr(out, j, 1) ~ /[0-9A-Za-z_]/; j--) w = substr(out, j, 1) w
			left = w ~ /^[0-9A-Fa-f]+$/ && length(w) <= 4
		}
		right = substr(s, 1, 1) ~ /[0-9A-Fa-f]/ || (substr(s, 1, 1) == ":" && substr(s, 2, 1) ~ /[0-9A-Fa-f]/)
		n = (length(m) + 1) / 3
		out = out ((n == 6 && !left && !right) ? macmark(m) : m)
	}
	return out s
}
# Hades: a MAC address with "-" between its six groups (AA-BB-CC-DD-EE-FF: a MAC typed for Kodi's Wake-on-LAN,
# which Kodi writes in its log as it was typed), not a part of a longer run of such groups (the serial number of a
# PCIe device has eight) nor of a word: the marker of the same address written with ":"
function macsdash(s,   out, m) {
	if (s !~ /[0-9A-Fa-f][0-9A-Fa-f]-[0-9A-Fa-f][0-9A-Fa-f]-[0-9A-Fa-f][0-9A-Fa-f]-[0-9A-Fa-f][0-9A-Fa-f]-/) return s
	out = ""
	while (more() && match(s, /[0-9A-Fa-f][0-9A-Fa-f](-[0-9A-Fa-f][0-9A-Fa-f])+/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		if (RLENGTH != 17 || lastc(out) ~ /[A-Za-z0-9_-]/ || substr(s, 1, 1) ~ /[A-Za-z0-9_-]/) { out = out m; continue }
		gsub(/-/, ":", m)
		out = out macmark(m)
	}
	return out s
}
function macmark(m,   l) {
	l = tolower(m)
	if (l == "00:00:00:00:00:00" || l == "ff:ff:ff:ff:ff:ff") return m
	# (the group addresses of IPv4 and IPv6 multicast and of IEEE 802.1 bridges: of a multicast, not of a device.
	# Not every address with the group bit: a Bluetooth address is written with its most significant byte
	# first, and half of the random addresses of Bluetooth LE devices would look like a group address)
	if (l ~ /^(01:00:5e|33:33|01:80:c2):/) return m
	return mark("mac", l, 6)
}
function colons(h,   i, r) {
	r = ""
	for (i = 1; i <= 11; i += 2) r = r (i > 1 ? ":" : "") substr(h, i, 2)
	return r
}

# ---- BlueZ's names of its devices (on D-Bus, and in its log and in the log of the settings add-on), the
# address with "_" for ":" (/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF): the marker of the address
function bluez(s,   out, m) {
	if (s !~ /dev_[0-9A-Fa-f][0-9A-Fa-f]_[0-9A-Fa-f][0-9A-Fa-f]_/) return s
	out = ""
	while (more() && match(s, /dev_[0-9A-Fa-f][0-9A-Fa-f](_[0-9A-Fa-f][0-9A-Fa-f])+/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		# (six groups, not the end of a longer word nor a part of a longer run of hex digits)
		if (lastc(out) ~ /[A-Za-z0-9]/ || length(m) != 21 || substr(s, 1, 1) ~ /[0-9A-Fa-f]/) { out = out m; continue }
		m = substr(m, 5)
		gsub(/_/, ":", m)
		out = out "dev_" macmark(m)
	}
	return out s
}

# ---- UUIDs
function uuids(s,   out, m, prv, nxt, l) {
	if (s !~ /[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f]-[0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f][0-9A-Fa-f]-/) return s
	out = ""
	while (more() && match(s, /[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		prv = lastc(out); nxt = substr(s, 1, 1)
		l = tolower(m)
		if (prv ~ /[0-9A-Fa-f]/ || nxt ~ /[0-9A-Fa-f-]/ || l == "00000000-0000-0000-0000-000000000000" || l ~ /-0000-1000-8000-00805f9b34fb$/) out = out m
		else out = out mark("uuid", l, 6)
	}
	return out s
}
# After UUID=, PARTUUID= and by-uuid/ (the kernel's command line, the init, mounts), also with the value between
# quotes as blkid writes it (UUID="1234-ABCD", in the log of the installer and in Submit Log): what is not marked yet,
# as the serial number of a FAT volume ("1234-ABCD"), of an NTFS volume (16 hex digits) or the PARTUUID of
# an MBR partition ("1234abcd-01").
function uuidvals(s,   out, m, i, v) {
	out = ""
	while (more() && match(s, /([Pp][Aa][Rr][Tt])?[Uu][Uu][Ii][Dd][=\/]"?[0-9A-Fa-f][0-9A-Fa-f-]*/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		i = match(m, /[=\/]"?/) + RLENGTH - 1
		v = substr(m, i + 1)
		if (substr(s, 1, 1) ~ /[A-Za-z0-9_]/ || length(v) < 8) out = out m
		else out = out substr(m, 1, i) mark("uuid", tolower(v), 6)
	}
	return out s
}
# The same in the names of systemd units, where "-" is written "\x2d": dev-disk-by\x2duuid-1234\x2dABCD.device
function escuuids(s,   out, m, i, v) {
	out = ""
	while (more() && match(s, /by\\x2d(part)?uuid-[0-9A-Fa-f]+(\\x2d[0-9A-Fa-f]+)*/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		i = index(m, "uuid-") + 4
		v = substr(m, i + 1)
		gsub(/\\x2d/, "-", v)
		out = out substr(m, 1, i) mark("uuid", tolower(v), 6)
	}
	return out s
}
# Hades: GRUB's search for a file system by its identifier, in the menu that Submit Log sends ("search --no-floppy
# --fs-uuid --set=root --hint=... 1234-ABCD", the serial number of the boot partition): the identifier, the last
# word of the line, has the marker that the same value has after UUID= on the line of the kernel below it
function grubsearch(s,   v) {
	if (s !~ /(^|[ \t])search[ \t]/ || !match(s, /[ \t][0-9A-Fa-f][0-9A-Fa-f-]*[ \t]*$/)) return s
	v = substr(s, RSTART + 1, RLENGTH - 1); sub(/[ \t]+$/, "", v)
	if (length(v) < 8 || v !~ /[0-9]/) return s
	return substr(s, 1, RSTART) mark("uuid", tolower(v), 6) substr(s, RSTART + 1 + length(v))
}
# lsblk -f: the serial number of a FAT or NTFS volume is a column of its own
function lsblk(s,   out, m) {
	out = ""
	while (more() && match(s, / [0-9A-F][0-9A-F][0-9A-F][0-9A-F]-[0-9A-F][0-9A-F][0-9A-F][0-9A-F] | [0-9A-F]{16} /)) {
		out = out substr(s, 1, RSTART)
		m = substr(s, RSTART + 1, RLENGTH - 2)
		s = substr(s, RSTART + RLENGTH - 1)
		out = out mark("uuid", tolower(m), 6)
	}
	return out s
}
# Hades: a row of the table that lsblk -f prints (Submit Log has lsblk -Afi), after its header. The label of a
# volume and its UUID are columns of their own there, with no LABEL= or UUID= before them: the label became no
# marker, and stood beside the marker of the folder that it is mounted on. Now it gets the marker that labels()
# gives the same label (and the folder), but for the labels of LibreELEC and of Windows; and what stands in the
# column of the UUID where no rule took it (the serial number of an HFS+ volume, 16 hex digits in lower case),
# the marker of a UUID. LBK_L and LBK_U: the characters at which the columns LABEL and UUID start, as the header
# has them. lsblk pads each column to its width in characters, not bytes: a label, and the tree of the column
# NAME without -i, may have characters of more than one byte, so the place of a column in a row is counted in
# characters (colbyte()), and the label ends where the marker of its UUID stands, where it has one. The table ends
# at a line that is no row of it: an empty one, a line of "=", or one whose character before the column of the
# label is not blank.
function lsblkrow(s,   lb, pre, rest, lab, ub, i, t) {
	lb = colbyte(s, LBK_L)
	if (s == "" || substr(s, 1, 1) == "=" || (lb <= length(s) && substr(s, lb - 1, 1) != " ")) { LBK_L = 0; return s }
	if (lb > length(s)) return s
	pre = substr(s, 1, lb - 1); rest = substr(s, lb)
	if (match(rest, / +\[uuid-[^]]*\]/)) { lab = substr(rest, 1, RSTART - 1); rest = substr(rest, RSTART) }
	else {
		ub = colbyte(rest, LBK_U - LBK_L + 1)
		lab = substr(rest, 1, ub - 1); rest = substr(rest, ub)
		if (match(rest, /^[^ ]+/) && !ismarker(substr(rest, 1, RLENGTH))) rest = mark("uuid", tolower(substr(rest, 1, RLENGTH)), 6) substr(rest, RLENGTH + 1)
	}
	# (the label without the blanks around it)
	match(lab, /^ */); i = RLENGTH; t = substr(lab, i + 1); sub(/ +$/, "", t)
	if (t == "" || ismarker(t) || (tolower(t) in LABELKEEP)) return pre lab rest
	return pre substr(lab, 1, i) mark("volume", t, 6) substr(lab, i + length(t) + 1) rest
}
# The byte at which the character n of s starts (a byte of UTF-8 that goes on a character is no character of its
# own); one past the end where s has fewer characters
function colbyte(s, n,   b, k, c) {
	k = 0
	for (b = 1; b <= length(s); b++) {
		c = ORD[substr(s, b, 1)]
		if ((c < 128 || c >= 192) && ++k == n) return b
	}
	return length(s) + 1
}
# Hades: a row of a partition that parted -m prints (the log of the installer has parted -s -m -l): its name, the
# field before the flags, as labels() takes PARTLABEL= of blkid, with the same marker
function partedrow(s,   p, r, v) {
	if (!match(s, /^([^:]*:){5}/)) return s
	p = substr(s, 1, RLENGTH); r = substr(s, RLENGTH + 1)
	if (!match(r, /:[^:]*;$/)) return s
	v = substr(r, 1, RSTART - 1)
	if (v == "" || ismarker(v) || (tolower(v) in LABELKEEP)) return s
	return p mark("volume", v, 6) substr(r, RSTART)
}

# ---- serial numbers that hardware reports
function serials(s,   l, out, k, v, r) {
	l = tolower(s); out = ""
	while (more() && match(l, /(serial[ _-]?(number|num|no\.?)|id_serial(_short)?|gpu pdi)[ \t]*[:=][ \t]*/)) {
		k = RSTART + RLENGTH
		out = out substr(s, 1, k - 1)
		s = substr(s, k); l = substr(l, k)
		v = ""
		if (match(s, /^\[[a-z0-9-]+(-[0-9a-f]+(\.[0-9a-f]+)?)?\]/) || match(s, /^[^] \t,;)]+/)) v = substr(s, 1, RLENGTH)
		r = tolower(v)
		if (v == "" || ismarker(v) || r ~ /^(n\/a|\[n\/a\]|none|null|\(null\)|unknown|not|0x0+|0+)$/) out = out v
		else out = out mark("serial", v, 6)
		s = substr(s, length(v) + 1); l = substr(l, length(v) + 1)
	}
	return out s
}

# ---- Hades: serial numbers as tools of the system print them, in what createlog collects (the share Logfiles):
# lsusb -v, "  iSerial                 3 0123456789AB" (the index of the string, then the string to the end of the
# line; a root hub's is the PCI address of its controller, which stays), lspci -vvv, "Capabilities: [100 v1] Device
# Serial Number 00-11-22-ff-ff-33-44-55", and the kernel's list of input devices, "U: Uniq=<value>" (a USB device's
# serial number; a Bluetooth device's address has its marker already)
function hwserials(s,   v, p) {
	if (match(s, /^[ \t]*iSerial[ \t]+[0-9]+[ \t]+/)) {
		p = substr(s, 1, RLENGTH); v = substr(s, RLENGTH + 1); sub(/[ \t\r]+$/, "", v)
		if (v == "" || ismarker(v) || v ~ /^[0-9a-f]{4}:[0-9a-f]{2}:[0-9a-f]{2}\.[0-7]$/) return s
		return p mark("serial", v, 6) substr(s, length(p) + length(v) + 1)
	}
	if (match(s, /Device Serial Number[ \t]+/)) {
		p = substr(s, 1, RSTART + RLENGTH - 1); v = substr(s, RSTART + RLENGTH)
		if (!match(v, /^[0-9A-Fa-f][0-9A-Fa-f](-[0-9A-Fa-f][0-9A-Fa-f])+/)) return s
		return p mark("serial", tolower(substr(v, 1, RLENGTH)), 6) substr(v, RLENGTH + 1)
	}
	if (substr(s, 1, 8) == "U: Uniq=") {
		v = substr(s, 9); sub(/[ \t\r]+$/, "", v)
		if (v == "" || ismarker(v)) return s
		return "U: Uniq=" mark("serial", v, 6) substr(s, 9 + length(v))
	}
	return s
}
# ---- Hades: a row of connmanctl services, "%c%c%c %-20s %s": the favourite, autoconnect and state flags, the name of
# the service (for Wi-Fi, the name of the network), and the service, wifi_<MAC>_<SSID in hex>_<security> last. The
# name takes the marker of the SSID of the service (the one that connman() gives the service and ssids() the name):
# so a report still tells which rows and lines are of one network. A hidden network has no name.
function cmrow(s,   i, n, F) {
	if (substr(s, 1, 3) !~ /^[* ][A ][ORacd ]$/ || substr(s, 4, 1) != " ") return s
	i = match(s, / wifi_[0-9A-Fa-f]+_[0-9A-Fa-f]+_[A-Za-z0-9_]+$/)
	if (i < 5) return s
	split(substr(s, i + 1), F, "_")
	if (length(F[2]) != 12 || length(F[3]) % 2) return s
	n = substr(s, 5, i - 5); sub(/ +$/, "", n)
	if (n == "" || ismarker(n)) return s
	return substr(s, 1, 4) mark("ssid", tolower(F[3]), 6) substr(s, 5 + length(n))
}

# ---- connman's names of its services: wifi_<MAC>_<SSID in hex>_managed_psk, ethernet_<MAC>_cable,
# bluetooth_<MAC>_<MAC>
function connman(s,   out, m, n, F, i, r) {
	if (s !~ /(wifi|ethernet|bluetooth)_[0-9A-Fa-f]{12}/) return s
	out = ""
	while (more() && match(s, /(wifi|ethernet|bluetooth)_[0-9A-Fa-f]{12}(_[0-9A-Za-z]+)*/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		if (lastc(out) ~ /[A-Za-z0-9]/) { out = out m; continue }
		n = split(m, F, "_")
		r = F[1] "_" macmark(colons(tolower(F[2])))
		for (i = 3; i <= n; i++) {
			if (F[1] == "wifi" && i == 3 && F[i] != "hidden" && F[i] ~ /^[0-9A-Fa-f]+$/ && length(F[i]) % 2 == 0) r = r "_" mark("ssid", tolower(F[i]), 6)
			else if (F[i] ~ /^[0-9A-Fa-f]+$/ && length(F[i]) == 12) r = r "_" macmark(colons(tolower(F[i])))
			else r = r "_" F[i]
		}
		out = out r
	}
	return out s
}
# ---- network names (SSID): iwd's "ssid: <name>, bss: ...", and "SSID 'name'" or "SSID \"name\"". The
# marker of a name is the one of its hex, which is what connman's names of its services hold.
function ssids(s,   i, j, rest, v, k, q) {
	if (match(s, /(^|[^A-Za-z])ssid: /)) {
		i = RSTART + RLENGTH - 6
		rest = substr(s, i + 6)
		k = 0
		while (more() && (j = index(substr(rest, k + 1), ", bss: ")) > 0) k += j
		v = (k > 0) ? substr(rest, 1, k - 1) : rest
		if (v != "" && !ismarker(v)) s = substr(s, 1, i + 5) mark("ssid", hexof(v), 6) substr(rest, length(v) + 1)
	}
	if (match(s, /SSID ['"]/)) {
		q = substr(s, RSTART + 5, 1)
		rest = substr(s, RSTART + 6)
		j = index(rest, q)
		if (j > 1 && !ismarker(substr(rest, 1, j - 1))) s = substr(s, 1, RSTART + 5) mark("ssid", hexof(substr(rest, 1, j - 1)), 6) substr(rest, j)
	}
	return s
}

# ---- SSH: fingerprints, public keys, and the picture of a key ("randomart")
function ssh(s,   out, m, i) {
	out = ""
	while (more() && match(s, /(SHA256:[A-Za-z0-9+\/]{43}[A-Za-z0-9+\/=]*|MD5(:[0-9a-f][0-9a-f]){16})/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		i = index(m, ":")
		out = out substr(m, 1, i) mark("ssh-key", m, 6)
	}
	s = out s; out = ""
	while (more() && match(s, /(ssh-(rsa|ed25519|dss)|ecdsa-sha2-nistp[0-9]+|sk-ssh-ed25519@openssh\.com|sk-ecdsa-sha2-nistp256@openssh\.com) AAAA[A-Za-z0-9+\/]+=*/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		i = index(m, " ")
		out = out substr(m, 1, i) mark("ssh-key", substr(m, i + 1), 6)
	}
	s = out s
	if (match(s, /\|[ .o+=*BOX@%&#\/^SE]{17}\|[ \t]*$/)) s = substr(s, 1, RSTART - 1) "[randomart]"
	return s
}

# ---- names of computers of the home network in addresses, and the name of this system
function lannames(s,   out, m, h, i) {
	out = ""
	while (more() && match(s, /(smb|nfs|ftps?|sftp|https?|davs?|webdavs?|rtsp|rtmp[a-z]*|mms[a-z]*|ssh|afp|udp|rtp):(\\?\/)(\\?\/)([^\/@ "'<>\\]*@)?[A-Za-z0-9][A-Za-z0-9_-]*(\.[A-Za-z0-9_-]+)*/)) {
		out = out substr(s, 1, RSTART - 1)
		m = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		# the name: after the slashes, and after the "user@" of an address that has one
		i = match(m, /\/[^\/]*$/)
		h = substr(m, i + 1)
		if ((i = index(h, "@")) > 0) h = substr(h, i + 1)
		# (not the user of an address whose host is a marker already: "smb://user:pw@[lan-ip-...]", nor the word that Kodi
		# writes in place of a user, "smb://USERNAME:PASSWORD@...", when its password was taken out before)
		if (h != "USERNAME" && lanname(h) && substr(s, 1, 1) != "@" && s !~ /^:[^\/ ]*@/) out = out substr(m, 1, length(m) - length(h)) mark("lan-name", tolower(h), 6)
		else out = out m
	}
	return out s
}
function lanname(h,   l) {
	l = tolower(h)
	if (l == "localhost") return 0
	if (index(l, ".") == 0) return 1
	return l ~ /\.(local|lan|home|home\.arpa|localdomain|internal|intranet|private|fritz\.box)$/
}
# The name of this system where a line names it as such: the field of the journal and of syslog that holds
# it (after the time as journalctl writes it: to the second, to the microsecond as Submit Log has it, or the
# seconds since the start in brackets as the diagnostics of a start of the installer have it), "Linux NAME ..."
# of uname, after "hostname" or "host name" (with "is" or not: connman says "System hostname is NAME"),
# "hostname set to <", "netbios name =", "@" or "//", the value of a key "fqdn", "host", "hostname", "node" or
# "nodename" (the TXT record that avahi publishes for PulseAudio, "fqdn=NAME"; Python's
# platform.uname() in the log of an add-on, "node='NAME'"; Hades: also a key between quotes, as JSON and Python
# write it, "hostname": "NAME"), and before ".local", ".lan" and the like. Not as
# any word of a line here: a name such as "kodi", "media" or "tv" would take every ".kodi/", "/var/media" or
# "LG TV" with it (hostword() takes it anywhere, last, where it is a name that no log uses as a word).
function host(s,   out, i, L, pre, nxt) {
	L = length(HOST)
	if (match(s, /^([A-Z][a-z][a-z] [ 0-9][0-9] [0-9][0-9]:[0-9][0-9]:[0-9][0-9](\.[0-9]+)?|\[ *[0-9]+\.[0-9]+\]) /) && substr(s, RLENGTH + 1, L + 1) == HOST " ")
		s = substr(s, 1, RLENGTH) "[hostname]" substr(s, RLENGTH + L + 1)
	if (substr(s, 1, L + 7) == "Linux " HOST " ") s = "Linux [hostname]" substr(s, L + 7)
	out = ""
	while (more() && (i = index(s, HOST)) > 0) {
		pre = out substr(s, 1, i - 1)
		nxt = substr(s, i + L, 1)
		if (nxt !~ /[A-Za-z0-9_-]/ && (pre ~ /([Hh]ost ?name( is)?[:=]? ?|[Hh]ostname set to <|[Nn]etbios name = |(^|[^A-Za-z0-9_])([Ff][Qq][Dd][Nn]|[Hh]ost(_?[Nn]ame)?|[Nn]ode(name)?)['"]?[:=] ?['"]?|@|\/\/)$/ ||
		    (substr(pre, length(pre), 1) !~ /[A-Za-z0-9_.-]/ && substr(s, i + L) ~ /^\.(local|lan|home|localdomain|home\.arpa|internal)([^A-Za-z0-9-]|$)/)))
			out = pre "[hostname]"
		else out = pre HOST
		s = substr(s, i + L)
	}
	return out s
}
# Hades: the name of this system as the last pass looks for it (hostword()), in lower case: one of four characters
# or more, with a letter from g to z (a digest of a marker, or a number, has none), that is no word of the logs
# (HOSTKEEP) nor of the markers; "" for any other, which only host() takes
function hostname_word(h,   l) {
	l = tolower(h)
	if (length(l) < 4 || l !~ /[g-z]/ || (l in HOSTKEEP) || (l in MKWORD) || (l in MKCLS)) return ""
	return l
}
# (a character that a word of a name goes on with: a letter, a digit, "_" or "-", a byte of UTF-8, or the byte of
# the placeholder of a digest)
function hostwc(c) { return c != "" && (c ~ /[A-Za-z0-9_-]/ || ORD[c] >= 128 || c == "\034") }
# Hades: the last pass, after every other rule: the name of this system wherever it stands as a word of its own, in
# any letter case (NetBIOS writes it in capitals), for the forms of lines that the rules above do not know yet
# (connman's "System hostname is", avahi's "fqdn=" and Python's "node=" were found so, one after another, in
# diagnostics that users sent). Only a name of its own (HOSTWORD): one that the logs use as a word ("media",
# "kodi", "server") would take that word everywhere. Linear in the length of a line; counted in NHOSTW.
function hostword(s,   l, out, i, L, b) {
	l = tolower(s)
	if (!index(l, HOSTWORD)) return s
	L = length(HOSTWORD); out = ""
	while ((i = index(l, HOSTWORD)) > 0) {
		b = i > 1 ? substr(s, i - 1, 1) : lastc(out)
		if (!hostwc(b) && !hostwc(substr(s, i + L, 1))) { out = out substr(s, 1, i - 1) "[hostname]"; NHOSTW++ }
		else out = out substr(s, 1, i - 1 + L)
		s = substr(s, i + L); l = substr(l, i + L)
	}
	return out s
}

# ---- in a log (MODE "log"): an address or a path of media whose name has spaces in it, up to the last name
# of a media file in its part of the line (between quotes or angle brackets), with that name's extension:
# "nfs://[lan-ip-...]/Movies/A Film (2001)/A Film.mkv" becomes "nfs:{//}[lan-ip-...]/[redacted].mkv". The
# braces keep redact.sed, which runs next, from taking it again as an address (it would cut the extension
# off), and redact.sed puts the slashes back. Of each part of the line, the first address or path before its
# last name of a media file is taken, and nothing else: the time stays linear in the length of the line,
# which it would not be with a rule of sed that looked for a name of a media file after each address. What
# has no such name after it is left to redact.sed, which cuts an address at the first space (at the end of
# the line for one with a query).
function paths(s,   out, p) {
	if (s !~ /:(\\?\/)(\\?\/)|\/(var\/media|media|mnt|run\/media|storage)\//) return s
	out = ""
	while (more() && match(s, /["'<>]/)) {
		# (pathpart() matches too: where this match was is kept first)
		p = RSTART
		out = out pathpart(substr(s, 1, p - 1)) substr(s, p, 1)
		s = substr(s, p + 1)
	}
	return out pathpart(s)
}
function pathpart(g,   l, x, e, c, u, k, t, h, rest) {
	l = tolower(g)
	# the last name of a media file: its extension at x, and its end at e
	x = 0; e = 0; k = 0
	while (more() && match(substr(l, k + 1), /\.(mkv|mk3d|mka|mp4|m4v|m4a|mov|avi|wmv|asf|flv|webm|ts|m2ts|mts|m2t|tp|trp|mpg|mpeg|vob|ifo|iso|img|bdmv|mpls|evo|divx|ogv|ogm|ogg|rmvb|3gp|wtv|strm|mp3|flac|aac|ac3|eac3|dts|thd|opus|wav|wma|ape|wv|dsf|dff|srt|ass|ssa|sub|idx|sup|vtt|smi|jpg|jpeg|png|gif|bmp|tbn|webp|nfo|cue|m3u|m3u8|pls|xsp|zip|rar|7z)([^a-z0-9]|$)/)) {
		x = k + RSTART; e = k + RSTART + RLENGTH - 1
		if (substr(l, e, 1) !~ /[a-z0-9]/) e--
		k = e
	}
	if (!x) return g
	# the first address before it, or the first path of media
	c = 0; u = 0
	if (match(l, /(https?|rtmp[a-z]*|rtsp[a-z]*|mms[a-z]*|smb|nfs|s?ftps?|ssh|davs?|webdavs?|wss?|udp|rtp|upnp|plugin):(\\?\/)(\\?\/)/) && RSTART < x) { c = RSTART; u = 1 }
	if (match(l, /(^|[^a-z0-9_.-])\/(var\/media\/[^\/]+|media\/[^\/]+|mnt\/[^\/]+|run\/media\/[^\/]+\/[^\/]+|storage\/(videos|music|pictures|tvshows|movies|downloads|recordings|emulators|roms))\//) && RSTART < x && (!c || RSTART < c)) {
		t = RSTART + RLENGTH - 1
		# (where the path starts: after the character before it, unless it starts the line)
		c = (substr(l, RSTART, RLENGTH) ~ /^\/(var\/media|media|mnt|run\/media|storage)\//) ? RSTART : RSTART + 1
		u = 0
	}
	if (!c) return g
	# what follows the extension up to a space goes too (a query, a part after a dot)
	rest = substr(g, e + 1)
	match(rest, /^[^ ]*/)
	rest = substr(rest, RLENGTH + 1)
	if (u) {
		# the scheme and the server stay, the user and the password of an address go (as in redact.sed)
		h = substr(g, c)
		if (!match(h, /^[A-Za-z0-9+.-]+:(\\?\/)(\\?\/)([^\/@ \\]*@)?[^\/:? \\]+/)) return g
		k = index(h, ":")
		t = substr(h, k, RLENGTH - k + 1)
		sub(/^:(\\?\/)(\\?\/)([^\/@ \\]*@)?/, "", t)
		return substr(g, 1, c - 1) substr(h, 1, k - 1) ":{//}" t "/[redacted]." substr(g, x + 1, e - x) rest
	}
	return substr(g, 1, c - 1) "{/}" substr(g, c + 1, t - c) "[redacted]." substr(g, x + 1, e - x) rest
}

# ---- paths of media, in every mode: each name in a path of a drive (/var/media, /media, /mnt, /run/media),
# of a media folder of /storage (videos, music, ...; not the folders of the system, such as .kodi or
# logfiles) and of a share of the network (smb, nfs, ftp, sftp, dav, afp) becomes a marker: [volume-...] for the
# drive, [share-...] for the share, [name-...] for each folder and file below, with the extension of a file
# after it ("[name-1a2b3c].mkv", "[name-1a2b3c].eng.srt"). The same name gives the same marker wherever it
# stands: a folder and the file in it that is named after it, a path and the same path inside another address.
# Kept as they are: the names that the structure of a disc gives (BDMV, PLAYLIST, STREAM, CLIPINF, JAR, BACKUP,
# VIDEO_TS, ...) and its standard files (index.bdmv, VTS_01_1.VOB, ...), names of digits (00000, 00001.m2ts),
# "." and "..", and what is a marker already (a second pass changes nothing). The same in a path that is
# percent-encoded inside another address (bluray://%2fvar%2fmedia%2f...), in the names that systemd gives the
# mounts of drives (var-media-Juan\x27s\x20Drive.mount), and in the labels that blkid and udev print.
# A path ends at a double quote, an angle bracket, a tab, a "|" or the end of the line, or where another such
# path starts after a space or a quote; at a space only in a line of the table of mounts, or where the path
# writes a space as \040 before its first space. A path that starts after a "'" ("Skipping dir '/var/...' due
# to ...") ends at the "'" that closes it: the first one followed by a space, the end of the line or one of
# ),;:] after which the line goes on with no more of a path (no "/" and no name of a file before the next such
# "'", or another path), so that the "'" of "Ana's" or of "Rock 'n' Roll/" stays in it. Its last name ends
# after its last extension of a known kind that is followed by none of a letter, a digit, ".", "-" or "_"
# ("... a.mkv took 3 ms": " took 3 ms" stays; "Film.Sub.Name" has no such end, and is one name); without one,
# the rest of the path is that name. In a log (MODE "log"), the path is written with "{/}" or ":{//}" where its
# first "/" or "://" goes: the rules of redact.sed for addresses and paths do not take it again (they would cut
# it down), and redact.sed puts the slashes back.
# (Each part looked for first with index(), which costs next to nothing: a regular expression is run only on a
# line that has what it looks for. The result of a name, its marker or itself, is kept in PNC by the name, its
# class and how it is written, for the other lines and the other files of the run.)
function mpaths(s,   loc, net) {
	loc = index(s, "/media/") || index(s, "/mnt/") || index(s, "/storage/")
	net = index(s, "://") && (index(s, "smb://") || index(s, "nfs://") || index(s, "ftp") || index(s, "dav") || index(s, "afp://"))
	if (loc || net) {
		MNT = s ~ /^[^ ]+ \/[^ ]* [^ ]+ [^ ]+ [0-9]+ [0-9]+$/ || s ~ /^[0-9]+ [0-9]+ [0-9]+:[0-9]+ /
		s = plainp(s)
	}
	if ((index(s, "%2") || index(s, "%252")) && s ~ /%(25)*2[Ff](var|media|mnt|run|storage)/) s = encp(s)
	if (index(s, "mount") && (index(s, "media-") || index(s, "mnt-"))) s = unitp(s)
	if (index(s, "LABEL") || index(s, "label")) s = labels(s)
	return s
}
# A name by its class c, as it is written n, and how that is meant to be read d ("" plain, "net" with percent
# escapes, "enc" percent escapes alone, "unit" the \x escapes of systemd): pname() once, then from PNC
function pnamec(n, c, d,   k, v, r) {
	k = d SUBSEP c SUBSEP n
	if (k in PNC) { NPC++; return PNC[k] }
	NPN++
	v = (d == "") ? poct(n) : (d == "net") ? pdec(poct(n)) : (d == "enc") ? pdec(n) : pxdec(n)
	r = pname(n, v, c)
	# (not a marker that has no digest, past the budget of the names: another file of the run may have one for it)
	if (NPNC < 50000 && r !~ /\[(volume|share|name)\]/) { NPNC++; NEWP[k] = 1; PNC[k] = r }
	return r
}
# Whether a name of a path is kept as it is (v: as it is meant, decoded)
function pkeep(n, v,   l, c) {
	if (n == "" || n == "." || n == ".." || pmarker(n)) return 1
	l = tolower(v)
	# (each expression only for a name that starts as it does)
	c = substr(l, 1, 1)
	return (l in DISCDIR) || (l in DISCFILE) || (c >= "0" && c <= "9" && l ~ /^[0-9]+(\.[a-z0-9]+)*$/) || (c == "v" && l ~ /^(video_ts|vts_[0-9]+_[0-9]+)\.(ifo|bup|vob)$/) || (c == "c" && l ~ /^(content|contenthash|contentcert)[0-9]+\.(cer|tbl)$/)
}
# Whether a name is a marker as pname() writes it (or redact.sed): an exact marker, then nothing, or an
# extension that pname() keeps
function pmarker(n,   i, t, x) {
	if (substr(n, 1, 1) != "[" || !(i = index(n, "]")) || !ismarker(substr(n, 1, i))) return 0
	t = substr(n, i + 1)
	if (t == "") return 1
	if (!match(t, /\.[A-Za-z0-9]+$/)) return 0
	x = tolower(substr(t, RSTART + 1)); t = substr(t, 1, RSTART - 1)
	return (x in EXT) && (t == "" || ((x in SUBX) && substr(t, 1, 1) == "." && (tolower(substr(t, 2)) in LANG)))
}
# A name of a path, n as it is written and v as it is meant: kept, or its marker of the class c with its
# extension after it (only one of a known kind; before that of a subtitle, also a language: "Film.eng.srt")
function pname(n, v, c,   x, e, b) {
	if (pkeep(n, v)) return n
	e = ""; b = v
	if (match(v, /\.[A-Za-z0-9]+$/) && RSTART > 1) {
		x = substr(v, RSTART + 1)
		if (tolower(x) in EXT) {
			e = "." x; b = substr(v, 1, RSTART - 1)
			if ((tolower(x) in SUBX) && match(b, /\.[A-Za-z]+$/) && RSTART > 1 && (tolower(substr(b, RSTART + 1)) in LANG)) {
				e = substr(b, RSTART) e; b = substr(b, 1, RSTART - 1)
			}
		}
	}
	return mark(c, b, 6) e
}
# What a name is meant to be: the octal escapes of the table of mounts (\040), and percent escapes ("%20",
# also "%2520" of an address inside an address)
function poct(v,   out) {
	if (!index(v, "\\")) return v
	out = ""
	while (match(v, /\\[0-3][0-7][0-7]/)) {
		out = out substr(v, 1, RSTART - 1) sprintf("%c", substr(v, RSTART + 1, 1) * 64 + substr(v, RSTART + 2, 1) * 8 + substr(v, RSTART + 3, 1))
		v = substr(v, RSTART + 4)
	}
	return out v
}
function pdec(v,   out) {
	if (!index(v, "%")) return v
	while (index(v, "%25")) gsub(/%25/, "%", v)
	out = ""
	while (match(v, /%[0-9A-Fa-f][0-9A-Fa-f]/)) {
		out = out substr(v, 1, RSTART - 1) sprintf("%c", HX[tolower(substr(v, RSTART + 1, 2))])
		v = substr(v, RSTART + 3)
	}
	return out v
}
function pxdec(v,   out) {
	if (!index(v, "\\x")) return v
	out = ""
	while (match(v, /\\x[0-9A-Fa-f][0-9A-Fa-f]/)) {
		out = out substr(v, 1, RSTART - 1) sprintf("%c", HX[tolower(substr(v, RSTART + 2, 2))])
		v = substr(v, RSTART + 4)
	}
	return out v
}
# The class of the name at depth i (1 the first after the root) of a path whose root is of kind k: "drive"
# (/var/media, /media, /mnt), "user" (/run/media: a user, then the drive), "net" (after the server) or
# "storage"; "" where the whole path stays (a folder of the system in /storage)
function pclass(k, i) {
	if (k == "drive") return i == 1 ? "volume" : "name"
	if (k == "user") return i == 2 ? "volume" : "name"
	if (k == "net") return i == 1 ? "share" : "name"
	return "name"
}
# Whether a path of /storage whose first name is v stays as it is: a folder of the system (hidden, or one of
# STOREKEEP)
function pstay(v,   l) {
	l = tolower(v)
	return substr(v, 1, 1) == "." || (l in STOREKEEP)
}
# The "'" that closes a path that starts after one, in t (the path and the rest of its part of the line): its
# position, or 0 where none could (see mpaths()). Of the "'" that are followed by a space, the end or one of
# ),;:] the first after which, up to the next such one, there is another path, or neither a "/" nor a name of a
# file, or a value between quotes of its own where the path before it ends in a name of a known kind (Kodi:
# "File '<path>' excluded. (Matches exclude rule RegExp: '<expression>')", "File matched:'<path>' (RE='...'"); where
# none is, the first of them. A name with "' " in it, "Rockin' 'Til Dawn.mkv", has no such end before its own. A
# value with a "/" that no "\" escapes (a path, as in an error of NFS: "error: 'NFS: Open of /export/<name>
# failed'") or that is the name of a file of a known kind stays with the path, whose names it may have: it is
# marked with them, and no name is let out.
function squote(t,   j, a, c, nc, CQ, seg, x, v) {
	nc = 0; j = 0
	while ((a = index(substr(t, j + 1), "'")) > 0) {
		j += a; c = substr(t, j + 1, 1)
		if (c == "" || index(" ),;:]", c)) CQ[++nc] = j
	}
	for (a = 1; a <= nc; a++) {
		seg = substr(t, CQ[a] + 1, (a < nc ? CQ[a + 1] : length(t) + 1) - CQ[a] - 1)
		if (match(seg, /[ (=:,]'[^ ]/)) {
			v = tolower(substr(seg, RSTART + 2))
			if (seg !~ /(^|[^\\])\// && !(match(v, /[^.]\.[a-z0-9]+$/) && (substr(v, RSTART + 2) in EXT)) && match(tolower(substr(t, 1, CQ[a] - 1)), /\.[a-z0-9]+$/) && (substr(tolower(t), RSTART + 1, RLENGTH - 1) in EXT)) return CQ[a]
		}
		if (seg ~ /\/(var\/media|media|mnt|run\/media|storage)\/|(smb|nfs|ftps?|sftp|davs?|webdavs?|afp):\/\//) return CQ[a]
		x = ""
		if (match(tolower(seg), /\.[a-z0-9]+$/)) x = substr(tolower(seg), RSTART + 1)
		if (!index(seg, "/") && !(x in EXT)) return CQ[a]
	}
	return nc ? CQ[1] : 0
}
# Paths with their slashes as they are
function plainp(s,   out, m, g, r, k, body, e, p, path, after, n, C, i, last, rem, x, q, ee, auth, res, l, o, sp) {
	out = ""
	while (more() && (index(s, "/media/") || index(s, "/mnt/") || index(s, "/storage/") || index(s, "://")) && match(s, /(^|[^A-Za-z0-9_.-])\/(var\/media|media|mnt|run\/media|storage)\/|(^|[^A-Za-z0-9+.-])(smb|nfs|ftps?|sftp|davs?|webdavs?|afp):\/\//)) {
		m = substr(s, RSTART, RLENGTH)
		body = substr(s, RSTART + RLENGTH)
		p = RSTART
		# (the character before it, where the match took one)
		g = match(m, /\/(var\/media|media|mnt|run\/media|storage)\/$|[A-Za-z]+:\/\/$/) - 1
		out = out substr(s, 1, p - 1 + g)
		r = substr(m, g + 1)
		l = tolower(r)
		k = (l ~ /:\/\/$/) ? "net" : (l == "/storage/") ? "storage" : (l == "/run/media/") ? "user" : "drive"
		# where it ends: a space ends it in a line of the table of mounts, and where it writes a space as \040
		o = index(body, "\\0") ? match(body, /\\0[0-7][0-7]/) : 0; sp = index(body, " ")
		e = length(body) + 1
		if (MNT || (o && (!sp || o < sp))) { if (match(body, /["<>\t| ]/)) e = RSTART }
		else if (match(body, /["<>\t|]/)) e = RSTART
		if ((index(body, "/media/") || index(body, "/mnt/") || index(body, "/storage/") || index(body, "://")) && match(body, /[ '"]\/(var\/media|media|mnt|run\/media|storage)\/|[ '"](smb|nfs|ftps?|sftp|davs?|webdavs?|afp):\/\//) && RSTART < e) e = RSTART
		if (g && substr(m, 1, 1) == "'" && (q = squote(substr(body, 1, e - 1)))) e = q
		path = substr(body, 1, e - 1); after = substr(body, e)
		res = ""
		# an address: its server stays (redact-ids.awk has marked it where it is of the home network), its user
		# and password go, and so does a query
		if (k == "net") {
			if ((q = index(path, "?")) > 0) { after = "?[redacted]" after; path = substr(path, 1, q - 1) }
			match(path, /^[^\/]*/)
			auth = substr(path, 1, RLENGTH); path = substr(path, RLENGTH + 1)
			sub(/^.*@/, "", auth)
			res = auth
			if (substr(path, 1, 1) == "/") { res = res "/"; path = substr(path, 2) }
			else { path = "" }
		}
		n = split(path, C, "/")
		if (k == "storage" && n >= 1 && pstay(C[1])) {
			out = out r path; s = after; continue
		}
		# (the last name: up to its last extension of a known kind that no letter or digit follows)
		rem = ""
		if (n >= 1) {
			last = C[n]; x = tolower(last); ee = 0; p = 0
			while (match(substr(x, p + 1), /\.[a-z0-9]+([^a-z0-9]|$)/)) {
				q = p + RSTART + RLENGTH - 1
				if (substr(x, q, 1) !~ /[a-z0-9]/) q--
				# (an end only where the name does not go on: "Film.Sub.Name" has none)
				if ((substr(x, p + RSTART + 1, q - p - RSTART) in EXT) && substr(x, q + 1, 1) !~ /[a-z0-9._-]/) ee = q
				p = q
			}
			if (ee && ee < length(last)) { rem = substr(last, ee + 1); C[n] = substr(last, 1, ee) }
			else if (match(C[n], / +$/)) { rem = substr(C[n], RSTART); C[n] = substr(C[n], 1, RSTART - 1) }
		}
		for (i = 1; i <= n && mname(); i++) {
			if (i > 1) res = res "/"
			# (a media folder of /storage: its name stays)
			if ((k == "storage" && i == 1 && (tolower(C[1]) in STOREDIR)) || (k == "user" && i == 1 && C[1] == "root")) res = res C[1]
			# (in an address, also its percent escapes: "Zorb%20Share" is the name "Zorb Share")
			else res = res pnamec(C[i], pclass(k, i), (k == "net") ? "net" : "")
		}
		# (written so that redact.sed does not take it again, in a log)
		if (k == "net") r = (MODE == "log") ? substr(r, 1, length(r) - 3) ":{//}" : r
		else if (MODE == "log") r = "{/}" substr(r, 2)
		out = out r res
		s = rem after
	}
	return out s
}
# Paths percent-encoded inside another address: bluray://%2fvar%2fmedia%2fA%20Drive%2fFilm%2f/menu. A path ends
# at the first character that an encoded path does not hold as it is (a "/", a space, a quote, "&", "?", "#").
function encp(s,   out, r, l, k, body, e, path, after, res, i, c, sep, v, stay) {
	out = ""
	while (more() && match(s, /%(25)*2[Ff](var%(25)*2[Ff]media|media|mnt|run%(25)*2[Ff]media|storage)%(25)*2[Ff]/)) {
		out = out substr(s, 1, RSTART - 1)
		r = substr(s, RSTART, RLENGTH)
		body = substr(s, RSTART + RLENGTH)
		l = tolower(r); gsub(/%(25)*2f/, "/", l)
		k = (l == "/storage/") ? "storage" : (l == "/run/media/") ? "user" : "drive"
		e = length(body) + 1
		if (match(body, /[\/ "'<>&?#\t|]/)) e = RSTART
		path = substr(body, 1, e - 1); after = substr(body, e)
		res = ""; i = 0; stay = 0
		while (path != "" && mname()) {
			if (match(path, /%(25)*2[Ff]/)) { c = substr(path, 1, RSTART - 1); sep = substr(path, RSTART, RLENGTH); path = substr(path, RSTART + RLENGTH) }
			else { c = path; sep = ""; path = "" }
			i++
			v = pdec(c)
			if (k == "storage" && i == 1) stay = pstay(v)
			if (stay || (k == "storage" && i == 1 && (tolower(v) in STOREDIR))) res = res c sep
			else res = res pnamec(c, pclass(k, i), "enc") sep
		}
		out = out r res
		s = after
	}
	return out s
}
# The names that systemd gives the mounts of drives: var-media-A\x20Drive.mount ("-" for "/", and "\x2d" for
# "-"), also as a second pass gets them, with markers in them
function unitp(s,   out, m, g, pre, name, suf, k, res, i, t, v) {
	out = ""
	while (more() && match(s, /(^|[^A-Za-z0-9_.:\\-])(var-media|media|mnt|run-media)-[][A-Za-z0-9_.:\\-]+\.(auto)?mount/)) {
		m = substr(s, RSTART, RLENGTH)
		g = (m ~ /^(var-media|media|mnt|run-media)-/) ? 0 : 1
		out = out substr(s, 1, RSTART - 1 + g)
		s = substr(s, RSTART + RLENGTH)
		m = substr(m, g + 1)
		match(m, /^(var-media|media|mnt|run-media)-/)
		pre = substr(m, 1, RLENGTH); name = substr(m, RLENGTH + 1)
		match(name, /\.(auto)?mount$/)
		suf = substr(name, RSTART); name = substr(name, 1, RSTART - 1)
		k = (pre == "run-media-") ? "user" : "drive"
		res = ""; i = 0
		while (name != "" && mname()) {
			# (a marker of a second pass has "-" in it: it is one name)
			if (match(name, /^\[[a-z0-9-]+(-[0-9a-f]+(\.[0-9a-f]+)?)?\](\.[A-Za-z0-9]+)*/) || match(name, /^[^-]*/)) { t = substr(name, 1, RLENGTH); name = substr(name, RLENGTH + 1) }
			i++
			v = pxdec(t)
			res = res (i > 1 ? "-" : "") pnamec(t, pclass(k, i), "unit")
			if (substr(name, 1, 1) == "-") name = substr(name, 2)
			else if (name != "") { res = res name; name = "" }
		}
		out = out pre res suf
	}
	return out s
}
# The labels of drives and partitions, as blkid prints them (LABEL="A Drive", PARTLABEL="...") and as udev
# keeps them (ID_FS_LABEL=A_Drive, ID_FS_LABEL_ENC=A\x20Drive): the marker of the drive, but for the labels of
# the partitions of LibreELEC and the ones that Windows and its tools give
function labels(s,   out, m, i, v, q) {
	out = ""
	while (more() && match(s, /(^|[^A-Za-z0-9_])((PART)?LABEL(_FATBOOT)?="([^"\\]|\\.)*"|ID_FS_LABEL(_ENC)?=[^ \t]+|by-(part)?label\/[^ \t"'<>]+|by\\x2d(part)?label-[^ \t"'<>.]+)/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART - 1)
		s = substr(s, RSTART + RLENGTH)
		# (the character before it, where the match took one)
		if (m !~ /^((PART)?LABEL|ID_FS_LABEL|by)/) { out = out substr(m, 1, 1); m = substr(m, 2) }
		# (/dev/disk/by-label/A\x20Drive, and its device unit dev-disk-by\x2dlabel-A\x5cx20Drive.device)
		if (m ~ /^by/) { i = (m ~ /^by-/) ? index(m, "/") : index(m, "label-") + 5 }
		else i = index(m, "=")
		v = substr(m, i + 1); q = ""
		# (Hades: blkid writes a " of a label as \" and a \ as \\: the marker is the one of the label itself)
		if (substr(v, 1, 1) == "\"") { q = "\""; v = substr(v, 2, length(v) - 2); if (index(v, "\\")) v = bsunq(v) }
		if (m ~ /_ENC=|^by/) { v = pxdec(v); if (m ~ /^by\\/) v = pxdec(v) }
		if (v == "" || ismarker(v) || (tolower(v) in LABELKEEP)) out = out m
		else out = out substr(m, 1, i) q mark("volume", v, 6) q
	}
	return out s
}
# (Hades: what blkid escapes in a value between quotes, \" and \\, as it is)
function bsunq(v,   out, i, c) {
	out = ""
	for (i = 1; i <= length(v); i++) {
		c = substr(v, i, 1)
		if (c == "\\" && i < length(v)) c = substr(v, ++i, 1)
		out = out c
	}
	return out
}
# Hades: the folder of a profile of Kodi, which whoever made the profile names, often after a person
# (/storage/.kodi/userdata/profiles/<name>/, special://masterprofile/profiles/<name>/): the name, the marker of
# the same name in a path; the rest of the path stays as the paths of the system in /storage stay (mpaths())
function profiles(s,   out, m, n) {
	out = ""
	while (more() && match(s, /(userdata|masterprofile)\/profiles\/[^\/"'<>|\t]+/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART - 1)
		s = substr(s, RSTART + RLENGTH)
		n = substr(m, index(m, "profiles/") + 9)
		out = out substr(m, 1, length(m) - length(n)) pnamec(n, "name", "")
	}
	return out s
}
# ---- the names of the Bluetooth devices that BlueZ keeps
# A byte of a word: a letter or a digit of ASCII, "_", or a byte of a character beyond ASCII (UTF-8).
function wordc(c) { return c != "" && (c ~ /[A-Za-z0-9_]/ || ORD[c] >= 128) }
function bttrim(v) { sub(/^[ \t]+/, "", v); sub(/[ \t\r]+$/, "", v); return v }
# Whether a name is looked for wherever it stands as a word: what is left of it without the signs at its two
# ends ("(null)" is "null") has 6 bytes or more, a letter (of ASCII, or beyond it), and is not one word of the
# letters A to Z alone. Shorter names ("TV", "K", "LG TV", "K380") and plain words ("Keyboard", "Remote",
# "Controller", "Television") stand in the logs for other things: such a name is taken where a line names an
# input device by it (btctx()), and nowhere else. So is a name that a marker could hold, whole or at one of its
# ends (only the characters of markers, "[" and those after it at its end, "]" and those before it at its start):
# a second pass of the filter, over its own markers, would find it in them ("bt-name", "Foo [lan").
function btfree(v,   i, j) {
	if (v ~ /^[][a-z0-9.-]+$/ || v ~ /\[[a-z0-9.-]*$/ || v ~ /^[a-z0-9.-]*\]/) return 0
	i = 1; j = length(v)
	while (i <= j && !alnum(substr(v, i, 1))) i++
	while (j >= i && !alnum(substr(v, j, 1))) j--
	v = substr(v, i, j - i + 1)
	if (length(v) < 6 || v ~ /^[A-Za-z]+$/) return 0
	if (v ~ /[A-Za-z]/) return 1
	for (i = 1; i <= length(v); i++) if (ORD[substr(v, i, 1)] >= 128) return 1
	return 0
}
function alnum(c) { return c ~ /[A-Za-z0-9]/ || ORD[c] >= 128 }
# A name of the list (NAMES): BTN[k] is the name, and its marker the one of that name. The kernel gives a
# Bluetooth input device the first 127 bytes of its name (BlueZ hands it over in a field of 128): those are
# looked for as well, with the marker of the whole name.
function btadd(v,   c) {
	c = "bt-name"
	if (substr(v, 1, 1) == "\001") { c = "name"; v = substr(v, 2) }
	v = bttrim(v)
	if (v == "" || (v in BTK) || length(v) > 1024) return
	BTK[v] = ++NBC; BTN[NBC] = v; BTC[NBC] = c
	btvar(v, NBC)
	if (length(v) > 127) btvar(substr(v, 1, 127), NBC)
}
# BS[1..NBS]: what is looked for in every line (64 at most; the rest goes to BW). BW[1..NBW]: what is taken
# where a line names an input device. BSK and BWK: the number of the name of each. PW[1..NPW] and PWK: the same for
# the names of profiles, where a line says "profile".
function btvar(x, k) {
	if (x in BTV) return
	BTV[x] = k
	if (btfree(x) && NBS < 64) { BS[++NBS] = x; BSK[NBS] = k }
	else if (BTC[k] == "name") { PW[++NPW] = x; PWK[NPW] = k }
	else { BW[++NBW] = x; BWK[NBW] = k }
}
# The longest first (a name that holds another one is taken whole), and at each end whether the name starts or
# ends with a byte of a word: there, the byte beside it in a line must be none, or the name is a part of a
# longer word ("Juan" in "Juana").
function btsort(   i, j, x, k) {
	for (i = 2; i <= NBS; i++) {
		x = BS[i]; k = BSK[i]
		for (j = i - 1; j >= 1 && length(BS[j]) < length(x); j--) { BS[j + 1] = BS[j]; BSK[j + 1] = BSK[j] }
		BS[j + 1] = x; BSK[j + 1] = k
	}
	for (i = 2; i <= NBW; i++) {
		x = BW[i]; k = BWK[i]
		for (j = i - 1; j >= 1 && length(BW[j]) < length(x); j--) { BW[j + 1] = BW[j]; BWK[j + 1] = BWK[j] }
		BW[j + 1] = x; BWK[j + 1] = k
	}
	for (i = 1; i <= NBS; i++) { BSL[i] = wordc(substr(BS[i], 1, 1)); BSR[i] = wordc(lastc(BS[i])) }
}
# The names in a line. Each one that is found becomes "\n<its number>\n" first, and its marker at the end: no
# line has a line end in it and no name has one, so that a shorter name is never found inside the marker of a
# longer one, nor across two of them. Each look goes on from where the last one ended, as in the other rules.
function btnames(s,   j) {
	# (a line that the filter left out, and says so, as a second pass gets it)
	if (substr(s, 1, 10) == "[left out,") return s
	for (j = 1; j <= NBS; j++) if (index(s, BS[j])) s = btword(s, BS[j], BSK[j], BSL[j], BSR[j])
	if (NPW && index(s, "rofile"))
		for (j = 1; j <= NPW; j++) if (index(s, PW[j])) s = btword(s, PW[j], PWK[j], wordc(substr(PW[j], 1, 1)), wordc(lastc(PW[j])))
	if (NBW) s = btctx(s)
	if (index(s, "\n")) s = btmarks(s)
	return s
}
# v, the name k, wherever it stands in s as a word of its own (l and r: whether it starts and ends with a byte of a
# word). Nor right after "[", or before "]" or "-", in the place of a word of a marker ("[name-1a2b3c]")
function btword(s, v, k, l, r,   L, out, i, pre, a, z) {
	L = length(v); out = ""
	while (more() && (i = index(s, v)) > 0) {
		pre = out substr(s, 1, i - 1); a = lastc(pre); z = substr(s, i + L, 1)
		# (a part of a longer word: the look goes on from its next byte)
		if ((l && wordc(a)) || (r && wordc(z)) || (a == "[" && (z == "]" || z == "-") && ismarker("[" v substr(s, i + L, index(substr(s, i + L), "]"))))) { out = pre substr(s, i, 1); s = substr(s, i + 1) }
		else { out = pre "\n" k "\n"; s = substr(s, i + L) }
	}
	return out s
}
# The other names, where a line names an input device by them: the kernel's "input: NAME as /devices/..." and
# "... HID v1.11 Keyboard [NAME] on ...", systemd-logind's "Watching system buttons on /dev/input/event5
# (NAME)" and Kodi's "... device added: NAME (event5)" (and "removed"). An input device of the kernel may have
# a word after the name of its device ("NAME Consumer Control"): the name is taken there too.
function btctx(s,   i, j, a) {
	if ((i = index(s, "input: ")) > 0 && (j = index(substr(s, i + 7), " as /")) > 1) s = btput(s, i + 7, substr(s, i + 7, j - 1))
	if ((i = index(s, " HID v")) > 0 && (j = index(substr(s, i), " [")) > 0) {
		a = i + j + 1
		if ((j = index(substr(s, a), "] on ")) > 1) s = btput(s, a, substr(s, a, j - 1))
	}
	if ((i = index(s, "Watching system buttons on /dev/input/event")) > 0 && lastc(s) == ")" && (j = index(substr(s, i), " (")) > 0) {
		a = i + j + 1
		if (a < length(s)) s = btput(s, a, substr(s, a, length(s) - a))
	}
	a = 0
	if ((i = index(s, " device added: ")) > 0) a = i + 15
	else if ((i = index(s, " device removed: ")) > 0) a = i + 17
	if (a && (j = index(substr(s, a), " (event")) > 1) s = btput(s, a, substr(s, a, j - 1))
	return s
}
# x, the text at a of s: where it is a name of BW, or starts with one and a space, that name becomes its number
function btput(s, a, x,   m, v) {
	for (m = 1; m <= NBW; m++) {
		v = BW[m]
		if (x == v || substr(x, 1, length(v) + 1) == v " ") return substr(s, 1, a - 1) "\n" BWK[m] "\n" substr(s, a + length(v))
	}
	return s
}
function btmarks(s,   out, k, b, n) {
	out = ""
	while (match(s, /\n[0-9]+\n/)) {
		b = RSTART; n = RLENGTH   # (what makes a marker matches too)
		k = substr(s, b + 1, n - 2) + 0
		if (!(k in BTM)) BTM[k] = (BTC[k] == "name") ? pnamec(BTN[k], "name", "") : mark("bt-name", BTN[k], 6)
		out = out substr(s, 1, b - 1) BTM[k]
		s = substr(s, b + n)
	}
	return out s
}
# GLib's key files, in which BlueZ keeps its devices: "\s" a space (at the start of a value), "\n", "\t", "\r",
# and "\\" a backslash
function gkey(v,   out, i, c, d) {
	out = ""
	for (i = 1; i <= length(v); i++) {
		c = substr(v, i, 1)
		if (c == "\\" && i < length(v)) {
			d = substr(v, ++i, 1)
			if (d == "s") c = " "; else if (d == "n") c = "\n"; else if (d == "t") c = "\t"; else if (d == "r") c = "\r"; else if (d == "\\") c = "\\"; else c = c d
		}
		out = out c
	}
	return out
}

# ---- one line
# ---- Hades: names that a line gives by the words before and after them, where nothing of their form tells them from
# any other word: the lines of Kodi and of sshd that write the name of a computer, of a profile, of a user or of a
# client of the event server. PHB: the words before, PHE: the byte (or the words) that end the name ("" for the end of
# the line), PHC: its class ("rel": a path of an NFS share that starts at the share). Each is looked for with index(),
# once in a line, and only in a line that has one of the words that all of them share (said()).
function phrase(b, e, c) { PHB[++NPH] = b; PHE[NPH] = e; PHC[NPH] = c }
function phrases() {
	phrase("Unable to lookup host: '", "'", "lan-name")
	phrase("Could not resolve hostname ", " ", "lan-name")
	phrase("Failed to resolve service '", "'", "name")
	phrase("ES: Incoming connection from ", "", "name")
	phrase("ES: Client ", " from ", "name")
	phrase("WakeOnAccess [", "] ", "lan-name")
	phrase("triggered by accessing : ", "", "lan-name")
	phrase("failed to bring up [", "] ", "lan-name")
	phrase("entry for host '", "'", "lan-name")
	phrase("  HostName : ", "", "lan-name")
	phrase("Registering upnp_map entry [", " : ", "name")
	phrase("settings for profile \"", "\"", "name")
	phrase("databases for profile \"", "\"", "name")
	phrase("language for profile \"", "\"", "name")
	phrase("nfs: server ", " ", "lan-name")
	phrase("nvalid user ", " ", "user")
	phrase("CSubtitleSpeechSync: \"", "\"", "file")
	phrase(" lines of \"", "\" to match", "file")
	phrase("Failed to mount nfs share: ", " (", "rel")
	phrase("NFS: Bad URL : '", "'", "rel")
	phrase("Unable to open file: '", "' error", "rel")
	phrase("Unable to open file : '", "' error", "rel")
	phrase("NFS: Failed to stat(", ") ", "rel")
	phrase("Failed to close(", ") - ", "rel")
	phrase("Failed to pwrite(", ") ", "rel")
	phrase("reads in flight, leaving ", " open", "rel")
	phrase("called with overwriting enabled! - ", "", "rel")
	phrase("Failed to open '", "' (", "rel")
	phrase("Failed to create '", "' (", "rel")
	phrase("Failed to remove '", "' (", "rel")
}
function said(s,   i, j, k, b, v, r) {
	for (i = 1; i <= NPH; i++) {
		if (!(j = index(s, PHB[i]))) continue
		b = j + length(PHB[i])
		r = substr(s, b)
		k = (PHE[i] == "") ? 0 : index(r, PHE[i])
		v = k ? substr(r, 1, k - 1) : r
		if (!k && PHE[i] != "" && PHE[i] != " ") continue
		if (v ~ /^ *$/ || ismarker(v) || tolower(v) == "localhost") continue
		# (a path of the system stays; one of a drive or of /storage is of the rules of paths, mpaths())
		if (PHC[i] == "rel") { if (v ~ /^(special:|\/(usr|etc|storage|flash|dev|sys|proc|run|tmp|var|media|mnt)\/)/) continue; v = relpath(v) }
		else if (PHC[i] == "file") v = pnamec(v, "name", "")
		else v = mark(PHC[i], PHC[i] == "lan-name" ? tolower(v) : v, 6)
		s = substr(s, 1, b - 1) v (k ? substr(r, k) : "")
	}
	return s
}
# A path that starts at a share of the network, with no address before it ("/volume1/Movies/A Film.mkv"): its first
# name is the share, as in an address (plainp()), the others the names of folders and files
function relpath(p,   out, i, c) {
	out = ""; c = "share"
	while (mname() && (i = index(p, "/")) > 0) {
		if (i > 1) { out = out pnamec(substr(p, 1, i - 1), c, ""); c = "name" }
		out = out "/"
		p = substr(p, i + 1)
	}
	return out (p == "" ? "" : pnamec(p, c, ""))
}

# ---- Hades: what somebody plays or looks for, in the JSON and the Python that add-ons and Kodi write in the log
# ("title":"...", 'query': '...', \"label\":\"...\"): a path has the marker of the name of its film, and here is that
# name in clear. The value up to the quote that closes it, the one that opened it (with its "\" where it had one).
# So are the names of people, the place where they live, their telephone and their birthday, under the keys that say so
# (a "location" that is an address of a server keeps it: "location": "https://...")
function titles(s,   out, m, v) {
	out = ""
	while (more() && match(s, /["'](title|label|label2|originaltitle|original_title|sorttitle|showtitle|show_title|tvshowtitle|media_title|query|searchquery|search_query|searchstring|plot|plotoutline|overview|(full|first|last|given|family|display|real|nick)_?[Nn]ame|surname|location|city|street|postal_?[Cc]ode|zip_?[Cc]ode|phone|phone_?[Nn]umber|birth_?([Dd]ay|[Dd]ate)|date_of_birth)\\?["'][ \t]*:[ \t]*u?\\?["']/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART - 1) m
		s = substr(s, RSTART + RLENGTH)
		v = quoted(s, m)
		if (v == "" || ismarker(v) || (index(m, "location") && index(v, ":"))) continue
		out = out mark("name", v, 6)
		s = substr(s, length(v) + 1)
	}
	return out s
}
# What s starts with, up to the quote that closes it, the one that m ends with
function quoted(s, m,   q, i, k, t) {
	q = lastc(m); t = (substr(m, length(m) - 1, 1) == "\\") ? "\\" q : q
	# (a quote of the value itself is written with one "\" more than the one that closes it)
	k = 0
	while (more() && (i = index(substr(s, k + 1), t)) > 0) {
		k += i
		if (k == 1 || substr(s, k - 1, 1) != "\\") break
	}
	return i > 0 ? substr(s, 1, k - 1) : s
}
# Who an account is of, in the data of an add-on: its name, its number and the word that stands for it in the addresses
# of the service, inside "user": {...}, account: {...} and the like, where "name" alone would be that of anything
function account(s,   out, o, m, v, n) {
	out = ""
	while (more() && match(s, /(user|account|profile|owner|member|customer|subscriber)\\?["']?[ \t]*[:=][ \t]*\{[^}]*/)) {
		out = out substr(s, 1, RSTART - 1)
		o = substr(s, RSTART, RLENGTH)
		s = substr(s, RSTART + RLENGTH)
		while (more() && match(o, /["'](name|id|slug)\\?["'][ \t]*:[ \t]*(u?\\?["']|[0-9])/)) {
			n = RSTART + RLENGTH
			if (substr(o, n - 1, 1) ~ /[0-9]/) n--
			m = substr(o, RSTART, n - RSTART)
			out = out substr(o, 1, n - 1)
			o = substr(o, n)
			if (lastc(m) ~ /["']/) v = quoted(o, m)
			else { match(o, /^[0-9]+/); v = substr(o, 1, RLENGTH) }
			if (v == "" || ismarker(v)) continue
			out = out mark("user", v, 6)
			o = substr(o, length(v) + 1)
		}
		out = out o
	}
	return out s
}

# ---- Hades: the mount of a share of the network, in the table of mounts and in what the kernel says of it: the
# computer, the share and what is below it, and the user and the domain of the mount ("//NAS/Films /storage/movies cifs
# rw,username=juan,domain=HOME,...", "nas:/volume1/films /storage/movies nfs4 rw,...", "CIFS: Attempting to mount
# //NAS/Films", "CIFS: VFS: \\NAS\Films ..."). An address in the place of the name has its marker already
function netmount(s,   out, m, i, h, p, c) {
	out = ""
	while (more() && match(s, /(^|[ \t"'=(])(\/\/|\\\\)[^\/\\ \t"']+[\/\\][^ \t"',)]*/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART - 1)
		s = substr(s, RSTART + RLENGTH)
		if (m !~ /^[\/\\]/) { out = out substr(m, 1, 1); m = substr(m, 2) }
		c = substr(m, 1, 1)
		h = substr(m, 3); i = index(h, c); p = substr(h, i + 1); h = substr(h, 1, i - 1)
		if (!ismarker(h) && !(h ~ /^\[/)) h = mark("lan-name", tolower(h), 6)
		if (c == "\\") gsub(/\\/, "/", p)
		p = (p ~ /^(IPC\$|ipc\$)/) ? p : relpath(p)
		if (c == "\\") gsub(/\//, "\\", p)
		out = out c c h c p
	}
	s = out s
	if (s ~ / nfs4? / && match(s, /^[^ \t:]+:\/[^ \t]*/)) {
		m = substr(s, 1, RLENGTH); p = substr(s, RLENGTH + 1)
		i = index(m, ":/"); h = substr(m, 1, i - 1)
		if (h !~ /^\[/) h = mark("lan-name", tolower(h), 6)
		s = h ":" relpath(substr(m, i + 1)) p
	}
	out = ""
	while (more() && match(s, /[, (](username|user|domain|dom|workgroup)=[^, )\t]+/)) {
		m = substr(s, RSTART, RLENGTH); i = index(m, "=")
		out = out substr(s, 1, RSTART - 1) substr(m, 1, i)
		s = substr(s, RSTART + RLENGTH)
		m = substr(m, i + 1)
		out = out (ismarker(m) ? m : mark("user", m, 6))
	}
	return out s
}

# ---- Hades: a share of the network that a line writes with no kind of address before it ("//NAS/Films is not available",
# "\\NAS\Films"): the computer and what is in it, where its name is one of the home network and none of the first
# folders of a system ("//usr/share/...", a path with a slash too many)
function netpath(s,   out, m, i, h, p, c) {
	out = ""
	while (more() && match(s, /(^|[ \t"'=(,])(\/\/|\\\\)[A-Za-z0-9[][^\/\\ \t"']*[\/\\][^ \t"',)]*/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART - 1)
		s = substr(s, RSTART + RLENGTH)
		if (m !~ /^[\/\\]/) { out = out substr(m, 1, 1); m = substr(m, 2) }
		c = substr(m, 1, 1)
		h = substr(m, 3); i = index(h, c); p = substr(h, i + 1); h = substr(h, 1, i - 1)
		if (!i || ismarker(h) || h !~ /^[A-Za-z0-9][A-Za-z0-9_.-]*$/ || h ~ /^(usr|etc|storage|flash|dev|sys|proc|run|tmp|var|media|mnt|lib|lib64|bin|sbin|home|opt|root|srv|boot)$/ || !lanname(h)) { out = out m; continue }
		if (c == "\\") gsub(/\\/, "/", p)
		p = relpath(p)
		if (c == "\\") gsub(/\//, "\\", p)
		out = out c c mark("lan-name", tolower(h), 6) c p
	}
	return out s
}

# ---- Hades: the names that udev gives a disk by its model and its serial number (/dev/disk/by-id/ata-<model>_<serial>,
# with -part<n>; in a unit of systemd, by\x2did-...): the serial number, what follows the last "_"; of a name with no
# model (wwn-0x..., nvme-eui...., nvme-nguid...), all that follows its first "-" or "."
function byid(s,   out, m, i, v, e) {
	out = ""
	while (more() && match(s, /by(-|\\x2d)id(\/|-)[^ \t"'<>,;)]+/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART - 1)
		s = substr(s, RSTART + RLENGTH)
		if (lastc(m) == ":") { m = substr(m, 1, length(m) - 1); s = ":" s }
		match(m, /id(\/|-)/); i = RSTART + RLENGTH - 1
		out = out substr(m, 1, i); v = substr(m, i + 1); e = ""
		if (match(v, /((-|\\x2d)part[0-9]+)?(\.(device|swap|mount))?$/)) { e = substr(v, RSTART); v = substr(v, 1, RSTART - 1) }
		# (the name of a USB drive has the number of its unit after the serial number, "-0:0")
		if (match(v, /(-|\\x2d)[0-9]+:[0-9]+$/)) { e = substr(v, RSTART) e; v = substr(v, 1, RSTART - 1) }
		if (v ~ /^(wwn|nvme(-|\\x2d)(eui|nguid|uuid))/) { match(v, /^(wwn(-|\\x2d)|nvme(-|\\x2d)[a-z]+\.)/); i = RLENGTH }
		else { i = 0; while (match(substr(v, i + 1), /_[^_]/)) i += RSTART }
		if (i < 1) { out = out v e; continue }
		m = substr(v, i + 1)
		out = out substr(v, 1, i) (m == "" || ismarker(m) ? m : mark("serial", m, 6)) e
	}
	return out s
}

# ---- Hades: the rest: the file of iwd of a network ("/iwd/<SSID>.psk", with "=" and its hex where the name has other
# characters), the names of network cards made of their address (enx00e04c680123), a torrent (its name goes with it), the
# user and the password after -u of curl, the user of an account by a name or a number (after "user=" and "login=" too,
# but the users that the system itself has), and a place on the map (to four
# decimals or more: a latency in ms has fewer). What it takes is left for no other rule: "[redacted]", as redact.sed writes
function rest(s,   out, m, i, v, e) {
	if (index(s, "/iwd/") && match(s, /\/iwd\/[^\/"']+\.(psk|open|8021x)/)) {
		m = substr(s, RSTART + 5, RLENGTH - 5); i = RSTART + 4
		match(m, /\.[a-z0-9]+$/); e = substr(m, RSTART); v = substr(m, 1, RSTART - 1)
		if (!ismarker(v)) s = substr(s, 1, i) mark("ssid", v ~ /^=([0-9a-f][0-9a-f])+$/ ? substr(v, 2) : hexof(v), 6) e substr(s, i + length(m) + 1)
	}
	if (s ~ /(^|[^A-Za-z0-9])(en|wl|ww)x[0-9a-f]{12}([^0-9A-Za-z]|$)/) {
		match(s, /(en|wl|ww)x[0-9a-f]{12}/)
		s = substr(s, 1, RSTART + 2) macmark(colons(substr(s, RSTART + 3, 12))) substr(s, RSTART + 15)
	}
	if (index(s, "magnet:?")) gsub(/magnet:\?[^ "'<>]*/, "magnet:?[redacted]", s)
	if ((index(s, "curl ") || index(s, "wget ")) && match(s, / -u *["']?[^ "':-][^ "':]*:[^ "']+/)) {
		e = RSTART + RLENGTH; i = RSTART
		match(substr(s, i), /^ -u *["']?/)
		s = substr(s, 1, i + RLENGTH - 1) "[redacted]" substr(s, e)
	}
	out = ""
	while (more() && match(s, /(^|[^A-Za-z0-9])(([Uu][Ss][Ee][Rr]|[Nn]ick|[Aa]ccount|[Cc]ustomer)[_ -]?([Nn][Aa][Mm][Ee]|[Ii][Dd])|lat|lon|lng|latitude|longitude)\\?["']?[ \t]*[=:][ \t]*u?\\?["']?/)) {
		m = substr(s, RSTART, RLENGTH)
		out = out substr(s, 1, RSTART + RLENGTH - 1)
		s = substr(s, RSTART + RLENGTH)
		if (m ~ /(lat|lon|lng|itude)[\\"' \t]*[=:]/) { if (!match(s, /^-?[0-9]+\.[0-9]{4,}/)) continue }
		else if (!match(s, /^[^] \t"'\\&,;<>[]+/)) continue
		out = out "[redacted]"
		s = substr(s, RLENGTH + 1)
	}
	s = out s; out = ""
	while (more() && match(s, /(^|[^A-Za-z0-9_])r?([Uu]ser|USER|[Ll]ogin|logname)=["']?[A-Za-z0-9][^] \t"'\\&,;<>[)]*/)) {
		m = substr(s, RSTART, RLENGTH); i = index(m, "=")
		out = out substr(s, 1, RSTART - 1)
		s = substr(s, RSTART + RLENGTH)
		if (substr(m, i + 1, 1) ~ /["']/) i++
		v = substr(m, i + 1)
		if (v ~ /^([0-9]+|root|nobody|avahi|dbus|messagebus|kodi|pulse|sshd|rpc|ftp|guest|anonymous|systemd-[a-z-]+|none|null|true|false|yes|no)$/) out = out m
		else out = out substr(m, 1, i) "[redacted]"
	}
	return out s
}

# ---- Hades: a line that has something for one of the rules above (ids() looks for all of it at once: a line of a log
# seldom has any, and each look costs)
function named(s) {
	if (s ~ /lookup host|hostname |service '|ES: |WakeOnAccess|bring up|for host '|HostName|upnp_map|for profile|nfs: server|nvalid user|SubtitleSpeechSync|nfs share|NFS|Unable to open file ?:|Failed to (open|create|remove) '|Failed to (close|pwrite)\(|overwriting enabled/) s = said(s)
	if (index(s, ":") && s ~ /title|label|query|search|plot|overview|[Nn]ame|location|city|street|[Cc]ode|phone|birth/) {
		s = titles(s)
		if (index(s, "{")) s = account(s)
	}
	if (index(s, "//") || index(s, "\\\\")) s = netpath(s)
	if (index(s, "cifs") || index(s, "CIFS") || index(s, "smb3") || index(s, " nfs")) s = netmount(s)
	if (index(s, "by-id") || index(s, "by\\x2did")) s = byid(s)
	return rest(s)
}
function ids(s,   some) {
	# (Hades: whether the line has something for the rules of names (named()), or for those of UUIDs, volumes and serial
	# numbers below: one look for all, where each of them had its own)
	some = s ~ /lookup host|hostname |service '|ES: |WakeOnAccess|bring up|for host '|HostName|upnp_map|for profile|nfs|NFS|nvalid user|SubtitleSpeechSync|Unable to open file|Failed to (open|create|remove|close|pwrite)|overwriting enabled|title|label|query|search|plot|overview|[Nn]ame\\?["']|"id|'id|"slug|'slug|location|"city|'city|street|(postal|zip)_?[Cc]ode|phone|birth|[Uu]ser=|USER=|ogin=|logname=|(^|[ \t"'=(,])(\/\/|\\\\)[A-Za-z0-9]|cifs|CIFS|smb3|by-id|x2did|\/iwd\/|[nlw]x[0-9a-f]{12}|magnet:|curl |wget |([Uu][Ss][Ee][Rr]|[Nn]ick|[Aa]ccount|[Cc]ustomer)[_ -]?([Nn][Aa][Mm][Ee]|[Ii][Dd])|l(at|on|ng)["'\\ ]*[=:]|itude|[Uu][Uu][Ii][Dd][=\/]| (vfat|exfat|ntfs3?|fuseblk) |[Ss][Ee][Rr][Ii][Aa][Ll]|PDI/
	# (the names first: a name may hold what another rule takes, a part of it then)
	if (NBC) s = btnames(s)
	NETSTAT = s ~ /^(tcp|udp|raw|udpl)6? +[0-9]+ +[0-9]+ /
	if (index(s, "SHA256:") || index(s, "MD5:") || index(s, " AAAA") || index(s, "|")) s = ssh(s)
	if (index(s, ":")) {
		s = macs(s)
		s = ip6(s)
	}
	if (index(s, "-")) { s = uuids(s); s = macsdash(s) }
	if (index(s, ".")) s = ip4(s)
	if (some && s ~ /[Uu][Uu][Ii][Dd][=\/]/) s = uuidvals(s)
	if (index(s, "x2duuid-") || index(s, "x2dpartuuid-")) s = escuuids(s)
	if (index(s, "--fs-uuid")) s = grubsearch(s)
	if (some && s ~ / (vfat|exfat|ntfs3?|fuseblk) /) s = lsblk(s)
	if (some && s ~ /[Ss][Ee][Rr][Ii][Aa][Ll]|PDI/) s = serials(s)
	if (index(s, "iSerial") || index(s, "Device Serial Number") || substr(s, 1, 8) == "U: Uniq=") s = hwserials(s)
	if (substr(s, 4, 1) == " " && index(s, " wifi_")) s = cmrow(s)
	if (index(s, "dev_")) s = bluez(s)
	if (index(s, "_")) s = connman(s)
	if (index(s, "ssid: ") || index(s, "SSID ")) s = ssids(s)
	if (index(s, "://")) s = lannames(s)
	if (some) s = named(s)
	if (HOST != "" && index(s, HOST)) s = host(s)
	if (index(s, "/profiles/")) s = profiles(s)
	# (the paths last: the server of an address has its marker then, and is not taken for a name)
	if (index(s, "/media/") || index(s, "/mnt/") || index(s, "/storage/") || index(s, "://") || index(s, "%2") || index(s, "media-") || index(s, "mnt-") || index(s, "LABEL") || index(s, "label")) s = mpaths(s)
	# (Hades: the columns of a table of lsblk -f, after the markers of its UUIDs and of the folders it is mounted
	# on, and the name of a partition in a row of parted -m)
	if (substr(s, 1, 5) == "NAME " && s ~ /^NAME +FSTYPE +(FSVER +)?LABEL +UUID /) { LBK_L = index(s, " LABEL ") + 1; LBK_U = index(s, " UUID ") + 1 }
	else if (LBK_L) s = lsblkrow(s)
	if (index(s, ";") && s ~ /^[0-9]+:[0-9.,]+[A-Za-z%]*:[0-9.,]+[A-Za-z%]*:[0-9.,]+[A-Za-z%]*:[^:;]*:[^;]*:[^:;]*;$/) s = partedrow(s)
	return s
}

# ---- an EDID, as bytes E[0..n-1]: its serial number (bytes 12 to 15) zero, the text of a "Display Product
# Serial Number" descriptor "REDACTED", and the serial number of a DisplayID "Product Identification" block
# zero. Each checksum moves by what the bytes it covers moved, so that one that was right stays right and
# one that was wrong stays as wrong as it was. Returns 0, with nothing changed, where E is no EDID. With force
# (a file of edid/ that is no EDID, or is cut short: in it, nothing tells where its serial numbers are), the
# same without looking at its header, as far as it goes: bytes 12 to 15, and the text of a descriptor of the
# kind of a serial number at 54, 72, 90 or 108.
function edid(n, force,   i, o, b, d) {
	if (!force) {
		if (n < 128 || E[0] != 0 || E[7] != 0) return 0
		for (i = 1; i <= 6; i++) if (E[i] != 255) return 0
	}
	d = 0
	for (i = 12; i <= 15 && i < n; i++) { d += E[i]; E[i] = 0 }
	for (o = 54; o <= 108 && o + 17 < n; o += 18)
		if (E[o] == 0 && E[o + 1] == 0 && E[o + 2] == 0 && E[o + 3] == 255)
			for (i = 0; i < 13; i++) { d += E[o + 5 + i]; E[o + 5 + i] = (i < 8) ? RED[i + 1] : (i == 8 ? 10 : 32); d -= E[o + 5 + i] }
	if (n >= 128) E[127] = ((E[127] + d) % 256 + 256) % 256
	for (b = 128; b + 127 < n; b += 128) if (E[b] == 112) displayid(b)
	# (Hades: a DisplayID block cut short, the last one: where its serial number is cannot be told for sure, so all of it
	# but its tag is made 0. Its length stays; it has no checksum)
	if (b < n && E[b] == 112) for (i = b + 1; i < n; i++) E[i] = 0
	return 1
}
# Hades: what cannot be read for sure is made 0, as far as it may go: a section longer than its block (all of the block
# but its tag and its checksum, which moves by what they moved, so that the block sums as it did), and a data block
# longer than what is left of the section (from it to the end of the section)
function displayid(b,   end, p, plen, tag, i, d) {
	end = b + 5 + E[b + 2]
	d = 0
	if (end > b + 126) {
		for (i = b + 1; i <= b + 126; i++) { d += E[i]; E[i] = 0 }
		E[b + 127] = ((E[b + 127] + d) % 256 + 256) % 256
		return
	}
	for (p = b + 5; p + 3 <= end; p += 3 + plen) {
		tag = E[p]; plen = E[p + 2]
		if (p + 3 + plen > end) { for (i = p; i < end; i++) { d += E[i]; E[i] = 0 }; break }
		if ((tag == 0 || tag == 32) && plen >= 9) for (i = p + 8; i <= p + 11; i++) { d += E[i]; E[i] = 0 }
	}
	# (the checksum of the section moves by what the serial number moved; the sum of the block is then
	# what it was, and its own checksum stays)
	if (d) E[end] = ((E[end] + d) % 256 + 256) % 256
}
# Rows of hex that may be an EDID: as modetest prints a blob (32 digits, after tabs) or as hexdump prints
# one in pastekodi (16 pairs). They are held until the blob ends, and come out as they were unless they are
# an EDID.
function hold(s,   f) {
	f = (s ~ /^([0-9a-f][0-9a-f] )+/) ? "hd" : "mt"
	if (NROWS > 0 && f != HF) flush()
	HF = f
	ROW[++NROWS] = s
}
function flush(   i, j, n, r, ind, t) {
	if (NROWS == 0) return
	n = 0
	for (i = 1; i <= NROWS; i++) {
		r = ROW[i]
		gsub(/[ \t]/, "", r)
		for (j = 1; j < length(r); j += 2) E[n++] = HX[substr(r, j, 2)]
	}
	if (edid(n)) {
		match(ROW[1], /^[ \t]*/)
		ind = substr(ROW[1], 1, RLENGTH)
		t = (ROW[1] ~ / $/) ? " " : ""
		for (i = 0; i < n; i += 16) {
			r = ""
			for (j = i; j < i + 16 && j < n; j++) r = r (HF == "hd" ? (j > i ? " " : "") : "") sprintf("%02x", E[j])
			emit(HF == "hd" ? r t : ind r)
		}
	} else for (i = 1; i <= NROWS; i++) emit(ROW[i])
	NROWS = 0
}
# One line of a log (MODE "log") or of a file of the system (MODE ""), through every rule, out
function oneline(x,   r) {
	NM = 0; NMN = 0; TOOMANY = 0
	r = (MODE == "log") ? paths(ids(x)) : ids(x)
	# (Hades: the name of this system as a word anywhere, last)
	if (HOSTWORD != "" && !TOOMANY) r = hostword(r)
	emit(TOOMANY == 2 ? "[left out, a line with more than 4096 names in its paths]" : TOOMANY ? "[left out, a line with more than 1024 addresses, names or paths]" : r)
}
# Hades: a line that is a section of its own ("[<name>]") is held until the next one (SMBH), which says whether it is
# the share of a drive in the configuration of Samba (/run/samba/smb.conf, which Submit Log sends): samba-config writes
# "[<name>]" and then "  path = /media/<name>" for each drive, the name of its folder in /var/media, which is often
# its label ("Juan's Disk"). Where the label is no name that Samba takes as it is ("[", "]", "%" or "\" in it, spaces
# that Samba folds, a name that another share has), the share has a name of its own ("Juan_s Disk_", "Juan Disk-2") and
# its path is a link of that name in /run/samba/media. A section is such a share by where its path leads, whatever its
# name: a folder right in /media, /var/media or /run/samba/media. Its name gets a marker, and so does the name of the
# link in its path (returns 1: the line of the path is written here); any other goes through the rules as any line
# ("[global]", "[Logfiles]", a line of a crash log such as "[New LWP 1234]"). n: the next line, "" where there is none.
function smbsec(n,   h, v, p, k, r, t) {
	h = SMBH; SMBH = ""
	v = substr(h, 2, index(h, "]") - 2)
	if (match(n, /^[ \t]*path[ \t]*=[ \t]*/)) {
		k = substr(n, 1, RLENGTH); r = substr(n, RLENGTH + 1)
		p = r; sub(/[ \t]+$/, "", p); t = substr(r, length(p) + 1)
		if (p ~ /^\/(var\/media|media|run\/samba\/media)\/[^\/]+$/) {
			NM = 0; NMN = 0; TOOMANY = 0
			emit("[" pnamec(v, "volume", "") substr(h, index(h, "]")))
			if (p !~ /^\/run\/samba\/media\//) return 0
			NM = 0; NMN = 0; TOOMANY = 0
			emit(k "/run/samba/media/" pnamec(substr(p, 18), "volume", "") t)
			return 1
		}
	}
	oneline(h)
	return 0
}
# What comes out is held one line, so that a last line that had no line end gets none: redact.sh puts a line
# end and the line LAST (a random word of its run) after its input, and the line before LAST is then empty
# where the input ended with a line end, and is the last line of the input where it did not.
function out1(s) {
	if (HELD) print PREV
	PREV = s; HELD = 1
}
# A line that comes out: held with the others until their digests are made (flushq()), where they are made in
# batches
function emit(s) {
	# (at once where nothing waits: a line is held only behind one that waits for a digest, to keep their order.
	# A line printed at once can still hold the placeholder of a digest made before, from a marker kept in PNC or
	# BTM: resolved here. What is held goes out in 48 KB at most: redact.sed reads it through a pipe of 64 KB, and
	# what is more waits for it, so that the two did not work at the same time: 1.6 s more in 16 MiB of a log)
	if (!DEFER || (!NQ && !NBUF)) { out1(index(s, "\034") ? resolve(s) : s); return }
	BUF[++NBUF] = s; NHELD++; HBY += length(s) + 1
	if (HBY > HBMAX) HBMAX = HBY
	if (NQ >= 256 || NBUF >= 4096 || HBY >= 49152) flushq()
}

MODE == "edid" {
	for (i = 1; i <= NF; i++) E[NB++] = HX[tolower($i)]
	next
}
# Files of BlueZ (<adapter>/<device>/info, <adapter>/cache/<device>): the name and the alias in the part
# [General] of each (redact.sh gives them one after another, each after a line [hades-file]: a part of its own)
MODE == "btlist" || MODE == "btmark" {
	if (FNR == 1) SEC = ""
	if ($0 ~ /^[ \t]*\[/) { SEC = bttrim($0); next }
	if (SEC == "[General]" && match($0, /^[ \t]*(Name|Alias)[ \t]*=/)) {
		n = RLENGTH
		k = $0; sub(/^[ \t]+/, "", k); sub(/[ \t]*=.*$/, "", k)
		v = bttrim(substr($0, n + 1))
		if (length(v) <= 1024) v = bttrim(gkey(v))
		# (a name with a line end in it would be two names of the list: no log writes it as one line anyway)
		if (MODE == "btlist") { if (v != "" && !index(v, "\n") && length(v) <= 1024) print v }
		else if (v != "") print k ": " mark("bt-name", v, 6)
	}
	next
}
# Hades: what the filter left of the name of this system in files that went through it (redact.sh hostnote): the
# times it stands as a word of its own, and the times it is inside a longer word. Nothing of the input is printed
MODE == "hostleft" {
	if (HOSTWORD == "") next
	l = tolower($0); k = 0; L = length(HOSTWORD)
	while ((i = index(substr(l, k + 1), HOSTWORD)) > 0) {
		p = k + i
		if (!hostwc(p > 1 ? substr($0, p - 1, 1) : "") && !hostwc(substr($0, p + L, 1))) NLEFTW++
		else NLEFTIN++
		k = p + L - 1
	}
	next
}
LAST != "" && $0 == LAST { if (SMBH != "") smbsec(""); ENDED = 1; next }
{
	# (the byte 034 is what the placeholders of digests are made with: none comes from the input)
	if (index($0, "\034")) gsub(/\034/, "?")
	# (Hades: a section held by the line before: this line says what it is)
	if (SMBH != "" && smbsec($0)) next
	if (length($0) >= 32767) { flush(); emit("[left out, a line of 32767 characters or more]"); next }
	if ($0 ~ /^[ \t]*[0-9a-f]{32}[ \t]*$/ || $0 ~ /^([0-9a-f][0-9a-f] ){15}[0-9a-f][0-9a-f] *$/) { hold($0); next }
	flush()
	if (substr($0, 1, 1) == "[" && $0 ~ /^\[[^]]+\][ \t]*$/) { SMBH = $0; next }
	oneline($0)
}
END {
	# (Hades: the kind of name, and the counts: "word" a name of its own, "plain" one that only host() takes,
	# "none" no name to take)
	if (MODE == "hostleft") {
		printf "%s %d %d\n", HOST == "" ? "none" : HOSTWORD == "" ? "plain" : "word", NLEFTW, NLEFTIN
		exit
	}
	if (MODE == "edid") {
		# (a copy that an earlier version damaged, putting a folder of a start through the filter for text:
		# each byte 0 a line end, so its header is 0a ff ff ff ff ff ff 0a. Its bytes 0 cannot be told from
		# its bytes 10, and its serial number is still in it: nothing of it is written)
		if (NB >= 8 && E[0] == 10 && E[7] == 10 && E[1] == 255 && E[2] == 255 && E[3] == 255 && E[4] == 255 && E[5] == 255 && E[6] == 255) exit
		# (a file that is no EDID, or not a whole one: its serial numbers go all the same, where an EDID has them)
		if (!edid(NB, 0)) edid(NB, 1)
		for (i = 0; i < NB; i++) printf "\\%03o", E[i]
		exit
	}
	if (SMBH != "") smbsec("")
	flush()
	flushq()
	if (DGFILE != "" && KEY != "") dgsave()
	# (with STATS, what it did, for a measure: lines, names worked out and taken from the cache, digests made, lines
	# held back behind a digest still to make, digests that sha256sum did not give, and the names of this system
	# that the last pass took, hostword())
	if (STATS != "") printf "redact-ids: %d lines, %d names worked out, %d from the cache, %d digests made, %d lines held (%d bytes at most), %d digests failed, %d names of the system taken by the last pass\n", NR, NPN, NPC, NDG, NHELD, HBMAX, NFAIL, NHOSTW > "/dev/stderr"
	if (!ENDED) { if (HELD) print PREV }
	# (a last line with no line end: where the input was cut while it was written (DROPCUT, from shutdown.sh), it is
	# left out: it may end in the middle of an address or a name, which no rule then sees whole)
	else if (HELD && PREV != "" && DROPCUT == "") printf "%s", PREV
}
