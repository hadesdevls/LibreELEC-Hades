// LibreELEC Hades installer for Windows: what the first start of Hades finds answered (its language, the time zone, its name, the Wi-Fi and
// the file sharing), and the file of the image that takes it. All of it is typed or chosen here by the person: nothing of it is read from what
// Windows has saved, its Wi-Fi passwords least of all.
// The file (/.hades-setup/answers of the storage of the image, 4096 bytes: scripts/mkimage) has its first line and, after it, one line for each
// answer, "field=value", filled with LF. The first start reads those fields and no other, each within the same limits as here
// (hades_setup.py of the settings of Hades), uses them once and deletes them.
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;

namespace Hades.Installer
{
    sealed class Setup
    {
        public const string File = ".hades-setup/answers", FirstLine = "hades-setup-slot 1\n";
        public const int Bytes = 4096;
        public const int NameMost = 63, WifiKeyMost = 64, SharingKeyMost = 32;

        // What was answered; null or "": it was not, and Hades asks it
        public string Language, TimeZone, Name, WifiName, WifiKey, SharingKey;
        public bool Sharing;

        // The languages that its wizard offers: the code that Hades has for each one, and its name in its own language, in the order of the names
        // there. The installer for Linux has the same (LANGUAGES_OF_HADES).
        public static readonly string[,] Languages =
        {
            { "af_za", "Afrikaans" }, { "ast_es", "Asturianu" }, { "az_az", "Azərbaycanca" }, { "id_id", "Bahasa Indonesia" }, { "ms_my", "Bahasa Melayu" },
            { "bs_ba", "Bosanski" }, { "ca_es", "Català" }, { "cs_cz", "Čeština" }, { "cy_gb", "Cymraeg" }, { "da_dk", "Dansk" }, { "de_de", "Deutsch" },
            { "et_ee", "Eesti" }, { "en_gb", "English" }, { "es_ar", "Español (Argentina)" }, { "es_es", "Español (España)" }, { "es_mx", "Español (México)" },
            { "eo", "Esperanto" }, { "eu_es", "Euskara" }, { "fo_fo", "Føroyskt" }, { "fr_ca", "Français (Canada)" }, { "fr_fr", "Français (France)" },
            { "gl_es", "Galego" }, { "hr_hr", "Hrvatski" }, { "is_is", "Íslenska" }, { "it_it", "Italiano" }, { "lv_lv", "Latviešu" }, { "lt_lt", "Lietuvių" },
            { "hu_hu", "Magyar" }, { "mt_mt", "Malti" }, { "mi", "Māori" }, { "nl_nl", "Nederlands" }, { "nb_no", "Norsk bokmål" }, { "uz_uz", "Oʻzbekcha" },
            { "pl_pl", "Polski" }, { "pt_br", "Português (Brasil)" }, { "pt_pt", "Português (Portugal)" }, { "ro_ro", "Română" }, { "sq_al", "Shqip" },
            { "szl", "Ślōnski" }, { "sk_sk", "Slovenčina" }, { "sl_si", "Slovenščina" }, { "sr_rs@latin", "Srpski" }, { "fi_fi", "Suomi" },
            { "sv_se", "Svenska" }, { "vi_vn", "Tiếng Việt" }, { "tr_tr", "Türkçe" }, { "el_gr", "Ελληνικά" }, { "be_by", "Беларуская" },
            { "bg_bg", "Български" }, { "mk_mk", "Македонски" }, { "mn_mn", "Монгол" }, { "ru_ru", "Русский" }, { "sr_rs", "Српски" }, { "tg_tj", "Тоҷикӣ" },
            { "uk_ua", "Українська" }, { "hy_am", "Հայերեն" }, { "he_il", "עברית" }, { "ar_sa", "العربية" }, { "fa_af", "دری" }, { "fa_ir", "فارسی" },
            { "ko_kr", "한국어" }, { "ja_jp", "日本語" }, { "zh_cn", "简体中文" }, { "zh_tw", "繁體中文" }
        };

        public bool Any
        {
            get { return Has(Language) || Has(TimeZone) || Has(Name) || Has(WifiName) || Has(WifiKey) || Sharing; }
        }

        public Setup Copy() { return (Setup)MemberwiseClone(); }

        static bool Has(string s) { return !string.IsNullOrEmpty(s); }

        public static bool NameOk(string s) { return Regex.IsMatch(s, @"\A[A-Za-z0-9][A-Za-z0-9-]{0,61}[A-Za-z0-9]\z"); }
        public static bool WifiKeyOk(string s) { return Regex.IsMatch(s, @"\A(?:[ -~]{8,63}|[0-9A-Fa-f]{64})\z"); }
        public static bool SharingKeyOk(string s) { return Regex.IsMatch(s, @"\A[A-Za-z0-9._-]{8,32}\z"); }

        public static bool WifiNameOk(string s)
        {
            foreach (char c in s) if (c < 0x20 || (c >= 0x7F && c < 0xA0) || (char.IsSurrogate(c) && !Paired(s))) return false;
            int bytes = Encoding.UTF8.GetByteCount(s);
            return bytes >= 1 && bytes <= 32;
        }

        // every half of a letter that takes two chars has its other half
        static bool Paired(string s)
        {
            for (int i = 0; i < s.Length; ++i)
            {
                if (char.IsHighSurrogate(s[i]) && i + 1 < s.Length && char.IsLowSurrogate(s[i + 1])) ++i;
                else if (char.IsSurrogate(s[i])) return false;
            }
            return true;
        }

        // Whether each thing that was typed can go (one that is empty can: it is asked)
        public bool NameFits { get { return !Has(Name) || NameOk(Name); } }
        public bool WifiNameFits { get { return Has(WifiName) ? WifiNameOk(WifiName) : !Has(WifiKey); } }
        public bool WifiKeyFits { get { return !Has(WifiKey) || WifiKeyOk(WifiKey); } }
        public bool SharingKeyFits { get { return !Sharing || !Has(SharingKey) || SharingKeyOk(SharingKey); } }
        public bool Fits { get { return NameFits && WifiNameFits && WifiKeyFits && SharingKeyFits; } }

        // What was answered, in words
        public string[] Said()
        {
            var said = new List<string>();
            // Translators: the things that were left ready for the first start of Hades, in a list: "language, time zone and Wi-Fi"
            if (Has(Language)) said.Add(L.T("language"));
            if (Has(TimeZone)) said.Add(L.T("time zone"));
            if (Has(Name)) said.Add(L.T("name"));
            if (Has(WifiName)) said.Add(L.T("Wi-Fi"));
            if (Sharing) said.Add(L.T("shared folders"));
            return said.ToArray();
        }

        // ... and for the log, which never has what they say
        public string Fields()
        {
            var said = new List<string>();
            if (Has(Language)) said.Add("language");
            if (Has(TimeZone)) said.Add("timezone");
            if (Has(Name)) said.Add("name");
            if (Has(WifiName)) said.Add(Has(WifiKey) ? "wifi-name wifi-key" : "wifi-name");
            if (Sharing) said.Add(Has(SharingKey) ? "sharing sharing-key" : "sharing");
            return string.Join(" ", said.ToArray());
        }

        // The bytes of the file with these answers
        public byte[] Compose()
        {
            if (!Fits) throw new InvalidOperationException("an answer that is not within its limits");
            var text = new StringBuilder(FirstLine);
            Action<string, string> line = delegate(string field, string value) { if (Has(value)) text.Append(field).Append('=').Append(value).Append('\n'); };
            line("language", Language);
            line("timezone", TimeZone);
            line("name", Name);
            line("wifi-name", WifiName);
            line("wifi-key", WifiKey);
            line("sharing", Sharing ? "on" : null);
            line("sharing-key", Sharing ? SharingKey : null);
            byte[] said = Encoding.UTF8.GetBytes(text.ToString());
            if (said.Length > Bytes) throw new InvalidOperationException("more answers than fit");
            var all = new byte[Bytes];
            for (int i = 0; i < Bytes; ++i) all[i] = i < said.Length ? said[i] : (byte)'\n';
            return all;
        }

        // ---- the file, in the storage of an image

        // Where an image has the file, from the bytes of its storage; null: it has none, or not as it has to be (an image older than this)
        public static Ext4File Find(byte[] storage)
        {
            if (storage == null) return null;
            try
            {
                string why;
                Ext4 fs = Ext4.Open(DiagFolder.Reader(storage), storage.Length, out why);
                Ext4File f = fs == null ? null : fs.Find(File, Bytes, out why);
                if (f == null) { Log.Line("the image takes no answers for its first start: " + why); return null; }
                string has = Encoding.ASCII.GetString(fs.ReadFile(f));
                if (has == FirstLine.PadRight(Bytes, '\n')) return f;
                Log.Line("the file for the answers of the first start is not empty in this image: it is not written");
            }
            catch (Exception e) { Log.Line("the answers of the first start: " + e.Message); }
            return null;
        }

        // What these answers change in the image as it is written
        public List<Patch> Patches(ImagePlan plan)
        {
            if (plan.Answers == null) throw new InvalidDataException(TooOld);
            byte[] all = Compose();
            var list = new List<Patch>();
            int at = 0;
            foreach (long[] r in plan.Answers.Runs)
            {
                var p = new Patch();
                p.Offset = plan.Storage.Start + r[0];
                p.Bytes = Der.Slice(all, at, at + (int)r[1]);
                list.Add(p);
                at += (int)r[1];
            }
            return list;
        }

        public static string TooOld { get { return L.T("This image is older than “Leave it ready”: with a more recent one, Hades does not ask those things."); } }

        // ---- the language and the time zone of this PC, when the person asks for them: the ones of the program and of the clock of Windows

        public void FromThisPc()
        {
            Language = LanguageOf(L.Language, CultureInfo.CurrentUICulture.Name, RegionInfo.CurrentRegion.TwoLetterISORegionName);
            TimeZone = Zones.OfWindows() ?? TimeZone;
        }

        // The language of Hades for one of the installer (English is also what it has where it does not have that of Windows, windows), and for a
        // country where the same language has two
        public static string LanguageOf(string installer, string windows, string country)
        {
            switch (installer)
            {
                case "pt_br": case "pt_pt": case "zh_cn": case "zh_tw": return installer;
                case "ja": return "ja_jp";
                case "ko": return "ko_kr";
                case "es":
                    return Array.IndexOf(new[] { "AR", "UY", "PY" }, country) >= 0 ? "es_ar"
                         : Array.IndexOf(new[] { "MX", "GT", "HN", "SV", "NI", "CR", "PA", "CU", "DO", "PR", "CO", "VE", "EC", "PE", "BO", "CL", "US" }, country) >= 0 ? "es_mx"
                         : "es_es";
                case "fr": return country == "CA" ? "fr_ca" : "fr_fr";
                case "fa": return country == "AF" ? "fa_af" : "fa_ir";
            }
            string start = (installer == "en" ? (windows ?? "").Split('-')[0].ToLowerInvariant() : installer) + "_";
            if (start == "no_") start = "nb_";
            if (start == "sr_") return (windows ?? "").IndexOf("Cyrl", StringComparison.OrdinalIgnoreCase) >= 0 ? "sr_rs" : "sr_rs@latin";
            // (one that the installer has, chosen in English, stays English)
            if (installer == "en" && Array.Exists(L.Codes, delegate(string c) { return c != "en" && (c + "_").StartsWith(start, StringComparison.Ordinal); })) return "en_gb";
            for (int i = 0; i < Languages.GetLength(0); ++i)
                if ((Languages[i, 0] + "_").StartsWith(start, StringComparison.Ordinal)) return Languages[i, 0];
            return "en_gb";
        }
    }

    // The time zones, by their names in the database that every system has (tz): one for each place of its table of countries
    static class Zones
    {
        // the names of the database that this list has under another one (those that Windows still gives)
        static readonly string[,] Older =
        {
            { "Africa/Asmera", "Africa/Asmara" }, { "America/Buenos_Aires", "America/Argentina/Buenos_Aires" }, { "America/Catamarca", "America/Argentina/Catamarca" },
            { "America/Coral_Harbour", "America/Atikokan" }, { "America/Cordoba", "America/Argentina/Cordoba" }, { "America/Godthab", "America/Nuuk" },
            { "America/Indianapolis", "America/Indiana/Indianapolis" }, { "America/Jujuy", "America/Argentina/Jujuy" },
            { "America/Louisville", "America/Kentucky/Louisville" }, { "America/Mendoza", "America/Argentina/Mendoza" }, { "Asia/Calcutta", "Asia/Kolkata" },
            { "Asia/Katmandu", "Asia/Kathmandu" }, { "Asia/Rangoon", "Asia/Yangon" }, { "Asia/Saigon", "Asia/Ho_Chi_Minh" },
            { "Atlantic/Faeroe", "Atlantic/Faroe" }, { "Europe/Kiev", "Europe/Kyiv" }, { "Pacific/Enderbury", "Pacific/Kanton" },
            { "Pacific/Ponape", "Pacific/Pohnpei" }, { "Pacific/Truk", "Pacific/Chuuk" }
        };

        static string[] all;

        public static string[] All { get { return all ?? (all = Unfold(Folded)); } }

        // "Europe/Madrid" as "Madrid, Europe": it is the place that is looked for, and by its first letter that a list is searched
        public static string Shown(string zone)
        {
            string[] parts = zone.Replace('_', ' ').Split('/');
            string place = parts[parts.Length - 1];
            Array.Resize(ref parts, parts.Length - 1);
            return place + ", " + string.Join(", ", parts);
        }

        public static string Known(string zone)
        {
            if (string.IsNullOrEmpty(zone)) return null;
            for (int i = 0; i < Older.GetLength(0); ++i) if (Older[i, 0] == zone) return Older[i, 1];
            return Array.IndexOf(All, zone) >= 0 ? zone : null;
        }

        // The name in the database of the time zone that Windows has, in the country of its settings: Windows brings that table with it
        // (icu.dll, since 2019; on an older one, null, and it is chosen in the list)
        [DllImport("icu.dll", CharSet = CharSet.Unicode, CallingConvention = CallingConvention.Cdecl)]
        static extern int ucal_getTimeZoneIDForWindowsID(string windows, int length, [MarshalAs(UnmanagedType.LPStr)] string country, [Out] char[] zone, int room, ref int error);

        public static string OfWindows() { return Of(TimeZoneInfo.Local.Id, RegionInfo.CurrentRegion.TwoLetterISORegionName); }

        public static string Of(string windows, string country)
        {
            try
            {
                var zone = new char[128];
                int error = 0, n = ucal_getTimeZoneIDForWindowsID(windows, windows.Length, country, zone, zone.Length, ref error);
                return error > 0 || n <= 0 || n > zone.Length ? null : Known(new string(zone, 0, n));
            }
            catch (DllNotFoundException) { return null; }
            catch (EntryPointNotFoundException) { return null; }
        }

        // "Europe: Madrid Paris;America/Argentina: Salta" as the whole names, by place
        static string[] Unfold(string folded)
        {
            var list = new List<string>();
            foreach (string area in folded.Split(';'))
            {
                int at = area.IndexOf(':');
                foreach (string place in area.Substring(at + 1).Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries)) list.Add(area.Substring(0, at) + "/" + place);
            }
            list.Sort(delegate(string a, string b) { return string.CompareOrdinal(Shown(a), Shown(b)); });
            return list.ToArray();
        }

        const string Folded =
            "Africa:Abidjan Accra Addis_Ababa Algiers Asmara Bamako Bangui Banjul Bissau Blantyre Brazzaville Bujumbura Cairo Casablanca " +
            "Ceuta Conakry Dakar Dar_es_Salaam Djibouti Douala El_Aaiun Freetown Gaborone Harare Johannesburg Juba Kampala Khartoum Kigali " +
            "Kinshasa Lagos Libreville Lome Luanda Lubumbashi Lusaka Malabo Maputo Maseru Mbabane Mogadishu Monrovia Nairobi Ndjamena Niamey " +
            "Nouakchott Ouagadougou Porto-Novo Sao_Tome Tripoli Tunis Windhoek;America:Adak Anchorage Anguilla Antigua Araguaina Aruba " +
            "Asuncion Atikokan Bahia Bahia_Banderas Barbados Belem Belize Blanc-Sablon Boa_Vista Bogota Boise Cambridge_Bay Campo_Grande " +
            "Cancun Caracas Cayenne Cayman Chicago Chihuahua Ciudad_Juarez Costa_Rica Coyhaique Creston Cuiaba Curacao Danmarkshavn Dawson " +
            "Dawson_Creek Denver Detroit Dominica Edmonton Eirunepe El_Salvador Fort_Nelson Fortaleza Glace_Bay Goose_Bay Grand_Turk Grenada " +
            "Guadeloupe Guatemala Guayaquil Guyana Halifax Havana Hermosillo Inuvik Iqaluit Jamaica Juneau Kralendijk La_Paz Lima " +
            "Los_Angeles Lower_Princes Maceio Managua Manaus Marigot Martinique Matamoros Mazatlan Menominee Merida Metlakatla Mexico_City " +
            "Miquelon Moncton Monterrey Montevideo Montserrat Nassau New_York Nome Noronha Nuuk Ojinaga Panama Paramaribo Phoenix " +
            "Port-au-Prince Port_of_Spain Porto_Velho Puerto_Rico Punta_Arenas Rankin_Inlet Recife Regina Resolute Rio_Branco Santarem " +
            "Santiago Santo_Domingo Sao_Paulo Scoresbysund Sitka St_Barthelemy St_Johns St_Kitts St_Lucia St_Thomas St_Vincent Swift_Current " +
            "Tegucigalpa Thule Tijuana Toronto Tortola Vancouver Whitehorse Winnipeg Yakutat;America/Argentina:Buenos_Aires Catamarca " +
            "Cordoba Jujuy La_Rioja Mendoza Rio_Gallegos Salta San_Juan San_Luis Tucuman Ushuaia;America/Indiana:Indianapolis Knox Marengo " +
            "Petersburg Tell_City Vevay Vincennes Winamac;America/Kentucky:Louisville Monticello;America/North_Dakota:Beulah Center " +
            "New_Salem;Antarctica:Casey Davis DumontDUrville Macquarie Mawson McMurdo Palmer Rothera Syowa Troll " +
            "Vostok;Arctic:Longyearbyen;Asia:Aden Almaty Amman Anadyr Aqtau Aqtobe Ashgabat Atyrau Baghdad Bahrain Baku Bangkok Barnaul " +
            "Beirut Bishkek Brunei Chita Colombo Damascus Dhaka Dili Dubai Dushanbe Famagusta Gaza Hebron Ho_Chi_Minh Hong_Kong Hovd Irkutsk " +
            "Jakarta Jayapura Jerusalem Kabul Kamchatka Karachi Kathmandu Khandyga Kolkata Krasnoyarsk Kuala_Lumpur Kuching Kuwait Macau " +
            "Magadan Makassar Manila Muscat Nicosia Novokuznetsk Novosibirsk Omsk Oral Phnom_Penh Pontianak Pyongyang Qatar Qostanay " +
            "Qyzylorda Riyadh Sakhalin Samarkand Seoul Shanghai Singapore Srednekolymsk Taipei Tashkent Tbilisi Tehran Thimphu Tokyo Tomsk " +
            "Ulaanbaatar Urumqi Ust-Nera Vientiane Vladivostok Yakutsk Yangon Yekaterinburg Yerevan;Atlantic:Azores Bermuda Canary " +
            "Cape_Verde Faroe Madeira Reykjavik South_Georgia St_Helena Stanley;Australia:Adelaide Brisbane Broken_Hill Darwin Eucla Hobart " +
            "Lindeman Lord_Howe Melbourne Perth Sydney;Europe:Amsterdam Andorra Astrakhan Athens Belgrade Berlin Bratislava Brussels " +
            "Bucharest Budapest Busingen Chisinau Copenhagen Dublin Gibraltar Guernsey Helsinki Isle_of_Man Istanbul Jersey Kaliningrad " +
            "Kirov Kyiv Lisbon Ljubljana London Luxembourg Madrid Malta Mariehamn Minsk Monaco Moscow Oslo Paris Podgorica Prague Riga Rome " +
            "Samara San_Marino Sarajevo Saratov Simferopol Skopje Sofia Stockholm Tallinn Tirane Ulyanovsk Vaduz Vatican Vienna Vilnius " +
            "Volgograd Warsaw Zagreb Zurich;Indian:Antananarivo Chagos Christmas Cocos Comoro Kerguelen Mahe Maldives Mauritius Mayotte " +
            "Reunion;Pacific:Apia Auckland Bougainville Chatham Chuuk Easter Efate Fakaofo Fiji Funafuti Galapagos Gambier Guadalcanal Guam " +
            "Honolulu Kanton Kiritimati Kosrae Kwajalein Majuro Marquesas Midway Nauru Niue Norfolk Noumea Pago_Pago Palau Pitcairn Pohnpei " +
            "Port_Moresby Rarotonga Saipan Tahiti Tarawa Tongatapu Wake Wallis";
    }
}
