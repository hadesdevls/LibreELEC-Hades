// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// BdliveNetSweep: the Java side of the test of BD-Live's address table (org.videolan.NetAddress of the jar of the
// recipe), for bdlivenet_check.py: the same lines as bdlivenet_test.c, with J- in place of C-:
//   J-BLOCKS a.b.c.0-w.x.y.255   each run of blocks of 256 addresses that the rule refuses (first and last address
//                                of each block; a block where they differ is a failed check)
//   J-ADDR a.b.c.d refused|allowed   each address given on the command line (the probes of the C side)
// The rule is the one with no subnets of a system (""): the table alone.
import org.videolan.NetAddress;

public class BdliveNetSweep {
    private static byte[] bytes(long a) {
        return new byte[] { (byte) (a >>> 24), (byte) (a >>> 16), (byte) (a >>> 8), (byte) a };
    }

    private static String dotted(long a) {
        return ((a >>> 24) & 255) + "." + ((a >>> 16) & 255) + "." + ((a >>> 8) & 255) + "." + (a & 255);
    }

    private static boolean refused(long a) {
        return NetAddress.refusal(bytes(a), "") != null;
    }

    public static void main(String[] args) {
        int fails = 0, runs = 0;
        boolean in = false;
        long start = 0;
        for (long block = 0; block <= 0xffffffL; block++) {
            long first = block << 8, last = first | 255;
            boolean r0 = refused(first), r1 = refused(last);
            if (r0 != r1) {
                System.out.println("FAIL the block of " + dotted(first) + " is refused in part");
                fails++;
            }
            if (r0 && !in) {
                start = first;
                in = true;
            }
            if (!r0 && in) {
                System.out.println("J-BLOCKS " + dotted(start) + "-" + dotted(first - 1));
                runs++;
                in = false;
            }
        }
        if (in) {
            System.out.println("J-BLOCKS " + dotted(start) + "-255.255.255.255");
            runs++;
        }
        for (String s : args) {
            String[] p = s.split("\\.");
            long a = 0;
            for (int i = 0; i < 4; i++)
                a = (a << 8) | Integer.parseInt(p[i]);
            System.out.println("J-ADDR " + s + " " + (refused(a) ? "refused" : "allowed"));
        }
        System.out.println("J-DONE " + runs + " runs of blocks, " + fails + " failed");
        System.exit(fails == 0 ? 0 : 1);
    }
}
