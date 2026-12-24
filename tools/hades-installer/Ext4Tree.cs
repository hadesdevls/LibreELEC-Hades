// LibreELEC Hades installer for Windows: the folders and the files of an ext4 file system, only read (Ext4.cs finds one file by its path).
// What comes from the drive is not trusted: every number of it is held to the size of the partition, and what this reader does not know is said
// and not guessed. Names and links are bytes: they go as a string with one char for each byte (Bytes).
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Hades.Installer
{
    // A file, a folder or a link, as its inode says
    sealed class Ext4Node
    {
        public uint Number;
        public int Mode;            // the kind and the permissions
        public uint User, Group;
        public long Size, Time;     // bytes, and seconds since 1970
        public bool Folder { get { return (Mode & 0xF000) == 0x4000; } }
        public bool Link { get { return (Mode & 0xF000) == 0xA000; } }
        public bool File { get { return (Mode & 0xF000) == 0x8000; } }
        internal uint Flags;
        internal byte[] Blocks;     // the 60 bytes where its extents start, or a short link is
    }

    sealed partial class Ext4
    {
        public static readonly Encoding Bytes = Encoding.GetEncoding(28591);
        const int Most = 2000000;   // names in one folder, or stretches of one file: more is not a file system of a person

        // The file system was put away as it has to be: nothing waits in its journal, and its list of files to forget is empty. Only then is what
        // is read all that there is.
        public bool PutAway
        {
            get { return Clean && (U32(read(1024, 1024), 0x64) & 0x10000) == 0; }
        }

        public Ext4Node Node(uint number)
        {
            byte[] sb = read(1024, 1024);
            if (number == 0 || number > U32(sb, 0)) throw new InvalidDataException("a file with a number that is not of this file system");
            byte[] raw = read(InodeOffset(number), InodeBytes);
            var n = new Ext4Node();
            n.Number = number;
            n.Mode = U16(raw, 0);
            n.User = (uint)U16(raw, 0x02) | (uint)U16(raw, 0x78) << 16;
            n.Group = (uint)U16(raw, 0x18) | (uint)U16(raw, 0x7A) << 16;
            n.Size = (long)U32(raw, 4) | (long)U32(raw, 0x6C) << 32;
            n.Time = (int)U32(raw, 0x10);
            // (the two low bits of the rest of the time are 2^32 seconds each: after 2038)
            if (InodeBytes > 128 && U16(raw, 0x80) >= 0x8C - 0x80) n.Time += (long)(U32(raw, 0x88) & 3) << 32;
            n.Flags = U32(raw, 0x20);
            n.Blocks = Der.Slice(raw, 0x28, 0x28 + 60);
            if (n.Size < 0) throw new InvalidDataException("a file with a size that is not sane");
            if ((n.Flags & 0x800) != 0) throw new InvalidDataException("a file that is encrypted on the drive");
            return n;
        }

        // What there is in a folder: {name, number}, by the bytes of the names, without "." and ".."
        public List<KeyValuePair<string, uint>> List(Ext4Node folder)
        {
            if (!folder.Folder) throw new InvalidDataException("not a folder");
            var all = new SortedDictionary<string, uint>(StringComparer.Ordinal);
            Read(folder, delegate(byte[] b, int count)
            {
                for (int block = 0; block < count; block += BlockBytes)
                {
                    int at = block;
                    while (at + 8 <= block + BlockBytes)
                    {
                        uint number = U32(b, at);
                        int rec = U16(b, at + 4), length = b[at + 6];
                        if (rec == 0 && BlockBytes == 65536) rec = 65536;
                        if (rec < 8 || (rec & 3) != 0 || at + rec > block + BlockBytes || 8 + length > rec) throw new InvalidDataException("a name of a folder that is not whole");
                        // (the blocks of the index of a big folder, and the sum at the end of each block, are entries of number 0)
                        if (number != 0)
                        {
                            string name = Bytes.GetString(b, at + 8, length);
                            if (name != "." && name != "..")
                            {
                                if (length == 0 || name.IndexOf('/') >= 0 || name.IndexOf('\0') >= 0 || all.ContainsKey(name) || all.Count >= Most)
                                    throw new InvalidDataException("a folder with a name that cannot be");
                                all[name] = number;
                            }
                        }
                        at += rec;
                    }
                }
            }, null);
            return new List<KeyValuePair<string, uint>>(all);
        }

        // Where a link goes to
        public string Target(Ext4Node link)
        {
            if (!link.Link || link.Size < 1 || link.Size > 4096) throw new InvalidDataException("a link that is not sane");
            // (a short one is in its inode, in the place of the extents)
            if (link.Size < 60 && (link.Flags & 0x80000) == 0) return Bytes.GetString(link.Blocks, 0, (int)link.Size);
            var target = new StringBuilder();
            Read(link, delegate(byte[] b, int count) { target.Append(Bytes.GetString(b, 0, count)); }, null);
            return target.ToString();
        }

        // All the bytes of a file, in order, in pieces of whole blocks (but the last); what the file system says to be empty is zeros. stop: null or
        // whether it is not wanted any more (OperationCanceledException).
        public void Read(Ext4Node node, Action<byte[], int> piece, Func<bool> stop)
        {
            if ((node.Flags & 0x10000000) != 0) throw new InvalidDataException("a file that this reader does not know (its data is in its inode)");
            if (node.Size > 0 && (node.Flags & 0x80000) == 0) throw new InvalidDataException("a file that this reader does not know (it has no extents)");
            var map = new List<long[]>();
            int nodes = 0;
            if (node.Size > 0) Stretches(node.Blocks, -1, map, ref nodes);
            long blocks = (node.Size + BlockBytes - 1) / BlockBytes, whole = size / BlockBytes, next = 0;
            int step = Math.Max(1, (1 << 20) / BlockBytes);
            byte[] zeros = null;
            Action<long, long> give = delegate(long from, long count) // from: the first block on the drive (-1: empty)
            {
                while (count > 0)
                {
                    if (stop != null && stop()) throw new OperationCanceledException();
                    int n = (int)Math.Min(count, step), bytes = (int)Math.Min((long)n * BlockBytes, node.Size - next * BlockBytes);
                    byte[] data = from < 0 ? zeros ?? (zeros = new byte[step * BlockBytes]) : read(from * BlockBytes, n * BlockBytes);
                    piece(data, bytes);
                    next += n;
                    count -= n;
                    if (from >= 0) from += n;
                }
            };
            foreach (long[] s in map)
            {
                if (s[0] < next || s[1] >= 0 && s[1] + s[2] > whole) throw new InvalidDataException("a file whose data is not where it can be");
                if (s[0] >= blocks) break; // (room that was kept for it past its end)
                give(-1, s[0] - next);
                give(s[1], Math.Min(s[2], blocks - s[0]));
            }
            give(-1, blocks - next);
        }

        // The stretches of a node of extents: {first block of the file, first block on the drive (-1: kept for it and never written), how many}.
        // level: how deep the node says that it is (-1: it is the first)
        void Stretches(byte[] node, int level, List<long[]> map, ref int nodes)
        {
            if (++nodes > Most) throw new InvalidDataException("a file in too many pieces");
            if (U16(node, 0) != 0xF30A) throw new InvalidDataException("a list of data that is not one");
            int entries = U16(node, 2), depth = U16(node, 6);
            if (depth > 5 || level >= 0 && depth != level - 1 || 12 + entries * 12 > node.Length) throw new InvalidDataException("a list of data that is not sane");
            for (int i = 0; i < entries; ++i)
            {
                int e = 12 + 12 * i;
                if (map.Count >= Most) throw new InvalidDataException("a file in too many pieces");
                if (depth > 0) Stretches(Block((long)U16(node, e + 8) << 32 | U32(node, e + 4)), depth, map, ref nodes);
                else
                {
                    int count = U16(node, e + 4);
                    bool written = count <= 32768;
                    if (count == 0) throw new InvalidDataException("a piece of a file with nothing");
                    map.Add(new[] { (long)U32(node, e), written ? (long)U16(node, e + 6) << 32 | U32(node, e + 8) : -1, written ? count : count - 32768 });
                }
            }
        }
    }
}
