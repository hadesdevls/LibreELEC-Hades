// LibreELEC Hades installer for Windows: what is written on a disk in pieces, from another disk (Move.cs) or with nothing behind it (the
// space for films, Films.cs), and read back.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Threading;

namespace Hades.Installer
{
    // A stretch of the disk that is written: where it goes, how long it is, and where it is read (Zero: it is all zeros).
    struct Piece
    {
        public const long Zero = -1;
        public long To, Length, From;
        public Piece(long to, long length, long from) { To = to; Length = length; From = from; }
    }

    // The disk that is read did not give what was asked.
    sealed class SourceException : IOException
    {
        public SourceException(string message, Exception why) : base(message, why) { }
    }

    static class Pieces
    {
        // What is not in use between two stretches that are, up to this much, goes as zeros in the same write
        public const long Gap = 1024 * 1024;

        // One write: pieces that follow each other, up to Engine.Chunk
        sealed class Batch
        {
            public long At;
            public int Length;
            public readonly List<long[]> Parts = new List<long[]>(); // {length, where it is read}
        }

        static IEnumerable<Batch> Batches(IEnumerable<Piece> pieces)
        {
            Batch b = null;
            foreach (Piece piece in pieces)
            {
                Piece p = piece;
                while (p.Length > 0)
                {
                    if (b != null && (p.To != b.At + b.Length || b.Length == Engine.Chunk))
                    {
                        yield return b;
                        b = null;
                    }
                    if (b == null) b = new Batch { At = p.To };
                    long k = Math.Min(p.Length, Engine.Chunk - b.Length);
                    b.Parts.Add(new[] { k, p.From });
                    b.Length += (int)k;
                    p = new Piece(p.To + k, p.Length - k, p.From == Piece.Zero ? Piece.Zero : p.From + k);
                }
            }
            if (b != null) yield return b;
        }

        // The bytes of a write. Stretches near each other are read together: what lies between them is not in use, and goes as zeros.
        static byte[] Bytes(Func<long, int, byte[]> read, Batch b)
        {
            var bytes = new byte[b.Length];
            var runs = new List<long[]>(); // {first, end, where it goes in bytes}
            long o = 0;
            foreach (long[] p in b.Parts)
            {
                if (p[1] != Piece.Zero)
                {
                    long[] last = runs.Count > 0 ? runs[runs.Count - 1] : null;
                    if (last != null && p[1] - last[0] == o - last[2] && p[1] >= last[1] && p[1] - last[1] <= Gap) last[1] = p[1] + p[0];
                    else runs.Add(new[] { p[1], p[1] + p[0], o });
                }
                o += p[0];
            }
            foreach (long[] r in runs)
            {
                byte[] data;
                try { data = read(r[0], (int)(r[1] - r[0])); }
                catch (Exception e) { throw new SourceException("at byte " + r[0] + ": " + e.Message, e); }
                if (data.Length != r[1] - r[0]) throw new SourceException("at byte " + r[0] + ": " + data.Length + " bytes of " + (r[1] - r[0]), null);
                Buffer.BlockCopy(data, 0, bytes, (int)r[2], data.Length);
            }
            o = 0;
            foreach (long[] p in b.Parts)
            {
                if (p[1] == Piece.Zero) Array.Clear(bytes, (int)o, (int)p[0]);
                o += p[0];
            }
            return bytes;
        }

        public static long Total(IEnumerable<Piece> pieces)
        {
            long n = 0;
            foreach (Piece p in pieces) n += p.Length;
            return n;
        }

        // Writes the pieces to the disk, with the patches over them, reading ahead while it writes. Returns the SHA-256 of what was sent.
        public static string Write(Func<long, int, byte[]> read, Stream target, IEnumerable<Piece> pieces, List<Patch> patches, Action<long> progress,
                                   Func<bool> cancelled)
        {
            patches = new List<Patch>(patches);
            patches.Sort(delegate(Patch a, Patch b) { return a.Offset.CompareTo(b.Offset); });
            using (var ready = new BlockingCollection<KeyValuePair<long, byte[]>>(3))
            using (var stop = new CancellationTokenSource())
            using (var sha = SHA256.Create())
            {
                Exception failed = null;
                var reader = new Thread(delegate()
                {
                    try
                    {
                        int first = 0;
                        foreach (Batch b in Batches(pieces))
                        {
                            byte[] data = Bytes(read, b);
                            while (first < patches.Count && patches[first].Offset + patches[first].Bytes.Length <= b.At) ++first;
                            for (int i = first; i < patches.Count && patches[i].Offset < b.At + b.Length; ++i)
                            {
                                Patch p = patches[i];
                                long lo = Math.Max(p.Offset, b.At), hi = Math.Min(p.Offset + p.Bytes.Length, b.At + b.Length);
                                if (lo < hi) Buffer.BlockCopy(p.Bytes, (int)(lo - p.Offset), data, (int)(lo - b.At), (int)(hi - lo));
                            }
                            ready.Add(new KeyValuePair<long, byte[]>(b.At, data), stop.Token);
                        }
                    }
                    catch (OperationCanceledException) { }
                    catch (Exception e) { failed = e; }
                    finally { ready.CompleteAdding(); }
                });
                reader.IsBackground = true;
                reader.Start();
                long done = 0;
                try
                {
                    foreach (KeyValuePair<long, byte[]> b in ready.GetConsumingEnumerable())
                    {
                        if (cancelled != null && cancelled()) throw new OperationCanceledException();
                        sha.TransformBlock(b.Value, 0, b.Value.Length, null, 0);
                        target.Seek(b.Key, SeekOrigin.Begin);
                        target.Write(b.Value, 0, b.Value.Length);
                        done += b.Value.Length;
                        if (progress != null) progress(done);
                    }
                }
                finally
                {
                    stop.Cancel();
                    reader.Join();
                }
                if (failed is SourceException) throw failed;
                if (failed != null) throw new IOException(failed.Message, failed);
                sha.TransformFinalBlock(new byte[0], 0, 0);
                return Words.Hex(sha.Hash);
            }
        }

        // The SHA-256 of what the disk gives back where the pieces went
        public static string Read(Stream target, IEnumerable<Piece> pieces, Action<long> progress, Func<bool> cancelled)
        {
            using (var sha = SHA256.Create())
            {
                var buffer = new byte[Engine.Chunk];
                long done = 0;
                foreach (Batch b in Batches(pieces))
                {
                    if (cancelled != null && cancelled()) throw new OperationCanceledException();
                    target.Seek(b.At, SeekOrigin.Begin);
                    if (Engine.ReadFull(target, buffer, b.Length) != b.Length) throw new IOException(L.T("Not everything that was written could be read back."));
                    sha.TransformBlock(buffer, 0, b.Length, null, 0);
                    done += b.Length;
                    if (progress != null) progress(done);
                }
                sha.TransformFinalBlock(buffer, 0, 0);
                return Words.Hex(sha.Hash);
            }
        }
    }

    // Stretches {first, how many}: what is in use of a file system.
    static class Runs
    {
        // Those of the bits that are on, of the first count of a bitmap, added to "into" from "first"
        public static void InBits(byte[] bits, long count, long first, List<long[]> into)
        {
            long start = -1;
            for (long i = 0; i < count; )
            {
                byte x = bits[i >> 3];
                if ((i & 7) == 0 && (x == 0 || x == 0xFF))
                {
                    if (x == 0 && start >= 0) { Add(into, first + start, i - start); start = -1; }
                    else if (x != 0 && start < 0) start = i;
                    i += 8;
                    continue;
                }
                bool on = (x >> (int)(i & 7) & 1) != 0;
                if (on && start < 0) start = i;
                else if (!on && start >= 0) { Add(into, first + start, i - start); start = -1; }
                ++i;
            }
            if (start >= 0) Add(into, first + start, count - start);
        }

        static void Add(List<long[]> into, long first, long n)
        {
            if (n > 0) into.Add(new[] { first, n });
        }

        // In order, those that touch or cover each other joined
        public static List<long[]> Joined(IEnumerable<long[]> runs)
        {
            var sorted = new List<long[]>();
            foreach (long[] r in runs) if (r[1] > 0) sorted.Add(r);
            sorted.Sort(delegate(long[] a, long[] b) { return a[0] != b[0] ? a[0].CompareTo(b[0]) : a[1].CompareTo(b[1]); });
            var list = new List<long[]>();
            foreach (long[] r in sorted)
            {
                long[] last = list.Count > 0 ? list[list.Count - 1] : null;
                if (last != null && r[0] <= last[0] + last[1]) last[1] = Math.Max(last[1], r[0] + r[1] - last[0]);
                else list.Add(new[] { r[0], r[1] });
            }
            return list;
        }

        // Those of "runs" without those of "cut" (the two as Joined gives them)
        public static List<long[]> Without(List<long[]> runs, List<long[]> cut)
        {
            var list = new List<long[]>();
            int i = 0;
            foreach (long[] r in runs)
            {
                long a = r[0], end = r[0] + r[1];
                while (i < cut.Count && cut[i][0] + cut[i][1] <= a) ++i;
                for (int j = i; a < end; ++j)
                {
                    if (j == cut.Count || cut[j][0] >= end) { list.Add(new[] { a, end - a }); break; }
                    if (cut[j][0] > a) list.Add(new[] { a, cut[j][0] - a });
                    a = cut[j][0] + cut[j][1];
                }
            }
            return list;
        }

        // The pieces of a part of the disk: what is used of it read from "source", and "blank" as zeros. whole: so many bytes of it are
        // written, with zeros where nothing is used (0: only what is used, and the small gaps).
        public static void ToPieces(List<Piece> into, long to, long source, IEnumerable<long[]> used, IEnumerable<long[]> blank, long whole)
        {
            var parts = new List<Piece>();
            foreach (long[] r in used) parts.Add(new Piece(r[0], r[1], source + r[0]));
            foreach (long[] r in blank) parts.Add(new Piece(r[0], r[1], Piece.Zero));
            parts.Sort(delegate(Piece a, Piece b) { return a.To.CompareTo(b.To); });
            if (whole > 0) parts.Add(new Piece(whole, 0, Piece.Zero));
            long end = 0;
            bool any = false;
            foreach (Piece p in parts)
            {
                if (p.To > end && (whole > 0 || any && p.To - end <= Pieces.Gap)) into.Add(new Piece(to + end, p.To - end, Piece.Zero));
                if (p.Length > 0) into.Add(new Piece(to + p.To, p.Length, p.From));
                any = true;
                end = p.To + p.Length;
            }
        }
    }
}
