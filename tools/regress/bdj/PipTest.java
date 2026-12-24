// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test of the picture-in-picture of BD-J (libbluray-9121 to -9123): what an application asks of its
// controls gets to the registers of the player and to its events. The natives of org.videolan.Libbluray are those of
// pip_natives.c, which keeps what they are given; the controls and the handler are the jar's.
package org.videolan.media.content.playlist;

import java.awt.Dimension;
import java.awt.Rectangle;
import java.lang.reflect.Field;

import org.videolan.Libbluray;
import org.videolan.media.content.BDHandler;

public class PipTest {
    static final java.io.PrintStream OUT =
        new java.io.PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true);
    static final int PIP = 14, CLIP = 100, GAIN = 110, CONTROL = 120, TIME = 122, TRICK = 123;
    static int checks = 0, failures = 0;

    static void is(String what, int got, int wanted) {
        checks++;
        if (got != wanted) {
            failures++;
            OUT.println("FAIL: " + what + ": 0x" + Integer.toHexString(got) + ", not 0x" + Integer.toHexString(wanted));
        }
    }

    static int pip() {
        return Libbluray.readPSR(PIP);
    }

    static void clip(String what, int calls, int x, int y, int w, int h) {
        is(what + ": told so many times", Libbluray.readPSR(CLIP), calls);
        is(what + ": x", Libbluray.readPSR(CLIP + 1), x);
        is(what + ": y", Libbluray.readPSR(CLIP + 2), y);
        is(what + ": width", Libbluray.readPSR(CLIP + 3), w);
        is(what + ": height", Libbluray.readPSR(CLIP + 4), h);
    }

    static void control(String what, int calls, int last) {
        is(what + ": told so many times", Libbluray.readPSR(CONTROL), calls);
        is(what, Libbluray.readPSR(CONTROL + 1), last);
    }

    static void elapsed(String what, javax.media.Time time, int milliseconds) {
        is(what, time == null ? -1 : (int)(time.getNanoseconds() / 1000000), milliseconds);
    }

    static Object bare(Class c) throws Exception {
        Field f = Class.forName("sun.misc.Unsafe").getDeclaredField("theUnsafe");
        f.setAccessible(true);
        Object unsafe = f.get(null);
        return unsafe.getClass().getMethod("allocateInstance", new Class[] { Class.class })
            .invoke(unsafe, new Object[] { c });
    }

    static class Window extends PiPControlImpl {
        Window() {
            super(null);
        }
        public Dimension getInputVideoSize() {
            return new Dimension(720, 480);
        }
        protected Dimension getScreenSize() {
            return new Dimension(1920, 1080);
        }
    }

    public static void main(String[] args) throws Exception {
        System.load(args[0]);
        Window window = new Window();
        SecondaryAudioControlImpl sound = new SecondaryAudioControlImpl(null);

        // the streams and their switches, each without a change of the others
        window.setStreamNumber(2);
        window.setDisplay(true);
        is("the window on", pip(), 0x80000200);
        sound.setStreamNumber(1);
        is("the sound chosen is on", pip(), 0xC0000201);
        window.setFullScreen(true);
        is("the whole screen", pip(), 0xCF000201);
        is("the whole screen, asked", window.getFullScreen() ? 1 : 0, 1);
        window.setFullScreen(false);
        is("the size of the playlist", pip(), 0xC0000201);
        is("the whole screen, asked again", window.getFullScreen() ? 1 : 0, 0);
        window.setDisplay(false);
        is("the window off", pip(), 0x40000201);

        // a part of its picture, in its own pixels
        Rectangle got = window.setClipRegion(new Rectangle(100, 40, 333, 401));
        clip("a part", 1, 100, 40, 333, 401);
        is("a part, answered", got.equals(new Rectangle(100, 40, 333, 401)) ? 1 : 0, 1);
        window.setClipRegion(new Rectangle(700, 470, 100, 100));
        clip("a part that goes out of it", 2, 700, 470, 20, 10);
        window.setClipRegion(null);
        clip("all of it", 3, 0, 0, 0, 0);
        window.setClipRegion(new Rectangle(0, 0, 720, 480));
        clip("all of it, as a part", 4, 0, 0, 0, 0);

        // how loud: a level of 0 to 1 is told as its attenuation in 1/100 dB
        Handler handler = (Handler)bare(Handler.class);
        handler.setGain(BDHandler.GAIN_PRIMARY, false, 0.5f);
        is("the film at 0.5: which", Libbluray.readPSR(GAIN + 1), BDHandler.GAIN_PRIMARY);
        is("the film at 0.5", Libbluray.readPSR(GAIN + 2), 301);
        handler.setGain(BDHandler.GAIN_SECONDARY, false, 1.0f);
        is("the commentary at 1: which", Libbluray.readPSR(GAIN + 1), BDHandler.GAIN_SECONDARY);
        is("the commentary at 1", Libbluray.readPSR(GAIN + 2), 0);
        handler.setGain(BDHandler.GAIN_OVERALL, true, 1.0f);
        is("both muted: which", Libbluray.readPSR(GAIN + 1), BDHandler.GAIN_OVERALL);
        is("both muted", Libbluray.readPSR(GAIN + 2), 0xffff);
        handler.setGain(BDHandler.GAIN_PRIMARY, false, 0.0f);
        is("the film at 0", Libbluray.readPSR(GAIN + 2), 0xffff);

        // one with a clock of its own, which the player has: 1 it starts, 2 stops, 3 waits, 4 goes on
        window.start();
        control("started", 1, 1);
        is("started: that it goes on is not asked", window.resume() ? 1 : 0, 0);
        control("not paused", 1, 1);
        window.pause();
        control("paused", 2, 3);
        is("paused: goes on", window.resume() ? 1 : 0, 1);
        control("resumed", 3, 4);
        is("resumed once", window.resume() ? 1 : 0, 0);
        window.pause();
        window.stop();
        control("stopped", 5, 2);
        is("stopped: nothing goes on", window.resume() ? 1 : 0, 0);
        Libbluray.writePSR(TIME, 90000 * 3 / 2);
        elapsed("after a second and a half", window.getElapsedTime(), 1500);
        Libbluray.writePSR(TIME, -1);
        elapsed("it does not play", window.getElapsedTime(), 0);
        is("not at another speed of the film", window.getIsSyncedDuringTrickPlay() ? 1 : 0, 0);
        Libbluray.writePSR(TRICK, 1);
        is("at another speed of the film", window.getIsSyncedDuringTrickPlay() ? 1 : 0, 1);

        OUT.println("PIP " + checks + " checks, " + failures + " failed");
        if (failures == 0)
            OUT.println("ALL PASSED");
        System.exit(failures == 0 ? 0 : 1);
    }
}
