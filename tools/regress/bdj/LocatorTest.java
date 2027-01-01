// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
// Exercise the positions stored by a playlist command before prefetch.
// The locator methods and the two command branches come from the patched reader.
public final class LocatorTest {
    private static class BDJUtil {
        static String makeFiveDigitStr(int n) {
            return Integer.toString(n + 100000).substring(1);
        }
    }

    private static class Locator {
        String disc = null, pathSegments = null, url;
        int jar = -1, sound = -1, titleNum = 11, playList = 42;
        int playItem = -1, mark = -1;
        int primaryAudioNum = 2, secondaryAudioNum = -1;
        int primaryVideoNum = -1, secondaryVideoNum = -1, textStreamNum = 3;

        /* locator */
    }

    private final Locator sourceLocator = new Locator();

    private void position(boolean toMark, int param) {
        LocatorTest player = this;
        if (toMark) {
            /* mark */
        } else {
            /* item */
        }
    }

    private static int run(boolean toMark) {
        int failed = 0;
        for (int first : new int[] {0, 1, 998}) {
            for (int last : new int[] {0, 1, 998}) {
                LocatorTest player = new LocatorTest();
                Locator loc = player.sourceLocator;
                player.position(!toMark, first);
                player.position(toMark, last);
                String expected = "bd://b.PLAYLIST:00042" + (toMark ? ".MARK:" : ".ITEM:") +
                                  BDJUtil.makeFiveDigitStr(last) + ".A1:2&P:3";
                for (int repeat = 0; repeat < 3; ++repeat) {
                    if (repeat == 1)
                        player.position(toMark, last);
                    if (repeat == 2) {
                        loc.setMarkId(-2);
                        loc.setPlayItemId(-2);
                    }
                    if (loc.getMarkId() != (toMark ? last : -1) ||
                        loc.getPlayItemId() != (toMark ? -1 : last) || !expected.equals(loc.url))
                        ++failed;
                }
            }
        }
        return failed;
    }

    public static void main(String[] args) {
        int mark = run(true);
        int item = run(false);
        System.out.println("after mark " + mark + "/27, after item " + item + "/27");
        if (mark != 0 || item != 0)
            System.exit(1);
    }
}
