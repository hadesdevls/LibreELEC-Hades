# The protocol for phones

This is for whoever writes a program that controls LibreELEC Hades from a phone: an app, a widget, a test. It says how to find the PC, how to be let in, what can be asked and what comes back. The page of [Hades in your browser](how-it-works.md#hades-in-your-browser) uses the same protocol, so what is here is what the page does.

The tables between the `generated` marks are made from the source of the player, and the tests fail when they are not the same (`tools/regress/hades-web/tests/contract_check.py`). A small client in Python that does all of this is in the same folder: `client.py`.

- [In short](#in-short)
- [Finding the PC](#finding-the-pc)
- [The connection](#the-connection)
- [Being let in](#being-let-in)
- [A session](#a-session)
- [Orders](#orders)
- [What the player tells](#what-the-player-tells)
- [Staying in touch](#staying-in-touch)
- [Versions](#versions)
- [The page inside an app](#the-page-inside-an-app)
- [Turning the PC on](#turning-the-pc-on)
- [When the player does not answer](#when-the-player-does-not-answer)
- [What is protected, and what is not](#what-is-protected-and-what-is-not)

## In short

- It is off until somebody turns it on at the TV: *Settings > Services > Control > Hades in your browser*. Nothing of this document works before that.
- A phone is let in by a person at the TV, once. After that the phone has a key, and the player has the key of the phone.
- Everything goes over plain HTTP on TCP port 8420 of the home network, inside messages that only the phone and the player can read and make.
- A phone has a permission, given at the TV: guest, remote control, picture, administer. Each order asks for one.
- A client says nothing of itself that gives it anything. What it may do is only what the TV gave to its key.

## Finding the PC

While the setting is on, the PC announces a service in the home network with DNS-SD (mDNS), since 3.1:

| | |
| --- | --- |
| Type | `_hades._tcp` in `local` |
| Name | the name of the PC (*Settings > Services > General > Device name*), up to 63 bytes; where two PCs have the same, one of them gets a number after it |
| Port | 8420 |
| TXT | empty: neither the version nor who the PC is |

- **Use the IPv4 address.** The announcement may have IPv6 ones too, and the port only answers over IPv4.
- **An announcement proves nothing.** Anybody in the network can make one. What proves that it is the player is that it knows the key (below). Show the name, and never send anything because of an announcement that you would not send to a stranger.
- **No announcement does not mean off.** Many networks lose multicast, and Kodi's own setting *Announce services to other systems* turns it off. Try the last address that worked first, and let people type an address.
- 3.0 has no announcement: there, the address comes with the code or by hand.

## The connection

Two requests, both `POST`, with a message as the body:

| Path | For | Answer |
| --- | --- | --- |
| `/k` | one message, one answer | the whole answer |
| `/s` | to listen | it stays open: parts of 4 bytes (their length, little endian) and that many bytes |

Headers that have to be there, or the answer is a status and nothing else:

- `Host`: the IPv4 address with the port (`192.168.1.50:8420`), or the name of the PC with `.local` and the port. Any other gives 421.
- `Origin`: `http://` and that same `Host`. `Content-Type: application/x-hades-box`. Without them, 403.

Other statuses: 404 (no such path), 405, 413 (more than 40 KB), 502 or 503 (the player is not there just now: try again). A request from outside the home network is not answered at all.

A connection can be kept for the next request. There may be 48 at once and 24 of one address. `/s` ends when who listens takes nothing for so long that 256 KB wait.

## Being let in

It is [Noise](https://noiseprotocol.org/noise.html) (revision 34), with X25519, ChaCha20-Poly1305 and SHA-256. The phone begins each time. The prologue is the 11 bytes `hades-web 1`. The phone makes its key pair once and keeps it where nothing else of the phone reads it.

There is a window to let a phone in for 120 seconds, that a person opens at the TV (*Add a phone*). The TV shows a QR code and an address.

**The code.** It is `http://<address>:8420/#<22 letters>`, and since 3.1 `.app` may follow the letters: it means that there is an app, and is for the page (below). A client takes both, and nothing else. The 22 letters are 16 bytes in base64url: the secret. It is used once, and never sent.

| | With the code | With the address alone |
| --- | --- | --- |
| Handshake | `Noise_XXpsk0_25519_ChaChaPoly_SHA256`, psk = HMAC-SHA256(key: the secret, `hades-web code`) | `Noise_XX_25519_ChaChaPoly_SHA256` |
| 1. To the player | byte `2`, first message | byte `3`, first message |
| 2. Back | byte `18`, session (16 bytes), second message | the same |
| 3. To the player | byte `4`, session, third message, whose payload is the name of the phone: UTF-8, up to 256 bytes, of which the TV shows 24 letters | the same |
| 4. Back | byte `21` and a [sealed](#a-session) answer: the letter `c` and 32 bytes, the commitment | the same |

The payloads of the first two messages are empty.

**The six digits.** They let people see that nobody is in between. The phone makes 32 random bytes and sends them sealed as an order that begins with byte `0xF0`. The answer is the letter `n` and the 32 bytes of the player. The commitment has to be HMAC-SHA256(key: the bytes of the player, `hades-web commitment` and the hash of the handshake); if it is not, stop. The number is HMAC-SHA256(key: the hash of the handshake, `hades-web number`, the bytes of the phone, the bytes of the player): its first 8 bytes as a little endian number, modulo 1,000,000, with zeros before it up to six digits.

**The answer.** Show the number and listen (below). The player tells `{"asked":true}`, and then `{"in":<permission>}` or `{"bye":"no"}`. If listening is refused with `session`, the TV answered before: say hello (below), and it goes well if the answer was yes. Only after `in`, or that hello, keep the key of the player (it came in the second message) with the address: from then on it is a phone that is known. There is no more to it: the same phone that asks again with the same key takes its own place, with the permission that it is given this time.

A phone that is known already says hello with `Noise_KK_25519_ChaChaPoly_SHA256`, with the prologue `hades-web 1` followed by its id, and both payloads empty:

| | |
| --- | --- |
| The id of a phone | the first 16 bytes of SHA-256(`hades-web phone`, its public key) |
| To the player | byte `1`, the id, first message |
| Back | byte `17`, session (16 bytes), second message |

If the second message does not open, it is not the player of that key: say so, and do not ask again by yourself.

## A session

The two keys that the handshake ends with: the first seals what the phone sends, the second what the player sends.

| | |
| --- | --- |
| From the phone | type (1), session (16), n (8), sealed. Type `5` is an order (to `/k`) and `6` listens (to `/s`, with an empty message) |
| An answer to `/k` | byte `21`, n (8), sealed |
| A part of `/s` | n (8), sealed |
| Sealed | ChaCha20-Poly1305. Nonce: 4 zeros and n, little endian. Additional data: a type and the session (17 bytes): `5` or `6` for what the phone sends, `21` for an answer, `6` for a part |
| Inside, from the phone | the length of the message (2 bytes, little endian), the message, and zeros up to a multiple of 64 |
| Inside, from the player | the message. JSON has spaces after it, up to a multiple of 64 |
| n of the phone | it begins at 0 and only goes up, over both types. One that is not higher than the last one is refused |
| n of the player | in `/s` it begins at 0 and goes up one by one; in the answers it begins at 2^56 |

Several orders may be out at once, up to 4 (a fifth one is `busy`): their answers can arrive in another order, so take an n that you miss once, and none twice. An order that another one overtakes on the way is refused with `session`, and was not carried out: send it again, sealed anew.

In the place of any answer there can be two bytes, `31` and why. Nobody signs them, so anybody in between can say them: they are a reason to try again, and never to forget a key.

<!-- generated: refusals -->
| Number | Name | Why |
| --- | --- | --- |
| 1 | `unknown` | a phone that is not let in, or no longer |
| 2 | `closed` | nobody at the TV is letting a phone in |
| 3 | `busy` | too much at once: try again in a second |
| 4 | `form` | it is not a message of these |
| 5 | `session` | a session that there is not (any longer): say hello again |
| 6 | `full` | as many phones are let in as there may be |
<!-- end -->

## Orders

The message of an order is its number (1 byte) and what goes with it:

| Argument | What it is |
| --- | --- |
| none | nothing |
| number | 4 bytes, little endian, signed, between the two that are said |
| text | UTF-8 to the end, up to 2,048 bytes, with no control characters |
| name + text | the length of the name (1 byte), the name (`a-z`, `0-9`, `.`, `_`, `-`; up to 80 bytes), and text to the end |
| piece | where it goes in the file (4 bytes, little endian) and up to 32 KB of it |

The answer is one of three, by its first letter:

- `j` and JSON: `{"re":<n of the order>,"result":"<word>"}`.
- `i`, the n of the order (8 bytes) and a picture.
- `d`, the n of the order (8 bytes), whether there is more (1 byte), and data: JSON, unless it is said otherwise. The rest is asked for with order 67 and the n of the first one, within 20 seconds, until there is no more. Up to 4 MB in all.

<!-- generated: results -->
| Result | What it means |
| --- | --- |
| `done` | it was done |
| `level` | the phone may not |
| `window` | not in the window that the TV has in front |
| `question` | the TV asks something that only who is at it may answer |
| `nothing` | there is nothing to do it to: nothing plays, no text is asked for |
| `not` | it is not one of what may be named, or not a value that it takes |
| `busy` | too many at once |
<!-- end -->

A file goes in pieces with order 66, in their order, and then the order that takes it.

"Up to" says how large that file may be. The window that the TV has in front matters too: a phone that is a remote control does not press OK in the settings, and nobody but who is at the TV answers some questions.

The orders of 3.0 have not changed: neither their number, nor their permission, nor what goes with them. Numbers are never used again for something else.

<!-- generated: orders -->
| Number | Name | Permission | Argument | Since | What it does |
| --- | --- | --- | --- | --- | --- |
| 1 | `UP` | remote | none | 3.0 | up |
| 2 | `DOWN` | remote | none | 3.0 | down |
| 3 | `LEFT` | remote | none | 3.0 | left |
| 4 | `RIGHT` | remote | none | 3.0 | right |
| 5 | `OK` | remote | none | 3.0 | OK |
| 6 | `BACK` | remote | none | 3.0 | back |
| 7 | `HOME` | remote | none | 3.0 | the first screen |
| 8 | `OPTIONS` | remote | none | 3.0 | the menu of what has the focus |
| 9 | `INFO` | remote | none | 3.0 | the information of it |
| 10 | `NAV_UP` | remote | none | 3.1 | up, whatever the keymap says |
| 11 | `NAV_DOWN` | remote | none | 3.1 | down, the same |
| 12 | `NAV_LEFT` | remote | none | 3.1 | left, the same |
| 13 | `NAV_RIGHT` | remote | none | 3.1 | right, the same |
| 14 | `NAV_OK` | remote | none | 3.1 | OK, the same |
| 15 | `NAV_BACK` | remote | none | 3.1 | back, the same |
| 16 | `PLAY_PAUSE` | guest | none | 3.0 | pauses what plays, or goes on |
| 17 | `STOP` | remote | none | 3.0 | stops it |
| 18 | `SEEK_BY` | remote | number, -86400 to 86400 | 3.0 | seconds, signed |
| 19 | `SEEK_TO` | remote | number, 0 to 604800 | 3.0 | the second |
| 20 | `CHAPTER` | remote | number, -1 to 1 | 3.0 | 1: the next one; -1: the one before |
| 21 | `PAUSE_TO` | guest | number, 0 to 1 | 3.0 | 1 paused, 0 playing: what the button of the page said, which is as good twice as once |
| 22 | `JUMP` | remote | name + text | 3.1 | name: the playback generation, text: seekby, seekto or chapter followed by '/' and the number |
| 23 | `TV_SHOW` | picture | number, 1 to 2 | 3.1 | opens it, or closes it where it is open: 1 the analyser, 2 the picture menu |
| 24 | `TV_INFO` | remote | none | 3.1 | the information of the player |
| 25 | `AGAIN` | remote | number, 5 to 60 | 3.1 | so many seconds back, with the subtitles until it is where it was |
| 26 | `HEADPHONES` | remote | number, 0 to 1 | 3.1 | the sound for headphones: 1 on, 0 off |
| 27 | `NEXT_EPISODE` | remote | none | 3.1 | the one that comes next, now |
| 28 | `SCENES` | picture | none | 3.1 | the scenes that are kept |
| 29 | `SCENE_PICTURE` | picture | number, 1 to the largest | 3.1 | the picture of one |
| 30 | `SCENE_DO` | picture | name + text | 3.1 | "keep" the current one; "open" one, that repeats; "leave" it; take one "out", or "all" |
| 31 | `WHAT` | picture | name + text | 3.1 | what a value of the picture does to the current light: which one; "value;value;..." |
| 32 | `VOLUME_BY` | guest | number, -20 to 20 | 3.0 | steps, signed |
| 33 | `VOLUME_TO` | guest | number, 0 to 100 | 3.0 | in hundredths |
| 34 | `MUTE` | guest | none | 3.0 | the sound off, or on |
| 35 | `START_IN` | administer | text | 3.1 | the PC again, this once in that system: its name, as it was told |
| 36 | `LOG_BEFORE` | administer | number, 0 to 1 | 3.1 | the log of the time before: 0 what went wrong, 1 all |
| 37 | `VERSIONS` | administer | number, 0 to 1 | 3.1 | of LibreELEC Hades, those that there are; 1: they are looked for again |
| 38 | `VERSION_GO` | administer | text | 3.1 | "3.0.1", or "3.0.1/copy" with the settings that there were with it |
| 39 | `COPIES` | administer | number, 0 to 1 | 3.1 | the whole copies that this system keeps; 1: they are looked for again |
| 40 | `COPY_DO` | administer | name + text | 3.1 | "make", "back" and which one, "undo" the last one that was put back |
| 41 | `SETTINGS_OUT` | picture | none | 3.1 | the settings, for a phone to keep (SettingsCopy.h) |
| 42 | `SETTINGS_IN` | picture | none, with a file (up to 512 KB) | 3.1 | and what it kept: it takes what was uploaded |
| 43 | `SETTINGS_BACK` | picture | none | 3.1 | as they were before the last copy that a phone brought |
| 48 | `TYPED` | remote | text | 3.0 | what the text that the TV asks for is so far |
| 49 | `TEXT_DONE` | remote | text | 3.0 | and it is whole |
| 50 | `APP` | guest | name + text | 3.1 | it is one, of this version: what this Hades understands, which its answer says |
| 51 | `PAGE_FILES` | guest | none | 3.1 | the files of the page: the name, the size and the SHA-256 of each one |
| 52 | `PAGE_FILE` | guest | number, 0 to 319 | 3.1 | one of them, by its place there: never by a name |
| 53 | `WAKE` | remote | none | 3.1 | what a message of the network that turns the PC on has to name |
| 54 | `WATCH` | guest | text | 3.1 | the parts of what is told that this session wants, "now,vol"; with none, all of them |
| 64 | `COVER` | guest | none | 3.0 | the picture of what plays |
| 65 | `MORE` | guest | none | 3.0 | the rest of an answer that was too long for one packet (CChannel keeps it) |
| 66 | `UPLOAD` | picture | piece | 3.0 | a piece of a file, for the order that takes it (CChannel keeps it) |
| 67 | `MORE_OF` | guest | number, 0 to the largest | 3.0 | as MORE, of the order with that number: a page may have two long answers on the way |
| 80 | `SETTINGS` | picture | name + text | 3.0 | those of a category, with their texts and values |
| 81 | `SETTING_TO` | picture | name + text | 3.0 | id, value |
| 82 | `SETTING_NORMAL` | picture | name + text | 3.0 | as it comes: one |
| 83 | `SETTINGS_NORMAL` | picture | name + text | 3.0 | all those of a category |
| 84 | `SETTING_KEEP` | picture | number, 0 to 1 | 3.0 | what the TV asks after one that can leave the screen black: 1 it looks well, 0 it does not |
| 85 | `CHANGE_STEP` | picture | number, -1 to 1 | 3.0 | -1 undoes what was changed last from here, 1 does it again |
| 86 | `SETTINGS_FIND` | picture | none | 3.0 | all of them, in a few words each, to look for one |
| 87 | `PICTURE_SAFE` | picture | number, 0 to 2 | 3.0 | a signal that every screen takes: 1 for now; 0 back to the one before; 2 it stays |
| 96 | `AUDIO_TRACK` | remote | number, 0 to 255 | 3.0 | which audio track |
| 97 | `SUBTITLE_TRACK` | remote | number, -1 to 255 | 3.0 | -1: none |
| 98 | `AUDIO_DELAY` | remote | number, -60000 to 60000 | 3.0 | ms |
| 99 | `SUBTITLE_DELAY` | remote | number, -60000 to 60000 | 3.0 | ms |
| 100 | `SUBTITLE_SEARCH` | remote | none | 3.0 | with the add-ons that are for it |
| 101 | `SUBTITLE_TAKE` | remote | number, 0 to 199 | 3.0 | one of those found |
| 102 | `SUBTITLE_ADD` | picture | name + text, with a file (up to 2 MB) | 3.0 | a file of the phone: its kind, its name; it takes what was uploaded |
| 103 | `SLEEP` | remote | number, -2 to 600 | 3.0 | in minutes; 0 not any longer; -1 when the chapter ends; -2 when the film ends |
| 104 | `REST` | remote | number, 1 to 2 | 3.0 | 1 suspend, 2 power off |
| 105 | `RESTART` | administer | number, 1 to 2 | 3.0 | 1 the same, 2 Windows |
| 106 | `DARK` | remote | number, 0 to 1 | 3.1.1 | the picture alone: 1 turns it off, with the sound going on, and 0 on again |
| 112 | `ROWS` | guest | none | 3.0 | what there is to watch: the rows of the first screen |
| 113 | `ART` | guest | number, 1 to the largest | 3.0 | the picture of one |
| 114 | `CARD` | guest | number, 0 to the largest | 3.0 | all of one; 0: what plays |
| 115 | `PLAY` | remote | number, 1 to the largest | 3.0 | from where it was left |
| 116 | `PLAY_ANEW` | remote | number, 1 to the largest | 3.0 | from the beginning |
| 117 | `NEXT` | guest | number, 1 to the largest | 3.0 | after what plays; of a guest, only a proposal |
| 118 | `QUEUE_OUT` | remote | number, 1 to the largest | 3.0 | takes one off what comes next |
| 119 | `QUEUE_PLAY` | remote | number, 1 to the largest | 3.0 | plays one of what comes next |
| 120 | `PROPOSAL` | remote | number, any | 3.0 | the proposal n: yes with n, no with -n |
| 121 | `FIND` | guest | text | 3.0 | searches |
| 122 | `FIND_THERE` | remote | text | 3.0 | in the add-ons, on the TV |
| 123 | `CARD_ART` | guest | number, 0 to the largest | 3.0 | the wide picture of one |
| 124 | `FIND_PAGE` | guest | name + text | 3.1 | search words and the positions returned by the previous search (LibraryPage.h) |
| 125 | `INSIDE` | guest | number, 1 to the largest | 3.1 | what there is in a series, in a collection or of somebody, and who is in a film |
| 128 | `METERS` | picture | number, 0 to the largest | 3.0 | what the analyser measured: which graphs, in the last four bits, and the one that the page has |
| 129 | `LOOK` | picture | number, 0 to the largest | 3.0 | the picture itself, small: the last bit, without what is being tried; and the one that it has |
| 130 | `TRY` | picture | name + text | 3.0 | a value of the picture, only for this film and until it is saved: id, value |
| 131 | `TRY_SAVE` | picture | name + text | 3.0 | where to, and the name of a new profile |
| 132 | `TRY_DROP` | picture | none | 3.0 | drops what is being tried |
| 133 | `TRY_SIDE` | picture | number, 0 to 1 | 3.0 | two tries beside each other: 0, 1 |
| 134 | `PROFILE` | picture | number, -2 to 15 | 3.0 | for this film: which one; -1 by the rules, -2 none |
| 135 | `ORIGINAL` | picture | number, 0 to 1 | 3.0 | while it is held: 1, again every few seconds; 0 |
| 136 | `PATTERN` | picture | number, 0 to 4 | 3.0 | a test picture; 0 none |
| 137 | `PROFILES` | picture | none | 3.0 | the profiles, their rules and what they can set |
| 138 | `PROFILES_OUT` | picture | none | 3.0 | as a file |
| 139 | `PROFILES_IN` | picture | none, with a file (up to 2 MB) | 3.0 | a file of them: it takes what was uploaded |
| 140 | `RULE_MOVE` | picture | number, -16 to 16 | 3.0 | the profile n one place up; -n down |
| 141 | `RULE_OUT` | picture | number, 1 to 16 | 3.0 | deletes a rule |
| 142 | `SIGNAL` | picture | none | 3.0 | what the screen says, what Hades sends and how the link is |
| 143 | `PAST` | picture | number, 0 to the largest | 3.0 | the light of the film so far |
| 144 | `EQUALIZER` | picture | none | 3.0 | the equalizer that is in use |
| 145 | `EQUALIZER_ON` | picture | number, 0 to 1 | 3.0 | on, off |
| 146 | `EQUALIZER_IN` | picture | name + text, with a file (up to 2 MB) | 3.0 | a file of filters: it takes what was uploaded |
| 147 | `EQUALIZER_UNDO` | picture | none | 3.0 | the one before |
| 148 | `SPEAKER` | picture | number, -1 to 15 | 3.0 | a voice in that speaker; -1: silence |
| 149 | `EQUALIZER_OWN` | picture | name + text | 3.0 | "own": one for this output alone, or "general"; and the output that the page showed |
| 150 | `PROFILE_PUT` | picture | name + text | 3.0 | a profile whole: which one, or "0" for a new one, and what it is |
| 151 | `ROOM` | picture | none | 3.0 | the correction of the room that is in use: what it does to each speaker |
| 152 | `ROOM_FILE` | picture | name + text, with a file (up to 64 MB) | 3.0 | "first" or "next": a file to look at, its name; it takes what was uploaded |
| 153 | `ROOM_LOOK` | picture | text | 3.0 | what the file with that name does, with the others that came |
| 154 | `ROOM_DO` | picture | name + text | 3.0 | "use" what was looked at, "on", "off", "undo", "out"; and the output that the page showed |
| 155 | `SPEAKERS_PUT` | picture | name + text | 3.0 | one value of the speakers: which one; the value, whether it goes on (0, 1), and that output |
| 156 | `SPEAKERS_DO` | picture | name + text | 3.0 | "on", "off", "undo", "normal"; and that output |
| 157 | `PROFILE_ROW` | picture | name + text | 3.1 | action, row and the revision of the list that the page showed |
| 160 | `PC` | administer | none | 3.0 | how the PC is |
| 161 | `LOG` | administer | number, 0 to the largest | 3.0 | 0 what went wrong, 1 all; and to follow it, 2 more for each of LogMark: that of what the page has |
| 162 | `REPORT` | administer | none | 3.0 | made, without what is private |
| 163 | `REPORT_PART` | administer | number, 0 to 4096 | 3.0 | a piece of the report |
| 164 | `PHONES` | administer | none | 3.0 | the phones that were let in |
| 165 | `PHONE_LEVEL` | administer | name + text | 3.0 | gives one another permission |
| 166 | `PHONE_OUT` | administer | name + text | 3.0 | takes one off |
| 167 | `UPDATE` | administer | number, 0 to 1 | 3.0 | 0 looks for one, 1 installs it: with a yes at the TV |
| 168 | `PROJECTOR` | picture | none | 3.0 | how it is, what it has, and what it says it receives; it is asked while a page looks |
| 169 | `PROJECTOR_SET` | picture | name + text | 3.0 | something that it has, to a value |
| 170 | `PROJECTOR_DO` | picture | name + text | 3.0 | "memory" n, "lens" a step, "unlock" the lens by hand, "power" 1 or 0 |
| 171 | `PROJECTOR_KIND` | picture | name + text | 3.0 | what goes with a kind of film: "hdr10.light", and the value; none: it is left as it is |
| 172 | `CALIBRATION` | picture | none | 3.0 | the files that there are, the one of each kind of film, and what became of it |
| 173 | `CALIBRATION_ADD` | picture | name + text, with a file (up to 16 MB) | 3.0 | a file, that is looked at before it is kept: what it is, its name; it takes what was uploaded |
| 174 | `CALIBRATION_USE` | picture | name + text | 3.0 | "sdr" or "hdr", and one of the files; none: without one |
| 175 | `CALIBRATION_OUT` | picture | text | 3.0 | deletes one of the files |
| 176 | `MOMENTS` | picture | none | 3.0 | the moments that were saved |
| 177 | `MOMENT` | picture | number, 1 to the largest | 3.0 | puts one |
| 178 | `MOMENT_SAVE` | picture | name + text, with a file (up to 64 KB) | 3.0 | its name; it takes what was uploaded |
| 179 | `MOMENT_OUT` | picture | number, 1 to the largest | 3.0 | deletes one |
| 180 | `CALIBRATION_HALF` | picture | number, 0 to 1 | 3.0 | the left half of the picture without it: 1, again every few seconds; 0 |
| 184 | `KEYS` | administer | none | 3.0 | the secret of one only to the phone that has just made it (CNewKeys) |
| 185 | `KEY_ADD` | administer | text | 3.0 | its name and what it may do: with a yes at the TV |
| 186 | `KEY_OUT` | administer | name + text | 3.0 | takes a key away |
| 187 | `SCREEN` | remote | none | 3.0 | what there is to know of the screens, and what is sent to the one in use |
| 188 | `SCREEN_LAST` | picture | none | 3.0 | the signal that somebody saw last |
| 189 | `SCREEN_LINK` | remote | none | 3.0 | the output off and on again, as when the cable is taken out and put back |
| 190 | `SCREEN_OTHER` | picture | none | 3.0 | the picture on the other screen that is connected |
| 191 | `SCREEN_SEEN` | picture | number, 0 to 1 | 3.0 | whether the picture is seen: 1 yes, 0 no; it answers what the TV asks of that too |
| 192 | `RESTART_KODI` | remote | none | 3.0 | Kodi alone, also when it does not answer |
| 193 | `START_CLEAN` | administer | number, 0 to 1 | 3.0 | 1 the PC again, with Kodi as it comes and what there is kept aside; 0 back to it |
| 194 | `SCREEN_SECOND` | picture | number, 0 to 2 | 3.1 | a second screen at once: 1 the same picture, 2 the menus, 0 off |
| 200 | `METER` | picture | none | 3.0 | its first screen, for while it is closed, and the files that it has |
| 201 | `METER_DO` | picture | name + text | 3.0 | "17.pick.3": what is chosen, on which of its screens; and the name of a file, where it is one |
| 202 | `METER_GIVE` | picture | name + text, with a file (up to 8 MB) | 3.0 | "correction" for a meter and its name, or "codes" of one; it takes what was uploaded |
| 203 | `METER_OUT` | picture | text | 3.0 | one of those files, or a report |
| 204 | `METER_REPORT` | picture | text | 3.0 | the text of a report |
| 210 | `HAND` | picture | none | 3.0 | what the display is corrected with, and the curves that there are |
| 211 | `HAND_PUT` | picture | name + text | 3.0 | "sdr.black", "hdr.temperature"... and its value; "colours"; "greys.sdr" and a file: of the display |
| 212 | `HAND_CURVE` | picture | name + text | 3.0 | "draw" a curve in the film, "drag" it on; "keep.0", "keep.3", "name.3", "out.3" |
| 213 | `HAND_LINES` | picture | text | 3.0 | the tone curve of the current picture: "peak of another film;profile;profile" |
| 214 | `TRY_MANY` | picture | text | 3.0 | "id=value;id=value...": several values at once, that are undone together |
| 215 | `QUEUE_MOVE` | remote | text | 3.0 | "title place after place": a title of what comes next goes after another one (NextUp.h) |
| 216 | `LIVE` | picture | number, 0 to the largest | 3.0 | what it has that is newer than what the page has, as soon as there is: LiveAsk |
| 217 | `HELD_ARROW` | remote | number, 0 to the largest | 3.1 | The original window activation and the direction of an arrow on repeat |
| 218 | `HEARD` | picture | none | 3.1 | how loud each speaker is now, and whether the voices are understood; it is measured while it is asked for |
| 219 | `VOICES` | picture | none | 3.1 | the voices a step louder, and after the last one as they were |
| 220 | `TV` | picture | none | 3.1 | how it is and what it has; it is asked while a page looks |
| 221 | `TV_SET` | picture | name + text | 3.1 | something that it has, to a value: in its picture it goes back by itself unless TV_DO keeps it |
| 222 | `TV_DO` | picture | text | 3.1 | "keep", "films" (with each one of that kind), "back"; "on", "off"; "here": the input of this PC; "louder", "quieter", "hush" |
| 223 | `HEARD_FILM` | picture | number, 0 to the largest | 3.1 | how loud each second of the film was, from that one on, as far as it was heard |
| 224 | `HEARD_SCREEN` | picture | number, 0 to the largest | 3.1 | the picture that plays, small, for the screen of the room: the number of the one that the page has |
| 225 | `THEME` | picture | text | 3.1 | "accent=25 62", "ground=dusk", "code=400-02A-89S"...: what Skin.HadesLook() takes, seen at once |
| 226 | `SOUND_AGAIN` | remote | none | 3.1 | the sound output closed and opened again: for a receiver that stays silent |
| 230 | `EARS_IN` | picture | name + text, with a file (up to 64 MB) | 3.1 | "head", and the name of the file with its measurements (SOFA); it takes what was uploaded |
| 231 | `EARS_DO` | picture | name + text | 3.1 | "use" one of its own (0, 1, 2 or hades-1...) or one of the user (its id), "out" one of these, "listen", "stop", "room" 0 (none), 1 (soft) or 2 (wide); and the questions that find one: "find" begins, "hear" 0 or 1, "say" 0, 1 or 2, "back". The last one asks for the room: there both are its number |
| 233 | `MEASURE` | picture | none | 3.1 | what came of it |
| 234 | `MEASURE_DO` | picture | name + text | 3.1 | "measure", "stop", "use"..., and what goes with it |
| 235 | `MEASURE_IN` | picture | name + text, with a file (up to 64 MB) | 3.1 | "curve": that of the microphone, and its name; "recorded": what a phone heard, and its rate. It takes what was uploaded |
| 236 | `SIGNAL_AGAIN` | remote | none | 3.1 | the signal sent to the display again: for one that shows nothing |
| 239 | `HAPPENED` | picture | number, 0 to 1 | 3.1 | 0: all that has happened to the film, or to the last one; 1: the light that the film declares |
<!-- end -->

An app that is a remote control needs few of them: 1 to 9, 16 to 19, 21, 32 to 34, 48 and 49, 50 to 54, 64 and 67.

- **The volume keys of the phone.** `vol` (below) says how the volume works now. With `"form":"level"`, use 33 with the level, or 32 with steps. With `"form":"steps"` a receiver or the TV has the volume: use 32 with 1 or -1 for each press, and there is no level to show. With `"form":"theirs"` the sound goes as it is to a receiver that nobody told us how to turn: nothing changes it from here. Up, the volume goes only so fast, whatever is asked.
- **A button that pauses** uses 21, which says what it wants, and not 16, which says "the other thing": a press that arrives twice does no harm.
- **The picture of what plays** is order 64. Ask for it when `cover` in `now` changes: it is a name for that picture, and nothing else.
- **What nobody has watched.** The TV can keep the story of a film or of an episode, and the picture of an episode, for after it has been watched (*Show information for unwatched items*, in the settings of Kodi). The player keeps them from the phones too, since 3.1: `plot` in order 114 is then a line that says so, and the pictures of orders 113 and 123 are those of the series.

## What the player tells

Listen with type `6`. What comes is JSON: an object with the parts that changed, whole each one. The first time come all of them. A part that is `null` is not there any more, or not for this phone. `{}` is a pulse: it is all well.

Some keys are not parts: `me` is the phone itself (`level`, `name`, and `until` for a guest, in seconds since 1970); `clock` is the clock of the player in ms, to work out times with; `bye` is the last thing that is said:

| `bye` | What it means | What to do |
| --- | --- | --- |
| `removed` | it was taken off at the TV or from another phone | delete the key of the player |
| `ended` | its permission is over (a guest, or 90 days without use) | the same |
| `left` | it took itself off (order `0xF1`) | the same |
| `no` | it was not let in | |
| `other` | a third session of this phone came | do not come back by itself |

<!-- generated: parts -->
| Part | Permission | Since | What it is |
| --- | --- | --- | --- |
| `ask` | remote | 3.0 | a text that the TV asks for: `id`, `kind` (`text`, `password`, `number`, `code`), `head`, and what there is in it unless it is hidden; `null` with none. Its permission is that of the window that asks |
| `back` | administer | 3.1 | the versions and the copies: how what was asked is going |
| `brought` | picture | 3.1 | what became of the settings that a phone brought |
| `buttons` | remote | 3.1 | the buttons for the TV: which there are now, and which are on |
| `can` | remote | 3.0 | what the PC can do: suspend, turn off, restart, and in which systems; and whether its picture is off (since 3.1.1) |
| `ears` | picture | 3.1 | the head of the headphones, and what goes on with it |
| `focus` | remote | 3.0 | what has the focus on the TV: `window`, `text`, whether it is a film (`full`) or a question, and `needs`: the permission for OK there |
| `lut` | picture | 3.0 | the calibration of the display |
| `marks` | guest | 3.0 | the chapters: `[ms, name, token]` each one |
| `measure` | picture | 3.1 | the room measured with a microphone |
| `meter` | picture | 3.0 | the guide of the color meter |
| `moments` | picture | 3.0 | the moments |
| `next` | guest | 3.0 | what comes next, and what guests propose |
| `now` | guest | 3.0 | what plays (below) |
| `out` | guest | 3.0 | what the TV is sent |
| `pc` | administer | 3.0 | the report, a new version of Hades, and what is asked at the TV |
| `pic` | picture | 3.0 | the profiles and what is being tried |
| `projector` | picture | 3.0 | the projector |
| `rescue` | guest | 3.0 | `null`; an object where the player does not answer (below) |
| `room` | picture | 3.0 | the correction of the room |
| `scenes` | picture | 3.1 | the scenes that are kept |
| `screen` | remote | 3.0 | what is wrong with the picture of the TV, if something is |
| `set` | picture | 3.0 | the settings that changed |
| `sleep` | remote | 3.0 | when it goes to sleep |
| `sound` | picture | 3.0 | the equalizer and the sound |
| `speakers` | picture | 3.0 | the speakers |
| `subs` | remote | 3.0 | the search of subtitles |
| `television` | picture | 3.1 | the television over the network |
| `theme` | guest | 3.1 | the look of the TV: its code, for the same colors |
| `tracks` | remote | 3.0 | the audio and subtitle tracks, and their delays |
| `tv` | guest | 3.0 | `name`: the name of the PC |
| `vol` | guest | 3.0 | the volume: `form` (`level`, `steps`, `theirs`), `level` (0 to 100), `muted` |
<!-- end -->

**What plays.** `now` has `s` (`none`, `pause`, `play`), and with something on, `title`, `more` (the series and the episode, the year, the artist), `kind` (`video`, `music`, `game`), `d` (how long it is, ms), `seek` (whether one can move in it), `cover`, and the time: `t` ms at the moment `at` of the clock of the player, going `speed` times as fast. So the time now is `t + (now of the player - at) * speed`, and nothing is told while it goes on by itself. Work out the clock of the player from `clock` once for each session.

**A channel** (since 3.1), and any other stream that is live, has `live` and a `d` of 0: nobody knows how long it is. With a guide, `live` says where the program that is seen begins and ends in the time of the player (`from`, `to`, in ms, compared with `t`) and when it began (`begins`, in seconds since 1970): what is left of it is `to` less the time now. `from` can be less than 0, because the program began before the channel was on. Without a guide, `from` and `to` are what the player keeps to go back to, there is no `begins`, and no end should be told. An empty `live`: neither of them. Order 19 goes to a time of the player also here, and to the nearest one that there is.

**What is found.** `FIND` and `FIND_PAGE` give a list, and what is in it has `id`, the number for the other orders (its picture, what it is about, what is in it, to play it), `t`, its title, and `g`, the name of its kind to group it by. Since 3.1 a channel has `tv`: its number as it is written (`n`) and its program (`t`, with `from` and `to` in seconds since 1970), which is the one of now, or with `next` the one that comes after it. With `lock` it has the code of the parents: its program is not told, `t` says so in the language of the TV, and the code is asked for there when it is played. A recording has `rec`: when it was made (`from`), the title of its episode (`t`) and its channel (`c`). A guest is given neither channels nor recordings, and their numbers are `nothing` to it. A genre has in `as` what it is of and how many there are, and is looked into as a series is.

**Less of it.** A phone that sleeps with the player on its lock screen needs only what plays. Order 54 with `now,vol,rescue` leaves the rest out for that session (`rescue` is how it knows that the player [does not answer](#when-the-player-does-not-answer)), and then the pulses come every 30 seconds and not every 10. `me` and `bye` always come. With an empty text everything comes again, whole. Send it right after the hello, before listening.

## Staying in touch

- **Say hello, then listen, then give orders.** n goes up over all of them, so an order that gets there before the listening, which was sealed first, has the listening refused: wait for the first part.
- **Silence.** The player says something every 10 seconds (30 with order 54). If nothing comes in two and a half times as long, the connection is gone: cut it and begin again with a hello. To listen again in the same session does not do: what was said meanwhile has its numbers, and is lost.
- **A session that nobody listens to** lasts 60 seconds after its last order. Then its orders are refused with `session`: say hello again and repeat the order, once.
- **After a cut**, wait 0, 0.3, 1, 2 and then 4 seconds between tries while somebody looks, and stop when nobody does. When the phone wakes up or changes network, try at once.
- **Do not hold a connection for nothing.** With the screen off and nothing on, stop listening. A button of a widget can say hello, give its order and leave: two requests.
- **Two sessions for each phone**, 12 in all. A third one takes the place of the oldest. An app that shows the page has one, and gives it to the page.

<!-- generated: limits -->
| Limit | |
| --- | --- |
| Phones that are let in | 16 |
| Sessions, of all the phones | 12 |
| ... of one phone | 2 |
| Time to let a phone in | 120 s |
| ... and for each step of the handshake | 10 s |
| A session that nobody listens to | 60 s |
| Something is said to who listens at least every | 10 s |
| ... with order 54 | 30 s |
| The rest of a long answer waits | 20 s |
| Long answers of a session on the way | 3 |
| A text | 2048 bytes |
| A piece of a file | 32 KB |
| A file | 64 MB |
| ... of all the phones at once | 80 MB |
| A guest is out after | 24 hours |
| ... and any other that is not used for | 90 days |
| Connections | 48 |
| ... of one address | 24 |
| The body of a request | 40 KB |
<!-- end -->

## Versions

Order 50 is the first thing to ask after a hello, with the version of the app as its name (16 bytes at most, as `1.0` or `1.1-rc1`) and no text. The answer:

```json
{"protocol": 1, "orders": [[1, 2], [2, 2]], "page": "<sha-256>", "app": {"version": "1.1", "code": 12, "page": "https://..."}}
```

- `protocol` is 1, and it is another number only when this document stops being true. A client that finds a larger one says that it needs to be updated.
- `orders` is each order that there is with the permission that it asks for (1 guest, 2 remote, 3 picture, 4 administer). **Ask for nothing that is not there, and show no button for it.** This is how an app goes on working with a Hades that is older or newer than it.
- `page` changes when any file of the page does.
- `app` is there when there is an app to offer: the newest one that the update channel of Hades knows, if its signature is right. `code` is Android's `versionCode`. The phone asks nobody else. It is up to the app to compare it with its own and to open the address in a browser, never to install anything by itself.

What the app says is shown in the list of phones, on the TV and on the page ("App 1.0"), so that somebody who lost one knows which it is. It gives no permission.

3.0 and 3.0.1 do not know this order and refuse it with `form`. That is how to know that it is one of those: there, the orders are those marked 3.0, there is no announcement and the page cannot be taken through the channel.

New parts, new keys in a part, and new words in a result can come with any version: leave out what you do not know.

## The page inside an app

An app can show the page for everything that it does not draw itself. The files come through the closed channel, so nobody in the network can change them.

1. Order 51 gives `{"page":"<sha-256>","files":[["index.html",<size>,<size as gzip>,"<sha-256>"],...]}`. Keep the files of the last one; if `page` is the same, there is nothing to do.
2. Order 52 with the place of a file in that list, from 0, gives it as gzip. Unpack it with the size of the list as the limit, and check the SHA-256 of what comes out.
3. Give them to a view of the app at an address of its own (on Android, `WebViewAssetLoader`), each with its type, and with the same headers as `hades-web.c`. The policy that matters most:

   `Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; img-src 'self' blob:; connect-src 'self'; manifest-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; require-trusted-types-for 'script'`

   Let the view go to no other address, open no window, read no file, and have no bridge but the one below, only for that address.

**The bridge.** Before the page loads, the view has an object `hadesApp` with `postMessage(text)`, and the app answers through its `onmessage` (this is what `WebViewCompat.addWebMessageListener` makes). All of it is JSON. The page has neither the key nor the connection, and says so little that the app can check all of it.

| The page says | The app answers |
| --- | --- |
| `{"id":n,"do":"hello"}`: it wants a session | `{"id":n,"at":"192.168.1.50:8420"}` when there is one, with the address of the player |
| `{"id":n,"do":"listen"}` | `{"id":n,"told":{...}}` for each thing that the player tells, the pulses too, beginning with everything (if the app wants less for itself, it sends order 54 with an empty text now), and `{"id":n,"lost":true}` if the connection is cut |
| `{"id":n,"do":"stop"}`: that listening is over | nothing |
| `{"id":n,"do":"order","order":"<base64>"}`: the message of an order | `{"id":n,"said":"<base64>"}`: the message of its answer, as it was sealed |
| `{"do":"pair"}`: the key is no good any more, and it wants to be let in | the app does it with its own screens |
| `{"do":"visit","at":"192.168.1.51:8420"}`: another Hades of the house | the app opens it if it knows it |
| `{"do":"section","section":"picture"}`: what is seen now | |
| `{"id":n,"do":"keep","name":"...","type":"...","size":n,"from":n,"part":"<base64>"}`: a file for the phone, in pieces | the app asks where to keep it |

- In the place of any answer, `{"id":n,"refused":<1 to 6>}` or `{"id":n,"lost":true}`. Answer within 12 seconds.
- `{"open":"picture"}` from the app opens a section of the page, and with `"alone":true` without the page's own bars. The sections are `now`, `remote`, `library`, `picture`, `sound`, `pc`, `hand`, `looks`, `settings` and `unseen`.
- The panels of the page are steps of its history: the way back of the phone goes back in the view while it can.
- The app gives the orders of the page the n of its own session. The page only sees n in the answers.

## Turning the PC on

Order 53 (remote control or more) says what a Wake-on-LAN message needs. Ask for it now and then and keep it: when it is needed, the PC cannot be asked.

```json
{"cards": [{"address": "0c:9d:92:00:00:01", "on": true, "cable": true}], "first": true}
```

- One for each card by cable that a message can wake: its address, whether waking is on in it (*LibreELEC > Network*), and whether its cable is in. With none, or none that is on, say where it is turned on in place of showing a button that does nothing.
- `first` is whether this system is the one that starts when the PC does, on a PC with another one. If it is not there, it is not known.
- The message is 6 bytes `FF` and the address 16 times, by UDP to port 9 of the broadcast address of the network. It has no answer and no password: whoever knows the address of the card can send it.
- Then try to say hello every second or two, for as long as a minute and a half. The PC has woken up when the player answers, and not when the message was sent.

## When the player does not answer

If the player hangs or does not start, a small program answers on the same port with the same keys: `rescue` in what it tells is an object and not `null`. It takes a few orders only (the screen, the log, the report, starting again) and answers `nothing` to the others, 50 to 53 included. Show the section `unseen` of the page, or say that the TV shows nothing.

## What is protected, and what is not

- **Who reads the network** sees that a phone talks to the PC, how much and when, the id of the phone in its hello, and nothing of what is said.
- **Who changes the network** can cut it, and can refuse in the name of the player. It cannot give an order, repeat one, or read an answer. When a phone is let in, the code of the TV keeps it out, and the six digits show it.
- **The page of a browser** is the weak point: its first file goes with no encryption, because a browser has no certificate for a PC at home. An app does not have that: read the code of the TV from inside the app, and take the page through the channel.
- **The link from the page to an app** (an Android `intent:` link, only when there is an app to offer) names the package `io.github.hadesdevls.hades`, so that no other app gets the code, and carries the code apart from the address. An app takes the code from it, asks the person before it does anything, and connects only to an address of the home network. A program that somebody installed by hand with that same package name would get it: Android lets only one have the name, and an app that is signed by somebody else cannot take its place.
- **A lost phone** is taken off in the list of phones, on the TV or from a phone that administers, and is out at once. What it knows after that is the address of the network card, that turns the PC on for whoever is in the network.
- **A guest** sees what plays, pauses and turns the volume, until the next day. It can have the files of the page, which are the same in every Hades, and not the address of the network card.
- **Keep the keys** in the storage of the app that is encrypted with the Android Keystore, out of the copies of the phone, and never in a log.
