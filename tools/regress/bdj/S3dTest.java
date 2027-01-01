// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What a menu of a 3D disc finds in the player (libbluray-9140), with the classes of the library in the modules of
// the image's Java, as the library starts it: the configurations of the planes say the mode that is asked for, and
// what is drawn for both eyes at once is on the screen. S3dTest <natives> 3d|2d: the profile of the player.
import java.awt.Color;
import java.awt.Dimension;
import java.awt.Graphics2D;
import java.awt.Image;
import java.awt.Rectangle;
import org.blurayx.s3d.ui.DirectDrawS3D;
import org.blurayx.s3d.ui.HBackgroundConfigTemplateS3D;
import org.blurayx.s3d.ui.HBackgroundConfigurationS3D;
import org.blurayx.s3d.ui.HGraphicsConfigTemplateS3D;
import org.blurayx.s3d.ui.HGraphicsConfigurationS3D;
import org.blurayx.s3d.ui.S3DProperty;
import org.dvb.ui.DVBBufferedImage;
import org.havi.ui.HBackgroundConfigTemplate;
import org.havi.ui.HBackgroundConfiguration;
import org.havi.ui.HBackgroundDevice;
import org.havi.ui.HGraphicsConfigTemplate;
import org.havi.ui.HGraphicsConfiguration;
import org.havi.ui.HGraphicsDevice;
import org.havi.ui.HScreen;
import org.havi.ui.HScreenConfigTemplate;
import org.videolan.GUIManager;

public class S3dTest {
    static final java.io.PrintStream OUT =
        new java.io.PrintStream(new java.io.FileOutputStream(java.io.FileDescriptor.out), true);
    static final int RED = 0xffff0000, BLUE = 0xff0000ff, GREEN = 0xff00ff00;
    static int checks = 0, failures = 0;

    static native int pixel(int x, int y);
    static native int frames();

    static void check(String what, boolean ok) {
        checks++;
        if (!ok) {
            failures++;
            OUT.println("FAIL: " + what);
        }
    }

    static void is(String what, int got, int want) {
        check(what + ": " + Integer.toHexString(got) + ", not " + Integer.toHexString(want), got == want);
    }

    static HGraphicsConfigTemplate graphics(Object mode, int priority) {
        HGraphicsConfigTemplate t = new HGraphicsConfigTemplateS3D();
        if (mode != null)
            t.setPreference(HGraphicsConfigTemplateS3D.S3D, mode, priority);
        return t;
    }

    static HGraphicsConfigTemplate size(HGraphicsConfigTemplate t, int w, int h) {
        t.setPreference(HScreenConfigTemplate.PIXEL_RESOLUTION, new Dimension(w, h), HScreenConfigTemplate.REQUIRED);
        return t;
    }

    static Object mode(HGraphicsConfiguration c) {
        return c.getConfigTemplate().getPreferenceObject(HGraphicsConfigTemplateS3D.S3D);
    }

    static Image picture(int w, int h, int argb) {
        DVBBufferedImage i = new DVBBufferedImage(w, h);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
                i.setRGB(x, y, argb);
        return i;
    }

    static void planes() throws Exception {
        HGraphicsDevice d = HScreen.getDefaultHScreen().getDefaultHGraphicsDevice();
        HGraphicsConfiguration two = d.getBestConfiguration(graphics(S3DProperty.TWO_PLANES, HScreenConfigTemplate.REQUIRED));
        check("graphics: a configuration of a 3D player", two instanceof HGraphicsConfigurationS3D);
        check("graphics: it says two planes", mode(two) == S3DProperty.TWO_PLANES);
        check("graphics: of the size of the default one", two.getPixelResolution().equals(new Dimension(1920, 1080)));
        check("graphics: the same one again", d.getBestConfiguration(new HGraphicsConfigTemplate[] {
            size(graphics(S3DProperty.ONE_PLANE, HScreenConfigTemplate.REQUIRED), 4000, 4000),
            graphics(S3DProperty.TWO_PLANES, HScreenConfigTemplate.PREFERRED) }) == two);
        HGraphicsConfiguration one =
            d.getBestConfiguration(size(graphics(S3DProperty.ONE_PLANE, HScreenConfigTemplate.PREFERRED), 1280, 720));
        check("graphics: one plane, at 1280x720", mode(one) == S3DProperty.ONE_PLANE &&
              one.getPixelResolution().equals(new Dimension(1280, 720)));
        check("graphics: two planes at 1280x720 is another one", d.getBestConfiguration(
            size(graphics(S3DProperty.TWO_PLANES, HScreenConfigTemplate.REQUIRED), 1280, 720)) != one);
        check("graphics: without a mode, the default one",
              d.getBestConfiguration(graphics(null, 0)) == d.getDefaultConfiguration());
        check("graphics: a mode that is not wanted is not taken", d.getBestConfiguration(
            graphics(S3DProperty.TWO_PLANES, HScreenConfigTemplate.REQUIRED_NOT)) == d.getDefaultConfiguration());
        d.setGraphicsConfiguration(two);
        check("graphics: the one in use says it", mode(d.getCurrentConfiguration()) == S3DProperty.TWO_PLANES);
        HGraphicsConfigurationS3D offset = (HGraphicsConfigurationS3D)one;
        is("graphics: no offset", offset.getOffsetValue(), 0);
        offset.setOffsetValue(-12);
        is("graphics: the offset that was set", offset.getOffsetValue(), -12);

        HBackgroundDevice b = HScreen.getDefaultHScreen().getDefaultHBackgroundDevice();
        HBackgroundConfigTemplate t = new HBackgroundConfigTemplateS3D();
        t.setPreference(HBackgroundConfigTemplateS3D.S3D, S3DProperty.TWO_PLANES, HScreenConfigTemplate.REQUIRED);
        HBackgroundConfiguration back = b.getBestConfiguration(t);
        check("background: a configuration of a 3D player", back instanceof HBackgroundConfigurationS3D);
        check("background: it says two planes",
              back.getConfigTemplate().getPreferenceObject(HBackgroundConfigTemplateS3D.S3D) == S3DProperty.TWO_PLANES);
        check("background: the same one again",
              b.getBestConfiguration(new HBackgroundConfigTemplate[] { t }) == back);
        b.setBackgroundConfiguration(back);
        back.setColor(Color.red);
        HBackgroundDevice.resetBackgroundPlane();
        is("background: nothing of a title in the next one", back.getColor().getRGB(), 0);
        check("background: the default one is in use again", b.getCurrentConfiguration() == b.getDefaultConfiguration());
    }

    static void draws(GUIManager plane) throws Exception {
        DirectDrawS3D s3d = DirectDrawS3D.getInstance();
        check("drawing: there is one", s3d != null);
        if (s3d == null)
            return;
        Image red = picture(1920, 1080, RED), blue = picture(1920, 1080, BLUE), clear = picture(1920, 1080, 0);
        s3d.drawStereoscopic(red, 0, 0, null, blue, 0, 0, null);
        plane.setVisible(true);
        plane.sync();
        is("drawing: nothing before the plane is shown", pixel(5, 5), 0);
        s3d.drawStereoscopic(red, 0, 0, null, blue, 0, 0, null);
        plane.sync();
        is("drawing: the left picture", pixel(0, 0), RED);
        is("drawing: ... whole", pixel(1919, 1079), RED);

        // a part, of a picture of the whole plane
        s3d.drawStereoscopic(blue, 0, 0, new Rectangle[] { new Rectangle(100, 50, 20, 10), null }, red, 0, 0, null);
        plane.sync();
        is("a part: in it", pixel(100, 50), BLUE);
        is("a part: its end", pixel(119, 59), BLUE);
        is("a part: after it", pixel(120, 59), RED);
        is("a part: over it", pixel(100, 49), RED);
        // what is transparent in the picture is so on the screen
        s3d.drawStereoscopic(clear, 0, 0, new Rectangle[] { new Rectangle(100, 50, 10, 10) }, red, 0, 0, null);
        plane.sync();
        is("a part: transparent", pixel(100, 50), 0);
        is("a part: beside it", pixel(110, 50), BLUE);
        // a smaller picture, whose area is told from the plane or from itself
        Image small = picture(64, 32, GREEN);
        s3d.drawStereoscopic(small, 500, 300, new Rectangle[] { new Rectangle(510, 310, 4, 4) }, null, 0, 0, null);
        plane.sync();
        is("small: its area in the plane", pixel(510, 310), GREEN);
        is("small: no more than it", pixel(514, 310), RED);
        s3d.drawStereoscopic(small, 700, 300, new Rectangle[] { new Rectangle(0, 0, 64, 32) }, null, 0, 0, null);
        plane.sync();
        is("small: its area in itself", pixel(700, 300), GREEN);
        is("small: ... to its end", pixel(763, 331), GREEN);
        is("small: ... and no more", pixel(764, 331), RED);
        is("small: ... nor at the start of the plane", pixel(0, 0), RED);

        // several, in one frame of the menu
        int before = frames();
        s3d.drawStereoscopicImages(new Image[] { small, null, blue }, new int[] { 0, 9, 200 }, new int[] { 0, 9, 200 }, null,
                                   new Image[] { red, red, red }, new int[3], new int[3], null);
        plane.sync();
        is("several: the first", pixel(10, 10), GREEN);
        is("several: the last", pixel(300, 300), BLUE);
        is("several: shown at once", frames() - before, 1);
        // and the plane is drawn as before for the rest
        Graphics2D g = (Graphics2D)plane.getGraphics();
        g.setColor(Color.red);
        g.fillRect(10, 10, 5, 5);
        plane.sync();
        is("the rest of the menu is drawn", pixel(12, 12), RED);
        plane.setVisible(false);
    }

    static void all(boolean is3D) throws Exception {
        if (is3D) {
            System.setProperty("bluray.profile.5", "YES");
            GUIManager plane = GUIManager.createInstance();
            plane.setBounds(0, 0, 1920, 1080);
            planes();
            draws(plane);
            return;
        }
        HGraphicsDevice d = HScreen.getDefaultHScreen().getDefaultHGraphicsDevice();
        HGraphicsConfiguration c = d.getBestConfiguration(graphics(S3DProperty.TWO_PLANES, HScreenConfigTemplate.REQUIRED));
        check("no 3D player: the graphics as they were", c == d.getDefaultConfiguration() &&
              !(c instanceof HGraphicsConfigurationS3D));
        check("no 3D player: the background too", !(HScreen.getDefaultHScreen().getDefaultHBackgroundDevice()
              .getDefaultConfiguration() instanceof HBackgroundConfigurationS3D));
    }

    public static void main(String[] args) {
        System.load(args[0]);
        try {
            all(args[1].equals("3d"));
        } catch (Throwable e) {
            // (the library takes the outputs of the system over)
            java.io.StringWriter trace = new java.io.StringWriter();
            e.printStackTrace(new java.io.PrintWriter(trace));
            check("it ended: " + trace, false);
        }
        OUT.println("S3D " + args[1] + " " + checks + " checks, " + failures + " failed");
        if (failures == 0)
            OUT.println("ALL PASSED");
        System.exit(failures == 0 ? 0 : 1);
    }
}
