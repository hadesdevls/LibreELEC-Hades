// LibreELEC Hades installer for Windows: the languages of its texts.
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every text that a user sees is written in English in the code, and that English is the key of its translation in the
// catalog of each language: texts/<language>.po, the same catalogs as those of the installer for Linux, carried inside this
// program as resources (build.ps1), so that it is still one file. A text with no translation, or whose translation was made
// from another English text, is said in English: it is never left out. A sentence is never made of pieces, so that it can be
// said in every language: what goes into a text goes in by its markers ({0}, {1}...: F), a number with a noun has the plural
// forms of the language (P), and sentences and paragraphs are put together by Sentences and Paragraphs, which know the
// languages that put no space between sentences. texts.py (next to this file) makes the catalogs from the sources and
// checks them.
//
// The language is the one of Windows (where it is one of these), and the window can change it while it runs, but not while a
// disk is being worked on. A text is worded when it is made: one that is kept and shown later is made again when the language
// changes (MainForm.SwitchLanguage). Nothing but texts and the way numbers are written depends on it. Log lines are in
// English; an error that they quote is in the language that was in use.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using System.Text.RegularExpressions;

namespace Hades.Installer
{
    static class L
    {
        // The languages, and their names in their own language (for the choice in the window). English is the first.
        public static readonly string[] Codes = { "en", "es", "de", "fr", "it", "pt_br", "pt_pt", "nl", "pl", "ru", "tr", "zh_cn", "zh_tw",
                                                  "ja", "ko", "ar", "he", "fa" };
        public static readonly string[] Names = { "English", "Español", "Deutsch", "Français", "Italiano", "Português (Brasil)",
                                                  "Português (Portugal)", "Nederlands", "Polski", "Русский", "Türkçe", "简体中文", "繁體中文",
                                                  "日本語", "한국어", "العربية", "עברית", "فارسی" };
        // the culture whose numbers each language writes (a decimal comma or point)
        static readonly string[] Cultures = { "", "es-ES", "de-DE", "fr-FR", "it-IT", "pt-BR", "pt-PT", "nl-NL", "pl-PL", "ru-RU", "tr-TR",
                                              "zh-CN", "zh-TW", "ja-JP", "ko-KR", "", "", "" };

        static string language = Of(CultureInfo.CurrentUICulture);
        static CultureInfo numbers = NumbersOf(language);

        public static string Language
        {
            get { return language; }
            set
            {
                if (Array.IndexOf(Codes, value) < 0) throw new ArgumentException("not a language of the installer: " + value);
                language = value;
                numbers = NumbersOf(value);
            }
        }

        // The culture of the numbers of the language that is in use
        public static CultureInfo Numbers { get { return numbers; } }

        // The language for a culture of Windows: Portuguese of Brazil or of Portugal (and of the other countries that write as
        // Portugal does), Chinese in its simplified or its traditional characters, the others by their language alone, and
        // English for a language that the installer does not have.
        public static string Of(CultureInfo culture)
        {
            string name = culture.Name.ToLowerInvariant(), two = culture.TwoLetterISOLanguageName;
            if (two == "pt") return name == "pt-br" ? "pt_br" : "pt_pt";
            if (two == "prs") return "fa"; // (Dari, the Persian of Afghanistan)
            if (two == "zh")
                return name.Contains("hant") || name.EndsWith("-tw") || name.EndsWith("-hk") || name.EndsWith("-mo") || name == "zh-cht"
                    ? "zh_tw" : "zh_cn";
            return two != "en" && Array.IndexOf(Codes, two) > 0 ? two : "en";
        }

        static CultureInfo NumbersOf(string code)
        {
            int i = Array.IndexOf(Codes, code);
            try { return i > 0 ? CultureInfo.GetCultureInfo(Cultures[i]) : CultureInfo.InvariantCulture; }
            catch (Exception) { return CultureInfo.InvariantCulture; }
        }

        // ---- the languages that are written from right to left (the window in them: Mirror.cs)

        public static bool Leftward { get { return language == "ar" || language == "he" || language == "fa"; } }

        static bool OfThem(char c)
        {
            return (c >= '\u0590' && c <= '\u08FF') || (c >= '\uFB1D' && c <= '\uFDFF') || (c >= '\uFE70' && c <= '\uFEFC');
        }

        // Whether a text is read from left to right in those languages too: it has no letter of them (the name of a drive, a size), or it is a path
        // or an address, whatever its names are
        public static bool Latin(string text)
        {
            if (string.IsNullOrEmpty(text)) return true;
            if (text.StartsWith("\\\\", StringComparison.Ordinal) || text.StartsWith("http", StringComparison.Ordinal) ||
                (text.Length > 2 && text[1] == ':' && text[2] == '\\' && text.IndexOf('\n') < 0)) return true;
            foreach (char c in text) if (OfThem(c)) return false;
            return true;
        }

        // Such a text as one piece inside another of those languages: without its marks (those of Unicode for it, which are not seen), its ends that
        // are not letters would go to the other side of it ("C:" as ":C", "64 GB" as "GB 64"), and two of them with a comma between, in the order of
        // English. (A mark of each direction at each end, not the pair of marks that embeds a text: DrawText of Windows takes no notice of that one.)
        // A number alone needs none.
        const string Before = "\u200F\u200E", After = "\u200E\u200F";

        public static string Piece(string text)
        {
            if (!Leftward || !Latin(text)) return text;
            // (one piece, whatever went into it: a mark inside would turn what is after it)
            text = text.Replace("\u200E", "").Replace("\u200F", "");
            foreach (char c in text) if ((c < '0' || c > '9') && c != '.' && c != ',') return Before + text + After;
            return text;
        }

        // A number with its unit is one piece too, on one line. And the mark between two sentences, or two things of a list, when one ends and the
        // other starts with a name in Latin letters ("USB. Secure Boot"), is of the language: they would be read as one name, in its order. That is
        // of a text before what goes into it: a name has marks of its own ("UEFI: Samsung, Partition 1"), and nothing goes into a piece.
        static readonly Regex units = new Regex("(?<![0-9A-Za-z.,\u200E])([0-9][0-9.,]*) (GB|MB/s|MB|KB|Hz)(?![0-9A-Za-z])");
        static readonly Regex between = new Regex("(?<=[0-9A-Za-z)}])([.,:;\u060C\u061B]) (?=[0-9A-Za-z({])");
        static readonly Regex pieces = new Regex("(\u200F\u200E.*?\u200E\u200F)", RegexOptions.Singleline);

        static string Ordered(string text)
        {
            return Leftward ? Sizes(between.Replace(text, "$1\u200F ")) : text;
        }

        static string Sizes(string text)
        {
            string[] parts = pieces.Split(text); // (every other one is a piece)
            for (int i = 0; i < parts.Length; i += 2) parts[i] = units.Replace(parts[i], Before + "$1\u00A0$2" + After);
            return string.Concat(parts);
        }

        // A text with what goes into it: a drive letter goes with the colon that follows it
        static string Fill(string text, object[] args)
        {
            if (Leftward)
            {
                args = (object[])args.Clone();
                for (int i = 0; i < args.Length; ++i)
                {
                    if (args[i] is char) text = text.Replace("{" + i + "}:", Before + "{" + i + "}:" + After);
                    else if (args[i] is string) args[i] = Piece((string)args[i]);
                }
            }
            text = string.Format(CultureInfo.InvariantCulture, text, args);
            return Leftward ? Sizes(text) : text;
        }

        // ---- the texts

        public static string T(string english)
        {
            string[] forms;
            if (language == "en" || !Catalog(language).TryGetValue(Key(english), out forms) || forms.Length != 1 || forms[0].Length == 0)
                return english;
            return Ordered(Back(english, forms[0]));
        }

        // A text in English and in every language of the installer, each once: the names that something named in some language may
        // have (the shortcut on the desktop is named in the language that was in use when it was made)
        public static List<string> InEvery(string english)
        {
            var all = new List<string> { english };
            foreach (string code in Codes)
            {
                string[] forms;
                if (code == "en" || !Catalog(code).TryGetValue(Key(english), out forms) || forms.Length != 1 || forms[0].Length == 0) continue;
                string text = Back(english, forms[0]);
                if (!all.Contains(text)) all.Add(text);
            }
            return all;
        }

        // A text with what goes into it by its markers ({0}, {1}...). A translation whose markers do not fit (which the checks of
        // the catalogs do not let through) gives way to the English.
        public static string F(string english, params object[] args)
        {
            string text = T(english);
            try { return Fill(text, args); }
            catch (FormatException) { return string.Format(CultureInfo.InvariantCulture, english, args); }
        }

        // A text with a number in it, {0}, in the plural form that the number takes in the language (one and other in English);
        // more: what goes into {1}, {2}...
        public static string P(long count, string one, string other, params object[] more)
        {
            var args = new object[more.Length + 1];
            args[0] = count;
            more.CopyTo(args, 1);
            string english = count == 1 ? one : other, text = english;
            string[] forms;
            if (language != "en" && Catalog(language).TryGetValue(Key(one) + "\0" + Key(other), out forms) && forms.Length == Plurals(language))
            {
                string form = forms[Plural(language, count)];
                if (form.Length > 0) text = Ordered(Back(one, form));
            }
            try { return Fill(text, args); }
            catch (FormatException) { return string.Format(CultureInfo.InvariantCulture, english, args); }
        }

        // Whole sentences one after the other (an empty one is left out): with a space between them, but for the languages that
        // write none (Chinese and Japanese)
        public static string Sentences(params string[] sentences)
        {
            var kept = new List<string>();
            foreach (string s in sentences)
                if (!string.IsNullOrEmpty(s))
                    // (one that ends with a name in Latin letters, and one that starts with another: Ordered)
                    kept.Add(Leftward && kept.Count > 0 && between.IsMatch(Ends(kept[kept.Count - 1]) + " " + s.Substring(0, 1)) ? "\u200F" + s : s);
            return string.Join(language == "zh_cn" || language == "zh_tw" || language == "ja" ? "" : " ", kept.ToArray());
        }

        static string Ends(string text) { return text.Substring(Math.Max(0, text.Length - 2)); }

        // Paragraphs, with an empty line between them (an empty one is left out)
        public static string Paragraphs(params string[] paragraphs)
        {
            var kept = new List<string>();
            foreach (string p in paragraphs) if (!string.IsNullOrEmpty(p)) kept.Add(p);
            return string.Join("\r\n\r\n", kept.ToArray());
        }

        // The items of a list, each whole, as the language writes a list ("{0}, {1}")
        public static string List(params string[] items)
        {
            if (items.Length == 0) return "";
            string list = items[0];
            for (int i = 1; i < items.Length; ++i)
                // Translators: how the language puts two items of a list one after the other (the first may already be a list)
                list = L.F("{0}, {1}", list, items[i]);
            return list;
        }

        // Whether what the person typed is the word that they are asked to type (word: in the language in use) or its English:
        // without case, accents or extra spaces, which a keyboard may not have or may add.
        public static bool Typed(string typed, string word)
        {
            string t = Plain(typed);
            return t.Length > 0 && (t == Plain(word) || t == Plain(English(word)));
        }

        static string Plain(string s)
        {
            var sb = new StringBuilder();
            foreach (char c in s.Trim().Normalize(NormalizationForm.FormD))
            {
                UnicodeCategory kind = CharUnicodeInfo.GetUnicodeCategory(c);
                // (the yeh and the kaf of an Arabic keyboard and of a Persian one are two letters each; and a Persian word may have a joiner that is not seen)
                if (kind != UnicodeCategory.NonSpacingMark && kind != UnicodeCategory.Format)
                    sb.Append(c == '\u064A' || c == '\u0649' ? '\u06CC' : c == '\u0643' ? '\u06A9' : c);
            }
            return string.Join(" ", sb.ToString().Normalize(NormalizationForm.FormC).ToUpperInvariant()
                                      .Split((char[])null, StringSplitOptions.RemoveEmptyEntries));
        }

        // The English of a text of the language in use (the text itself when it is English, or has no entry in the catalog)
        static string English(string text)
        {
            if (language == "en") return text;
            foreach (KeyValuePair<string, string[]> entry in Catalog(language))
                if (entry.Value.Length == 1 && entry.Value[0] == text && entry.Key.IndexOf('\0') < 0) return entry.Key;
            return text;
        }

        // The plural forms of a language, in the order of its catalog (that of the Plural-Forms of gettext, which its header
        // says), and which of them a number takes. Only whole numbers are counted here.
        public static int Plurals(string code)
        {
            switch (code)
            {
                case "zh_cn": case "zh_tw": case "ja": case "ko": return 1;
                case "ru": case "pl": return 3;
                case "ar": return 6;
                default: return 2;
            }
        }

        public static int Plural(string code, long n)
        {
            n = Math.Abs(n);
            switch (code)
            {
                case "zh_cn": case "zh_tw": case "ja": case "ko": return 0;
                case "fr": case "pt_br": case "fa": return n > 1 ? 1 : 0;
                case "ar": return n < 3 ? (int)n : n % 100 >= 3 && n % 100 <= 10 ? 3 : n % 100 >= 11 ? 4 : 5;
                case "ru": return n % 10 == 1 && n % 100 != 11 ? 0 : n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 10 || n % 100 >= 20) ? 1 : 2;
                case "pl": return n == 1 ? 0 : n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 10 || n % 100 >= 20) ? 1 : 2;
                default: return n != 1 ? 1 : 0;
            }
        }

        // The catalogs have one line break, "\n", where a text of the window has "\r\n"
        static string Key(string english) { return english.IndexOf('\r') >= 0 ? english.Replace("\r\n", "\n") : english; }
        static string Back(string english, string text) { return english.IndexOf('\r') >= 0 ? text.Replace("\n", "\r\n") : text; }

        // ---- the catalogs

        static readonly Dictionary<string, Dictionary<string, string[]>> catalogs = new Dictionary<string, Dictionary<string, string[]>>();

        // The translations of a language, read once from the resource of its catalog: English -> its forms (one, or the plural
        // forms, under the singular and the plural joined by a NUL). A catalog that cannot be read leaves the language in English,
        // and says so in the log.
        public static Dictionary<string, string[]> Catalog(string code)
        {
            lock (catalogs)
            {
                Dictionary<string, string[]> c;
                if (catalogs.TryGetValue(code, out c)) return c;
                c = new Dictionary<string, string[]>(StringComparer.Ordinal);
                try
                {
                    using (Stream s = typeof(L).Assembly.GetManifestResourceStream("Hades.Installer.texts." + code + ".po"))
                        if (s != null)
                            using (var r = new StreamReader(s, new UTF8Encoding(false, true)))
                                Po.Read(r.ReadToEnd(), c);
                }
                catch (Exception e)
                {
                    c.Clear();
                    Log.Line("texts: the catalog of " + code + " cannot be read, its texts are in English: " + e.Message);
                }
                catalogs[code] = c;
                return c;
            }
        }
    }

    // The catalogs, in the format of gettext (.po) that texts.py writes: a header, then entries of msgid (the English) and
    // msgstr, or of msgid, msgid_plural and msgstr[n]; comments start with #. Only what texts.py writes is read: anything else
    // stops the reading (the self-test reads every catalog that the program carries).
    static class Po
    {
        public static void Read(string text, Dictionary<string, string[]> into)
        {
            string id = null, plural = null, field = null;
            var forms = new List<string>();
            int line = 0;
            Action end = delegate
            {
                if (id == null) return;
                if (forms.Count == 0) throw new InvalidDataException("line " + line + ": an entry without msgstr");
                if (id.Length > 0)
                {
                    string key = plural == null ? id : id + "\0" + plural;
                    if (into.ContainsKey(key)) throw new InvalidDataException("line " + line + ": the same msgid twice");
                    into[key] = forms.ToArray();
                }
                id = plural = field = null;
                forms.Clear();
            };
            foreach (string raw in text.Replace("\r\n", "\n").Split('\n'))
            {
                ++line;
                string s = raw.Trim();
                if (s.Length == 0 || s[0] == '#') { if (s.Length == 0) end(); continue; }
                if (s[0] == '"')
                {
                    string more = Unquote(s, line);
                    if (field == "msgid") id += more;
                    else if (field == "msgid_plural") plural += more;
                    else if (field == "msgstr") forms[forms.Count - 1] += more;
                    else throw new InvalidDataException("line " + line + ": a string outside an entry");
                    continue;
                }
                int space = s.IndexOf(' ');
                if (space < 0) throw new InvalidDataException("line " + line + ": not a line of a catalog");
                string word = s.Substring(0, space), value = Unquote(s.Substring(space + 1), line);
                if (word == "msgid")
                {
                    end();
                    id = value;
                    field = "msgid";
                }
                else if (word == "msgid_plural" && id != null && plural == null && forms.Count == 0)
                {
                    plural = value;
                    field = "msgid_plural";
                }
                else if (id != null && (word == "msgstr" ? plural == null && forms.Count == 0
                                                          : plural != null && word == "msgstr[" + forms.Count + "]"))
                {
                    forms.Add(value);
                    field = "msgstr";
                }
                else throw new InvalidDataException("line " + line + ": " + word + " is not expected here");
            }
            end();
        }

        static string Unquote(string s, int line)
        {
            if (s.Length < 2 || s[0] != '"' || s[s.Length - 1] != '"') throw new InvalidDataException("line " + line + ": not a quoted string");
            var sb = new StringBuilder();
            for (int i = 1; i < s.Length - 1; ++i)
            {
                char c = s[i];
                if (c == '"') throw new InvalidDataException("line " + line + ": a quote that is not escaped");
                if (c != '\\') { sb.Append(c); continue; }
                if (++i >= s.Length - 1) throw new InvalidDataException("line " + line + ": a backslash at the end");
                switch (s[i])
                {
                    case 'n': sb.Append('\n'); break;
                    case 't': sb.Append('\t'); break;
                    case '"': sb.Append('"'); break;
                    case '\\': sb.Append('\\'); break;
                    default: throw new InvalidDataException("line " + line + ": an escape that the catalogs do not use: \\" + s[i]);
                }
            }
            return sb.ToString();
        }
    }
}
