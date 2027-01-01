// LibreELEC Hades installer for Windows: the tests of the download of a release (Download.cs). Only in
// LibreELEC-Hades-Installer-tests.exe (build.ps1, /define:HADES_TESTS). None of them uses the network: the channel is served
// from memory, with throw-away keys (the same seeds as the tests of the installer for Linux).
// SPDX-License-Identifier: GPL-2.0-or-later
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;

namespace Hades.Installer
{
    static partial class SelfTest
    {
        static byte[] Seed(byte b)
        {
            var s = new byte[32];
            for (int i = 0; i < s.Length; ++i) s[i] = b;
            return s;
        }

        static readonly byte[] RootSeed = Seed(0x11), OtherRootSeed = Seed(0x22), RelSeed = Seed(0x33), OtherSeed = Seed(0x44);
        const string Base = "https://github.com/hadesdevls/LibreELEC-Hades/releases/latest/download/";
        const string Issued = "2026-12-09T00:00:00Z";

        static string Pub(byte[] seed) { return Convert.ToBase64String(Ed25519.PublicKey(seed)); }
        static string Id(byte[] seed) { return Release.KeyId(Ed25519.PublicKey(seed)); }
        static byte[] Utf8(string s) { return new UTF8Encoding(false).GetBytes(s); }

        [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
        static extern bool CreateHardLink(string name, string existing, IntPtr security);

        // (flags 2: without the privilege, where Windows allows it: Developer Mode)
        [System.Runtime.InteropServices.DllImport("kernel32.dll", CharSet = System.Runtime.InteropServices.CharSet.Unicode)]
        [return: System.Runtime.InteropServices.MarshalAs(System.Runtime.InteropServices.UnmanagedType.I1)]
        static extern bool CreateSymbolicLink(string name, string target, int flags);

        static string Keys(params byte[][] seeds)
        {
            var parts = new List<string>();
            foreach (byte[] s in seeds) parts.Add("\"" + Pub(s) + "\"");
            return "[" + string.Join(", ", parts) + "]";
        }

        static byte[] PolicyData(long serial, byte[][] roots, byte[][] releases, long floor, string revoked, string extra = "")
        {
            return Utf8("{\"format\": \"hades-update-policy-1\", \"serial\": " + serial + ", \"issued\": \"" + Issued + "\", \"root_keys\": " +
                        Keys(roots) + ", \"release_keys\": " + Keys(releases) + ", \"floor\": " + floor + ", \"revoked\": " + revoked + extra + "}\n");
        }

        static byte[] PolicySignature(byte[] data, params byte[][] seeds)
        {
            var parts = new List<string>();
            foreach (byte[] s in seeds)
                parts.Add("{\"key\": \"" + Id(s) + "\", \"signature\": \"" +
                          Convert.ToBase64String(Ed25519.Sign(s, Concat(Utf8("hades-update-policy-1\n"), data))) + "\"}");
            return Utf8("{\"format\": \"hades-update-policy-signature-1\", \"signatures\": [" + string.Join(", ", parts) + "]}\n");
        }

        static string FileEntry(string name, byte[] content)
        {
            return "{\"name\": \"" + name + "\", \"url\": \"https://github.com/hadesdevls/LibreELEC-Hades/releases/download/v" +
                   name + "\", \"size\": " + content.Length + ", \"sha256\": \"" + Sha(content, 0, content.Length) + "\"}";
        }

        static string Entry(string version, long serial, byte[] image, string arch = "Generic.x86_64", long minSerial = 1, string more = "")
        {
            return "{\"version\": \"" + version + "\", \"serial\": " + serial + ", \"min_serial\": " + minSerial + ", \"arch\": \"" + arch +
                   "\", \"notes\": \"https://github.com/hadesdevls/LibreELEC-Hades/releases/tag/v" + version + "\", \"file\": " +
                   FileEntry("LibreELEC-Hades-" + version + "-" + arch + ".tar", Utf8("tar " + version)) + ", \"image\": " +
                   FileEntry("LibreELEC-Hades-" + version + "-" + arch + ".img.gz", image) + more + "}";
        }

        static byte[] Catalog(params string[] entries)
        {
            return Utf8("{\"format\": \"hades-update-releases-1\", \"channel\": \"stable\", \"serial\": 7, \"issued\": \"" + Issued +
                        "\", \"releases\": [" + string.Join(", ", entries) + "]}\n");
        }

        static byte[] OneSignature(byte[] seed, string prefix, byte[] data, string format)
        {
            return Utf8("{\"format\": \"" + format + "\", \"key\": \"" + Id(seed) + "\", \"signature\": \"" +
                        Convert.ToBase64String(Ed25519.Sign(seed, Concat(Utf8(prefix), data))) + "\"}\n");
        }

        static byte[] CatalogSignature(byte[] seed, byte[] data)
        {
            return OneSignature(seed, "hades-update-releases-1\n", data, "hades-update-releases-signature-1");
        }

        static Dictionary<string, byte[]> Roots(params byte[][] seeds)
        {
            var keys = new byte[seeds.Length][];
            for (int i = 0; i < seeds.Length; ++i) keys[i] = Ed25519.PublicKey(seeds[i]);
            return Channel.KeyMap(keys);
        }

        static bool PolicyRefused(byte[] data, byte[] sig, Dictionary<string, byte[]> roots)
        {
            try
            {
                Channel.AcceptPolicy(data, sig, roots);
                return false;
            }
            catch (Untrusted)
            {
                return true;
            }
        }

        static bool CatalogRefused(byte[] data)
        {
            try
            {
                Channel.ParseReleases(data);
                return false;
            }
            catch (Untrusted)
            {
                return true;
            }
        }

        // A body that ends with an error after so many bytes (a connection that is lost)
        sealed class CutStream : Stream
        {
            readonly byte[] data;
            int at;
            readonly int cut;

            public CutStream(byte[] data, int from, int cut) { this.data = data; at = from; this.cut = cut; }
            public override bool CanRead { get { return true; } }
            public override bool CanSeek { get { return false; } }
            public override bool CanWrite { get { return false; } }
            public override long Length { get { throw new NotSupportedException(); } }
            public override long Position { get { throw new NotSupportedException(); } set { throw new NotSupportedException(); } }
            public override void Flush() { }
            public override long Seek(long offset, SeekOrigin origin) { throw new NotSupportedException(); }
            public override void SetLength(long value) { throw new NotSupportedException(); }
            public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }

            public override int Read(byte[] buffer, int offset, int count)
            {
                if (at >= cut && cut < data.Length) throw new IOException("the connection was lost (made up by the test)");
                int n = Math.Min(count, Math.Min(cut, data.Length) - at);
                if (n <= 0) return 0;
                Buffer.BlockCopy(data, at, buffer, offset, n);
                at += n;
                return n;
            }
        }

        // A channel served from memory: its files by address; each request is written down ("<from> <url>")
        sealed class Server
        {
            public readonly Dictionary<string, byte[]> Files = new Dictionary<string, byte[]>();
            public readonly List<string> Asked = new List<string>();
            public int CutAt = -1;          // the first answer with a body ends with an error after this many bytes
            public bool NoRanges;           // the server answers a Range with the whole file
            public bool Broken;             // every request fails (not a 404)
            public Action<string> Missing;  // called with each url that is answered with a 404 (a file that goes up meanwhile)

            public Channel.Answer Open(string url, long from)
            {
                Asked.Add(from + " " + url);
                if (Broken) throw new NetFailure(url + ": HTTP 503 (made up by the test)");
                byte[] data;
                if (!Files.TryGetValue(url, out data))
                {
                    if (Missing != null) Missing(url);
                    throw new NetFailure(url + ": HTTP 404", true);
                }
                var a = new Channel.Answer();
                a.Ranged = from == 0 || !NoRanges;
                int start = a.Ranged ? (int)from : 0;
                int cut = CutAt >= 0 ? start + CutAt : data.Length;
                CutAt = -1;
                a.Body = new CutStream(data, start, cut);
                return a;
            }
        }

        static Server Channel3(out byte[][] images)
        {
            // three releases: 1.4 (serial 1040099), 2.0 (2000099) and 1.3.2 (1030299), which the policy puts below its floor
            images = new[] { Utf8(new string('a', 3000)), Utf8(new string('b', 5000)), Utf8(new string('c', 4000)) };
            byte[] catalog = Catalog(Entry("1.4", 1040099, images[0]), Entry("2.0", 2000099, images[1]), Entry("1.3.2", 1030299, images[2]),
                                     Entry("2.0", 2000099, Utf8("arm"), "Generic.aarch64"));
            byte[] policy = PolicyData(3, new[] { RootSeed }, new[] { RelSeed }, 1040000, "[]");
            var s = new Server();
            s.Files[Base + "hades-policy.json"] = policy;
            s.Files[Base + "hades-policy.json.sig"] = PolicySignature(policy, RootSeed);
            s.Files[Base + "hades-releases.json"] = catalog;
            s.Files[Base + "hades-releases.json.sig"] = CatalogSignature(RelSeed, catalog);
            string[] versions = { "1.4", "2.0", "1.3.2" };
            for (int i = 0; i < 3; ++i)
                s.Files["https://github.com/hadesdevls/LibreELEC-Hades/releases/download/vLibreELEC-Hades-" + versions[i] +
                        "-Generic.x86_64.img.gz"] = images[i];
            return s;
        }

        // The download of a release: the strict JSON of the channel, the policy of the root keys, the signed list of releases,
        // the redirects that are followed, what is offered, the download itself (pieces, a server without ranges, a file
        // that does not match), and what the signed list next to an image says of it (Release.Check)
        static void Downloads(string directory)
        {
            // ---- JSON
            {
                var o = Json.Parse(Utf8("{\"a\": [1, -0, 2.5, 1e3, true, false, null], \"b\": \"\\u00e9\\ud83d\\ude00\\n\\\"\", \"c\": {}}")) as Dictionary<string, object>;
                var a = o == null ? null : o["a"] as List<object>;
                Check("JSON: an object with its values is read (whole numbers as such, others not)",
                      a != null && a.Count == 7 && a[0] is long && (long)a[0] == 1 && a[1] is long && a[2] is double && a[3] is double &&
                      (bool)a[4] && !(bool)a[5] && a[6] == null && (string)o["b"] == "\u00e9\ud83d\ude00\n\"" && o["c"] is Dictionary<string, object>);
                string deep = new string('[', 40) + new string(']', 40);
                string[] bad = { "{\"a\": 1, \"a\": 2}", "{\"a\": NaN}", "{\"a\": Infinity}", "{\"a\": 1} x", "\ufeff{\"a\": 1}", "{\"a\": 01}",
                                 "{\"a\": \"x\ty\"}", deep, "{'a': 1}", "{\"a\": 1,}", "[1, 2", "{\"a\": \"\\x41\"}", "{\"a\\u0000\": 1, \"a\\u0000\": 2}" };
                bool refused = true;
                foreach (string b in bad)
                    refused &= Throws(delegate { Json.Parse(Utf8(b)); });
                refused &= Throws(delegate { Json.Parse(new byte[] { (byte)'"', 0xC3, 0x28, (byte)'"' }); });
                Check("... and what the client of the system refuses is refused (a field twice, NaN, something after, a byte order mark, " +
                      "a leading zero, a control character, too deep, not UTF-8...)", refused);
                Check("... a text that can be shown, and one that cannot", Json.Printable("2.0 rc1") && !Json.Printable("2.0\u200e") &&
                      !Json.Printable("a\u00a0b") && !Json.Printable("\ud800"));
            }

            // ---- the policy of the root keys
            {
                Dictionary<string, byte[]> roots = Roots(RootSeed);
                byte[] p = PolicyData(5, new[] { RootSeed }, new[] { RelSeed, OtherSeed }, 1030000, "[1040099, 1050099]");
                Trust t = null;
                try { t = Channel.AcceptPolicy(p, PolicySignature(p, RootSeed), roots); }
                catch (Untrusted e) { Say("      " + e.Message); }
                Check("policy: one signed by the root key is taken, with its keys, floor and revoked releases",
                      t != null && t.Policy == 5 && t.Keys.Count == 2 && t.Keys.ContainsKey(Id(OtherSeed)) && t.Floor == 1030000 &&
                      t.Withdrawn(1029999) && !t.Withdrawn(1030000) && t.Withdrawn(1040099) && !t.Withdrawn(2000099));
                byte[] theirs = PolicyData(5, new[] { OtherRootSeed }, new[] { OtherSeed }, 0, "[]");
                Check("... not when another key signs it, even one that the policy names as its own root key",
                      PolicyRefused(p, PolicySignature(p, OtherRootSeed), roots) && PolicyRefused(theirs, PolicySignature(theirs, OtherRootSeed), roots));
                byte[] moved = PolicyData(6, new[] { OtherRootSeed }, new[] { RelSeed }, 0, "[]");
                Check("... a new root key: taken only when it signs too (the root key written in the program and one of its own)",
                      PolicyRefused(moved, PolicySignature(moved, RootSeed), roots) &&
                      !PolicyRefused(moved, PolicySignature(moved, RootSeed, OtherRootSeed), roots));
                var bad = new List<byte[]>
                {
                    PolicyData(5, new[] { RootSeed }, new[] { RootSeed }, 0, "[]"),
                    PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[]", ", \"more\": 1"),
                    Utf8(Encoding.UTF8.GetString(PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[]")).Replace(", \"floor\": 0", "")),
                    PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[7, 7]"),
                    PolicyData(0, new[] { RootSeed }, new[] { RelSeed }, 0, "[]"),
                    PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, -1, "[]"),
                    PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[0]"),
                    PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[1.5]"),
                    Utf8(Encoding.UTF8.GetString(PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[]")).Replace(Issued, "2026-12-09 00:00:00")),
                    Utf8(Encoding.UTF8.GetString(PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[]")).Replace("\"" + Pub(RelSeed) + "\"",
                                                 "\"" + Pub(RelSeed).Substring(0, 40) + " AA=\"")),
                    Utf8(Encoding.UTF8.GetString(PolicyData(5, new[] { RootSeed }, new[] { RelSeed }, 0, "[]")).Replace("hades-update-policy-1", "hades-update-policy-2")),
                };
                bool allBad = true;
                foreach (byte[] b in bad) allBad &= PolicyRefused(b, PolicySignature(b, RootSeed), roots);
                Check("... one with a root key among the release keys, a field more or less, a release revoked twice, a serial, floor or " +
                      "revoked release that is not one, a time that is not one, a key that is not base64, another format: refused", allBad);
                var nine = new List<byte[]>();
                for (int i = 0; i < 9; ++i) nine.Add(RootSeed);
                byte[] changed = (byte[])p.Clone();
                changed[changed.Length - 3] ^= 1;
                Check("... a signature file of more than 8 signatures, and a policy changed after it was signed: refused",
                      PolicyRefused(p, PolicySignature(p, nine.ToArray()), roots) && PolicyRefused(changed, PolicySignature(p, RootSeed), roots));
            }

            // ---- the signed list of releases
            {
                byte[] img = Utf8("image");
                byte[] ok = Catalog(Entry("1.4", 1040099, img), Entry("2.0", 2000099, img, "Generic.x86_64", 1040000));
                List<ReleaseEntry> all = null;
                try { all = Channel.ParseReleases(ok); }
                catch (Untrusted e) { Say("      " + e.Message); }
                Check("releases: a list is read, each release with its file and image", all != null && all.Count == 2 &&
                      all[1].Version == "2.0" && all[1].MinSerial == 1040000 && all[1].Image.Name == "LibreELEC-Hades-2.0-Generic.x86_64.img.gz" &&
                      all[1].Image.Size == 5 && all[0].File.Name.EndsWith(".tar"));
                string bigger = "";
                for (int i = 0; i < 201; ++i) bigger += (i > 0 ? ", " : "") + Entry("9." + i, 9000000 + i, img);
                string[] badEntries =
                {
                    Entry("1.4", 1040099, img, "Generic.x86_64", 1040100),
                    Entry("1.4", 1040099, img).Replace(".img.gz\", \"url\"", ".img\", \"url\""),
                    Entry("1.4", 1040099, img).Replace("\"name\": \"LibreELEC-Hades-1.4-Generic.x86_64.tar\"", "\"name\": \"../x.tar\""),
                    Entry("1.4", 1040099, img).Replace("\"url\": \"https://github.com/hadesdevls/LibreELEC-Hades/releases/download/vLibreELEC-Hades-1.4-Generic.x86_64.tar\"",
                                                       "\"url\": \"http://github.com/x.tar\""),
                    Entry("1.4", 1040099, img).Replace("\"size\": 5", "\"size\": 0"),
                    Entry("1.4", 1040099, img).Replace("\"notes\": \"https:", "\"notes\": \"http:"),
                    Entry("", 1040099, img),
                    Entry("1.4\u0007", 1040099, img),
                    Entry("1.4", 1040099, img, "Generic.x86_64", 1, ", \"more\": 1"),
                    Entry("1.4", 1040099, img) + ", " + Entry("1.4", 1040099, img),
                    bigger,
                };
                bool allBad = true;
                foreach (string b in badEntries) allBad &= CatalogRefused(Catalog(b));
                allBad &= CatalogRefused(Utf8(Encoding.UTF8.GetString(ok).Replace("\"stable\"", "\"testing\"")));
                allBad &= CatalogRefused(Catalog());
                allBad &= CatalogRefused(Catalog(Entry("1.4", 1040099, img, "Generic.x86_64", 1, ", \"x\": \"" + new string('x', 262144) + "\"")));
                Check("... a min_serial above the serial, a name that is not one, an address that is not HTTPS, a size of 0, notes " +
                      "not over HTTPS, a version empty or with a control character, a field more, a release twice, more than 200, " +
                      "another channel, none, more than 256 KiB: refused", allBad);
                var trust = new Trust();
                trust.Floor = 1040000;
                trust.Revoked.Add(2000099);
                var choices = Channel.Choices(Channel.ParseReleases(Catalog(Entry("1.3.2", 1030299, img), Entry("1.4", 1040099, img),
                    Entry("2.0", 2000099, img), Entry("2.1", 2010099, img), Entry("2.1", 2010099, Utf8("arm"), "Generic.aarch64"))), trust);
                Check("... what may be installed: newest first, none below the floor, none revoked, none of another arch",
                      choices.Count == 2 && choices[0].Version == "2.1" && choices[0].Arch == "Generic.x86_64" && choices[1].Version == "1.4");
            }

            // ---- redirects
            {
                var from = new Uri("https://github.com/hadesdevls/LibreELEC-Hades/releases/latest/download/hades-releases.json");
                Check("redirects: to GitHub itself and to its hosts of the files of a release, over HTTPS on its port",
                      Channel.RedirectAllowed(from, new Uri("https://github.com/hadesdevls/LibreELEC-Hades/releases/download/v2.0/x")) &&
                      Channel.RedirectAllowed(from, new Uri("https://release-assets.githubusercontent.com/github-production-release-asset/1?sig=x")) &&
                      Channel.RedirectAllowed(from, new Uri("https://objects.githubusercontent.com/x")));
                Check("... never to HTTP, another host, another port, or an address that names a user",
                      !Channel.RedirectAllowed(from, new Uri("http://github.com/x")) &&
                      !Channel.RedirectAllowed(from, new Uri("https://example.com/x")) &&
                      !Channel.RedirectAllowed(from, new Uri("https://objects.githubusercontent.com:8443/x")) &&
                      !Channel.RedirectAllowed(from, new Uri("https://github.com:444/x")) &&
                      !Channel.RedirectAllowed(from, new Uri("https://user@github.com/x")) &&
                      !Channel.RedirectAllowed(from, new Uri("https://githubusercontent.com.example.com/x")));
                Check("... and what is shown of an address keeps no token", Channel.Shown("https://u:p@objects.githubusercontent.com/a/b?sig=SECRET#x") ==
                      "https://objects.githubusercontent.com/a/b");
            }

            Release.TestKeys = new[] { Ed25519.PublicKey(RelSeed) };
            Channel.TestRoots = new[] { Ed25519.PublicKey(RootSeed) };
            Channel.PairPause = 0;
            string dir = Path.Combine(directory, "download");
            try
            {
                // ---- what the channel offers
                {
                    byte[][] images;
                    Server s = Channel3(out images);
                    Channel.Offer o = Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys());
                    Check("offer: with the policy, the releases that it lets be installed, newest first, and how many it withdrew",
                          !o.NoList && o.Releases.Count == 2 && o.Releases[0].Version == "2.0" && o.Releases[1].Version == "1.4" &&
                          o.Withdrawn == 1 && o.Trust.Policy == 3 && o.Keep.Count == 4);
                    s.Files.Remove(Base + "hades-policy.json");
                    s.Files.Remove(Base + "hades-policy.json.sig");
                    o = Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys());
                    Check("... with no policy published (neither the file nor its signature), the keys written in the program: nothing " +
                          "withdrawn, the list kept without a policy", o.Releases.Count == 3 && o.Withdrawn == 0 && o.Trust.Policy == 0 && o.Keep.Count == 2);
                    s.Files.Remove(Base + "hades-releases.json");
                    s.Files.Remove(Base + "hades-releases.json.sig");
                    o = Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys());
                    Check("... with no list of releases (before 2.0: neither the file nor its signature), nothing to offer, and it says so",
                          o.NoList && o.Releases.Count == 0);

                    // (only one half of a pair: a channel that is being published, or was published wrong. The policy here names only a
                    // new key and withdraws 1.4; the list is signed by the key written in the program, which the policy no longer names)
                    Func<string, bool, string> half = delegate(string gone, bool policyHalf)
                    {
                        Server h = Channel3(out images);
                        byte[] q = PolicyData(5, new[] { RootSeed }, new[] { OtherSeed }, 1040100, "[]");
                        h.Files[Base + "hades-policy.json"] = q;
                        h.Files[Base + "hades-policy.json.sig"] = PolicySignature(q, RootSeed);
                        if (!policyHalf)
                            h.Files[Base + "hades-releases.json.sig"] = CatalogSignature(OtherSeed, h.Files[Base + "hades-releases.json"]);
                        h.Files.Remove(Base + gone);
                        try
                        {
                            Channel.Offer got = Channel.Ask(h.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys());
                            return "offered " + got.Releases.Count + (got.NoList ? ", no list" : "");
                        }
                        catch (Incomplete e)
                        {
                            int times = h.Asked.FindAll(delegate(string a) { return a.EndsWith(Base + gone); }).Count;
                            return (e.Policy ? "policy" : "list") + " half, asked " + times;
                        }
                        catch (Exception e) { return e.GetType().Name; }
                    };
                    string noPolicySig = half("hades-policy.json.sig", true), noPolicy = half("hades-policy.json", true);
                    string noListSig = half("hades-releases.json.sig", false), noList = half("hades-releases.json", false);
                    Check("... a policy without its signature, or a signature without its policy: nothing offered (not the keys written " +
                          "in the program), after asking once more", noPolicySig == "policy half, asked 2" && noPolicy == "policy half, asked 2");
                    Check("... and the same for the list of releases", noListSig == "list half, asked 2" && noList == "list half, asked 2");
                    s = Channel3(out images);
                    byte[] late = s.Files[Base + "hades-policy.json.sig"];
                    s.Files.Remove(Base + "hades-policy.json.sig");
                    s.Missing = delegate(string url) { if (url == Base + "hades-policy.json.sig") s.Files[url] = late; };
                    o = Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys());
                    Check("... a half that goes up while it waits makes the pair whole, and it is taken as such",
                          o.Trust.Policy == 3 && o.Releases.Count == 2 && o.Withdrawn == 1);
                    s = Channel3(out images);
                    s.Files[Base + "hades-policy.json.sig"] = Utf8("not a signature\n");
                    bool unreadable = false;
                    try { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); }
                    catch (Untrusted) { unreadable = true; }
                    s = Channel3(out images);
                    byte[] retired = PolicyData(5, new[] { RootSeed }, new[] { OtherSeed }, 0, "[]");
                    s.Files[Base + "hades-policy.json"] = retired;
                    s.Files[Base + "hades-policy.json.sig"] = PolicySignature(retired, RootSeed);
                    bool olderKey = false;
                    try { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); }
                    catch (Untrusted) { olderKey = true; }
                    Check("... both halves there: a signature that cannot be read stops everything, and so does a list signed by a key " +
                          "written in the program that the policy no longer names", unreadable && olderKey);
                    s = Channel3(out images);
                    s.Files[Base + "hades-releases.json.sig"] = CatalogSignature(OtherSeed, s.Files[Base + "hades-releases.json"]);
                    bool otherKey = Throws(delegate { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); });
                    s = Channel3(out images);
                    // (a policy of someone else, with its own root key and no floor)
                    byte[] p = PolicyData(9, new[] { OtherRootSeed }, new[] { RelSeed }, 0, "[]");
                    s.Files[Base + "hades-policy.json"] = p;
                    s.Files[Base + "hades-policy.json.sig"] = PolicySignature(p, OtherRootSeed);
                    bool otherRoot = false;
                    try { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); }
                    catch (Untrusted) { otherRoot = true; }
                    s = Channel3(out images);
                    s.Files[Base + "hades-releases.json.sig"] = OneSignature(RelSeed, "hades-update-manifest-1\n", s.Files[Base + "hades-releases.json"],
                                                                             "hades-update-releases-signature-1");
                    bool asManifest = Throws(delegate { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); });
                    s = Channel3(out images);
                    s.Files[Base + "hades-releases.json"] = Concat(s.Files[Base + "hades-releases.json"], new byte[Channel.ReleasesMax]);
                    bool tooBig = false;
                    try { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); }
                    catch (Untrusted) { tooBig = true; }
                    s.Broken = true;
                    bool broken = false;
                    try { Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()); }
                    catch (NetFailure e) { broken = !e.Missing; }
                    Check("... nothing offered from a list signed by a key the policy does not name, a policy of another root key, a list " +
                          "signed as a manifest, one larger than the channel sends, or a server that fails",
                          otherKey && otherRoot && asManifest && tooBig && broken);
                }

                // ---- the download
                {
                    if (Directory.Exists(dir)) Directory.Delete(dir, true);
                    Directory.CreateDirectory(dir);
                    byte[][] images;
                    Server s = Channel3(out images);
                    ReleaseEntry r = Channel.Ask(s.Open, Base, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys()).Releases[0];
                    string dest = Path.Combine(dir, r.Image.Name);
                    Action<int, Func<bool>> noWait = delegate { };
                    Channel.DownloadFile(s.Open, r.Image, dest, null, null, 5, noWait);
                    Check("download: the image, whole, under its name, and no part left",
                          File.Exists(dest) && Sha(File.ReadAllBytes(dest), 0, (int)new FileInfo(dest).Length) == r.Image.Sha256 && !File.Exists(dest + ".part"));
                    File.Delete(dest);
                    s.Asked.Clear();
                    s.CutAt = 1500;
                    Channel.DownloadFile(s.Open, r.Image, dest, null, null, 5, noWait);
                    Check("... a connection lost after 1500 bytes goes on from there (a Range), and the image is whole",
                          s.Asked.Count == 2 && s.Asked[1].StartsWith("1500 ") && Sha(File.ReadAllBytes(dest), 0, (int)new FileInfo(dest).Length) == r.Image.Sha256);
                    File.Delete(dest);
                    s.Asked.Clear();
                    s.CutAt = 1500;
                    s.NoRanges = true;
                    Channel.DownloadFile(s.Open, r.Image, dest, null, null, 5, noWait);
                    Check("... and from the start when the server does not take a Range",
                          s.Asked.Count == 2 && Sha(File.ReadAllBytes(dest), 0, (int)new FileInfo(dest).Length) == r.Image.Sha256);
                    File.Delete(dest);
                    s.NoRanges = false;
                    byte[] good = s.Files[r.Image.Url];
                    s.Files[r.Image.Url] = Utf8(new string('x', good.Length));
                    s.Asked.Clear();
                    bool wrong = false;
                    try { Channel.DownloadFile(s.Open, r.Image, dest, null, null, 3, noWait); }
                    catch (Untrusted) { wrong = true; }
                    Check("... what does not have the SHA-256 of the list is refused, after trying again from the start, and nothing is left",
                          wrong && s.Asked.Count == 3 && !File.Exists(dest) && !File.Exists(dest + ".part"));
                    s.Files[r.Image.Url] = Concat(good, new byte[] { 1 });
                    bool more = false;
                    try { Channel.DownloadFile(s.Open, r.Image, dest, null, null, 3, noWait); }
                    catch (Untrusted) { more = true; }
                    Check("... and so is a file larger than the list says", more && !File.Exists(dest) && !File.Exists(dest + ".part"));
                    s.Files[r.Image.Url] = good;
                    s.Files.Remove(r.Image.Url);
                    s.Asked.Clear();
                    bool missing = false;
                    try { Channel.DownloadFile(s.Open, r.Image, dest, null, null, 5, noWait); }
                    catch (NetFailure e) { missing = e.Missing; }
                    Check("... a file that is not there is said at once, not asked for again", missing && s.Asked.Count == 1);
                    s.Files[r.Image.Url] = good;
                    bool stopped = Throws(delegate { Channel.DownloadFile(s.Open, r.Image, dest, null, delegate { return true; }, 5, noWait); });
                    Check("... and a download that is stopped stops", stopped && !File.Exists(dest));
                    if (File.Exists(dest + ".part")) File.Delete(dest + ".part");
                    // a part of that name that is a second name of another file, or a link to one (where this account may make
                    // links): this program runs as administrator, and the download stops; that file is neither written nor
                    // removed, nor the name taken away (DownloadFile, the window's RemovePart)
                    string witness = Path.Combine(dir, "witness.txt"), part = dest + ".part";
                    File.WriteAllBytes(witness, Utf8("twenty bytes kept ok"));
                    var badParts = new List<string>();
                    string links = "";
                    foreach (bool hard in new[] { true, false })
                    {
                        string how = hard ? "a second name" : "a link";
                        bool made = hard ? CreateHardLink(part, witness, IntPtr.Zero) : CreateSymbolicLink(part, witness, 2);
                        if (!made)
                        {
                            if (hard) badParts.Add(how + " could not be made");
                            else links = " (a link: not tried, this account may not make links)";
                            continue;
                        }
                        bool refused = false, left = false;
                        try { Channel.DownloadFile(s.Open, r.Image, dest, null, null, 3, noWait); }
                        catch (NotPlainFile) { refused = true; }
                        catch (Exception) { }
                        try { Channel.RemovePart(part); }
                        catch (NotPlainFile) { left = true; }
                        if (!(refused && left && File.ReadAllText(witness) == "twenty bytes kept ok" && File.Exists(part) && !File.Exists(dest)))
                            badParts.Add(how);
                        File.Delete(part);
                    }
                    // the files that vouch for it, kept next to it: written whole and renamed over what has their name, never
                    // through it
                    string list = Path.Combine(dir, "hades-releases.json");
                    if (File.Exists(list)) File.Delete(list);
                    bool second = CreateHardLink(list, witness, IntPtr.Zero);
                    Channel.KeepNextTo(dir, new List<KeyValuePair<string, byte[]>> { new KeyValuePair<string, byte[]>("hades-releases.json", Utf8("{}")) });
                    if (!(second && File.ReadAllText(witness) == "twenty bytes kept ok" && File.ReadAllText(list) == "{}" &&
                          !File.Exists(list + ".part")))
                        badParts.Add("a file kept next to it");
                    Check("download: a part that is a second name of another file or a link to one is neither written nor removed, and a " +
                          "file kept next to it replaces what has its name, not what that leads to" + links +
                          (badParts.Count > 0 ? " (wrong: " + string.Join(", ", badParts.ToArray()) + ")" : ""), badParts.Count == 0);
                    File.Delete(list);
                    File.Delete(witness);
                }

                // ---- what the signed list next to an image says of it
                {
                    if (Directory.Exists(dir)) Directory.Delete(dir, true);
                    Directory.CreateDirectory(dir);
                    byte[] image = Utf8(new string('h', 6000));
                    string path = Path.Combine(dir, "LibreELEC-Hades-2.0-Generic.x86_64.img.gz");
                    File.WriteAllBytes(path, image);
                    string hash = Sha(image, 0, image.Length);
                    Func<byte[], byte[], OriginCheck> with = delegate(byte[] catalog, byte[] sig)
                    {
                        File.WriteAllBytes(Path.Combine(dir, "hades-releases.json"), catalog);
                        File.WriteAllBytes(Path.Combine(dir, "hades-releases.json.sig"), sig);
                        return Release.Check(path, hash, Release.PublisherKeys());
                    };
                    byte[] listed = Catalog(Entry("1.4", 1040099, Utf8("old")), Entry("2.0", 2000099, image));
                    bool before = Release.Present(path);
                    OriginCheck c = with(listed, CatalogSignature(RelSeed, listed));
                    Check("next to an image: hades-releases.json.sig is a signature to check (its SHA-256 is worked out)", !before && Release.Present(path));
                    Check("... the signed list of releases that names it (SHA-256 and size) verifies it, with its release",
                          c.Result == Origin.Verified && c.Catalog && c.Version == "2.0" && c.Line == Path.GetFileName(path));
                    byte[] policy = PolicyData(4, new[] { RootSeed }, new[] { RelSeed }, 2000100, "[]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, RootSeed));
                    c = with(listed, CatalogSignature(RelSeed, listed));
                    Check("... unless the policy next to it puts that release below its floor: then it is not written", c.Result == Origin.NoMatch &&
                          c.What == Found.Withdrawn && c.Version == "2.0" && !MainForm.OriginText(c).Contains("SHA256SUMS"));
                    policy = PolicyData(4, new[] { RootSeed }, new[] { RelSeed }, 0, "[2000099]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, RootSeed));
                    c = with(listed, CatalogSignature(RelSeed, listed));
                    Check("... or has revoked it", c.Result == Origin.NoMatch && c.What == Found.Withdrawn);
                    policy = PolicyData(4, new[] { RootSeed }, new[] { OtherSeed }, 0, "[]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, RootSeed));
                    c = with(listed, CatalogSignature(OtherSeed, listed));
                    OriginCheck old = with(listed, CatalogSignature(RelSeed, listed));
                    Check("... the release keys are those of that policy (a new key signs; the old one, which it no longer names, does not)",
                          c.Result == Origin.Verified && old.Result == Origin.NoMatch && old.What == Found.OtherKey);
                    // (a policy of someone else, with its own root key and release key)
                    policy = PolicyData(4, new[] { OtherRootSeed }, new[] { OtherSeed }, 0, "[]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, OtherRootSeed));
                    c = with(listed, CatalogSignature(RelSeed, listed));
                    Check("... a policy there that no root key signs is not taken: the keys written in the program", c.Result == Origin.Verified &&
                          c.Why.Contains("not taken"));
                    File.Delete(Path.Combine(dir, "hades-policy.json"));
                    File.Delete(Path.Combine(dir, "hades-policy.json.sig"));
                    byte[] other = Catalog(Entry("2.0", 2000099, Utf8(new string('h', 5999) + "i")));
                    c = with(other, CatalogSignature(RelSeed, other));
                    Check("... a signed list that gives its name another SHA-256: not written", c.Result == Origin.NoMatch && c.What == Found.OtherHash &&
                          c.Catalog);
                    c = with(listed, CatalogSignature(OtherSeed, listed));
                    Check("... a list signed by a key that is not of LibreELEC Hades: not written", c.Result == Origin.NoMatch && c.What == Found.OtherKey);
                    byte[] changed = (byte[])listed.Clone();
                    changed[changed.Length - 4] ^= 1;
                    c = with(changed, CatalogSignature(RelSeed, listed));
                    Check("... a list changed after it was signed: not written", c.Result == Origin.NoMatch && c.What == Found.Changed);
                    byte[] notThere = Catalog(Entry("1.4", 1040099, Utf8("old")));
                    c = with(notThere, CatalogSignature(RelSeed, notThere));
                    Check("... a signed list that does not name it, and no SHA256SUMS: not signed (the question before writing it)",
                          c.Result == Origin.NotSigned);
                    byte[] sums = Utf8(hash + "  " + Path.GetFileName(path) + "\n");
                    File.WriteAllBytes(Path.Combine(dir, Release.SumsName), sums);
                    File.WriteAllText(Path.Combine(dir, Release.SignatureName), SignatureFile(Ed25519.PublicKey(RelSeed),
                                      Ed25519.Sign(RelSeed, Concat(Utf8(Release.Label), sums))), new UTF8Encoding(false));
                    c = with(listed, CatalogSignature(OtherSeed, listed));
                    Check("... SHA256SUMS signed verifies it all the same, whatever a list of releases next to it says (but a withdrawal)",
                          c.Result == Origin.Verified && !c.Catalog);
                    policy = PolicyData(4, new[] { RootSeed }, new[] { RelSeed }, 2000100, "[]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, RootSeed));
                    c = with(listed, CatalogSignature(RelSeed, listed));
                    Check("... but a withdrawal by the policy next to it counts even then", c.Result == Origin.NoMatch && c.What == Found.Withdrawn);

                    // (a policy next to it that no longer names the key written in the program, RelSeed, and names a new one,
                    // OtherSeed: one trust for SHA256SUMS and for the list of releases)
                    policy = PolicyData(5, new[] { RootSeed }, new[] { OtherSeed }, 0, "[]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, RootSeed));
                    File.Delete(Path.Combine(dir, "hades-releases.json"));
                    File.Delete(Path.Combine(dir, "hades-releases.json.sig"));
                    c = Release.Check(path, hash, Release.PublisherKeys());
                    Check("... SHA256SUMS signed by a key that the policy next to it no longer names does not verify it",
                          c.Result == Origin.NoMatch && c.What == Found.OtherKey && c.Why.Contains("policy 5"));
                    c = with(notThere, CatalogSignature(OtherSeed, notThere));
                    Check("... nor with a list of releases there, signed by the new key, that does not name it", c.Result != Origin.Verified);
                    File.WriteAllText(Path.Combine(dir, Release.SignatureName), SignatureFile(Ed25519.PublicKey(OtherSeed),
                                      Ed25519.Sign(OtherSeed, Concat(Utf8(Release.Label), sums))), new UTF8Encoding(false));
                    File.Delete(Path.Combine(dir, "hades-releases.json"));
                    File.Delete(Path.Combine(dir, "hades-releases.json.sig"));
                    c = Release.Check(path, hash, Release.PublisherKeys());
                    Check("... SHA256SUMS signed by the key that it names verifies it", c.Result == Origin.Verified && !c.Catalog);
                    policy = PolicyData(5, new[] { RootSeed }, new[] { OtherSeed }, 0, "[2000099]");
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json"), policy);
                    File.WriteAllBytes(Path.Combine(dir, "hades-policy.json.sig"), PolicySignature(policy, RootSeed));
                    c = with(listed, CatalogSignature(OtherSeed, listed));
                    Check("... and a release that it has revoked is withdrawn, signed by that key too", c.Result == Origin.NoMatch &&
                          c.What == Found.Withdrawn);
                    File.Delete(Path.Combine(dir, "hades-policy.json"));
                    File.Delete(Path.Combine(dir, "hades-policy.json.sig"));
                    File.Delete(Path.Combine(dir, "hades-releases.json"));
                    File.Delete(Path.Combine(dir, "hades-releases.json.sig"));
                    File.WriteAllText(Path.Combine(dir, Release.SignatureName), SignatureFile(Ed25519.PublicKey(RelSeed),
                                      Ed25519.Sign(RelSeed, Concat(Utf8(Release.Label), sums))), new UTF8Encoding(false));
                    c = Release.Check(path, hash, Release.PublisherKeys());
                    Check("... with no policy next to it (an older release kept offline), the keys written in the program, as before",
                          c.Result == Origin.Verified && !c.Catalog && !c.Why.Contains("policy"));
                }

                // ---- the window: asked, chosen, downloaded, checked
                {
                    if (Directory.Exists(dir)) Directory.Delete(dir, true);
                    Directory.CreateDirectory(dir);
                    byte[][] images;
                    Server s = Channel3(out images);
                    using (var form = new DownloadForm(s.Open, Base, dir))
                    {
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        Check("window: it offers the two releases that may be installed", form.Offered == 2 && form.Noted.Contains("1 release"));
                        form.Pick(1);
                        Pump(delegate { return true; }, 1);
                        Check("... an earlier one is said to be one", form.Noted.Contains("1.4 is not the newest release (2.0)"));
                        form.Pick(0);
                        form.Start();
                        Pump(delegate { return !form.Downloading; }, 60);
                        string got = form.ImagePath;
                        Check("... the newest is downloaded into the folder, with the signed list and the policy next to it",
                              form.DialogResult == System.Windows.Forms.DialogResult.OK && got == Path.Combine(dir, "LibreELEC-Hades-2.0-Generic.x86_64.img.gz") &&
                              File.Exists(got) && File.Exists(Path.Combine(dir, "hades-releases.json.sig")) && File.Exists(Path.Combine(dir, "hades-policy.json")));
                        OriginCheck c = got == null ? null : Release.Check(got, Engine.FileHash(got, null, null), Release.PublisherKeys());
                        Check("... and the installer takes it as signed by LibreELEC Hades", c != null && c.Result == Origin.Verified && c.Catalog && c.Version == "2.0");
                    }
                    // the program has an image already: which one it is, and that there is nothing newer
                    string mine = Path.Combine(dir, "LibreELEC-Hades-2.0-Generic.x86_64.img.gz"), away = Path.Combine(dir, "elsewhere");
                    Directory.CreateDirectory(away);
                    using (var form = new DownloadForm(s.Open, Base, away) { Have = mine })
                    {
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        string noted = form.Noted, go = form.GoText;
                        form.Pick(1);
                        Pump(delegate { return true; }, 1);
                        bool other = form.GoText.StartsWith("Download (") && form.Noted.Contains("1.4 is not the newest release");
                        form.Pick(0);
                        s.Asked.Clear();
                        form.Start();
                        Pump(delegate { return !form.Downloading; }, 60);
                        Check("... with the newest image there already it says so and uses it, checked, without downloading it again: " + noted + " (" + go + ")", other && go == "Use this one" &&
                              noted.Contains("You have the image of 2.0 already") && form.ImagePath == mine && Directory.GetFiles(away).Length == 0 && !s.Asked.Exists(u => u.EndsWith(".img.gz")));
                    }
                    byte[] good = File.ReadAllBytes(mine), changed = (byte[])good.Clone();
                    changed[changed.Length / 2] ^= 1;
                    File.WriteAllBytes(mine, changed);
                    using (var form = new DownloadForm(s.Open, Base, away) { Have = mine })
                    {
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        form.Start();
                        Pump(delegate { return form.ImagePath != null; }, 60);
                        Check("... and where that one is not what its name says, the release is downloaded, and that one stays as it is", form.ImagePath == Path.Combine(away, Path.GetFileName(mine)) &&
                              Sha(File.ReadAllBytes(mine), 0, changed.Length) == Sha(changed, 0, changed.Length));
                    }
                    File.WriteAllBytes(mine, good);
                    Directory.Delete(away, true);
                    Trouble.RoomForTest = 1000;
                    using (var form = new DownloadForm(s.Open, Base, away = Path.Combine(directory, "no-room")))
                    {
                        Directory.CreateDirectory(away);
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        s.Asked.Clear();
                        form.Start();
                        Check("... a folder with no room for it is told before the first byte: " + form.StatusText, !form.Downloading && form.StatusText.Contains("That folder has") && s.Asked.Count == 0 &&
                              Directory.GetFiles(away).Length == 0);
                    }
                    Trouble.RoomForTest = -1;
                    Directory.Delete(away, true);
                    using (var form = new DownloadForm(s.Open, Base, dir))
                    {
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        form.Pick(1);
                        string there = Path.Combine(dir, "LibreELEC-Hades-1.4-Generic.x86_64.img.gz");
                        File.WriteAllBytes(there, Utf8("not that one"));
                        form.Start();
                        Pump(delegate { return !form.Downloading; }, 60);
                        Check("... a file of that name there already that is not the release is left as it is, and it says so",
                              form.DialogResult != System.Windows.Forms.DialogResult.OK && File.ReadAllText(there) == "not that one" &&
                              form.StatusText.Contains("Move it away"));
                        File.Delete(there);
                    }
                    s.Broken = true;
                    using (var form = new DownloadForm(s.Open, Base, dir))
                    {
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        Check("... GitHub out of reach: nothing offered, and it says so", form.Offered == 0 && form.Said.Contains("could not be reached"));
                    }
                    s.Broken = false;
                    s.Files.Remove(Base + "hades-policy.json.sig");
                    using (var form = new DownloadForm(s.Open, Base, dir))
                    {
                        form.Show();
                        Pump(delegate { return form.Answered; }, 60);
                        Check("... only half of the policy there: nothing offered, and it says to try again in a few minutes",
                              form.Offered == 0 && form.Said.Contains("Only half of the policy") && form.Said.Contains("few minutes"));
                    }
                }
            }
            finally
            {
                Release.TestKeys = null;
                Channel.TestRoots = null;
                if (Directory.Exists(dir)) Directory.Delete(dir, true);
            }
            OneTouch(directory);
        }

        // "Download and install" and "Download and update", in the window with no image next to the program: what comes after the button is
        // what the same drive has with the image there, with the same question before anything is written; and what is not to go on, does not.
        static void OneTouch(string directory)
        {
            string dir = Path.Combine(directory, "one-touch"), name = "LibreELEC-Hades-2.0-Generic.x86_64.img.gz";
            if (Directory.Exists(dir)) Directory.Delete(dir, true);
            Directory.CreateDirectory(dir);
            byte[] packed, raw = SameImage();
            using (var to = new MemoryStream())
            {
                using (var gz = new System.IO.Compression.GZipStream(to, System.IO.Compression.CompressionMode.Compress)) gz.Write(raw, 0, raw.Length);
                packed = to.ToArray();
            }
            byte[][] images;
            Server s = Channel3(out images);
            byte[] list = Catalog(Entry("1.4", 1040099, images[0]), Entry("2.0", 2000099, packed));
            s.Files[Base + "hades-releases.json"] = list;
            s.Files[Base + "hades-releases.json.sig"] = CatalogSignature(RelSeed, list);
            string address = "https://github.com/hadesdevls/LibreELEC-Hades/releases/download/v" + name;
            s.Files[address] = packed;

            PartitionInfo system, storage;
            var data = new MainForm.TestData();
            data.Spare = 700L << 30;
            DiskInfo stick = Make(3, "USB Flash Drive 32GB", 7, 29, 'X'), other = Make(4, "Samsung T7", 7, 931, 'Y'), usb = HadesDisk(5, '\0', out system, out storage),
                     inner = Make(1, "WD Blue SN580 1TB", 17, 931, 'Z');
            usb.BusType = 7;
            usb.HasHades = true;
            data.Disks.AddRange(new[] { stick, other, usb, inner });
            var windows = new List<DownloadForm>();
            var ways = new List<bool>();
            data.Download = delegate(bool atOnce)
            {
                ways.Add(atOnce);
                var form = new DownloadForm(s.Open, Base, dir, atOnce);
                windows.Add(form);
                return form;
            };
            MainForm.TestData before = MainForm.Test;
            var orders = new List<string>();
            string asked = "";
            bool yes = true;
            Action<DownloadForm> there = null;      // what the person does in the window of the download (null: nothing)
            int waits = 0;                          // ... and for how long the window has waited for them, where it should not
            var person = new System.Windows.Forms.Timer { Interval = 40 };
            person.Tick += delegate
            {
                foreach (System.Windows.Forms.Form f in Forms())
                {
                    var question = f as ConfirmForm;
                    var download = f as DownloadForm;
                    if (question != null && question.Visible)
                    {
                        asked += "[" + question.Said + "]";
                        if (yes) question.AnswerYes(); else question.Close();
                    }
                    if (download != null && download.Visible && there != null) there(download);
                    // (it would be open for ever, and this test with it)
                    else if (download != null && download.Visible && download.Answered && !download.Downloading && ++waits > 100) { asked += "[the download waits]"; download.ClickCancel(); }
                }
            };
            Release.TestKeys = new[] { Ed25519.PublicKey(RelSeed) };
            Channel.TestRoots = new[] { Ed25519.PublicKey(RootSeed) };
            MainForm.Test = data;
            Operations.Asked = delegate(string what) { orders.Add(what); };
            person.Start();
            string image = Path.Combine(dir, name);
            Action clean = delegate
            {
                ImageFile.Release();
                foreach (string f in Directory.GetFiles(dir)) File.Delete(f);
                orders.Clear();
                windows.Clear();
                ways.Clear();
                asked = "";
                waits = 0;
                yes = true;
                there = null;
            };
            // one run: the window without an image (or with it), a drive, the button, and what came of it
            Func<string, DiskInfo, string, Action<MainForm>, string> run = delegate(string with, DiskInfo disk, string place, Action<MainForm> then)
            {
                using (var form = new MainForm(with))
                {
                    form.Show();
                    Pump(delegate { return !form.Scanning; }, 60);
                    if (place.Length > 0) form.ShowInternal();
                    if (disk != null) form.SelectDisk(disk);
                    if (place == "whole") form.ChooseWhole();
                    Pump(delegate { return !form.Scanning && (form.GoReady || form.UpdateReady); }, 60);
                    bool update = form.UpdateReady;
                    string button = update ? form.UpdateText : form.GoText;
                    orders.Clear();
                    asked = "";
                    if (update) form.PressUpdate(); else form.PressGo();
                    if (then != null) then(form);
                    Pump(delegate { return orders.Count > 0; }, then == null ? 20 : 2);
                    Pump(delegate { return true; }, 1);
                    return button + ": " + string.Join("; ", orders.ToArray()) + "; " + asked;
                }
            };
            try
            {
                foreach (var way in new[] { new { Disk = stick, Place = "" }, new { Disk = usb, Place = "" }, new { Disk = inner, Place = "whole" } })
                {
                    clean();
                    string got = run(null, way.Disk, way.Place, null);
                    bool once = ways.Count == 1 && ways[0];
                    string by = run(image, way.Disk, way.Place, null);
                    bool verified = File.Exists(image) && Release.Check(image, Engine.FileHash(image, null, null), Release.PublisherKeys()).Result == Origin.Verified;
                    string word = way.Disk == usb ? "Update" : "Install", want = way.Disk == usb ? "Download and update" : "Download and install";
                    Check("one touch: \"" + want + "\" on " + way.Disk.Name + " downloads the newest release and asks the very same as with the image there: " + got.Replace("\r\n", " / "),
                          once && verified && got.StartsWith(want + ": ") && by.StartsWith(word + ": ") && got.Substring(want.Length) == by.Substring(word.Length) &&
                          got.Contains(" <- " + name) && asked.Length > 0 && ways.Count == 1);
                }

                clean();
                yes = false;
                string no = run(null, stick, "", null);
                Check("... a \"no\" to that question writes nothing, and the image is there for the next time", no.EndsWith("]") && no.StartsWith("Download and install: ; [") && File.Exists(image));

                // nothing was chosen yet (there are two drives): the window waits for the drive, with the image there
                clean();
                string later = run(null, null, "", delegate(MainForm form)
                {
                    Pump(delegate { return !form.Scanning && form.GoText == "Install"; }, 60);
                    Pump(delegate { return false; }, 1);
                    Check("... with no drive chosen, it is downloaded and the window waits for one, without asking anything: " + form.GoText + ", " + form.StatusText,
                          File.Exists(image) && asked.Length == 0 && orders.Count == 0 && form.GoText == "Install" && !form.GoReady && form.ListShows && form.StatusText.Contains("Choose a drive"));
                    form.SelectDisk(other);
                    Pump(delegate { return form.GoReady; }, 30);
                    form.PressGo();
                });
                Check("... and with one chosen then, it is asked about and written: " + (orders.Count > 0 ? orders[0] : "nothing"),
                      orders.Count == 1 && orders[0].StartsWith("whole Usb disk 4 ") && later.Contains("Samsung T7"));

                // room on a disk: how much is for Hades has still to be chosen, so nothing is asked yet
                clean();
                run(null, inner, "beside", delegate(MainForm form)
                {
                    Pump(delegate { return !form.Scanning && form.GoText != "Download and install" && form.GoReady; }, 60);
                    Pump(delegate { return false; }, 1);
                    Check("... where the space for Hades is still to be chosen, the window waits for it: " + form.GoText + ", " + form.SizeControl.Value + " GB",
                          asked.Length == 0 && orders.Count == 0 && form.GoText == "Make room and install" && form.SizeControl.Visible && form.SizeControl.Value == 64);
                    // (a number that may not be, typed and not left, with no window in between: the nearest is asked about, and used)
                    Type(form.SizeControl.Box, "3");
                    form.PressGo();
                    Pump(delegate { return orders.Count > 0; }, 20);
                    Check("... and what is chosen there is asked about and done: " + string.Join("; ", orders.ToArray()),
                          orders.Count == 1 && orders[0].StartsWith("beside disk 1 volume Z storage " + (8L << 30) + " ") && asked.Contains("8.1 GB smaller"));
                });

                // something else was chosen while the image was looked at
                clean();
                string changed = run(null, stick, "", delegate(MainForm form) { form.SelectDisk(other); });
                Check("... with another drive chosen while the image is looked at, nothing is asked by itself about either", changed == "Download and install: ; " && File.Exists(image));
                clean();
                changed = run(null, stick, "", delegate(MainForm form) { form.Go(Page.Tools); });
                Check("... nor from another page", changed == "Download and install: ; ");
                clean();
                changed = run(null, stick, "", delegate(MainForm form) { data.Disks.Remove(stick); form.DevicesChangedForTest(); });
                data.Disks.Insert(0, stick);
                Check("... nor when the drive was taken out", changed == "Download and install: ; ");

                // stopped half way: the window of the download stays, and then the one of the program, as they were
                clean();
                HoldStream held = null;
                Channel.Opener slow = delegate(string url, long from)
                {
                    if (url != address) return s.Open(url, from);
                    var a = new Channel.Answer { Ranged = true, Body = held = new HoldStream(packed, packed.Length / 3) };
                    HoldStream h = held;
                    a.Abort = delegate { h.Dropped.Set(); };
                    return a;
                };
                Func<bool, DownloadForm> quick = data.Download;
                data.Download = delegate(bool atOnce) { ways.Add(atOnce); return new DownloadForm(slow, Base, dir, atOnce); };
                string stopped = "", left = "";
                there = delegate(DownloadForm form)
                {
                    if (stopped.Length == 0 && form.Downloading && File.Exists(image + ".part")) { stopped = "stopped"; form.ClickCancel(); }
                    else if (stopped.Length > 0 && !form.Downloading) { left = form.StatusText + (File.Exists(image + ".part") ? " BUT the part is there" : ""); form.ClickCancel(); }
                };
                string after = "";
                string half = run(null, stick, "", delegate(MainForm form) { after = form.GoText + ", " + form.GoReady; });
                Check("... it can be stopped half way: nothing is kept, nothing is asked, and the window is as it was: " + left + " " + after,
                      left == "Stopped. Nothing was kept." && half == "Download and install: ; " && after == "Download and install, True" && Directory.GetFiles(dir).Length == 0);
                data.Download = quick;

                // no network: it says so, and goes on from there by itself once there is
                clean();
                s.Broken = true;
                string trouble = "";
                there = delegate(DownloadForm form)
                {
                    if (!form.Answered || form.Downloading || trouble.Length > 0) return;
                    trouble = form.Said;
                    s.Broken = false;
                    form.Start();
                };
                string back = run(null, stick, "", null);
                Check("... with no network it says so, and \"Try again\" goes on to the end: " + trouble, trouble.Contains("could not be reached") && ways.Count == 1 &&
                      back.StartsWith("Download and install: whole Usb disk 3 <- " + name));

                // what comes is not what the signed list says, or the list is not signed: it is not kept, and nothing is asked
                clean();
                byte[] wrong = (byte[])packed.Clone();
                wrong[wrong.Length / 2] ^= 1;
                s.Files[address] = wrong;
                string refused = "";
                there = delegate(DownloadForm form)
                {
                    if (!form.Answered || form.Downloading || refused.Length > 0) return;
                    refused = form.StatusText + form.Said;
                    form.ClickCancel();
                };
                string bad = run(null, stick, "", null);
                Check("... what is not the image of the signed list is not kept, and nothing is asked: " + refused, refused.Contains("NOT the image of the signed list") &&
                      bad == "Download and install: ; " && Directory.GetFiles(dir).Length == 0);
                s.Files[address] = packed;
                clean();
                s.Files[Base + "hades-releases.json.sig"] = CatalogSignature(OtherSeed, list);
                refused = "";
                there = delegate(DownloadForm form)
                {
                    if (!form.Answered || form.Downloading || refused.Length > 0) return;
                    refused = form.StatusText + form.Said;
                    form.ClickCancel();
                };
                bad = run(null, stick, "", null);
                Check("... with a list that LibreELEC Hades did not sign nothing is downloaded: " + refused, refused.Contains("NOT signed by LibreELEC Hades") &&
                      bad == "Download and install: ; " && Directory.GetFiles(dir).Length == 0);
                s.Files[Base + "hades-releases.json.sig"] = CatalogSignature(RelSeed, list);
            }
            finally
            {
                person.Dispose();
                Operations.Asked = null;
                MainForm.Test = before;
                Release.TestKeys = null;
                Channel.TestRoots = null;
                ImageFile.Release();
                if (Directory.Exists(dir)) Directory.Delete(dir, true);
            }
        }

        // A body that waits, after so many bytes, until the answer is dropped (a download caught half way, for a picture)
        sealed class HoldStream : Stream
        {
            readonly byte[] data;
            int at;
            readonly int hold;
            public readonly System.Threading.ManualResetEvent Dropped = new System.Threading.ManualResetEvent(false);

            public HoldStream(byte[] data, int hold) { this.data = data; this.hold = hold; }
            public override bool CanRead { get { return true; } }
            public override bool CanSeek { get { return false; } }
            public override bool CanWrite { get { return false; } }
            public override long Length { get { throw new NotSupportedException(); } }
            public override long Position { get { throw new NotSupportedException(); } set { throw new NotSupportedException(); } }
            public override void Flush() { }
            public override long Seek(long offset, SeekOrigin origin) { throw new NotSupportedException(); }
            public override void SetLength(long value) { throw new NotSupportedException(); }
            public override void Write(byte[] buffer, int offset, int count) { throw new NotSupportedException(); }

            public override int Read(byte[] buffer, int offset, int count)
            {
                if (at >= hold)
                {
                    Dropped.WaitOne(60000);
                    throw new IOException("dropped");
                }
                int n = Math.Min(count, hold - at);
                Buffer.BlockCopy(data, at, buffer, offset, n);
                at += n;
                return n;
            }
        }

        // The window of "Download...": "36-download-offer" (the releases offered), "37-download-earlier" (an earlier one chosen),
        // "38-download-progress" (half way), "39-download-no-list" (a channel of before 2.0)
        static void CaptureDownload(string directory)
        {
            string dir = Path.Combine(directory, "download");
            if (Directory.Exists(dir)) Directory.Delete(dir, true);
            Directory.CreateDirectory(dir);
            Release.TestKeys = new[] { Ed25519.PublicKey(RelSeed) };
            Channel.TestRoots = new[] { Ed25519.PublicKey(RootSeed) };
            try
            {
                byte[][] images;
                Server s = Channel3(out images);
                // (the sizes of real images, for the picture: the bytes of the list are not downloaded here, but for the third)
                string text = Encoding.UTF8.GetString(s.Files[Base + "hades-releases.json"]).Replace("\"size\": 5000,", "\"size\": 1112539136,")
                                                                                            .Replace("\"size\": 3000,", "\"size\": 1089470464,");
                s.Files[Base + "hades-releases.json"] = Utf8(text);
                s.Files[Base + "hades-releases.json.sig"] = CatalogSignature(RelSeed, s.Files[Base + "hades-releases.json"]);
                HoldStream held = null;
                Channel.Opener open = delegate(string url, long from)
                {
                    if (!url.EndsWith(".img.gz")) return s.Open(url, from);
                    var a = new Channel.Answer();
                    a.Ranged = true;
                    held = new HoldStream(new byte[1112539136 / 1024], 1112539136 / 1024 / 3);
                    a.Body = held;
                    HoldStream h = held;
                    a.Abort = delegate { h.Dropped.Set(); };
                    return a;
                };
                // (the window with no image next to the program, which downloads it with its main button)
                using (var form = new MainForm(null))
                {
                    form.Show();
                    form.SelectFirst();
                    Save(form, Path.Combine(directory, "1b-no-image" + (form.UpdateReady ? "-with-hades" : "") + ".png"));
                    form.ShowInternal();
                    form.SelectFirst();
                    Save(form, Path.Combine(directory, "1c-no-image-internal.png"));
                }
                using (var form = new DownloadForm(open, Base, dir))
                {
                    form.Show();
                    Pump(delegate { return form.Answered; }, 60);
                    Save(form, Path.Combine(directory, "36-download-offer.png"));
                    form.Pick(1);
                    Pump(delegate { return true; }, 1);
                    Save(form, Path.Combine(directory, "37-download-earlier.png"));
                    form.Pick(0);
                    form.Start();
                    Pump(delegate { return Matches(form.StatusText, L.T("Downloading: {0} of {1}")); }, 30);
                    // (the picture shows a download well under way: the bytes of a gigabyte are not sent here)
                    form.ShowProgress(Channel.Downloading, 431L << 20, 1112539136, 11.6e6);
                    Pump(delegate { return true; }, 1);
                    Save(form, Path.Combine(directory, "38-download-progress.png"));
                    form.ClickCancel();
                    Pump(delegate { return !form.Downloading; }, 60);
                    bool ok = !form.Downloading && !File.Exists(Path.Combine(dir, "LibreELEC-Hades-2.0-Generic.x86_64.img.gz.part"));
                    if (!ok) ++captureFailures;
                    File.WriteAllText(Path.Combine(directory, "38-state.txt"), (ok ? "ok:   " : "FAIL: ") +
                                      "the download caught half way stops at Stop, and leaves no part behind\r\n");
                }
                s.Files.Remove(Base + "hades-releases.json");
                s.Files.Remove(Base + "hades-releases.json.sig");
                using (var form = new DownloadForm(s.Open, Base, dir))
                {
                    form.Show();
                    Pump(delegate { return form.Answered; }, 60);
                    Save(form, Path.Combine(directory, "39-download-no-list.png"));
                }
            }
            finally
            {
                Release.TestKeys = null;
                Channel.TestRoots = null;
                Directory.Delete(dir, true);
            }
        }
    }
}
