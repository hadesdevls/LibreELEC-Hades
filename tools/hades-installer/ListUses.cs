// LibreELEC Hades installer for Windows: what a built program can use of the outside, read from the program itself and not from its source:
// the functions of Windows that it calls, the parts of .NET that start programs, open addresses, read the registry or WMI or load code, and
// the addresses, keys, queries and programs that its texts name. build.ps1 compares the list with uses.txt, which is what was reviewed, and
// stops where they are not the same. A tool of the build: it is in neither program, and it runs nothing of the program that it reads.
// Usage: ListUses.exe PROGRAM
// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026-present Hades
using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;

static class ListUses
{
    // The types of .NET that are watched, by the start of their full names
    static readonly string[] Watched = {
        "System.Diagnostics.Process", "System.Net.", "System.Web", "System.ServiceModel", "System.ServiceProcess", "System.Management.", "Microsoft.Win32.Registry",
        "Microsoft.Win32.SystemEvents", "Microsoft.CSharp", "Microsoft.VisualBasic", "System.CodeDom", "System.Reflection.", "System.Activator", "System.AppDomain",
        "System.Runtime.Remoting", "System.Runtime.Serialization", "System.Security.Cryptography.ProtectedData", "System.Security.Principal", "System.IO.Pipes",
        "System.IO.MemoryMappedFiles", "System.IO.FileSystemWatcher", "System.Windows.Forms.Clipboard", "System.Windows.Forms.SendKeys", "System.Windows.Forms.WebBrowser",
        "System.Linq.Expressions", "System.Messaging", "System.DirectoryServices", "System.Threading.Mutex"
    };
    // ... and single members of others
    static readonly string[] Members = {
        "System.Runtime.InteropServices.Marshal.GetDelegateForFunctionPointer", "System.Runtime.InteropServices.Marshal.GetActiveObject",
        "System.Runtime.InteropServices.Marshal.BindToMoniker", "System.Drawing.Graphics.CopyFromScreen", "System.Type.InvokeMember", "System.Type.GetType",
        "System.Type.GetTypeFromProgID", "System.Type.GetTypeFromCLSID", "System.Environment.GetEnvironmentVariables", "System.Environment.SetEnvironmentVariable",
        "System.IO.File.SetAttributes", "System.Windows.Forms.Application.Restart", "System.Windows.Forms.Application.AddMessageFilter",
        "System.Windows.Forms.TextBoxBase.Copy", "System.Windows.Forms.TextBoxBase.Cut", "System.Windows.Forms.TextBoxBase.Paste"
    };
    // ... and texts: addresses and names of servers, places of the registry and of WMI, and names of programs and of scripts
    static readonly Regex Named = new Regex(@"://|\bSELECT\b.*\bFROM\b|^\\\\\.\\root|^root\\|\w\.(com|net|org|io|dev|app)\b|\b(HKEY_|SOFTWARE\\|SYSTEM\\)", RegexOptions.IgnoreCase);
    static readonly Regex Program = new Regex(@"[\w.-]*\.(exe|dll|cmd|bat|ps1|vbs|msi|sys)\b", RegexOptions.IgnoreCase);

    static int Main(string[] args)
    {
        string path = Path.GetFullPath(args[0]);
        Assembly program = Assembly.ReflectionOnlyLoad(File.ReadAllBytes(path));
        AppDomain.CurrentDomain.ReflectionOnlyAssemblyResolve += delegate(object s, ResolveEventArgs e) { return Assembly.ReflectionOnlyLoad(e.Name); };
        var uses = new SortedDictionary<string, bool>(StringComparer.Ordinal);
        const BindingFlags all = BindingFlags.Static | BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.DeclaredOnly;
        foreach (Type t in program.GetTypes())
            foreach (MethodInfo m in t.GetMethods(all))
            {
                if ((m.Attributes & MethodAttributes.PinvokeImpl) == 0) continue;
                string dll = null, entry = m.Name;
                foreach (CustomAttributeData a in CustomAttributeData.GetCustomAttributes(m))
                {
                    if (a.Constructor.DeclaringType.FullName != typeof(DllImportAttribute).FullName) continue;
                    dll = (string)a.ConstructorArguments[0].Value;
                    foreach (CustomAttributeNamedArgument n in a.NamedArguments) if (n.MemberInfo.Name == "EntryPoint") entry = (string)n.TypedValue.Value;
                }
                uses["function " + (dll ?? "?").ToLowerInvariant() + " " + entry] = true;
            }
        Module module = program.ManifestModule;
        foreach (AssemblyName a in program.GetReferencedAssemblies()) uses["library " + a.Name] = true;
        // (what stands for the type of a generic that is used inside another one, whose name is all that is wanted here)
        Type any = module.GetTypes()[0];
        var context = new[] { any, any, any, any };
        // the table of the members of other assemblies that its code names (0x0A), to its end
        for (int i = 1; ; ++i)
        {
            MemberInfo m;
            try { m = module.ResolveMember(0x0A000000 | i, context, context); }
            catch (ArgumentOutOfRangeException) { break; }
            if (m.DeclaringType == null) { uses["member ? " + m.Name] = true; continue; }
            string type = m.DeclaringType.IsGenericType ? m.DeclaringType.GetGenericTypeDefinition().FullName : m.DeclaringType.FullName, name = type + "." + m.Name;
            if (Array.Exists(Watched, delegate(string w) { return type.StartsWith(w, StringComparison.Ordinal); }) || Array.IndexOf(Members, name) >= 0) uses["member " + name] = true;
        }
        // its texts (the heap of the strings of its code), one after the other: the length of each says where the next is
        for (int at = 1; ; )
        {
            string s;
            try { s = module.ResolveString(0x70000000 | at); }
            catch (ArgumentException) { break; }
            int bytes = 2 * s.Length + 1;
            at += bytes + (bytes < 0x80 ? 1 : bytes < 0x4000 ? 2 : 4);
            if (Named.IsMatch(s)) uses["text " + s.Replace("\r", "").Replace('\n', ' ').Trim()] = true;
            else foreach (Match m in Program.Matches(s)) uses["name " + m.Value] = true;
        }
        foreach (string u in uses.Keys) Console.Out.WriteLine(u);
        return 0;
    }
}
