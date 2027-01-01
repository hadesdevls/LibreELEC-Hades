// LibreELEC Hades installer for Windows: how fast a drive is, from the reads and writes that are made anyway: it times them and changes
// nothing of them. And, at the end, a short sample of small reads here and there, which is what menus and cover art are made of.
// And how long something that goes on at its own pace still takes.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;

namespace Hades.Installer
{
    sealed class Pace
    {
        long readTicks, writeTicks, read, written;
        public int Small;               // small reads that were made, of 4 KiB each ...
        long smallTicks;

        const int Piece = 4096, MostPieces = 256;
        const double MostSeconds = 1.5;
        const long Enough = 32L << 20;  // (of less than this nothing is said)

        // MB (as those of the makers of drives, a million bytes) a second; 0: not measured
        public double ReadRate { get { return Rate(read, readTicks); } }
        public double WriteRate { get { return Rate(written, writeTicks); } }
        // ... and how many of them a second
        public double SmallRate { get { return Small < 16 || smallTicks <= 0 ? 0 : Small / (smallTicks / (double)Stopwatch.Frequency); } }

#if HADES_TESTS
        // (for the screenshots)
        public static Pace Made(double read, double write, int small)
        {
            var p = new Pace { Small = MostPieces, read = 1L << 30, readTicks = (long)((1L << 30) / 1e6 / read * Stopwatch.Frequency) };
            p.smallTicks = (long)(MostPieces / (double)small * Stopwatch.Frequency);
            if (write > 0) { p.written = 1L << 30; p.writeTicks = (long)((1L << 30) / 1e6 / write * Stopwatch.Frequency); }
            return p;
        }
#endif

        static double Rate(long bytes, long ticks) { return bytes < Enough || ticks <= 0 ? 0 : bytes / 1e6 / (ticks / (double)Stopwatch.Frequency); }

        // The same stream, timed (closed by who opened it)
        public Stream Around(Stream s) { return new Timed(s, this); }

        // Small reads in the bytes from "from" on, "length" of them, never further; at places that are the same each time. What cannot be
        // read ends them, and says nothing of what was asked for.
        public void Sample(Stream s, long from, long length)
        {
            try
            {
                var place = new Random(1);
                var buffer = new byte[Piece];
                long first = (from + Piece - 1) / Piece, pieces = (from + length) / Piece - first, start = Stopwatch.GetTimestamp();
                if (pieces < 1) return;
                while (Small < MostPieces && smallTicks < MostSeconds * Stopwatch.Frequency)
                {
                    s.Seek((first + (long)(place.NextDouble() * pieces)) * Piece, SeekOrigin.Begin);
                    if (Engine.Fill(s, buffer, Piece) != Piece) return;
                    ++Small;
                    smallTicks = Stopwatch.GetTimestamp() - start;
                }
            }
            catch (Exception e) { Log.Line("the sample of small reads: " + e.Message); }
        }

        // For the log
        public override string ToString()
        {
            return string.Format(System.Globalization.CultureInfo.InvariantCulture, "read at {0:0.0} MB/s, written at {1:0.0} MB/s, {2} reads of 4 KiB at {3:0} a second",
                                 ReadRate, WriteRate, Small, SmallRate);
        }

        const double FilmsAsk = 16; // MB/s: the 128 Mbit/s that a UHD Blu-ray gives at most

        // What is said of it, in a few sentences; "" where nothing was measured. stick: a memory stick, not an SSD; whole: with the small reads.
        public string Said(bool stick, bool whole)
        {
            string reads = ReadRate <= 0 ? "" : WriteRate > 0 ? L.F("It reads at {0} MB/s and writes at {1} MB/s.", Number(ReadRate), Number(WriteRate))
                                                               : L.F("It reads at {0} MB/s.", Number(ReadRate));
            string films = ReadRate >= 2 * FilmsAsk ? L.F("The heaviest films in 4K need {0} MB/s at most.", Number(FilmsAsk)) : "";
            string small = SmallRate <= 0 || (!whole && reads.Length > 0) ? "" : L.F("Of the small pieces that menus and cover art are made of, it reads {0} a second.", Number(SmallRate));
            if (reads.Length + small.Length == 0) return "";
            return L.Sentences(reads, films, small, stick ? L.T("On an SSD connected by USB, menus and cover art load faster than on a memory stick.") : "");
        }

        internal static string Number(double n) { return Math.Round(n, n < 10 ? 1 : 0).ToString(n < 10 ? "0.#" : "0", L.Numbers); }

        sealed class Timed : Stream
        {
            readonly Stream inner;
            readonly Pace to;
            public Timed(Stream inner, Pace to) { this.inner = inner; this.to = to; }
            public override bool CanRead { get { return inner.CanRead; } }
            public override bool CanSeek { get { return inner.CanSeek; } }
            public override bool CanWrite { get { return inner.CanWrite; } }
            public override long Length { get { return inner.Length; } }
            public override long Position { get { return inner.Position; } set { inner.Position = value; } }
            public override long Seek(long offset, SeekOrigin origin) { return inner.Seek(offset, origin); }
            public override void SetLength(long value) { inner.SetLength(value); }

            public override void Flush()
            {
                long start = Stopwatch.GetTimestamp();
                inner.Flush();
                to.writeTicks += Stopwatch.GetTimestamp() - start;
            }

            public override int Read(byte[] buffer, int offset, int count)
            {
                long start = Stopwatch.GetTimestamp();
                int n = inner.Read(buffer, offset, count);
                to.readTicks += Stopwatch.GetTimestamp() - start;
                to.read += Math.Max(0, n);
                return n;
            }

            public override void Write(byte[] buffer, int offset, int count)
            {
                long start = Stopwatch.GetTimestamp();
                inner.Write(buffer, offset, count);
                to.writeTicks += Stopwatch.GetTimestamp() - start;
                to.written += count;
            }
        }
    }

    // How long is left of something that is done byte after byte: by the pace of its last half a minute, since a drive gets slower as its fast
    // cells fill and a connection comes and goes. Until there are a few seconds to judge by, nothing is said.
    sealed class Countdown
    {
        const double Judge = 4, Last = 30;      // seconds: of these at least, and of these at most
        readonly Func<double> clock;            // seconds
        readonly Queue<double[]> marks = new Queue<double[]>();     // {second, bytes}, one a second
        double last = -1;

        public Countdown(Func<double> clock = null)
        {
            if (clock == null)
            {
                Stopwatch watch = Stopwatch.StartNew();
                clock = delegate { return watch.Elapsed.TotalSeconds; };
            }
            this.clock = clock;
        }

        // So much is done now; bytes a second, 0: not known yet
        public double At(long done)
        {
            double now = clock();
            if (marks.Count > 0 && done < marks.Peek()[1]) { marks.Clear(); last = -1; } // (it started again)
            if (last < 0 || now - last >= 1) marks.Enqueue(new[] { last = now, done });
            while (marks.Count > 2 && now - marks.Peek()[0] > Last) marks.Dequeue();
            double[] first = marks.Peek();
            double seconds = now - first[0];
            return seconds < Judge || done <= first[1] ? 0 : (done - first[1]) / seconds;
        }

        // The rest at that pace, in words, never less than it is; "" where it is not known. more: something else comes after it
        public static string Left(long rest, double rate, bool more = false)
        {
            if (rate <= 0 || rest <= 0) return "";
            double seconds = rest / rate;
            long minutes = (long)Math.Ceiling(seconds / 60);
            if (minutes >= 60) return L.F("About {0} h {1} min left", minutes / 60, minutes % 60);
            if (more)
                // Translators: of the writing of a drive; what was written is read back after it
                return seconds < 50 ? L.T("Less than a minute left, and then it is checked") : L.F("About {0} min left, and then it is checked", minutes);
            return seconds < 50 ? L.T("Less than a minute left") : L.F("About {0} min left", minutes);
        }

        // What is being done with how far it is, its pace and what is left, on one line
        public static string Line(string what, long rest, double rate, bool more = false)
        {
            string left = Left(rest, rate, more);
            return left.Length == 0 ? what : what + "    " + L.F("{0} MB/s", Pace.Number(rate / 1e6)) + "    " + left;
        }
    }
}
