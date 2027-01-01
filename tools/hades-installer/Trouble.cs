// LibreELEC Hades installer for Windows: what Windows says of a drive, of a file or of the network when it does not go on, in words that
// tell the person what to do. What this program says itself is said as it is. The error as Windows gives it is in the log.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.ComponentModel;
using System.IO;
using System.Runtime.InteropServices;

namespace Hades.Installer
{
    // The image that is being written could not be read to its end: it is on another disk than the one that is written
    sealed class ImageGoneException : IOException
    {
        public ImageGoneException(IOException why)
            : base(L.T("The image could not be read to its end, so what is on the drive is not finished. If the image is on another drive, connect that one again, " +
                       "or copy the image to this PC, and repeat this."), why) { }
    }

    static class Trouble
    {
        public enum Kind { None, Gone, Protected, Faulty, Denied, Full }

        // The number that Windows gives an error (winerror.h), or 0: it is not one of Windows
        public static int Code(Exception e)
        {
            var win = e as Win32Exception;
            if (win != null) return win.NativeErrorCode;
            if (!(e is IOException) && !(e is UnauthorizedAccessException)) return 0;
            int hr = Marshal.GetHRForException(e);
            return (hr & 0x7FFF0000) == 0x00070000 ? hr & 0xFFFF : 0; // (FACILITY_WIN32)
        }

        public static Kind Of(Exception e)
        {
            switch (Code(e))
            {
                // not ready, a device that is not there, one that does not answer, taken away, or that came back as another
                case 21: case 31: case 55: case 433: case 995: case 1006: case 1167: case 1617: return Kind.Gone;
                case 19: return Kind.Protected;
                // a sum that does not hold, a sector that is not found, a write or a read that failed, an error of the device
                case 23: case 27: case 29: case 30: case 483: case 1117: return Kind.Faulty;
                case 5: return Kind.Denied;
                case 39: case 112: return Kind.Full;
                default: return Kind.None;
            }
        }

        // What is said when the work on a drive did not get to its end
        public static string Said(Exception e)
        {
            string plain;
            switch (Of(e))
            {
                case Kind.Gone:
                    plain = L.T("The drive stopped answering before the end: it was unplugged, or its port lost it. What is on it is not finished. Connect it " +
                                "straight to the PC, in another port if you can, and repeat this.");
                    break;
                case Kind.Protected:
                    plain = L.T("The drive does not let anything be written on it. Some have a small switch on one side for that: move it, connect the drive again " +
                                "and repeat this.");
                    break;
                case Kind.Faulty:
                    plain = L.T("The drive did not take, or did not give back, a part of what it was asked, so what is on it is not finished. A loose or a tired port " +
                                "does that too: repeat this in another port. If it happens again, use another drive.");
                    break;
                case Kind.Denied:
                    plain = L.T("Windows did not let this program write on the drive. What keeps it is most likely another program: the antivirus, where it guards " +
                                "drives, or a rule of a company. Close what uses the drive, or let this program through there, and repeat this.");
                    break;
                default:
                    return e.Message;
            }
            return L.Paragraphs(plain, L.F("Its number in Windows: {0}.", Code(e)));
        }

#if HADES_TESTS
        public static long RoomForTest = -1;
#endif
        // The free room of the disk of a folder, or -1: it is not known (a folder of the network, say)
        public static long Room(string folder)
        {
#if HADES_TESTS
            if (RoomForTest >= 0) return RoomForTest;
#endif
            try { return new DriveInfo(Path.GetPathRoot(Path.GetFullPath(folder))).AvailableFreeSpace; }
            catch (Exception) { return -1; }
        }

        // ... and what is said where a file does not fit there; "": it does, or it is not known
        public static string TooLittle(string folder, long needs)
        {
            long room = Room(folder);
            return room < 0 || room >= needs ? "" : L.F("That folder has {0} free, and the image takes {1}. Choose another one with “Change...”.", Words.Size(room), Words.Size(needs));
        }
    }
}
