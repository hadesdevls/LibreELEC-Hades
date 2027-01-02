# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Every order that a phone can give, as it was decided and not as Orders.h has it: its number, the permission that it asks
# for, what goes with it, what has to be in front on the TV, and what else is asked where it is carried out. An order that
# is not here, or is here with something else, is a failure of guards_check.py: whoever adds one says here what it needs.
GUEST, REMOTE, PICTURE, ADMINISTER = 'GUEST', 'REMOTE', 'PICTURE', 'ADMINISTER'
#: name: (number, permission, what goes with it, what is in front, what else)
ORDERS = {
    # as any remote control: Windows.h says in which windows with that permission
    'UP': (1, REMOTE, 'NONE', 'PLACE', ''), 'DOWN': (2, REMOTE, 'NONE', 'PLACE', ''),
    'LEFT': (3, REMOTE, 'NONE', 'PLACE', ''), 'RIGHT': (4, REMOTE, 'NONE', 'PLACE', ''),
    'OK': (5, REMOTE, 'NONE', 'PLACE', ''), 'OPTIONS': (8, REMOTE, 'NONE', 'PLACE', ''), 'INFO': (9, REMOTE, 'NONE', 'PLACE', ''),
    'BACK': (6, REMOTE, 'NONE', 'WAY_OUT', ''), 'HOME': (7, REMOTE, 'NONE', 'WAY_OUT', ''),
    'HELD_ARROW': (217, REMOTE, 'NUMBER', 'PLACE', ''),
    'NAV_UP': (10, REMOTE, 'NONE', 'PLACE', ''),
    'NAV_DOWN': (11, REMOTE, 'NONE', 'PLACE', ''),
    'NAV_LEFT': (12, REMOTE, 'NONE', 'PLACE', ''),
    'NAV_RIGHT': (13, REMOTE, 'NONE', 'PLACE', ''),
    'NAV_OK': (14, REMOTE, 'NONE', 'PLACE', ''),
    'NAV_BACK': (15, REMOTE, 'NONE', 'WAY_OUT', ''),
    'TYPED': (48, REMOTE, 'WORDS', 'KEYBOARD', ''), 'TEXT_DONE': (49, REMOTE, 'WORDS', 'KEYBOARD', ''),
    # what plays
    'PLAY_PAUSE': (16, GUEST, 'NONE', 'NOTHING', ''), 'STOP': (17, REMOTE, 'NONE', 'NOTHING', ''),
    'SEEK_BY': (18, REMOTE, 'NUMBER', 'NOTHING', ''), 'SEEK_TO': (19, REMOTE, 'NUMBER', 'NOTHING', ''),
    'JUMP': (22, REMOTE, 'NAMED', 'NOTHING', 'only within the playback the remote saw'),
    'CHAPTER': (20, REMOTE, 'NUMBER', 'NOTHING', ''), 'VOLUME_BY': (32, GUEST, 'NUMBER', 'NOTHING', 'no more than so much a second'),
    'VOLUME_TO': (33, GUEST, 'NUMBER', 'NOTHING', 'no more than so much a second'), 'MUTE': (34, GUEST, 'NONE', 'NOTHING', ''),
    # for an app of the phone (docs/phone-protocol.md): what it asks gives it nothing that a guest does not have
    'APP': (50, GUEST, 'NAMED', 'NOTHING', 'what it says of itself is shown, and is no permission'),
    'PAGE_FILES': (51, GUEST, 'NONE', 'NOTHING', ''), 'PAGE_FILE': (52, GUEST, 'NUMBER', 'NOTHING', 'one of the list that is made with the image'),
    'WAKE': (53, REMOTE, 'NONE', 'NOTHING', 'only looks: nothing is turned on or off in the PC'),
    'WATCH': (54, GUEST, 'WORDS', 'NOTHING', 'less of what it is told, never more'),
    'COVER': (64, GUEST, 'NONE', 'NOTHING', ''), 'MORE': (65, GUEST, 'NONE', 'NOTHING', 'of what this phone asked for'),
    'PAUSE_TO': (21, GUEST, 'NUMBER', 'NOTHING', ''), 'MORE_OF': (67, GUEST, 'NUMBER', 'NOTHING', 'of what this phone asked for'),
    'AUDIO_TRACK': (96, REMOTE, 'NUMBER', 'NOTHING', ''), 'SUBTITLE_TRACK': (97, REMOTE, 'NUMBER', 'NOTHING', ''),
    'AUDIO_DELAY': (98, REMOTE, 'NUMBER', 'NOTHING', ''), 'SUBTITLE_DELAY': (99, REMOTE, 'NUMBER', 'NOTHING', ''),
    'SUBTITLE_SEARCH': (100, REMOTE, 'NONE', 'NOTHING', 'one at a time'), 'SUBTITLE_TAKE': (101, REMOTE, 'NUMBER', 'NOTHING', 'one of those found'),
    'SUBTITLE_ADD': (102, PICTURE, 'NAMED', 'NOTHING', 'a file of 2 MB'), 'SLEEP': (103, REMOTE, 'NUMBER', 'NOTHING', ''),
    'REST': (104, REMOTE, 'NUMBER', 'NOTHING', ''), 'RESTART': (105, ADMINISTER, 'NUMBER', 'NOTHING', ''),
    'DARK': (106, REMOTE, 'NUMBER', 'NOTHING', ''),
    # what there is to watch: only by the numbers of what was told
    'ROWS': (112, GUEST, 'NONE', 'NOTHING', 'nothing while the videos are locked'), 'ART': (113, GUEST, 'NUMBER', 'NOTHING', 'the same'),
    'CARD': (114, GUEST, 'NUMBER', 'NOTHING', 'the same'), 'CARD_ART': (123, GUEST, 'NUMBER', 'NOTHING', 'the same'),
    'FIND': (121, GUEST, 'WORDS', 'NOTHING', 'the same'), 'PLAY': (115, REMOTE, 'NUMBER', 'NOTHING', 'the same'),
    'FIND_PAGE': (124, GUEST, 'NAMED', 'NOTHING', 'bounded search positions, nothing while the videos are locked'),
    'INSIDE': (125, GUEST, 'NUMBER', 'NOTHING', 'the same'),
    'PLAY_ANEW': (116, REMOTE, 'NUMBER', 'NOTHING', 'the same'), 'NEXT': (117, GUEST, 'NUMBER', 'NOTHING', 'of a guest, only a proposal'),
    'QUEUE_OUT': (118, REMOTE, 'NUMBER', 'NOTHING', ''), 'QUEUE_PLAY': (119, REMOTE, 'NUMBER', 'NOTHING', ''),
    'PROPOSAL': (120, REMOTE, 'NUMBER', 'NOTHING', ''), 'FIND_THERE': (122, REMOTE, 'WORDS', 'PLACE', ''),
    'THEME': (225, PICTURE, 'WORDS', 'NOTHING', 'one of the changes of the look, and nothing while another skin is on'),
    'QUEUE_MOVE': (215, REMOTE, 'WORDS', 'NOTHING', 'never what is being watched'),
    # a piece of a file, for the order that takes it
    'UPLOAD': (66, PICTURE, 'PIECE', 'NOTHING', '64 MB, and 80 MB of all the phones'),
    # the settings of SettingsList.h
    'SETTINGS': (80, PICTURE, 'NAMED', 'NOTHING', 'of the list'), 'SETTING_TO': (81, PICTURE, 'NAMED', 'NOTHING', 'of the list, and a value that it takes'),
    'SETTING_NORMAL': (82, PICTURE, 'NAMED', 'NOTHING', 'of the list'), 'SETTINGS_NORMAL': (83, PICTURE, 'NAMED', 'NOTHING', 'of the list'),
    'SETTING_KEEP': (84, PICTURE, 'NUMBER', 'NOTHING', ''), 'CHANGE_STEP': (85, PICTURE, 'NUMBER', 'NOTHING', ''),
    'SETTINGS_FIND': (86, PICTURE, 'NONE', 'NOTHING', ''), 'PICTURE_SAFE': (87, PICTURE, 'NUMBER', 'NOTHING', ''),
    # the picture and its profiles
    'METERS': (128, PICTURE, 'NUMBER', 'NOTHING', ''), 'LOOK': (129, PICTURE, 'NUMBER', 'NOTHING', ''),
    'LIVE': (216, PICTURE, 'NUMBER', 'NOTHING', 'one at a time'),
    'TRY': (130, PICTURE, 'NAMED', 'NOTHING', 'of the list'), 'TRY_SAVE': (131, PICTURE, 'NAMED', 'NOTHING', ''),
    'TRY_DROP': (132, PICTURE, 'NONE', 'NOTHING', ''), 'TRY_SIDE': (133, PICTURE, 'NUMBER', 'NOTHING', ''),
    'PROFILE': (134, PICTURE, 'NUMBER', 'NOTHING', ''), 'ORIGINAL': (135, PICTURE, 'NUMBER', 'NOTHING', ''),
    'PATTERN': (136, PICTURE, 'NUMBER', 'NOTHING', ''), 'PROFILES': (137, PICTURE, 'NONE', 'NOTHING', ''),
    'PROFILES_OUT': (138, PICTURE, 'NONE', 'NOTHING', ''), 'PROFILES_IN': (139, PICTURE, 'NONE', 'NOTHING', 'a file of 2 MB'),
    'RULE_MOVE': (140, PICTURE, 'NUMBER', 'NOTHING', ''), 'RULE_OUT': (141, PICTURE, 'NUMBER', 'NOTHING', ''),
    'SIGNAL': (142, PICTURE, 'NONE', 'NOTHING', ''), 'PAST': (143, PICTURE, 'NUMBER', 'NOTHING', ''),
    'HAPPENED': (239, PICTURE, 'NUMBER', 'NOTHING', 'the TV keeps it in memory'),
    'PROFILE_PUT': (150, PICTURE, 'NAMED', 'NOTHING', ''),
    'PROFILE_ROW': (157, PICTURE, 'NAMED', 'NOTHING', 'a row in the list the phone saw'),
    # ... by hand
    'HAND': (210, PICTURE, 'NONE', 'NOTHING', ''), 'HAND_PUT': (211, PICTURE, 'NAMED', 'NOTHING', 'of the list, and a value that it takes'),
    'HAND_CURVE': (212, PICTURE, 'NAMED', 'NOTHING', 'a curve that can be drawn'), 'HAND_LINES': (213, PICTURE, 'WORDS', 'NOTHING', ''),
    'TRY_MANY': (214, PICTURE, 'WORDS', 'NOTHING', 'of the list'),
    # ... and calibrated with a colour meter: what is pressed has to be on the screen that the guide shows now
    'METER': (200, PICTURE, 'NONE', 'NOTHING', ''), 'METER_DO': (201, PICTURE, 'NAMED', 'NOTHING', 'of that screen, and one that can be chosen'),
    'METER_GIVE': (202, PICTURE, 'NAMED', 'NOTHING', 'a correction of 1 MB, or the one file that has the codes, by its sum'),
    'METER_OUT': (203, PICTURE, 'WORDS', 'NOTHING', 'one of its files'), 'METER_REPORT': (204, PICTURE, 'WORDS', 'NOTHING', 'one of its reports'),
    # the sound
    'HEARD': (218, PICTURE, 'NONE', 'NOTHING', 'measured a moment more than it is asked for'), 'VOICES': (219, PICTURE, 'NONE', 'NOTHING', ''),
    'SOUND_AGAIN': (226, REMOTE, 'NONE', 'NOTHING', ''), 'SIGNAL_AGAIN': (236, REMOTE, 'NONE', 'NOTHING', ''),
    'HEARD_FILM': (223, PICTURE, 'NUMBER', 'NOTHING', 'as far as it was heard'),
    'HEARD_SCREEN': (224, PICTURE, 'NUMBER', 'NOTHING', 'small, and only while the room is looked at'),
    'EARS_IN': (230, PICTURE, 'NAMED', 'NOTHING', 'a file of 64 MB'), 'EARS_DO': (231, PICTURE, 'NAMED', 'NOTHING', 'of those that there are'),
    'MEASURE': (233, PICTURE, 'NONE', 'NOTHING', ''), 'MEASURE_DO': (234, PICTURE, 'NAMED', 'NOTHING', 'of what can be done at that step'),
    'MEASURE_IN': (235, PICTURE, 'NAMED', 'NOTHING', 'the text of a microphone, or what a phone recorded'),
    'EQUALIZER': (144, PICTURE, 'NONE', 'NOTHING', ''), 'EQUALIZER_ON': (145, PICTURE, 'NUMBER', 'NOTHING', ''),
    'EQUALIZER_IN': (146, PICTURE, 'NAMED', 'NOTHING', 'a file of 2 MB'), 'EQUALIZER_UNDO': (147, PICTURE, 'NONE', 'NOTHING', ''),
    'SPEAKER': (148, PICTURE, 'NUMBER', 'NOTHING', ''), 'EQUALIZER_OWN': (149, PICTURE, 'NAMED', 'NOTHING', ''),
    # the projector, the television and the calibration
    'PROJECTOR': (168, PICTURE, 'NONE', 'NOTHING', ''), 'PROJECTOR_SET': (169, PICTURE, 'NAMED', 'NOTHING', 'of what that one has'),
    'PROJECTOR_DO': (170, PICTURE, 'NAMED', 'NOTHING', 'of what that one has'), 'PROJECTOR_KIND': (171, PICTURE, 'NAMED', 'NOTHING', 'of what that one has'),
    'TV': (220, PICTURE, 'NONE', 'NOTHING', ''), 'TV_SET': (221, PICTURE, 'NAMED', 'NOTHING', 'of what it said, to a value that it said'),
    'TV_DO': (222, PICTURE, 'WORDS', 'NOTHING', 'its power, its input, and what is on trial; which one it is, at the TV'),
    'CALIBRATION': (172, PICTURE, 'NONE', 'NOTHING', ''), 'CALIBRATION_ADD': (173, PICTURE, 'NAMED', 'NOTHING', 'a file of 16 MB'),
    'CALIBRATION_USE': (174, PICTURE, 'NAMED', 'NOTHING', 'one of those there'), 'CALIBRATION_OUT': (175, PICTURE, 'WORDS', 'NOTHING', 'one of those there'),
    'CALIBRATION_HALF': (180, PICTURE, 'NUMBER', 'NOTHING', ''),
    # several values at once
    'MOMENTS': (176, PICTURE, 'NONE', 'NOTHING', ''), 'MOMENT': (177, PICTURE, 'NUMBER', 'NOTHING', ''),
    'MOMENT_SAVE': (178, PICTURE, 'NAMED', 'NOTHING', 'of 64 KB'), 'MOMENT_OUT': (179, PICTURE, 'NUMBER', 'NOTHING', ''),
    # the PC, the phones and the keys for home automation
    'PC': (160, ADMINISTER, 'NONE', 'NOTHING', ''), 'LOG': (161, ADMINISTER, 'NUMBER', 'NOTHING', ''),
    'REPORT': (162, ADMINISTER, 'NONE', 'NOTHING', ''), 'REPORT_PART': (163, ADMINISTER, 'NUMBER', 'NOTHING', ''),
    'PHONES': (164, ADMINISTER, 'NONE', 'NOTHING', ''), 'PHONE_LEVEL': (165, ADMINISTER, 'NAMED', 'NOTHING', 'to ADMINISTER: a yes at the TV'),
    'PHONE_OUT': (166, ADMINISTER, 'NAMED', 'NOTHING', ''), 'UPDATE': (167, ADMINISTER, 'NUMBER', 'NOTHING', 'to install it: a yes at the TV'),
    'KEYS': (184, ADMINISTER, 'NONE', 'NOTHING', ''), 'KEY_ADD': (185, ADMINISTER, 'WORDS', 'NOTHING', 'a yes at the TV'),
    'KEY_OUT': (186, ADMINISTER, 'NAMED', 'NOTHING', ''),
    'ROOM': (151, PICTURE, 'NONE', 'NOTHING', ''), 'ROOM_FILE': (152, PICTURE, 'NAMED', 'NOTHING', 'of 64 MB'),
    'ROOM_LOOK': (153, PICTURE, 'WORDS', 'NOTHING', ''), 'ROOM_DO': (154, PICTURE, 'NAMED', 'NOTHING', ''),
    'SPEAKERS_PUT': (155, PICTURE, 'NAMED', 'NOTHING', ''), 'SPEAKERS_DO': (156, PICTURE, 'NAMED', 'NOTHING', ''),
    # a screen with no picture
    'SCREEN': (187, REMOTE, 'NONE', 'NOTHING', ''), 'SCREEN_LAST': (188, PICTURE, 'NONE', 'NOTHING', ''),
    'SCREEN_LINK': (189, REMOTE, 'NONE', 'NOTHING', ''), 'SCREEN_OTHER': (190, PICTURE, 'NONE', 'NOTHING', ''), 'SCREEN_SECOND': (194, PICTURE, 'NUMBER', 'NOTHING', ''),
    'SCREEN_SEEN': (191, PICTURE, 'NUMBER', 'NOTHING', ''), 'START_CLEAN': (193, ADMINISTER, 'NUMBER', 'NOTHING', ''),
    'RESTART_KODI': (192, REMOTE, 'NONE', 'NOTHING', 'while Kodi answers, of who may restart the PC'),
    # (3.1) on the TV with one touch, while a film plays
    'TV_SHOW': (23, PICTURE, 'NUMBER', 'NOTHING', ''), 'TV_INFO': (24, REMOTE, 'NONE', 'NOTHING', ''),
    'AGAIN': (25, REMOTE, 'NUMBER', 'NOTHING', 'at most a minute back'), 'HEADPHONES': (26, REMOTE, 'NUMBER', 'NOTHING', ''),
    'NEXT_EPISODE': (27, REMOTE, 'NONE', 'NOTHING', ''),
    # ... another system, another version, a copy
    'START_IN': (35, ADMINISTER, 'WORDS', 'NOTHING', 'one that the PC has, this once, and a yes at the TV'),
    'LOG_BEFORE': (36, ADMINISTER, 'NUMBER', 'NOTHING', ''), 'VERSIONS': (37, ADMINISTER, 'NUMBER', 'NOTHING', ''),
    'VERSION_GO': (38, ADMINISTER, 'WORDS', 'NOTHING', 'one that the signed list has, and a yes at the TV'),
    'COPIES': (39, ADMINISTER, 'NUMBER', 'NOTHING', ''),
    'COPY_DO': (40, ADMINISTER, 'NAMED', 'NOTHING', 'one that this system keeps; to put it back, a yes at the TV'),
    'SETTINGS_OUT': (41, PICTURE, 'NONE', 'NOTHING', 'what that phone may change one by one, and nothing written by hand'),
    'SETTINGS_IN': (42, PICTURE, 'NONE', 'NOTHING', 'a file of 512 KB, and a yes at the TV'),
    'SETTINGS_BACK': (43, PICTURE, 'NONE', 'NOTHING', 'to what there was before that copy'),
    # ... what a value does, and the scenes to fit the picture with: never of a guest
    'WHAT': (31, PICTURE, 'NAMED', 'NOTHING', ''), 'SCENES': (28, PICTURE, 'NONE', 'NOTHING', 'without the address of the video'),
    'SCENE_PICTURE': (29, PICTURE, 'NUMBER', 'NOTHING', ''), 'SCENE_DO': (30, PICTURE, 'NAMED', 'NOTHING', ''),
}
#: all that a phone has that came with a key made on another computer (3.0): what a TV that shows nothing needs, and what
#: it takes to bring the report whole. Whoever adds one gives it to somebody that nobody at the TV let in
BY_KEY = ['SCREEN', 'PICTURE_SAFE', 'REPORT', 'REPORT_PART', 'MORE', 'MORE_OF']
