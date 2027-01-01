// LibreELEC Hades installer for Windows: the releases that LibreELEC Hades publishes, downloaded when the user asks for one.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// This is the only code of the installer that uses the network, and only after "Download..." is clicked. It asks
// GitHub for the policy of the root keys (hades-policy.json) and the signed list of the releases (hades-releases.json) of
// the update channel of LibreELEC Hades, offers the releases that the policy lets be installed (none below its floor, none
// that it revoked), and downloads the image chosen, which is kept only with the size and SHA-256 that the signed list gives
// it. The formats, limits and checks are those of the client of the system (hades_update.py of the settings add-on) and of
// the installer for Linux. Nothing of this PC is sent but the requests themselves, with a fixed user agent.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Cache;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

namespace Hades.Installer
{
    // Something of the channel that is not taken (in English: what was wrong); What: how, for the window
    sealed class Untrusted : Exception
    {
        public readonly Found What;
        public Untrusted(string why, Found what = Found.Unreadable) : base(why) { What = what; }
    }

    // A file of the channel without its signature, or the signature without the file (Channel.Pair): the channel is being
    // published, or was published wrong. Policy: it is the policy of the root keys; else the list of releases.
    sealed class Incomplete : Exception
    {
        public readonly bool Policy;
        public Incomplete(string why, bool policy) : base(why) { Policy = policy; }
    }

    // A request that failed (in English); Missing: the server says that the address is not there (HTTP 404)
    sealed class NetFailure : Exception
    {
        public readonly bool Missing;
        public NetFailure(string why, bool missing = false) : base(why) { Missing = missing; }
    }

    // JSON as the channel writes it, read strictly, as the client of the system reads it: UTF-8 without a byte order mark, no
    // field twice in an object, no NaN or infinity, nothing after the value. Objects are Dictionary<string, object>, arrays
    // List<object>, whole numbers long, other numbers double (never a whole number of the channel), true and false bool.
    // Throws FormatException.
    static class Json
    {
        const int Depth = 32;
        static readonly Encoding Utf8 = new UTF8Encoding(false, true);
        static readonly Regex NumberText = new Regex("\\G-?(?:0|[1-9][0-9]*)(\\.[0-9]+)?([eE][+-]?[0-9]+)?");
        static readonly Regex Base64Text = new Regex("\\A(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{2}==|[A-Za-z0-9+/]{3}=)?\\z");

        public static object Parse(byte[] data)
        {
            string text;
            try
            {
                text = Utf8.GetString(data);
            }
            catch (DecoderFallbackException)
            {
                throw new FormatException("not UTF-8");
            }
            int at = 0;
            object value = Value(text, ref at, 0);
            Space(text, ref at);
            if (at != text.Length) throw new FormatException("something after the value");
            return value;
        }

        static void Space(string t, ref int at)
        {
            while (at < t.Length && (t[at] == ' ' || t[at] == '\t' || t[at] == '\n' || t[at] == '\r')) ++at;
        }

        static object Value(string t, ref int at, int depth)
        {
            if (depth > Depth) throw new FormatException("nested deeper than any file of the channel");
            Space(t, ref at);
            if (at >= t.Length) throw new FormatException("the text ends before its value");
            char c = t[at];
            if (c == '{')
            {
                var obj = new Dictionary<string, object>(StringComparer.Ordinal);
                ++at;
                Space(t, ref at);
                if (at < t.Length && t[at] == '}') { ++at; return obj; }
                while (true)
                {
                    Space(t, ref at);
                    if (at >= t.Length || t[at] != '"') throw new FormatException("the name of a field was expected");
                    string name = Text(t, ref at);
                    Space(t, ref at);
                    if (at >= t.Length || t[at] != ':') throw new FormatException("':' was expected");
                    ++at;
                    object v = Value(t, ref at, depth + 1);
                    if (obj.ContainsKey(name)) throw new FormatException("the field '" + name + "' twice");
                    obj[name] = v;
                    Space(t, ref at);
                    if (at < t.Length && t[at] == ',') { ++at; continue; }
                    if (at < t.Length && t[at] == '}') { ++at; return obj; }
                    throw new FormatException("',' or '}' was expected");
                }
            }
            if (c == '[')
            {
                var list = new List<object>();
                ++at;
                Space(t, ref at);
                if (at < t.Length && t[at] == ']') { ++at; return list; }
                while (true)
                {
                    list.Add(Value(t, ref at, depth + 1));
                    Space(t, ref at);
                    if (at < t.Length && t[at] == ',') { ++at; continue; }
                    if (at < t.Length && t[at] == ']') { ++at; return list; }
                    throw new FormatException("',' or ']' was expected");
                }
            }
            if (c == '"') return Text(t, ref at);
            foreach (string word in new[] { "true", "false", "null" })
                if (string.CompareOrdinal(t, at, word, 0, word.Length) == 0)
                {
                    at += word.Length;
                    return word == "null" ? null : (object)(word == "true");
                }
            Match m = NumberText.Match(t, at);
            if (!m.Success || m.Length == 0) throw new FormatException("not a value of JSON at character " + at);
            at += m.Length;
            long whole;
            if (!m.Groups[1].Success && !m.Groups[2].Success && long.TryParse(m.Value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out whole))
                return whole;
            return double.Parse(m.Value, NumberStyles.Float, CultureInfo.InvariantCulture);
        }

        static string Text(string t, ref int at)
        {
            ++at;
            var sb = new StringBuilder();
            while (true)
            {
                if (at >= t.Length) throw new FormatException("a text without its end");
                char c = t[at++];
                if (c == '"') return sb.ToString();
                if (c < ' ') throw new FormatException("a control character in a text");
                if (c != '\\') { sb.Append(c); continue; }
                if (at >= t.Length) throw new FormatException("a text without its end");
                char e = t[at++];
                switch (e)
                {
                    case '"': sb.Append('"'); break;
                    case '\\': sb.Append('\\'); break;
                    case '/': sb.Append('/'); break;
                    case 'b': sb.Append('\b'); break;
                    case 'f': sb.Append('\f'); break;
                    case 'n': sb.Append('\n'); break;
                    case 'r': sb.Append('\r'); break;
                    case 't': sb.Append('\t'); break;
                    case 'u':
                        int code;
                        if (at + 4 > t.Length ||
                            !int.TryParse(t.Substring(at, 4), NumberStyles.AllowHexSpecifier, CultureInfo.InvariantCulture, out code))
                            throw new FormatException("a \\u without its four hexadecimal digits");
                        sb.Append((char)code);
                        at += 4;
                        break;
                    default:
                        throw new FormatException("an escape that JSON does not have");
                }
            }
        }

        // obj, an object with exactly these fields (those of optional may be missing)
        public static Dictionary<string, object> Fields(object value, string what, string[] names, params string[] optional)
        {
            var obj = value as Dictionary<string, object>;
            if (obj == null) throw new FormatException(what + " is not an object");
            foreach (string k in obj.Keys)
                if (Array.IndexOf(names, k) < 0) throw new FormatException(what + " has a field that it may not have: " + k);
            foreach (string n in names)
                if (!obj.ContainsKey(n) && Array.IndexOf(optional, n) < 0) throw new FormatException(what + " lacks " + n);
            return obj;
        }

        public static bool Whole(object value, long low, long high)
        {
            return value is long && (long)value >= low && (long)value <= high;
        }

        // Base64 with its padding and nothing else (Convert.FromBase64String alone would skip spaces)
        public static byte[] Base64(object value)
        {
            var s = value as string;
            if (s == null || !Base64Text.IsMatch(s)) throw new FormatException("not base64");
            return Convert.FromBase64String(s);
        }

        // A text that can be shown: no control, format, separator other than the space, surrogate or unassigned character
        // (Python's str.isprintable(), which the client of the system uses)
        public static bool Printable(string s)
        {
            for (int i = 0; i < s.Length; ++i)
            {
                UnicodeCategory k = CharUnicodeInfo.GetUnicodeCategory(s[i]);
                if (char.IsHighSurrogate(s[i]) && i + 1 < s.Length && char.IsLowSurrogate(s[i + 1]))
                {
                    k = CharUnicodeInfo.GetUnicodeCategory(s, i);
                    ++i;
                }
                switch (k)
                {
                    case UnicodeCategory.Control:
                    case UnicodeCategory.Format:
                    case UnicodeCategory.Surrogate:
                    case UnicodeCategory.PrivateUse:
                    case UnicodeCategory.OtherNotAssigned:
                    case UnicodeCategory.LineSeparator:
                    case UnicodeCategory.ParagraphSeparator:
                        return false;
                    case UnicodeCategory.SpaceSeparator:
                        if (s[i] != ' ') return false;
                        break;
                }
            }
            return true;
        }
    }

    // The keys that may sign what a release publishes, the floor (the lowest release serial that may be installed) and the
    // release serials revoked: those of a policy that a root key signs, or the two keys written in this program
    sealed class Trust
    {
        public Dictionary<string, byte[]> Keys = new Dictionary<string, byte[]>(StringComparer.Ordinal); // by Release.KeyId
        public long Floor;
        public HashSet<long> Revoked = new HashSet<long>();
        public long Policy;  // the serial of the policy that gave them; 0: the keys written in this program

        public bool Withdrawn(long serial) { return serial < Floor || Revoked.Contains(serial); }
    }

    sealed class ReleaseFile
    {
        public string Name, Url, Sha256;
        public long Size;
    }

    // A release of the signed list
    sealed class ReleaseEntry
    {
        public string Version, Arch, Notes;
        public long Serial, MinSerial;
        public ReleaseFile File, Image;
        // (what a screen reader says of it in the list)
        public override string ToString() { return "LibreELEC Hades " + Version; }
    }

    static class Channel
    {
        public const string BaseUrl = "https://github.com/hadesdevls/LibreELEC-Hades/releases/latest/download/";
        public const string ReleasesPage = "https://github.com/hadesdevls/LibreELEC-Hades/releases";
        public const string Name = "stable", Arch = "Generic.x86_64";
        public const string PolicyName = "hades-policy.json", ReleasesName = "hades-releases.json";
        const string PolicyPrefix = "hades-update-policy-1\n", PolicyFormat = "hades-update-policy-1";
        const string PolicySignatureFormat = "hades-update-policy-signature-1";
        const string ReleasesPrefix = "hades-update-releases-1\n", ReleasesFormat = "hades-update-releases-1";
        const string ReleasesSignatureFormat = "hades-update-releases-signature-1";
        public const int PolicyMax = 64 * 1024, ReleasesMax = 256 * 1024, SignatureMax = 4096;
        const int ReleasesCount = 200, RevokedMax = 1000, MaxRedirects = 4;
        const long FileMax = 2L << 30, ImageMax = 4L << 30, SerialMax = 1L << 53;
        const string UserAgent = "LibreELEC-Hades-installer";
        static readonly Regex FileName = new Regex("\\A[A-Za-z0-9][A-Za-z0-9._-]{0,199}\\.tar\\z");
        static readonly Regex ImageName = new Regex("\\A[A-Za-z0-9][A-Za-z0-9._-]{0,199}\\.img\\.gz\\z");
        static readonly Regex Sha256Text = new Regex("\\A[0-9a-f]{64}\\z");
        static readonly string[] AssetHosts = { "github.com", "release-assets.githubusercontent.com", "objects.githubusercontent.com" };
        static readonly string[] SignatureFields = { "format", "key", "signature" };
        static readonly string[] PolicyFields = { "format", "serial", "issued", "root_keys", "release_keys", "floor", "revoked" };
        static readonly string[] PolicySignatureFields = { "format", "signatures" };
        static readonly string[] SignatureEntryFields = { "key", "signature" };
        static readonly string[] ReleasesFields = { "format", "channel", "serial", "issued", "releases" };
        static readonly string[] EntryFields = { "version", "serial", "min_serial", "arch", "notes", "file", "image" };
        static readonly string[] FileFields = { "name", "url", "size", "sha256" };

        // Root key 1 of LibreELEC Hades, kept off line, which signs only the policy that may change the release keys and
        // withdraw releases (packages/sysutils/hades-update-channel/roots/hades-root-1.pub, as the system has it)
        static readonly string[] PinnedRoots = { "oH07oeTu4PCafAxC1Z2rc3T6QYyeR1Zz4LcRn9U2EgY=" };

#if HADES_TESTS
        // (only in the program of the tests: the root key of the tests)
        public static byte[][] TestRoots;
#endif

        public static byte[][] RootKeys()
        {
#if HADES_TESTS
            if (TestRoots != null) return TestRoots;
#endif
            var keys = new byte[PinnedRoots.Length][];
            for (int i = 0; i < PinnedRoots.Length; ++i) keys[i] = Convert.FromBase64String(PinnedRoots[i]);
            return keys;
        }

        public static Dictionary<string, byte[]> KeyMap(byte[][] keys)
        {
            var map = new Dictionary<string, byte[]>(StringComparer.Ordinal);
            foreach (byte[] k in keys) map[Release.KeyId(k)] = k;
            return map;
        }

        // The keys written in this program (Release.PublisherKeys()), with no floor and nothing revoked
        public static Trust Pinned(byte[][] keys)
        {
            var t = new Trust();
            t.Keys = KeyMap(keys);
            return t;
        }

        static byte[] Prefixed(string prefix, byte[] data)
        {
            byte[] p = Encoding.ASCII.GetBytes(prefix);
            var all = new byte[p.Length + data.Length];
            Buffer.BlockCopy(p, 0, all, 0, p.Length);
            Buffer.BlockCopy(data, 0, all, p.Length, data.Length);
            return all;
        }

        static void Time(object value)
        {
            var s = value as string;
            DateTime unused;
            if (s == null || !DateTime.TryParseExact(s, "yyyy'-'MM'-'dd'T'HH':'mm':'ss'Z'", CultureInfo.InvariantCulture,
                                                     DateTimeStyles.AdjustToUniversal | DateTimeStyles.AssumeUniversal, out unused))
                throw new FormatException("a time that is not one");
        }

        public static bool HttpsUrl(object value)
        {
            var url = value as string;
            if (url == null || url.Length > 2048) return false;
            foreach (char c in url) if (c <= ' ' || char.IsWhiteSpace(c)) return false;
            Uri u;
            return Uri.TryCreate(url, UriKind.Absolute, out u) && u.Scheme == Uri.UriSchemeHttps && u.Host.Length > 0;
        }

        // A redirect is followed only to HTTPS, naming no user, on the host and port of current or to one of GitHub's hosts
        // of the files of a release on the HTTPS port
        public static bool RedirectAllowed(Uri current, Uri next)
        {
            if (next == null || !next.IsAbsoluteUri || next.Scheme != Uri.UriSchemeHttps || next.Host.Length == 0 ||
                next.AbsoluteUri.Length > 2048 || next.UserInfo.Length > 0)
                return false;
            string host = next.Host.ToLowerInvariant();
            return (host == current.Host.ToLowerInvariant() && next.Port == current.Port) ||
                   (Array.IndexOf(AssetHosts, host) >= 0 && next.Port == 443);
        }

        // An address as it may be shown or logged: without who, what it asks (GitHub's addresses of the files carry a token
        // there) or where in the page
        public static string Shown(string url)
        {
            Uri u;
            if (url == null || !Uri.TryCreate(url, UriKind.Absolute, out u)) return "(an address that cannot be read)";
            return u.GetComponents(UriComponents.SchemeAndServer | UriComponents.Path, UriFormat.UriEscaped);
        }

        // Throws Untrusted unless signature (a signature file of signatureFormat) holds for prefix + data by one of keys
        static void VerifyOne(byte[] data, byte[] signature, Dictionary<string, byte[]> keys, string prefix, string signatureFormat,
                              int limit, string what)
        {
            if (data.Length > limit || signature.Length > SignatureMax)
                throw new Untrusted("a " + what + " or a signature larger than any that the channel sends");
            string name;
            byte[] value;
            try
            {
                var sig = Json.Parse(signature) as Dictionary<string, object>;
                object format;
                if (sig == null || !sig.TryGetValue("format", out format) || !(format is string) || (string)format != signatureFormat)
                    throw new FormatException("format");
                Json.Fields(sig, "the signature file", SignatureFields);
                name = sig["key"] as string;
                value = Json.Base64(sig["signature"]);
                if (name == null || value.Length != 64) throw new FormatException("fields");
            }
            catch (FormatException e)
            {
                throw new Untrusted("the signature file is not one: " + e.Message, Found.NotASignature);
            }
            byte[] raw;
            if (!keys.TryGetValue(name, out raw))
                throw new Untrusted("signed by key '" + name + "', which is not one of LibreELEC Hades", Found.OtherKey);
            if (!Ed25519.Verify(raw, Prefixed(prefix, data), value))
                throw new Untrusted("the signature does not match the " + what, Found.Changed);
        }

        static Dictionary<string, byte[]> KeyList(object value, int low, int high, string what)
        {
            var list = value as List<object>;
            if (list == null || list.Count < low || list.Count > high) throw new FormatException(what + ": from " + low + " to " + high + " keys");
            var keys = new Dictionary<string, byte[]>(StringComparer.Ordinal);
            foreach (object text in list)
            {
                var s = text as string;
                if (s == null || s.Length != 44) throw new FormatException(what + ": not an Ed25519 key");
                byte[] raw = Json.Base64(s);
                if (raw.Length != 32) throw new FormatException(what + ": not an Ed25519 key");
                string id = Release.KeyId(raw);
                if (keys.ContainsKey(id)) throw new FormatException(what + ": a key twice");
                keys[id] = raw;
            }
            return keys;
        }

        // The Trust of a policy, and its own root keys. Throws Untrusted.
        static Trust ParsePolicy(byte[] data, out Dictionary<string, byte[]> roots)
        {
            if (data.Length > PolicyMax) throw new Untrusted("a policy larger than any that the channel sends");
            try
            {
                var p = Json.Parse(data) as Dictionary<string, object>;
                object format;
                if (p == null || !p.TryGetValue("format", out format) || !(format is string) || (string)format != PolicyFormat)
                    throw new FormatException("not a policy of this format");
                Json.Fields(p, "the policy", PolicyFields);
                if (!Json.Whole(p["serial"], 1, SerialMax)) throw new FormatException("serial");
                Time(p["issued"]);
                roots = KeyList(p["root_keys"], 1, 4, "root_keys");
                Dictionary<string, byte[]> keys = KeyList(p["release_keys"], 1, 8, "release_keys");
                foreach (string id in roots.Keys)
                    if (keys.ContainsKey(id)) throw new FormatException("a key that is a root key and a release key");
                if (!Json.Whole(p["floor"], 0, SerialMax)) throw new FormatException("floor");
                var revoked = p["revoked"] as List<object>;
                if (revoked == null || revoked.Count > RevokedMax) throw new FormatException("revoked");
                var t = new Trust();
                foreach (object s in revoked)
                    if (!Json.Whole(s, 1, SerialMax) || !t.Revoked.Add((long)s)) throw new FormatException("revoked");
                t.Keys = keys;
                t.Floor = (long)p["floor"];
                t.Policy = (long)p["serial"];
                return t;
            }
            catch (FormatException e)
            {
                throw new Untrusted("the policy is not a valid one: " + e.Message);
            }
        }

        // The key ids of those of keys that sign data in the signature file of a policy
        static HashSet<string> PolicySigners(byte[] data, byte[] signature, Dictionary<string, byte[]> keys)
        {
            if (data.Length > PolicyMax || signature.Length > SignatureMax)
                throw new Untrusted("a policy or a signature file larger than any that the channel sends");
            var pairs = new Dictionary<string, byte[]>(StringComparer.Ordinal);
            try
            {
                var s = Json.Parse(signature) as Dictionary<string, object>;
                object format;
                if (s == null || !s.TryGetValue("format", out format) || !(format is string) || (string)format != PolicySignatureFormat)
                    throw new FormatException("format");
                Json.Fields(s, "the signature file", PolicySignatureFields);
                var listed = s["signatures"] as List<object>;
                if (listed == null || listed.Count < 1 || listed.Count > 8) throw new FormatException("from 1 to 8 signatures");
                foreach (object e in listed)
                {
                    Dictionary<string, object> one = Json.Fields(e, "a signature", SignatureEntryFields);
                    var key = one["key"] as string;
                    byte[] value = Json.Base64(one["signature"]);
                    if (key == null || value.Length != 64 || pairs.ContainsKey(key)) throw new FormatException("a signature");
                    pairs[key] = value;
                }
            }
            catch (FormatException e)
            {
                throw new Untrusted("the signature file of the policy is not one: " + e.Message, Found.NotASignature);
            }
            var signers = new HashSet<string>(StringComparer.Ordinal);
            byte[] signed = Prefixed(PolicyPrefix, data);
            foreach (var pair in pairs)
            {
                byte[] raw;
                if (keys.TryGetValue(pair.Key, out raw) && Ed25519.Verify(raw, signed, pair.Value)) signers.Add(pair.Key);
            }
            return signers;
        }

        // The Trust of a policy signed by one of roots (the root keys written in this program) and by one of its own root
        // keys. Throws Untrusted. (This program keeps nothing between runs: it starts from the root keys written in it each time.)
        public static Trust AcceptPolicy(byte[] data, byte[] signature, Dictionary<string, byte[]> roots)
        {
            if (PolicySigners(data, signature, roots).Count == 0)
                throw new Untrusted("the policy is not signed by a root key of LibreELEC Hades", Found.OtherKey);
            Dictionary<string, byte[]> own;
            Trust t = ParsePolicy(data, out own);
            if (PolicySigners(data, signature, own).Count == 0)
                throw new Untrusted("the policy is not signed by one of its own root keys", Found.OtherKey);
            return t;
        }

        static ReleaseFile CheckFile(object value, Regex name, long limit, string what)
        {
            Dictionary<string, object> f = Json.Fields(value, what, FileFields);
            var r = new ReleaseFile();
            r.Name = f["name"] as string;
            if (r.Name == null || !name.IsMatch(r.Name)) throw new FormatException(what + ": name");
            if (!HttpsUrl(f["url"])) throw new FormatException(what + ": address");
            r.Url = (string)f["url"];
            if (!Json.Whole(f["size"], 1, limit)) throw new FormatException(what + ": size");
            r.Size = (long)f["size"];
            r.Sha256 = f["sha256"] as string;
            if (r.Sha256 == null || !Sha256Text.IsMatch(r.Sha256)) throw new FormatException(what + ": SHA-256");
            return r;
        }

        // The releases of a signed list (its signature has been checked). Throws Untrusted.
        public static List<ReleaseEntry> ParseReleases(byte[] data)
        {
            if (data.Length > ReleasesMax) throw new Untrusted("a list of releases larger than any that the channel sends");
            var all = new List<ReleaseEntry>();
            try
            {
                var c = Json.Parse(data) as Dictionary<string, object>;
                object format;
                if (c == null || !c.TryGetValue("format", out format) || !(format is string) || (string)format != ReleasesFormat)
                    throw new FormatException("not a list of releases of this format");
                Json.Fields(c, "the list of releases", ReleasesFields);
                if (!(c["channel"] is string) || (string)c["channel"] != Name)
                    throw new FormatException("for another channel than '" + Name + "'");
                if (!Json.Whole(c["serial"], 1, SerialMax)) throw new FormatException("serial");
                Time(c["issued"]);
                var listed = c["releases"] as List<object>;
                if (listed == null || listed.Count < 1 || listed.Count > ReleasesCount)
                    throw new FormatException("from 1 to " + ReleasesCount + " releases");
                var seen = new HashSet<string>(StringComparer.Ordinal);
                var names = new HashSet<string>(StringComparer.Ordinal);
                foreach (object one in listed)
                {
                    Dictionary<string, object> r = Json.Fields(one, "a release of the list", EntryFields, "notes");
                    var e = new ReleaseEntry();
                    e.Version = r["version"] as string;
                    e.Arch = r["arch"] as string;
                    if (e.Version == null || e.Version.Length == 0 || e.Version.Length > 64 || !Json.Printable(e.Version))
                        throw new FormatException("version");
                    if (e.Arch == null || e.Arch.Length == 0 || e.Arch.Length > 64 || !Json.Printable(e.Arch))
                        throw new FormatException("arch of " + e.Version);
                    if (!Json.Whole(r["serial"], 1, SerialMax)) throw new FormatException("serial of " + e.Version);
                    e.Serial = (long)r["serial"];
                    if (!Json.Whole(r["min_serial"], 1, e.Serial))
                        throw new FormatException("min_serial of " + e.Version + " (a whole number, at most the serial of the release)");
                    e.MinSerial = (long)r["min_serial"];
                    if (r.ContainsKey("notes"))
                    {
                        if (!HttpsUrl(r["notes"])) throw new FormatException("notes of " + e.Version);
                        e.Notes = (string)r["notes"];
                    }
                    e.File = CheckFile(r["file"], FileName, FileMax, "the file of " + e.Version);
                    e.Image = CheckFile(r["image"], ImageName, ImageMax, "the image of " + e.Version);
                    if (!seen.Add(e.Serial.ToString(CultureInfo.InvariantCulture) + "\n" + e.Arch) || !names.Add(e.File.Name) || !names.Add(e.Image.Name))
                        throw new FormatException("release " + e.Version + " twice");
                    all.Add(e);
                }
            }
            catch (FormatException e)
            {
                throw new Untrusted("the list of releases is not a valid one: " + e.Message);
            }
            return all;
        }

        // The releases of the list that may be installed (of this arch, not withdrawn by the policy), newest first
        public static List<ReleaseEntry> Choices(List<ReleaseEntry> all, Trust trust)
        {
            var ok = all.FindAll(delegate(ReleaseEntry r) { return r.Arch == Arch && !trust.Withdrawn(r.Serial); });
            ok.Sort(delegate(ReleaseEntry a, ReleaseEntry b) { return b.Serial.CompareTo(a.Serial); });
            return ok;
        }

        // ---------------------------------------------------------------------------------------- next to an image

        static byte[] ReadAtMost(string path, int max)
        {
            using (var f = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                if (f.Length > max) return null;
                var b = new byte[f.Length];
                int at = 0, read;
                while (at < b.Length && (read = f.Read(b, at, b.Length - at)) > 0) at += read;
                return at == b.Length ? b : null;
            }
        }

        // The trust for the files in dir: that of the policy next to them (hades-policy.json and its .sig, which "Download a
        // release..." keeps) when a root key signs it, else the keys written in this program. note: what was used, or why a
        // policy there was not taken (then nothing next to it is trusted more than the keys written in this program).
        static Trust LocalTrust(string dir, byte[][] keys, out string note)
        {
            note = "";
            string data = Path.Combine(dir, PolicyName), sig = data + ".sig";
            try
            {
                if (!File.Exists(data) || !File.Exists(sig)) return Pinned(keys);
                byte[] d = ReadAtMost(data, PolicyMax), s = ReadAtMost(sig, SignatureMax);
                if (d == null || s == null) throw new Untrusted(PolicyName + " or its signature is larger than any that the channel sends");
                Trust t = AcceptPolicy(d, s, KeyMap(RootKeys()));
                note = "policy " + t.Policy + " of the root keys, next to it";
                return t;
            }
            catch (Exception e)
            {
                if (!(e is Untrusted) && !(e is IOException) && !(e is UnauthorizedAccessException)) throw;
                note = "the policy next to it was not taken: " + e.Message;
                return Pinned(keys);
            }
        }

        // The trust for an image (Release.Check), worked out once for all that vouches for it: that of the policy next to it when a
        // root key signs it (LocalTrust), else the keys written in this program. Never throws.
        public static Trust TrustNextTo(string imagePath, byte[][] keys, out string note)
        {
            try { return LocalTrust(Path.GetDirectoryName(Path.GetFullPath(imagePath)), keys, out note); }
            catch (Exception e)
            {
                note = "the policy next to it was not taken: " + e.Message;
                return Pinned(keys);
            }
        }

        // The keys of a trust in a fixed order: those of keys (written in this program) that it keeps, in their order, and then
        // the others by their identifier. With no policy, keys as they are.
        public static byte[][] KeysOf(Trust trust, byte[][] keys)
        {
            var list = new List<byte[]>();
            var taken = new HashSet<string>(StringComparer.Ordinal);
            foreach (byte[] k in keys)
            {
                string id = Release.KeyId(k);
                if (trust.Keys.ContainsKey(id) && taken.Add(id)) list.Add(trust.Keys[id]);
            }
            var rest = new List<string>();
            foreach (string id in trust.Keys.Keys) if (!taken.Contains(id)) rest.Add(id);
            rest.Sort(StringComparer.Ordinal);
            foreach (string id in rest) list.Add(trust.Keys[id]);
            return list.ToArray();
        }

        // Whether there is a signed list of releases next to the image (so that its SHA-256 has to be worked out)
        public static bool Present(string dir)
        {
            return File.Exists(Path.Combine(dir, ReleasesName + ".sig"));
        }

        // The image against the signed list of releases next to it (hades-releases.json and its .sig, which "Download a
        // release..." keeps there), with the keys of trust (TrustNextTo; note: what it says of it): null when there is no such
        // list there. A list that names the image (its SHA-256 and its size) verifies it, unless the policy has withdrawn that
        // release. Never throws.
        public static OriginCheck CheckCatalog(string imagePath, string imageHash, Trust trust, string note)
        {
            OriginCheck c;
            try
            {
                string dir = Path.GetDirectoryName(Path.GetFullPath(imagePath));
                string dataPath = Path.Combine(dir, ReleasesName), sigPath = dataPath + ".sig";
                if (!File.Exists(sigPath)) return null;
                c = CheckCatalogIn(imagePath, imageHash, trust, note, dataPath, sigPath);
            }
            catch (Untrusted e)
            {
                c = OriginCheck.Of(Origin.NoMatch, e.What, ReleasesName + ": " + e.Message);
            }
            catch (Exception e)
            {
                c = OriginCheck.Of(Origin.NoMatch, Found.Unreadable, "the signed list of releases could not be read: " + e.Message);
            }
            c.Catalog = true;
            return c;
        }

        static OriginCheck CheckCatalogIn(string imagePath, string imageHash, Trust trust, string note, string dataPath, string sigPath)
        {
            if (!File.Exists(dataPath))
                return OriginCheck.Of(Origin.NotSigned, Found.NoList, "there is " + ReleasesName + ".sig but no " + ReleasesName + " next to the image");
            note = note.Length > 0 ? " (" + note + ")" : "";
            byte[] data = ReadAtMost(dataPath, ReleasesMax), sig = ReadAtMost(sigPath, SignatureMax);
            if (data == null || sig == null) throw new Untrusted("larger than any list of releases that the channel sends");
            VerifyOne(data, sig, trust.Keys, ReleasesPrefix, ReleasesSignatureFormat, ReleasesMax, "list of releases");
            if (imageHash == null) return OriginCheck.Of(Origin.NotSigned, Found.NotHashed, "the SHA-256 of the image was not worked out");
            long size = new FileInfo(imagePath).Length;
            string name = Path.GetFileName(imagePath);
            ReleaseEntry named = null;
            foreach (ReleaseEntry r in ParseReleases(data))
            {
                if (r.Arch != Arch) continue;
                if (r.Image.Sha256 == imageHash && r.Image.Size == size)
                {
                    OriginCheck c;
                    if (trust.Withdrawn(r.Serial))
                        c = OriginCheck.Of(Origin.NoMatch, Found.Withdrawn, "the signed " + ReleasesName + " lists the image as " + r.Image.Name +
                                           " of " + r.Version + ", which the policy has withdrawn" + note);
                    else
                    {
                        c = OriginCheck.Of(Origin.Verified, Found.Listed, "the signed " + ReleasesName + " lists the image as " + r.Image.Name +
                                           " of " + r.Version + note);
                        c.Line = r.Image.Name;
                    }
                    c.Version = r.Version;
                    return c;
                }
                if (string.Equals(r.Image.Name, name, StringComparison.OrdinalIgnoreCase)) named = r;
            }
            if (named != null)
                return OriginCheck.Of(Origin.NoMatch, Found.OtherHash, "the signed " + ReleasesName + " gives " + name + " another SHA-256 or size (" +
                                      named.Image.Sha256.Substring(0, 16) + "..., " + named.Image.Size + " bytes): the image changed after it was signed");
            return OriginCheck.Of(Origin.NotSigned, Found.NotListed, "the signed " + ReleasesName + " next to the image does not list it" + note);
        }

        // ---------------------------------------------------------------------------------------- the network

        // One answer of the server: its body, whether it starts at the byte asked for, and how to drop it without reading the
        // rest (closing the body of an answer that was not read to its end would read the rest first)
        public sealed class Answer : IDisposable
        {
            public Stream Body;
            public bool Ranged;
            public Action Abort;

            public void Dispose()
            {
                // (an answer that is dropped may complain of it: there is nothing more to do with it either way)
                try { if (Abort != null) Abort(); }
                catch (WebException) { }
                catch (InvalidOperationException) { }
                try { if (Body != null) Body.Dispose(); }
                catch (WebException) { }
                catch (IOException) { }
            }
        }

        // What answers a GET of url from byte from (0: the whole of it): Open, or what the tests serve
        public delegate Answer Opener(string url, long from);

        static bool tls;

        // A GET of url over HTTPS with TLS 1.2, a fixed user agent and nothing else of this PC, not from any cache, and redirects
        // only as RedirectAllowed() says. The proxy is the one that Windows is set to use, as for any program. Throws NetFailure.
        public static Answer Open(string url, long from)
        {
            if (!HttpsUrl(url)) throw new NetFailure("not an HTTPS address: " + Shown(url));
            if (!tls)
            {
                // (a program built for .NET Framework 4 offers only TLS 1.0 unless told: GitHub needs 1.2 or newer)
                ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
                tls = true;
            }
            var at = new Uri(url);
            for (int hop = 0; ; ++hop)
            {
                var request = (HttpWebRequest)WebRequest.Create(at);
                request.AllowAutoRedirect = false;
                request.UserAgent = UserAgent;
                request.Timeout = request.ReadWriteTimeout = 60000;
                request.CachePolicy = new RequestCachePolicy(RequestCacheLevel.NoCacheNoStore);
                request.AutomaticDecompression = DecompressionMethods.None;
                if (from > 0) request.AddRange(from);
                HttpWebResponse response;
                try
                {
                    response = (HttpWebResponse)request.GetResponse();
                }
                catch (WebException e)
                {
                    var r = e.Response as HttpWebResponse;
                    if (r == null) throw new NetFailure(Shown(at.AbsoluteUri) + ": " + e.Message);
                    int code = (int)r.StatusCode;
                    r.Close();
                    throw new NetFailure(Shown(at.AbsoluteUri) + ": HTTP " + code, code == 404);
                }
                int status = (int)response.StatusCode;
                if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308)
                {
                    string location = response.Headers[HttpResponseHeader.Location];
                    response.Close();
                    Uri next = null;
                    if (hop >= MaxRedirects) throw new NetFailure(Shown(url) + ": more than " + MaxRedirects + " redirects");
                    if (location == null || !Uri.TryCreate(at, location, out next) || !RedirectAllowed(at, next))
                        throw new NetFailure("a redirect that is not followed: from " + Shown(at.AbsoluteUri) + " to " +
                                             Shown(next != null ? next.AbsoluteUri : location));
                    at = next;
                    continue;
                }
                if (status < 200 || status > 299)
                {
                    request.Abort();
                    response.Close();
                    throw new NetFailure(Shown(at.AbsoluteUri) + ": HTTP " + status);
                }
                HttpWebRequest held = request;
                var a = new Answer();
                a.Body = response.GetResponseStream();
                a.Ranged = from == 0 || status == 206;
                a.Abort = delegate { held.Abort(); };
                return a;
            }
        }

        // The bytes at url, at most limit of them. Throws NetFailure or Untrusted.
        public static byte[] Fetch(Opener open, string url, int limit)
        {
            using (Answer a = open(url, 0))
            {
                var data = new MemoryStream();
                var buffer = new byte[65536];
                while (data.Length <= limit)
                {
                    int n = Receive(a, url, buffer, (int)Math.Min(buffer.Length, limit + 1 - data.Length));
                    if (n <= 0) break;
                    data.Write(buffer, 0, n);
                }
                if (data.Length > limit) throw new Untrusted(Shown(url) + ": more than the " + limit + " bytes that it may have");
                return data.ToArray();
            }
        }

        // What the channel offers
        public sealed class Offer
        {
            public Trust Trust;
            public string TrustNote = "";
            public List<ReleaseEntry> Releases = new List<ReleaseEntry>(); // those that may be installed, newest first
            public int Withdrawn;          // releases of the list that the policy withdrew, which are not offered
            public bool NoList;            // the channel publishes no list of releases (before 2.0): nothing to offer here
            // what vouches for the image, to be kept next to it: the signed list of releases and the policy that gave the keys
            public List<KeyValuePair<string, byte[]>> Keep = new List<KeyValuePair<string, byte[]>>();
        }

        // How long Ask waits before it asks once more for a pair of which only one half was there (the tests: 0)
        internal static int PairPause = 3000;

        // A file of the channel and its signature (url and url + ".sig"): both, or null when the server says of both that they are
        // not there (a channel of before the policy, or before the list). One without the other is a channel that is being
        // published (the files of a release go up one after another), or was published wrong: it is asked for once more after a
        // moment, and then nothing is offered (Incomplete). It never counts as a pair that is not published, which would drop
        // what the policy says.
        static byte[][] Pair(Opener open, string url, int max, bool policy)
        {
            for (int attempt = 0; ; ++attempt)
            {
                byte[] data = Half(open, url, max), sig = Half(open, url + ".sig", SignatureMax);
                if ((data == null) == (sig == null)) return data == null ? null : new[] { data, sig };
                string why = Shown(url) + (data == null ? " is not there, and its signature is" : " is there, and its signature is not");
                if (attempt > 0) throw new Incomplete(why, policy);
                Log.Line("download: " + why + ": asked again in a moment");
                Thread.Sleep(PairPause);
            }
        }

        // The bytes at url, or null when the server says that it is not there (HTTP 404)
        static byte[] Half(Opener open, string url, int max)
        {
            try { return Fetch(open, url, max); }
            catch (NetFailure e)
            {
                if (!e.Missing) throw;
                return null;
            }
        }

        // What the channel at baseUrl offers: its policy when one is published and one of roots signs it, else the keys
        // written in this program (pinned); and its signed list of releases. A policy or list that is there and does not
        // hold stops everything (Untrusted), and so does one that is there without its signature or the other way round
        // (Incomplete). Throws NetFailure, Untrusted or Incomplete.
        public static Offer Ask(Opener open, string baseUrl, Dictionary<string, byte[]> roots, byte[][] pinned)
        {
            var o = new Offer();
            byte[][] policyPair = Pair(open, baseUrl + PolicyName, PolicyMax, true);
            byte[] policy = policyPair != null ? policyPair[0] : null, policySig = policyPair != null ? policyPair[1] : null;
            if (policy != null)
            {
                o.Trust = AcceptPolicy(policy, policySig, roots);
                o.TrustNote = "policy " + o.Trust.Policy + " of the root keys: " + o.Trust.Keys.Count + " keys, floor " + o.Trust.Floor + ", " +
                              o.Trust.Revoked.Count + " releases revoked";
            }
            else
            {
                o.Trust = Pinned(pinned);
                o.TrustNote = "no policy of the root keys published yet: the keys written in this program";
            }
            byte[][] listPair = Pair(open, baseUrl + ReleasesName, ReleasesMax, false);
            if (listPair == null)
            {
                o.NoList = true;
                return o;
            }
            byte[] list = listPair[0], listSig = listPair[1];
            VerifyOne(list, listSig, o.Trust.Keys, ReleasesPrefix, ReleasesSignatureFormat, ReleasesMax, "list of releases");
            List<ReleaseEntry> all = ParseReleases(list);
            o.Releases = Choices(all, o.Trust);
            o.Withdrawn = all.FindAll(delegate(ReleaseEntry r) { return r.Arch == Arch; }).Count - o.Releases.Count;
            o.Keep.Add(new KeyValuePair<string, byte[]>(ReleasesName, list));
            o.Keep.Add(new KeyValuePair<string, byte[]>(ReleasesName + ".sig", listSig));
            if (policy != null)
            {
                o.Keep.Add(new KeyValuePair<string, byte[]>(PolicyName, policy));
                o.Keep.Add(new KeyValuePair<string, byte[]>(PolicyName + ".sig", policySig));
            }
            return o;
        }

        // Waits seconds, unless cancelled first (then OperationCanceledException)
        static void Pause(int seconds, Func<bool> cancelled)
        {
            for (int i = 0; i < seconds * 5; ++i)
            {
                if (cancelled != null && cancelled()) throw new OperationCanceledException();
                Thread.Sleep(200);
            }
        }

        // The file f into dest, only when it has the size and SHA-256 of the signed list: it comes into dest + ".part" (a part
        // left earlier, no larger than the file, is continued with a Range), is written to the drive, read back and checked,
        // and only then renamed to dest. A connection that is lost is tried again from where it stopped, up to tries requests;
        // a file made of pieces that does not match is downloaded once more from its first byte. progress(stage, done, total):
        // Engine.Checking while it is read back. Throws NetFailure, Untrusted, OperationCanceledException (the part is left:
        // the caller removes it) or an error of the file. The part is only ever a plain file with one name in the folder of
        // dest, which stays open meanwhile (OwnFolder): a part of that name that is a link, a junction or a second name of
        // another file is neither written nor removed (NotPlainFile), and the part is written, renamed and removed through its
        // own handle, never by its name again: this program runs as administrator, in a folder that the person can write.
        public static void DownloadFile(Opener open, ReleaseFile f, string dest, Engine.Progress progress, Func<bool> cancelled,
                                        int tries = 5, Action<int, Func<bool>> wait = null)
        {
            string name = Path.GetFileName(dest), part = name + ".part";
            bool wholeAgain = false;
            if (wait == null) wait = Pause;
            var buffer = new byte[1 << 20];
            using (var folder = new OwnFolder(Path.GetDirectoryName(Path.GetFullPath(dest))))
            {
                for (int attempt = 0; attempt < tries; ++attempt)
                {
                    FileStream file = folder.Existing(part, true);
                    try
                    {
                        if (file != null && (file.Length > f.Size || wholeAgain))
                        {
                            OwnFolder.Remove(file);
                            file.Dispose();
                            file = null;
                        }
                        wholeAgain = false;
                        long have = file != null ? file.Length : 0;
                        if (have < f.Size)
                        {
                            try
                            {
                                using (Answer a = open(f.Url, have))
                                {
                                    if (!a.Ranged) have = 0;
                                    if (file == null) file = folder.Make(part);
                                    file.SetLength(have);
                                    file.Seek(have, SeekOrigin.Begin);
                                    while (have < f.Size)
                                    {
                                        if (cancelled != null && cancelled()) throw new OperationCanceledException();
                                        int n = Receive(a, f.Url, buffer, (int)Math.Min(buffer.Length, f.Size - have));
                                        if (n <= 0) break;
                                        file.Write(buffer, 0, n);
                                        have += n;
                                        if (progress != null) progress(Downloading, have, f.Size);
                                    }
                                    file.Flush(true);
                                    if (have == f.Size && Receive(a, f.Url, buffer, 1) > 0)
                                    {
                                        OwnFolder.Remove(file);
                                        throw new Untrusted(Shown(f.Url) + ": more than the " + f.Size + " bytes of the list");
                                    }
                                }
                            }
                            catch (NetFailure e)
                            {
                                // (a connection that is lost, or a server that does not answer: again, a little later. An error of
                                // the file on the drive is no NetFailure, and is not tried again.)
                                if (e.Missing || attempt + 1 >= tries) throw;
                                wait(Math.Min(30, 1 << attempt), cancelled);
                                continue;
                            }
                            if (have < f.Size)
                            {
                                if (attempt + 1 < tries) continue;
                                throw new NetFailure(Shown(f.Url) + ": the connection ended " + (f.Size - have) + " bytes before the end");
                            }
                        }
                        // (what is checked is the file that was written: the one open)
                        if (file == null) break;
                        string got = Engine.FileHash(file, progress, cancelled);
                        if (file.Length == f.Size && got == f.Sha256)
                        {
                            folder.Rename(file, name, false);
                            return;
                        }
                        wholeAgain = true;
                    }
                    finally
                    {
                        if (file != null) file.Dispose();
                    }
                }
                folder.RemoveFile(part);
            }
            throw new Untrusted(Shown(f.Url) + ": what came is not the file of the signed list (its SHA-256 differs)");
        }

        // The files that vouch for a download (Offer.Keep), next to it in folder: each written whole and renamed over what has its
        // name, never through a link of that name (OwnFolder.WriteWhole)
        public static void KeepNextTo(string folder, List<KeyValuePair<string, byte[]>> keep)
        {
            using (var own = new OwnFolder(folder))
                foreach (var k in keep) own.WriteWhole(k.Key, k.Value);
        }

        // The part of a download that a window leaves (path): it goes where it is a plain file of its folder; NotPlainFile
        // where it is not (and it is left as it is)
        public static void RemovePart(string path)
        {
            using (var own = new OwnFolder(Path.GetDirectoryName(Path.GetFullPath(path))))
                own.RemoveFile(Path.GetFileName(path));
        }

        public const string Downloading = "downloading"; // the stage of DownloadFile's progress while it receives (Engine.Checking after)

        // At most count bytes of the body of an answer; what the connection throws is a NetFailure
        static int Receive(Answer a, string url, byte[] buffer, int count)
        {
            try
            {
                return a.Body.Read(buffer, 0, count);
            }
            catch (Exception e)
            {
                if (!(e is IOException) && !(e is WebException) && !(e is ObjectDisposedException)) throw;
                throw new NetFailure(Shown(url) + ": " + e.Message);
            }
        }

        // The folder of the downloads of the user (it can have been moved), else Documents
        public static string DownloadsFolder()
        {
            IntPtr path;
            var downloads = new Guid("374DE290-123F-4565-9164-39C4925E467B");
            if (SHGetKnownFolderPath(ref downloads, 0, IntPtr.Zero, out path) == 0)
            {
                try
                {
                    string s = Marshal.PtrToStringUni(path);
                    if (!string.IsNullOrEmpty(s) && Directory.Exists(s)) return s;
                }
                finally
                {
                    Marshal.FreeCoTaskMem(path);
                }
            }
            return Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments);
        }

        [DllImport("shell32.dll")]
        static extern int SHGetKnownFolderPath(ref Guid id, uint flags, IntPtr token, out IntPtr path);
    }

    // "Download...": the releases that the channel offers (asked for when the window opens), the folder to keep
    // the image in, and the download with its progress. It ends with OK and ImagePath when the image is there, whole, with
    // the signed list of releases (and the policy that gave the keys) next to it, so that Release.Check verifies it. "Download and
    // install" (atOnce) is the same window with its buttons pressed: the newest release that is offered is downloaded as soon as it is
    // known, into the folder of the downloads, until the person stops it; what fails is said here, with the button that goes on from there.
    sealed class DownloadForm : Sheet
    {
        readonly Say say = new Say();
        readonly ListBox list = new ListBox();
        readonly Callout note = new Callout();
        readonly LinkLabel page = new LinkLabel();
        readonly Box place = new Box();
        readonly Say folderLabel = new Say(), folderPath = new Say();
        readonly PillButton folderButton = new PillButton();
        readonly SlimBar bar = new SlimBar();
        readonly Say status = new Say();
        readonly PillButton go = new PillButton(), cancel = new PillButton();
        readonly Channel.Opener open;
        readonly string baseUrl;
        Channel.Offer offer;      // what the channel offers, once asked
        string folder;
        BackgroundWorker work;    // asking or downloading
        bool asked, downloading;
        readonly bool atOnce;     // the newest release is downloaded as soon as the channel says which it is
        volatile bool stop;       // Cancel was clicked during a download
        bool closeAfterStop;      // ... or the window was closed
        Channel.Answer current;   // the answer that the download reads now, dropped at once when it is stopped
        string part;              // the part of the download (dest + ".part"), removed when the window goes without the image
        public string ImagePath;  // the image, when the window ends with OK
        public string Have;       // the image that the program has already, to say which release it is; null: none
        readonly Countdown pace = new Countdown();

        public DownloadForm(bool atOnce) : this(Channel.Open, Channel.BaseUrl, null, atOnce) { }

        // open, baseUrl: where the channel is (the tests serve one of their own); folder: where the image goes (null: the
        // folder of the downloads)
        public DownloadForm(Channel.Opener open, string baseUrl, string folder, bool atOnce = false) : base(L.T("Download LibreELEC Hades"), 640)
        {
            this.atOnce = atOnce;
            this.open = open;
            this.baseUrl = baseUrl;
            this.folder = folder ?? Channel.DownloadsFolder();
            int y = HeadFoot, w = Ui.S(Inner), x = Ui.S(Edge);
            say.SetBounds(x, y, w, Ui.S(46));
            say.ForeColor = Ui.Soft;
            y += Ui.S(46 + 10);
            list.SetBounds(x, y, w, Ui.S(60 * 3 - 8));
            list.DrawMode = DrawMode.OwnerDrawFixed;
            list.IntegralHeight = false;
            list.BorderStyle = BorderStyle.None;
            list.BackColor = Ui.Surface;
            list.ForeColor = Ui.Text;
            list.ItemHeight = Ui.S(60);
            list.DrawItem += DrawRelease;
            list.SelectedIndexChanged += delegate { Chosen(); };
            list.HandleCreated += delegate { Ui.DarkScroll(list); };
            y = list.Bottom + Ui.S(10);
            note.SetBounds(x, y, w, Ui.S(62));
            note.BackColor = Ui.Surface2;
            note.ForeColor = Ui.Soft;
            note.Font = Ui.F(15f);
            note.Padding = new Padding(Ui.S(16), Ui.S(9), Ui.S(12), Ui.S(8));
            page.SetBounds(x, y, w, Ui.S(24));
            Ui.Link(page);
            page.LinkClicked += delegate { OpenPage(); };
            y += Ui.S(62 + 10);
            place.SetBounds(x, y, w, Ui.S(72));
            place.Radius = 20;
            place.Outlined = Ui.Contrast;
            place.BackColor = Ui.Surface2;
            Mirror.Put(folderLabel, Ui.S(16), Ui.S(11), Ui.S(Inner - 180), Ui.S(24));
            folderLabel.Font = Ui.F(15f);
            folderLabel.ForeColor = Ui.Faint;
            Mirror.Put(folderPath, Ui.S(16), Ui.S(36), Ui.S(Inner - 180), Ui.S(24));
            folderPath.ForeColor = Ui.Text;
            folderButton.Font = Ui.F(16f, "medium");
            folderButton.Outline = true;
            folderButton.Click += delegate { ChooseFolder(); };
            place.Controls.AddRange(new Control[] { folderLabel, folderPath, folderButton });
            y = place.Bottom + Ui.S(14);
            bar.SetBounds(x, y, w, Ui.S(12));
            status.SetBounds(x, y + Ui.S(16), w, Ui.S(44));
            status.Font = Ui.F(15f);
            y = status.Bottom + Ui.S(8);
            go.Click += delegate { Go(); };
            cancel.Click += delegate { Stop(); };
            Controls.AddRange(new Control[] { say, list, note, page, place, bar, status });
            foot = y;
            Shown += delegate { Ask(); };
            ShowState();
            CancelButton = cancel;
            AcceptButton = go;
        }

        readonly int foot; // (pixels) where the buttons are

        ReleaseEntry Selected
        {
            get { return offer != null && list.SelectedIndex >= 0 ? offer.Releases[list.SelectedIndex] : null; }
        }

        // Where the image of a release is already: the one that the program uses, or one with its name in the folder; null: nowhere. (Before it is used
        // it is checked, as one that comes.)
        string Had(ReleaseEntry r)
        {
            if (Have != null && string.Equals(Path.GetFileName(Have), r.Image.Name, StringComparison.OrdinalIgnoreCase) && File.Exists(Have)) return Have;
            string there = Path.Combine(folder, r.Image.Name);
            return File.Exists(there) ? there : null;
        }

        // The window as what is known now says
        void ShowState()
        {
            folderLabel.Text = L.T("Save in");
            folderButton.Text = L.T("Change...");
            int wide = Math.Max(Ui.S(120), Ui.ButtonWidth(folderButton));
            Mirror.Put(folderButton, place.Width - Ui.S(14) - wide, Ui.S(14), wide, Ui.S(44));
            folderLabel.Width = folderPath.Width = place.Width - Ui.S(14) - wide - Ui.S(16 + 10);
            folderPath.Text = Fit(folder, folderPath.Font, folderPath.Width);
            page.Text = L.T("Open the page of the releases on GitHub");
            bool ready = offer != null && offer.Releases.Count > 0;
            ReleaseEntry r = Selected;
            go.Text = downloading ? L.T("Downloading...")
                    : offer == null && work == null ? L.T("Try again")
                    : r != null ? Had(r) != null ? L.T("Use this one") : L.F("Download ({0})", Words.Size(r.Image.Size)) : L.T("Download");
            go.Enabled = !downloading && (work == null || !work.IsBusy) && (ready ? r != null : offer == null && work == null);
            cancel.Text = downloading ? L.T("Stop") : L.T("Close");
            cancel.Enabled = !(downloading && stop);
            list.Enabled = folderButton.Enabled = !downloading;
            list.Visible = ready;
            say.Height = ready ? list.Top - say.Top : list.Bottom - say.Top;
            page.Visible = offer != null && (offer.NoList || offer.Releases.Count == 0);
            bar.Visible = downloading;
            // the note: going back to an earlier release, else how many the policy withdrew
            string text = "";
            if (r != null && offer.Releases.IndexOf(r) > 0)
            {
                text = L.F("{0} is not the newest release ({1}). Going back on a drive that has a newer one may lose settings that only " +
                           "the newer one knows.", r.Version, offer.Releases[0].Version);
            }
            else if (r != null && Had(r) != null)
                text = L.F("You have the image of {0} already, and it is the newest release. Nothing has to be downloaded.", r.Version);
            else if (ready && offer.Withdrawn > 0)
                text = L.P(offer.Withdrawn, "{0} release of the list, withdrawn by LibreELEC Hades (for its security, most likely), is not offered.",
                           "{0} releases of the list, withdrawn by LibreELEC Hades (for its security, most likely), are not offered.");
            note.Text = text;
            note.Visible = text.Length > 0 && !page.Visible;
            // (a note of more than two lines takes the room of the list, which scrolls)
            int two = Ui.S(62), more = note.Visible ? Math.Max(0, Ui.TextHeight(note) + 1 - two) : 0;
            list.Height = Ui.S(60 * 3 - 8) - more;
            note.SetBounds(note.Left, list.Bottom + Ui.S(10), note.Width, two + more);
            ClientSize = new Size(Ui.S(Wide), Buttons(go, cancel, foot, false));
        }

        void Ask()
        {
            asked = true;
            offer = null;
            list.Items.Clear();
            say.Text = L.T("Asking GitHub for the releases of LibreELEC Hades...");
            say.ForeColor = Ui.Soft;
            status.Text = "";
            work = new BackgroundWorker();
            BackgroundWorker mine = work;
            work.DoWork += delegate(object s, DoWorkEventArgs e)
            {
                e.Result = Channel.Ask(open, baseUrl, Channel.KeyMap(Channel.RootKeys()), Release.PublisherKeys());
            };
            work.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                if (IsDisposed || work != mine) return;
                work = null;
                if (e.Error != null)
                {
                    Log.Line("download: the releases were not offered: " + e.Error.Message);
                    var half = e.Error as Incomplete;
                    say.Text = half != null
                        ? half.Policy
                            ? L.T("Only half of the policy of LibreELEC Hades was found (the file or its signature is missing): it may be " +
                                  "being published right now. Nothing was downloaded: try again in a few minutes.")
                            : L.T("Only half of the list of releases of LibreELEC Hades was found (the file or its signature is missing): it " +
                                  "may be being published right now. Nothing was downloaded: try again in a few minutes.")
                        : e.Error is Untrusted
                        ? L.F("What GitHub sent is NOT signed by LibreELEC Hades, so nothing is offered: {0}", e.Error.Message)
                        : L.F("GitHub could not be reached. Check the connection and try again. ({0})", e.Error.Message);
                    say.ForeColor = Ui.Danger;
                    ShowState();
                    return;
                }
                offer = (Channel.Offer)e.Result;
                Log.Line("download: " + offer.TrustNote + "; " + (offer.NoList ? "no list of releases" : offer.Releases.Count + " releases offered, " +
                         offer.Withdrawn + " withdrawn"));
                if (offer.NoList)
                    say.Text = L.T("GitHub does not have the list of the releases of LibreELEC Hades right now. Try again in a while, or download the " +
                                   "image (.img.gz) from the page of the releases, with SHA256SUMS and SHA256SUMS.sig, and choose it.");
                else if (offer.Releases.Count == 0)
                    say.Text = L.T("Every release of the list has been withdrawn by LibreELEC Hades.");
                else
                {
                    say.Text = L.T("Releases signed by LibreELEC Hades, newest first. The image is checked against that signed list " +
                                   "before it is used.");
                    foreach (ReleaseEntry r in offer.Releases) list.Items.Add(r);
                    list.SelectedIndex = 0;
                }
                ShowState();
                if (atOnce && Selected != null) Go();
            };
            work.RunWorkerAsync();
            ShowState();
        }

        void DrawRelease(object sender, DrawItemEventArgs e)
        {
            if (e.Index < 0 || offer == null || e.Index >= offer.Releases.Count || e.Bounds.Width <= 0) return;
            ReleaseEntry r = offer.Releases[e.Index];
            bool selected = (e.State & DrawItemState.Selected) != 0;
            using (BufferedGraphics buffer = BufferedGraphicsManager.Current.Allocate(e.Graphics, e.Bounds))
            {
                Graphics g = buffer.Graphics;
                g.Clear(list.BackColor);
                g.SmoothingMode = System.Drawing.Drawing2D.SmoothingMode.AntiAlias;
                Rectangle b = new Rectangle(e.Bounds.X, e.Bounds.Y, e.Bounds.Width - 1, Ui.S(52));
                Mirror turned = Mirror.Of(g, b.Width, b.X);
                Art.Fill(g, b, Ui.Sf(18), Ui.Surface2, selected ? Ui.Primary : Ui.Hair, selected ? Ui.Sf(3) : Ui.Contrast ? 1 : 0);
                Font big = Ui.F(17f, "medium");
                string name = "LibreELEC Hades " + r.Version;
                const TextFormatFlags flags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding | TextFormatFlags.EndEllipsis |
                                              TextFormatFlags.SingleLine | TextFormatFlags.NoPrefix | TextFormatFlags.PreserveGraphicsTranslateTransform;
                int w = Ui.OneLine(g, name, big, flags);
                Ui.Draw(g, name, big, new Rectangle(b.Left + Ui.S(18), b.Top, b.Width - Ui.S(36), b.Height), Ui.Text, flags);
                string more = Words.Size(r.Image.Size) + (e.Index == 0 ? "    " + L.T("the newest") : "") + (Had(r) != null ? "    " + L.T("you have it") : "");
                Ui.Draw(g, more, Ui.F(15f), new Rectangle(b.Left + Ui.S(18) + w + Ui.S(14), b.Top, b.Width - w - Ui.S(50), b.Height), Ui.Faint, flags);
                if (turned != null) turned.Dispose();
                buffer.Render();
            }
        }

        void Chosen()
        {
            status.Text = "";
            ShowState();
        }

        void ChooseFolder()
        {
            using (var dialog = new FolderBrowserDialog())
            {
                dialog.Description = L.T("Where to keep the image of LibreELEC Hades");
                dialog.SelectedPath = folder;
                if (dialog.ShowDialog(this) != DialogResult.OK) return;
                folder = dialog.SelectedPath;
                status.Text = "";
                ShowState();
            }
        }

        void OpenPage()
        {
            try
            {
                Process.Start(new ProcessStartInfo(Channel.ReleasesPage) { UseShellExecute = true });
            }
            catch (Exception e)
            {
                if (!(e is Win32Exception) && !(e is InvalidOperationException)) throw;
                status.Text = Channel.ReleasesPage;
            }
        }

        void Go()
        {
            if (offer == null) { Ask(); return; }
            ReleaseEntry r = Selected;
            if (r == null || downloading) return;
            string dest = Had(r) ?? Path.Combine(folder, r.Image.Name);
            ReleaseFile f = r.Image;
            // (it is said before the first byte comes, not after the last one that fits)
            string little = File.Exists(dest) ? "" : Trouble.TooLittle(folder, f.Size - PartLength(dest + ".part"));
            if (little.Length > 0)
            {
                Log.Line("download: " + r.Version + " does not fit in " + folder + ": " + Trouble.Room(folder) + " bytes free");
                status.ForeColor = Ui.Danger;
                status.Text = little;
                bar.Visible = false;
                return;
            }
            Channel.Offer from = offer;
            downloading = true;
            stop = false;
            part = dest + ".part";
            status.ForeColor = Ui.Soft;
            status.Text = L.T("Starting...");
            bar.Value = 0;
            Log.Line("download: " + r.Version + " (" + f.Name + ", " + f.Size + " bytes, " + f.Sha256 + ") into " + folder);
            work = new BackgroundWorker();
            work.WorkerReportsProgress = true;
            BackgroundWorker mine = work;
            Channel.Opener tracked = delegate(string url, long at)
            {
                if (stop) throw new OperationCanceledException();
                Channel.Answer a = open(url, at);
                current = a;
                return a;
            };
            work.DoWork += delegate(object s, DoWorkEventArgs e)
            {
                Engine.Progress report = delegate(string stage, long done, long total)
                {
                    mine.ReportProgress(total > 0 ? (int)(done * 1000 / total) : 0, new object[] { stage, done, total });
                };
                if (File.Exists(dest))
                {
                    // (one there already: used when it is that file, else left as it is)
                    string hash = Engine.FileHash(dest, report, delegate { return stop; });
                    if (new FileInfo(dest).Length != f.Size || hash != f.Sha256) throw new ThereAlready();
                    e.Result = "there";
                }
                else
                    Channel.DownloadFile(tracked, f, dest, report, delegate { return stop; });
                Channel.KeepNextTo(Path.GetDirectoryName(dest), from.Keep);
            };
            work.ProgressChanged += delegate(object s, ProgressChangedEventArgs e)
            {
                if (IsDisposed) return;
                var p = (object[])e.UserState;
                ShowProgress((string)p[0], (long)p[1], (long)p[2]);
            };
            work.RunWorkerCompleted += delegate(object s, RunWorkerCompletedEventArgs e)
            {
                work = null;
                downloading = false;
                current = null;
                if (stop || e.Error is OperationCanceledException)
                {
                    RemovePart();
                    Log.Line("download: stopped");
                    if (closeAfterStop || IsDisposed) { if (!IsDisposed) Close(); return; }
                    status.Text = L.T("Stopped. Nothing was kept.");
                    bar.Value = 0;
                    ShowState();
                    return;
                }
                if (e.Error != null)
                {
                    Log.Line("download: failed: " + e.Error.Message);
                    // (the one that the program has is not what its name says: it is not used here, and the release is downloaded)
                    if (e.Error is ThereAlready && Have != null && string.Equals(dest, Have, StringComparison.OrdinalIgnoreCase) &&
                        !string.Equals(dest, Path.Combine(folder, f.Name), StringComparison.OrdinalIgnoreCase))
                    {
                        Have = null;
                        if (closeAfterStop) Close(); else Go();
                        return;
                    }
                    status.ForeColor = Ui.Danger;
                    status.Text = e.Error is ThereAlready || e.Error is NotPlainFile
                        ? L.F("There is a file named {0} in that folder already, and it is not that release. Move it away, or choose another folder.",
                              e.Error is NotPlainFile ? ((NotPlainFile)e.Error).Name : f.Name)
                        : e.Error is Untrusted
                        ? L.F("The download is NOT the image of the signed list, and it was not kept: {0}", e.Error.Message)
                        : e.Error is NetFailure
                        ? L.F("The download failed ({0}). Download again to go on from where it stopped.", e.Error.Message)
                        : L.F("The image could not be kept in that folder: {0}", e.Error.Message);
                    // (a part that has the size of the image and did not match is no use: it goes; else it is continued by "Download")
                    if (e.Error is Untrusted) RemovePart();
                    bar.Value = 0;
                    ShowState();
                    if (closeAfterStop && !IsDisposed) Close();
                    return;
                }
                Log.Line("download: done: " + dest + ((string)e.Result == "there" ? " (there already)" : ""));
                part = null;
                ImagePath = dest;
                DialogResult = DialogResult.OK;
            };
            work.RunWorkerAsync();
            ShowState();
        }

        // rate: the bytes per second (the screenshots give it); below nothing: what it is measured to be
        public void ShowProgress(string stage, long done, long total, double rate = -1)
        {
            bar.Value = total > 0 ? (int)Math.Max(0, Math.Min(1000, done * 1000 / total)) : 0;
            status.Text = stage == Channel.Downloading
                ? Countdown.Line(L.F("Downloading: {0} of {1}", Words.Size(done), Words.Size(total)), total - done, rate < 0 ? pace.At(done) : rate)
                : L.T("Checking the download...");
        }

        // What there is already of a file that was coming; 0: nothing
        static long PartLength(string path)
        {
            try { return new FileInfo(path).Length; }
            catch (IOException) { return 0; }
            catch (UnauthorizedAccessException) { return 0; }
        }

        // A path that fits in width: its start and its end, with "..." between them
        static string Fit(string path, Font font, int width)
        {
            if (TextRenderer.MeasureText(path, font).Width <= width) return path;
            string root = Path.GetPathRoot(path) ?? "";
            string rest = path.Substring(root.Length);
            while (rest.Length > 0)
            {
                int cut = rest.IndexOf(Path.DirectorySeparatorChar, 1);
                if (cut < 0) break;
                rest = rest.Substring(cut);
                string shown = root + "..." + rest;
                if (TextRenderer.MeasureText(shown, font).Width <= width) return shown;
            }
            return root + "..." + Path.DirectorySeparatorChar + Path.GetFileName(path);
        }

        void RemovePart()
        {
            try
            {
                // (through its own handle, where it is a plain file of its folder: never what a link of its name leads to)
                if (part != null) Channel.RemovePart(part);
            }
            catch (Exception e)
            {
                if (!(e is IOException) && !(e is UnauthorizedAccessException)) throw;
                Log.Line("download: " + part + " could not be removed: " + e.Message);
            }
            part = null;
        }

        // Cancel: a download stops (the window stays); else the window closes
        void Stop()
        {
            if (!downloading) { DialogResult = DialogResult.Cancel; return; }
            stop = true;
            status.Text = L.T("Stopping...");
            Channel.Answer a = current;
            if (a != null) a.Dispose();
            ShowState();
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (downloading)
            {
                // (it closes when the download has stopped, and its part is gone)
                e.Cancel = true;
                closeAfterStop = true;
                Stop();
                return;
            }
            if (DialogResult != DialogResult.OK) RemovePart();
            base.OnFormClosing(e);
        }

        // Another file with the name of the image in that folder
        sealed class ThereAlready : Exception { }

        // (for the tests)
        public bool Answered { get { return asked && work == null; } }
        public bool Downloading { get { return downloading; } }
        public int Offered { get { return list.Items.Count; } }
        public string Said { get { return say.Text; } }
        public string Noted { get { return note.Visible ? note.Text : ""; } }
        public string StatusText { get { return status.Text; } }
        public string GoText { get { return go.Text; } }
        public void Pick(int i) { list.SelectedIndex = i; }
        public void Start() { Go(); }
        public void ClickCancel() { Stop(); }
    }
}
