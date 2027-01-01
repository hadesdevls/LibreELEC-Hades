# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Builds the installer with the C# compiler that Windows itself brings (.NET Framework 4): nothing is installed or
# downloaded. Two programs, from the same sources:
#   LibreELEC-Hades-Installer.exe        the installer, the one that is published: without the tests;
#   LibreELEC-Hades-Installer-tests.exe  the same installer with its tests (--selftest, --capture, --vhd-test, the
#                                        --simulate-* commands, --make-test-image), built with /define:HADES_TESTS.
# The tests carry data that is no part of the installer: a throw-away private key, certificates and small disk images
# that they write to files. In the published program the words of the tests only say where the tests are. Installing,
# updating and removing are the same code in both.
# Usage: build.ps1 [-Out <directory>]   (-Salida, its first name, still works)
param([Alias('Salida')][string]$Out = (Join-Path $PSScriptRoot 'bin'))
$ErrorActionPreference = 'Stop'
$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (-not (Test-Path -LiteralPath $csc)) { throw "The C# compiler of Windows was not found: $csc" }
New-Item -ItemType Directory -Force $Out | Out-Null
$product = 'AssemblyInfo.cs', 'Model.cs', 'Image.cs', 'BootMenus.cs', 'Diagnostics.cs', 'Disks.cs', 'SecureBoot.cs', 'Ext4.cs', 'Luks.cs', 'Fat.cs',
           'SecureJob.cs', 'Operations.cs', 'Ui.cs', 'Parts.cs', 'Signature.cs', 'Download.cs', 'Confirm.cs', 'Window.cs', 'WindowLayout.cs',
           'WindowWork.cs', 'WindowAsk.cs', 'WindowDone.cs', 'WindowTools.cs', 'PageTools.cs', 'PcLook.cs', 'PageLook.cs', 'Pace.cs', 'Check.cs', 'PageCheck.cs', 'DiagCopy.cs', 'PageDiag.cs', 'Ext4Tree.cs', 'SettingsCopy.cs', 'Setup.cs', 'Field.cs', 'PageCopy.cs',
           'PageSetup.cs', 'PageFilms.cs', 'PageMove.cs', 'Qr.cs', 'PhoneKey.cs', 'PageKey.cs', 'DiskMap.cs', 'FirmwareBoot.cs', 'Program.cs',
           'Texts.cs', 'Mirror.cs', 'Ids.cs', 'DriveSecret.cs', 'Pieces.cs', 'ExFat.cs', 'Films.cs', 'Move.cs', 'MoveWork.cs', 'Overwrite.cs', 'Trouble.cs', 'SecureSheet.cs', 'GoBack.cs', 'PageBack.cs'
$tests = 'TestVectors.cs', 'SecureBootTests.cs', 'SecureBootCapture.cs', 'SecureBootVhd.cs', 'Tests.cs', 'BootTests.cs', 'VhdTest.cs',
         'FirmwareBootTests.cs', 'SignatureTests.cs', 'DownloadTests.cs', 'IdsTests.cs', 'DriveVectors.cs', 'DriveTests.cs', 'SameTests.cs', 'WindowTests.cs',
         'WindowForTests.cs', 'ToolTests.cs', 'CheckTests.cs', 'SettingsVectors.cs', 'SetupTests.cs', 'MoveVectors.cs',
         'MoveTests.cs', 'LuksTests.cs', 'KeyVectors.cs', 'KeyTests.cs', 'BackTests.cs', 'TroubleTests.cs'
# The sources are UTF-8 without a byte order mark: /codepage says so, or the accents and quotes of the texts
# would depend on what the compiler guesses.
# There is no /deterministic: the compiler that Windows brings is the one of C# 5 (.NET Framework 4), which does
# not have that option (nor /pathmap: they came with the Roslyn compiler), and an option that it does not know
# stops the build. Two builds of the same sources can therefore differ in their bytes.
# The catalogs of the texts (texts/<language>.po, which texts.py makes and checks) go into the program as resources, one for
# each language but English (the language of the sources): the installer is still one file.
$catalogs = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'texts') -File | Where-Object { $_.Extension -eq '.po' } |
              Sort-Object Name | ForEach-Object { "/resource:$($_.FullName),Hades.Installer.texts.$($_.Name)" })
# ... and so do the typeface of the window and its picture (look, which make-fonts.py and make-eclipse.py make), as they are.
$look = @('jost-regular.ttf', 'jost-medium.ttf', 'jost-semibold.ttf', 'jost-digits.ttf', 'eclipse.jpg' |
          ForEach-Object { "/resource:$(Join-Path (Join-Path $PSScriptRoot 'look') $_),Hades.Installer.$_" })
if ($catalogs.Count -ne 17) { throw "texts has $($catalogs.Count) catalogs, not the 17 of the languages of the installer other than English" }
# The version of the program is said twice: in the assembly (AssemblyInfo.cs, what Explorer shows) and in the identity that
# the manifest gives Windows (app.manifest). They are one number: a release raises both.
$assemblyVersion = [regex]::Match([System.IO.File]::ReadAllText((Join-Path $PSScriptRoot 'AssemblyInfo.cs')),
                                  'AssemblyVersion\("([0-9.]+)"\)').Groups[1].Value
$manifestVersion = ([xml][System.IO.File]::ReadAllText((Join-Path $PSScriptRoot 'app.manifest'))).assembly.assemblyIdentity.version
if (-not $assemblyVersion -or $assemblyVersion -ne $manifestVersion)
{
  throw "app.manifest says $manifestVersion and AssemblyInfo.cs $assemblyVersion`: a release raises both"
}
function Build-Installer([string]$name, [string[]]$files, [string[]]$extra)
{
  $exe = Join-Path $Out $name
  $sources = $files | ForEach-Object { Join-Path $PSScriptRoot $_ }
  & $csc /nologo /target:winexe /platform:anycpu /optimize+ /warn:4 /warnaserror+ /codepage:65001 @extra `
    "/win32manifest:$(Join-Path $PSScriptRoot 'app.manifest')" "/win32icon:$(Join-Path $PSScriptRoot 'app.ico')" `
    "/resource:$(Join-Path $PSScriptRoot 'app.ico'),Hades.Installer.app.ico" @catalogs @look "/out:$exe" `
    /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /r:System.Management.dll /r:System.Numerics.dll $sources | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "The build of $name failed ($LASTEXITCODE)" }
  $exe
}
$published = Build-Installer 'LibreELEC-Hades-Installer.exe' $product @()
$withTests = Build-Installer 'LibreELEC-Hades-Installer-tests.exe' ($product + $tests) @('/define:HADES_TESTS')
# The published program must carry nothing of the tests: no piece of the data of TestVectors.cs, DriveVectors.cs, SettingsVectors.cs, MoveVectors.cs and KeyVectors.cs (40
# characters of each of their values: the test key, the certificates, the packed images, the hashes), no PEM key (the header followed by
# its body; the installer itself writes and reads the PEM of the key that it makes for a PC, so the header alone is
# its own), no packed image (gzip in base64 starts "H4sI"), and no class of the tests. Strings of a .NET program are
# UTF-16 and its names UTF-8, so both are looked for.
$bytes = [System.IO.File]::ReadAllBytes($published)
$text = [System.Text.Encoding]::GetEncoding(28591).GetString($bytes)
$wide = [System.Text.Encoding]::Unicode.GetString($bytes, 0, $bytes.Length - ($bytes.Length % 2)) +
        [System.Text.Encoding]::Unicode.GetString($bytes, 1, ($bytes.Length - 1) - (($bytes.Length - 1) % 2))
$words = @("PRIVATE KEY-----`nMII", 'H4sI', 'SbVectors', 'SelfTest', 'VhdTest', 'FakeFirmware', 'TestKeyPem', 'Ext4Small', 'Ext4Big', 'SignatureVectors',
           'DriveVectors', 'Ext4Drive4k', 'Ext4Drive1k', 'SettingsVectors', 'MoveVectors', 'KeyVectors')
foreach ($file in @(@('TestVectors.cs', 9), @('DriveVectors.cs', 2), @('SettingsVectors.cs', 3), @('MoveVectors.cs', 1), @('KeyVectors.cs', 7)))
{
  $before = $words.Count
  $vectors = [System.IO.File]::ReadAllText((Join-Path $PSScriptRoot $file[0]))
  foreach ($m in [regex]::Matches($vectors, '"([^"]{64,})"')) { $words += [regex]::Match($m.Groups[1].Value, '(?<!\\)[A-Za-z0-9+/=]{40}').Value }
  if ($words.Count - $before -lt $file[1]) { throw "$($file[0]) gave $($words.Count - $before) values to look for, not the $($file[1]) or more that it has" }
}
foreach ($word in $words)
{
  if ($word.Length -eq 0 -or $text.Contains($word) -or $wide.Contains($word)) { throw "The published program carries '$word', which belongs to the tests" }
}
# What the published program can use of the outside is a closed list, uses.txt, where each use was reviewed: the functions of Windows, the
# parts of .NET that start programs, open addresses, read the registry or WMI or load code, and the addresses, keys, queries and programs
# that its texts name. It is read from the program that was built (ListUses.cs), and one use more, or one less, stops the build: whoever
# adds it writes it in uses.txt, with what it is for.
$list = Join-Path $Out 'ListUses.exe'
& $csc /nologo /target:exe /platform:anycpu /warn:4 /warnaserror+ /codepage:65001 "/out:$list" (Join-Path $PSScriptRoot 'ListUses.cs') | Out-Host
if ($LASTEXITCODE -ne 0) { throw "The build of ListUses.exe failed ($LASTEXITCODE)" }
$uses = @(& $list $published)
if ($LASTEXITCODE -ne 0 -or $uses.Count -lt 50) { throw "ListUses.exe could not read the published program ($LASTEXITCODE)" }
Remove-Item -LiteralPath $list
$reviewed = @([System.IO.File]::ReadAllLines((Join-Path $PSScriptRoot 'uses.txt')) | Where-Object { $_ -and -not $_.StartsWith('#') })
$new = @($uses | Where-Object { $reviewed -cnotcontains $_ })
$gone = @($reviewed | Where-Object { $uses -cnotcontains $_ })
if ($new.Count) { throw "The published program uses what is not in uses.txt, the list of what was reviewed:`n  $($new -join "`n  ")" }
if ($gone.Count) { throw "uses.txt lists what the published program does not use any more:`n  $($gone -join "`n  ")" }
$published
$withTests
