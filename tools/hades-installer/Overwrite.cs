// LibreELEC Hades installer for Windows: writing over what LibreELEC Hades held as it is taken off a disk, when the person asks for it
// (a box of that question, not ticked). Taking the partitions away, or a quick format, leaves the bytes where they were.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
//
// One pass of bytes at random, which a drive has to keep whole (zeros, some only note down), and a sample of them read back. The start of the storage, by
// which this program knows it, goes after the rest: until then LibreELEC Hades can still be taken off, whatever cuts the work short. What
// a drive keeps where nobody can write (the spare cells of an SSD or of a memory stick) is out of reach, and the question says so.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

namespace Hades.Installer
{
    sealed class Overwrite
    {
        public const long Head = 32L << 20;    // the start of the storage that waits for the rest
        const int Steps = 512, Step = 40;      // (where in "noise" a piece starts: no two of 512 in a row have a block of 4096 bytes in common)
        const int Samples = 64;

        readonly byte[] noise = new byte[Engine.Chunk + Steps * Step];
        readonly Stopwatch clock = new Stopwatch();
        readonly Queue<double[]> marks = new Queue<double[]>();     // {seconds, bytes}, one a second, of the last minute: a drive gets slower
        double last;
        volatile bool asked;

        public long Done, Total;
        public Action<Overwrite> Progress = delegate { };
        public bool Stopped { get; private set; }   // the person stopped it, and something was left as it was
        public bool Failed;                         // the drive did not take all of it, once its partitions were gone

        public Overwrite()
        {
            using (RandomNumberGenerator random = RandomNumberGenerator.Create()) random.GetBytes(noise);
        }

        // Asked for by the person, from the window: it ends at the next piece
        public void Stop() { asked = true; }
        public bool CanStop { get { return !asked && !Failed && Done < Total; } }

        // Where in "noise" the piece that is written at that byte starts (a multiple of 8: a disk may want its memory so)
        static int From(long at) { return (int)(at / Engine.Chunk % Steps) * Step; }

        static IEnumerable<long[]> Pieces(IEnumerable<long[]> stretches)
        {
            foreach (long[] s in stretches)
                for (long at = s[0], end = s[0] + s[1]; at < end; at += Engine.Chunk) yield return new[] { at, Math.Min(Engine.Chunk, end - at) };
        }

        // Writes over stretches {first byte, how many} of a disk or of a partition. always: also when it was asked to stop
        public void Over(Stream target, List<long[]> stretches, bool always = false)
        {
            clock.Start();
            try
            {
                foreach (long[] p in Pieces(stretches))
                {
                    if (asked && !always) { Stopped = true; return; }
                    target.Seek(p[0], SeekOrigin.Begin);
                    target.Write(noise, From(p[0]), (int)p[1]);
                    Done += p[1];
                    double now = clock.Elapsed.TotalSeconds;
                    if (marks.Count == 0 || now - last >= 1) marks.Enqueue(new[] { last = now, Done });
                    while (marks.Count > 2 && now - marks.Peek()[0] > 60) marks.Dequeue();
                    Progress(this);
                }
                target.Flush();
            }
            finally { clock.Stop(); }
        }

        // Whether the disk gives back what was written: the first piece, the last one, and others evenly between them
        public bool Holds(Stream target, List<long[]> stretches)
        {
            if (Stopped) return true;
            var all = new List<long[]>(Pieces(stretches));
            var buffer = new byte[Engine.Chunk];
            for (int i = 0, before = -1; i < Samples && all.Count > 0; ++i)
            {
                int n = (int)((all.Count - 1L) * i / (Samples - 1));
                if (n == before) continue;
                before = n;
                target.Seek(all[n][0], SeekOrigin.Begin);
                if (Engine.ReadFull(target, buffer, (int)all[n][1]) != all[n][1]) return false;
                for (int j = 0, from = From(all[n][0]); j < all[n][1]; ++j)
                    if (buffer[j] != noise[from + j])
                    {
                        Log.Line("written over: byte " + (all[n][0] + j) + " is not what was written");
                        return false;
                    }
            }
            return true;
        }

        // How far it is, for the window
        public string Said
        {
            get
            {
                if (marks.Count < 2) return Line(Done, Total, 0);
                double[] first = marks.Peek();
                double seconds = clock.Elapsed.TotalSeconds - first[0];
                return Line(Done, Total, seconds < 4 ? 0 : (Done - first[1]) / seconds);
            }
        }

        // rate: bytes a second; 0: not known yet
        public static string Line(long done, long total, double rate)
        {
            string a = Words.Size(done), b = Words.Size(total);
            long minutes = rate <= 0 ? 0 : (long)Math.Ceiling((total - done) / rate / 60);
            return minutes < 1 ? L.F("Overwriting...  {0} of {1}", a, b)
                 : minutes < 60 ? L.F("Overwriting...  {0} of {1}. About {2} min left.", a, b, minutes)
                                : L.F("Overwriting...  {0} of {1}. About {2} h {3} min left.", a, b, minutes / 60, minutes % 60);
        }

        // What came of it, once LibreELEC Hades is off the disk
        public string Result
        {
            get
            {
                return Failed ? L.T("Not everything it held could be overwritten: the drive may be failing. If what it held matters, do not give it away.")
                     : Stopped ? L.F("You stopped the overwriting at {0} of {1}: what was left could still be recovered.", Words.Size(Done), Words.Size(Total))
                     : L.F("Everything it held was overwritten ({0}).", Words.Size(Total));
            }
        }
    }

    // While a disk is worked on, the PC does not go to sleep by itself for want of a keyboard: the display does, and the person can still put
    // it to sleep. Made and ended in the thread that works.
    sealed class Awake : IDisposable
    {
        [DllImport("kernel32.dll")]
        static extern uint SetThreadExecutionState(uint state);

        const uint Continuous = 0x80000000, SystemRequired = 1;

        public Awake() { SetThreadExecutionState(Continuous | SystemRequired); }
        public void Dispose() { SetThreadExecutionState(Continuous); }
    }
}
