<#
.SYNOPSIS
  Local check before pushing: compares what the push would publish against the real identifiers
  on this PC. Issues #241 and #243.

.DESCRIPTION
  The replay fixtures (tests/fixtures/hardware-replay) come from real operator sessions and the
  repository is public. The shape checks in the C# tests (HardwareReplayAnonymizationRules.Scan)
  cannot find a value whose shape is unremarkable, such as a 7-character body serial or an
  approval GUID. This script closes that gap.

  Real values are read at run time and kept in memory only:
    - the records under %LOCALAPPDATA%\A0CameraStitcher (IDs, hashes, run IDs, sizes, dates, paths)
    - EXIF of the original photographs found there and in the export folders named in the records
      (owner, serials, dates, unique ID, maker note), read only
    - the registry (Nikon USB / WPD device keys, registered owner)
    - the environment (PC name, user profile paths)
    - the local list leak-check-needles.txt in the same folder (not tracked by git; UTF-8, or UTF-16
      with a byte order mark; one value per line, lines that start with '#' or with the full-width
      number sign (U+FF03) and empty lines are skipped, surrounding spaces removed; a comment after a
      value is not supported, so a value cannot hold a space followed by '#', nor the full-width
      number sign anywhere; a '#' with no space before it, as in a device name, is a value):
      values that no record holds, such as the names of the other PCs. The run prints whether the
      list was not found, is empty, or holds values (read, added, dropped as too short or as repeated
      within the list, ignoring case). A line that cannot be read as a value (a control or invisible
      character, including the tag characters of the supplementary planes; a '#' after a space of
      any width, or U+FF03 anywhere in the value; a file that is not valid text in its encoding; a
      UTF-32 file, which is not read) would otherwise drop out of the comparison
      unnoticed, so the check stops instead (exit 2); for an invisible character the line is to be
      typed again by hand, because a copied name can carry one. When the records exist but the list adds not a
      single value (not found, empty, only comments, only values shorter than 4 characters), the
      check cannot verify (exit 2) unless -MissingLocalList Warn is given, which goes on with a
      warning that is repeated after the summary (the default is set once, in
      DefaultMissingLocalList; what a list that exists but adds nothing does is set once, in
      EmptyLocalListAction). Values shorter than 4 characters are not compared and are reported with
      a warning after the summary.
  Nothing is written to disk and no value or hash of one is stored in the repository. Output has
  only labels (category#number) and locations (commit, file, line). Values are never printed;
  neither are absolute paths or the messages of exceptions.

  What is compared (the content a push publishes): for every commit in <Base>..<Head>, the commit
  message, the author and committer name and e-mail, every path the commit touches (a rename
  counts both its old and its new path), the added lines of the diff, the decoded text of hex and
  base64 strings found in added lines (including terminalResultHex), and the decoded content of
  every added or changed .b64 file. Each needle is also tried as dashed GUID, as hex of its UTF-8
  and of its UTF-16LE bytes, and as base64 in the three alignments. The added lines are also read
  in normalized forms: hex written with separators or as 0x / \x arrays (decoded as UTF-8, Latin-1
  and UTF-16LE), JSON, URL and HTML escapes restored, and the lines joined without line breaks and
  indentation (so a value wrapped over two lines, or a base64 string wrapped at 76 characters, is
  still found). A decoded base64 or hex string that starts like an image (JPEG, PNG, GIF, TIFF,
  WebP) is reported as a hit, unless it is one of the three pinned fixture dummy images (by SHA-256,
  the same list as PinnedSha256 in the C# fixture check) that sits in tests/fixtures/hardware-replay/images/.
  A .b64 file is accepted only as such a pinned dummy at that path; any other .b64 file is a hit.
  Binary files in the range are reported as hits. So is every path that touches a file named
  a0_live_view_map_values.hpp (the header the configure step writes; any depth, any case, a rename
  counts its old path too): it holds real values, and its name alone is the hit, whatever it holds.
  A merge commit is compared by what was changed while merging: the difference between the
  automatic merge and the merge as committed (git show --remerge-diff), read like the diff of any
  other commit (its added lines, paths, binary files and .b64 files). A merge that equals its
  automatic merge adds nothing. A merge of more than two parents, or one that git cannot remerge
  (git older than 2.36, or anything git writes to stderr during the remerge, even with exit 0),
  cannot be verified.
  -IncludeChangedFiles also compares the whole working tree content of every file the range
  touches.

  Exit codes: 0 = no hits, 1 = hits (judge each: a hit may be a false positive such as a real date
  that also appears in prose, but a real value must not be pushed), 2 = could not verify
  (no local source data, no body serial number to compare, a photograph folder that was too large
  to read completely, a merge commit that cannot be inspected, a range <Base>..<Head> that holds no
  commit, a local list that cannot be read in full, a local list that is missing or adds no value
  when it is required, or an error). Treat 2 as "do not push".

  The check refuses to call a push clean when it has no body serial number to look for (neither
  from the EXIF of a photograph nor from the Nikon USB / WPD registry entries of this PC): a PC
  without the original photographs and without the camera's registry entries cannot verify.

.PARAMETER Base
  The revision the push starts from. Default: the upstream of the current branch, otherwise
  origin/main.

.PARAMETER Head
  The last revision to publish. Default: HEAD.

.PARAMETER ExtraNeedle
  Extra values to look for (for example an approval reference you know by heart). They stay in
  memory, but they are on this command line, so prefer the automatic sources.

.PARAMETER ExtraPhotoRoot
  Extra folders searched for original photographs (*.jpg, *.jpeg) whose EXIF is read.

.PARAMETER NoLocalSources
  Only valid together with -SelfTest. In a normal run it is refused (exit 2): skipping the real
  values is not a way to get a clean result.

.PARAMETER MissingLocalList
  What to do when the records exist but the local list (leak-check-needles.txt) is missing or adds no
  value: Require stops with exit 2, Warn goes on with a warning (the values that no record holds are
  then not compared). Only the exact text Require or Warn is accepted; any other text is exit 2.
  Without the parameter, DefaultMissingLocalList at the top of the script decides. Order of
  precedence: an explicit Require always stops (EmptyLocalListAction cannot loosen it); an explicit
  Warn goes on; without the parameter, a list that exists but adds no value goes on with a warning
  if EmptyLocalListAction is Warn, and otherwise the default decides. Use Warn only with
  the owner's approval, on a PC that has no other PC.

.PARAMETER SelfTest
  Runs the check against a throw-away repository with invented values and reports PASS or FAIL.
  Needs no local source data.

.EXAMPLE
  pwsh -NoProfile -File scripts/Test-ReplayFixtureLeak.ps1 -Base origin/main
#>
#Requires -Version 7.2
[CmdletBinding()]
param(
    [string]$Base,
    [string]$Head = 'HEAD',
    [string]$RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path,
    [string]$SourceRoot = (Join-Path $env:LOCALAPPDATA 'A0CameraStitcher'),
    [string[]]$ExtraNeedle = @(),
    [string[]]$ExtraPhotoRoot = @(),
    [switch]$IncludeChangedFiles,
    [switch]$NoLocalSources,
    [string]$MissingLocalList = '',
    [switch]$SelfTest
)

$ErrorActionPreference = 'Stop'
$script:Utf8 = [Text.UTF8Encoding]::new($false)
$script:Latin1 = [Text.Encoding]::Latin1
$script:Utf16 = [Text.Encoding]::Unicode
# More photographs than this under one folder cannot be read completely: report it (exit 2).
$script:MaxPhotosPerRoot = 2000
# The local list of extra values in the source folder (not tracked by git; see .DESCRIPTION).
$script:LocalNeedleListName = 'leak-check-needles.txt'
# What a run does when the records exist but the local list does not, or the list adds no value (see
# EmptyLocalListAction below): 'Require' = exit 2 (cannot verify), 'Warn' = print a conspicuous warning and
# go on. Only the exact text Require or Warn is accepted here and in -MissingLocalList; any other text is
# exit 2. -MissingLocalList overrides it for one run. This is the only place that sets the default.
$script:DefaultMissingLocalList = 'Require'
# What a run does when the local list exists but adds no value (empty, comments only, only values shorter
# than 4 characters): 'Stop' = the same as a missing list (exit 2 under Require, a warning under Warn);
# 'Warn' = go on with a warning after the summary, unless -MissingLocalList Require is given on the
# command line (an explicit Require always stops). Only the exact text 'Warn' goes on; any other text
# stops. This is the only place that sets it.
$script:EmptyLocalListAction = 'Stop'
# The full-width number sign (U+FF03): a line that starts with it is a comment line, like one that starts with '#'.
$script:FullWidthNumberSign = [string][char]0xFF03
# The notice the fixture dummy images carry (the self test builds its invented dummies with it; the
# check itself does not accept an image because of the notice).
$script:SyntheticImageNotice = 'A0 replay fixture: synthetic image, not a photograph'
# The only images the check accepts: the three fixture dummies, by SHA-256, and only as
# tests/fixtures/hardware-replay/images/<name>.jpg.b64. This is a copy of PinnedSha256 in
# tests/m3/OperatorShellTests/HardwareReplayFixtures.cs; the OperatorShellTests compare the two
# copies, so changing a dummy image means changing both places.
$script:PinnedImageSha256 = @(
    '7be3a2b90fdc9e6d8c7bcc87985aa7893f3192e8562a941f6b9b05c89b3e79c6'   # single-cam-a
    'febcdb554f3a14f918f2cae41130d254edd38f9c207b16f24e787249a2981b19'   # dual-cam-a
    '7c6ff5ee413bf1eca56ecef055fbfe58e42af688c1c04d60342038af701a0eda'   # dual-cam-b
)
$script:PinnedImageDirectory = 'tests/fixtures/hardware-replay/images/'
# This script, as the repository path whose hash list is compared between a commit and its parent (#266 L-4).
$script:PinnedListScript = 'scripts/Test-ReplayFixtureLeak.ps1'
# A decoded string shorter than this is a header, not a picture (the array of a JPEG header in code, say).
# It stays below one line of wrapped base64 (48 bytes at 64 columns, 57 at 76) so that each line of a
# wrapped picture is still checked on its own when joining the lines shifts the start of the picture.
$script:MinEmbeddedImageBytes = 32
# Hashes of the pinned dummy images that sit at the pinned path at Head (set for each range; see Get-HeadPinnedImageHashes).
$script:AllowedImageSha256 = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
# The header that the configure step of a build folder writes (S of the Live View; see cmake/a0_live_view_map.cmake).
# It holds the real values, so a tracked file of this name, at any depth and under any case, is a hit by its name
# alone (a forced add, or a build folder placed inside the repository, is not stopped by .gitignore). A path
# that touches it counts too, whether the commit adds, changes, deletes or renames it away.
$script:GeneratedHeaderName = 'a0_live_view_map_values.hpp'

# Plain English words that are also short account or owner names. A short plain-word needle is
# skipped only when it equals the account name (the profile path forms cover that) or is listed
# here; any other short word is compared as a whole word, case-sensitively.
$script:GenericWords = @(
    'user', 'users', 'admin', 'administrator', 'owner', 'test', 'tester', 'demo', 'guest', 'home',
    'host', 'name', 'none', 'null', 'temp', 'work', 'info', 'data', 'main', 'root', 'this', 'that',
    'nikon', 'camera', 'photo', 'photos', 'local', 'public', 'default', 'system', 'unknown', 'n/a')

# A thrown error whose message is fixed text only (no path, no value, no tool output).
function New-SafeError {
    param([string]$Message)
    $e = [System.InvalidOperationException]::new($Message)
    $e.Data['SafeMessage'] = $Message
    return $e
}

# ------------------------------------------------------------------ needles

function New-NeedleSet {
    [pscustomobject]@{
        List  = [System.Collections.Generic.List[object]]::new()
        Seen  = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        Count = @{}
        Skipped = @{}
    }
}

function Add-Needle {
    param($Set, [string]$Value, [string]$Category, [string]$AccountName = $env:USERNAME)
    if ([string]::IsNullOrWhiteSpace($Value)) { return }
    $Value = $Value.Trim()
    if ($Value.Length -lt 4) { return }
    $strict = $false
    # A short plain word (an account or owner name such as a bare first name) matches ordinary
    # prose. It is skipped only when it is the account name (the profile path forms below cover
    # the real exposure) or a generic word; otherwise it is kept and compared as a whole word,
    # case-sensitively.
    if ($Category -in 'regowner', 'username', 'pcname' -and $Value.Length -lt 5 -and $Value -match '^[A-Za-z]+$') {
        $reason = $null
        if (-not [string]::IsNullOrWhiteSpace($AccountName) -and $Value -ieq $AccountName) { $reason = 'account name' }
        elseif ($script:GenericWords -contains $Value.ToLowerInvariant()) { $reason = 'generic word' }
        if ($reason) {
            $key = "$Category ($reason)"
            if (-not $Set.Skipped.ContainsKey($key)) { $Set.Skipped[$key] = 0 }
            $Set.Skipped[$key]++
            return
        }
        $strict = $true
    }
    if (-not $Set.Seen.Add($Value)) { return }
    if (-not $Set.Count.ContainsKey($Category)) { $Set.Count[$Category] = 0 }
    $Set.Count[$Category]++
    $Set.List.Add([pscustomobject]@{ Value = $Value; Category = $Category; Label = "$Category#$($Set.Count[$Category])"; Strict = $strict })
}

# A serial number as read, and without its leading zeros (USB / WPD identifiers pad the serial
# that EXIF and the camera menu show without padding).
function Add-SerialNeedle {
    param($Set, [string]$Value, [string]$Category)
    if ([string]::IsNullOrWhiteSpace($Value)) { return }
    $Value = $Value.Trim()
    Add-Needle $Set $Value $Category
    $trimmed = $Value.TrimStart('0')
    if ($trimmed -ne $Value) { Add-Needle $Set $trimmed $Category }
}

# The name of a USB / WPD device instance. A name with an '&' is an ID Windows made up because the
# device has no serial number (6&1a2b3c4d&0&1): it is compared like a serial, but it does not say
# which camera body it is, so it has a category of its own and does not count as a body serial.
function Add-UsbInstanceNeedle {
    param($Set, [string]$Value)
    if ([string]::IsNullOrWhiteSpace($Value)) { return }
    $category = if ($Value.Contains('&')) { 'usb-instance' } else { 'usb-serial' }
    Add-SerialNeedle $Set $Value $category
}

# Registry key names of Nikon USB / WPD devices: the serial sits after VID_04B0&PID_xxxx.
function Add-DeviceNameNeedles {
    param($Set, [string]$Name)
    if ($Name -match '(?i)VID_04B0&PID_[0-9A-F]{4}[#\\]([^#\\]+)') {
        Add-UsbInstanceNeedle $Set $Matches[1]
        Add-Needle $Set $Name 'wpd-devicekey'
        return $true
    }
    return $false
}

$script:TextExtensions = @('.json', '.jsonl', '.txt', '.log', '.md', '.csv', '.yaml', '.yml', '.xml', '.ini', '')

function Add-NeedlesFromText {
    param($Set, [string]$Text, $ExportDirs)
    foreach ($m in [regex]::Matches($Text, '(?i)(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])')) { Add-Needle $Set $m.Value.ToLowerInvariant() 'hex64' }
    foreach ($m in [regex]::Matches($Text, '(?i)(?<![0-9a-f])[0-9a-f]{32}(?![0-9a-f])')) { Add-Needle $Set $m.Value.ToLowerInvariant() 'hex32' }
    foreach ($m in [regex]::Matches($Text, '(?:dual-leg-CAM-[AB]-)?run-\d{13}-\d+|hybrid-tx-\d{13}-\d+')) { Add-Needle $Set $m.Value 'runid' }
    foreach ($m in [regex]::Matches($Text, '(?<!\d)\d{13}(?!\d)')) { Add-Needle $Set $m.Value 'epoch13' }
    foreach ($m in [regex]::Matches($Text, '(?<!\d)1[5-9]\d{8}(?!\d)')) { Add-Needle $Set $m.Value 'epoch10' }
    foreach ($m in [regex]::Matches($Text, 'app:[0-9a-fA-F]{32}')) { Add-Needle $Set $m.Value 'approvalref' }
    foreach ($m in [regex]::Matches($Text, '[A-Za-z0-9]+(?:-[A-Za-z0-9]+)*-\d{8}')) { Add-Needle $Set $m.Value 'profileid' }
    foreach ($m in [regex]::Matches($Text, '"(?:bytes|originalSizeBytes|sizeBytes)"\s*:\s*(\d{5,})')) { Add-Needle $Set $m.Groups[1].Value 'origsize' }
    foreach ($m in [regex]::Matches($Text, '(?<!\d)20\d{2}(?:0[1-9]|1[0-2])(?:0[1-9]|[12]\d|3[01])(?!\d)')) { Add-Needle $Set $m.Value 'date8' }
    foreach ($m in [regex]::Matches($Text, '20\d{2}-\d{2}-\d{2}')) { Add-Needle $Set $m.Value 'dateiso' }
    foreach ($m in [regex]::Matches($Text, '(?<!\d)20\d{2}[/:.](?:0[1-9]|1[0-2])[/:.](?:0[1-9]|[12]\d|3[01])(?!\d)')) { Add-Needle $Set $m.Value 'datesep' }
    foreach ($m in [regex]::Matches($Text, '"exportDirectory"\s*:\s*"([^"]+)"')) {
        $p = $m.Groups[1].Value.Replace('\\', '\')
        Add-Needle $Set (Split-Path $p -Leaf) 'exportdir'
        Add-Needle $Set $p 'exportpath'
        # The folder the operator exported to holds copies of the photographs: read them too.
        if ($null -ne $ExportDirs) { $ExportDirs.Add($p) }
    }
    # Absolute paths of the operator's drives (user names appear inside them).
    foreach ($m in [regex]::Matches($Text, '(?i)[A-Z]:\\\\?Users\\\\?[^\\"\r\n]+')) { Add-Needle $Set $m.Value 'userpath' }
}

# --- EXIF reader (read only, first 200 KB of each photograph) ---
function Get-U16([byte[]]$b, [int]$o, [bool]$be) { if ($be) { return ([int]$b[$o] -shl 8) -bor [int]$b[$o + 1] } else { return [int]$b[$o] -bor ([int]$b[$o + 1] -shl 8) } }
function Get-U32([byte[]]$b, [int]$o, [bool]$be) { if ($be) { return ([long]$b[$o] -shl 24) -bor ([long]$b[$o + 1] -shl 16) -bor ([long]$b[$o + 2] -shl 8) -bor [long]$b[$o + 3] } else { return [long]$b[$o] -bor ([long]$b[$o + 1] -shl 8) -bor ([long]$b[$o + 2] -shl 16) -bor ([long]$b[$o + 3] -shl 24) } }
$script:ExifTypeSize = @{ 1 = 1; 2 = 1; 3 = 2; 4 = 4; 5 = 8; 6 = 1; 7 = 1; 8 = 2; 9 = 4; 10 = 8; 11 = 4; 12 = 8; 13 = 4 }

function Get-Ifd([byte[]]$b, [long]$tiffBase, [long]$ifdOffset, [bool]$be) {
    $list = [System.Collections.Generic.List[object]]::new()
    $p = [int]($tiffBase + $ifdOffset)
    if ($p -lt 0 -or $p + 2 -gt $b.Length) { return , $list }
    $n = Get-U16 $b $p $be
    for ($k = 0; $k -lt $n; $k++) {
        $e = $p + 2 + 12 * $k
        if ($e + 12 -gt $b.Length) { break }
        $tag = Get-U16 $b $e $be; $type = Get-U16 $b ($e + 2) $be; $cnt = Get-U32 $b ($e + 4) $be
        $sz = $script:ExifTypeSize[[int]$type]; if (-not $sz) { continue }
        $total = [long]$sz * $cnt
        $off = if ($total -le 4) { [long]$e + 8 } else { $tiffBase + (Get-U32 $b ($e + 8) $be) }
        if ($off + $total -gt $b.Length) { continue }
        $list.Add([pscustomobject]@{ Tag = $tag; Type = $type; Off = [int]$off; Total = [int]$total })
    }
    return , $list
}

function Get-ExifAscii([byte[]]$b, $e) { return $script:Latin1.GetString($b, $e.Off, $e.Total).Split([char]0)[0].Trim() }

# A record that a running app is still writing is read as it stands: the reader allows the writer's own access, so the open does not
# fail while the app runs (today the camera agent's diagnostic file, which its writer shares for reading only). This holds for every
# record file read here, and it is sound only because the writers under the records append or publish a finished file under a new
# name: do not put a writer there that truncates and rewrites a file in place. Any other failure still stops the check.
function Read-RecordText {
    param([string]$Path)
    $fs = [IO.FileStream]::new($Path, [IO.FileMode]::Open, [IO.FileAccess]::Read, ([IO.FileShare]::ReadWrite -bor [IO.FileShare]::Delete))
    try {
        $reader = [IO.StreamReader]::new($fs, $script:Utf8, $true)
        try { return $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $fs.Dispose() }
}

function Add-ExifNeedles {
    param($Set, [string]$Path)
    $fs = [IO.File]::OpenRead($Path)
    try { $buf = [byte[]]::new(200000); $null = $fs.Read($buf, 0, $buf.Length) } finally { $fs.Dispose() }
    $i = 2; $app1 = -1
    while ($i + 4 -lt $buf.Length) {
        if ($buf[$i] -ne 0xFF) { break }
        $m = $buf[$i + 1]; $len = ([int]$buf[$i + 2] -shl 8) -bor $buf[$i + 3]
        if ($m -eq 0xE1 -and $app1 -lt 0 -and $script:Latin1.GetString($buf, $i + 4, 4) -eq 'Exif') { $app1 = $i }
        if ($m -eq 0xDA) { break }
        $i += 2 + $len
    }
    if ($app1 -lt 0) { return }
    $tb = $app1 + 10; $be = ($script:Latin1.GetString($buf, $tb, 2) -eq 'MM')
    $e0 = Get-Ifd $buf $tb (Get-U32 $buf ($tb + 4) $be) $be
    $exifIfd = $null
    foreach ($e in $e0) {
        switch ($e.Tag) {
            0x010E { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-owner' }
            0x013B { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-owner' }
            0x8298 { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-owner' }
            0x0132 { $v = Get-ExifAscii $buf $e; Add-Needle $Set $v 'exif-datetime'; if ($v.Length -ge 10) { Add-Needle $Set $v.Substring(0, 10) 'exif-date'; Add-Needle $Set $v.Substring(0, 10).Replace(':', '-') 'exif-date' } }
            0x8769 { $exifIfd = Get-U32 $buf $e.Off $be }
        }
    }
    if ($null -eq $exifIfd) { return }
    foreach ($e in (Get-Ifd $buf $tb $exifIfd $be)) {
        switch ($e.Tag) {
            0x9003 { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-datetime' }
            0x9004 { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-datetime' }
            0xA420 { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-id' }
            0xA430 { Add-Needle $Set (Get-ExifAscii $buf $e) 'exif-owner' }
            0xA431 { Add-SerialNeedle $Set (Get-ExifAscii $buf $e) 'exif-serial' }
            # The lens, not the body: compared, but not counted as a body serial number.
            0xA435 { Add-SerialNeedle $Set (Get-ExifAscii $buf $e) 'exif-lensserial' }
            0x9286 {
                if ($e.Total -gt 8) { Add-Needle $Set ($script:Latin1.GetString($buf, $e.Off + 8, $e.Total - 8).Replace([string][char]0, '').Trim()) 'exif-owner' }
            }
            0x927C {
                if ($script:Latin1.GetString($buf, $e.Off, 5) -eq 'Nikon') {
                    $mb = $e.Off + 10; $mbe = ($script:Latin1.GetString($buf, $mb, 2) -eq 'MM')
                    foreach ($me in (Get-Ifd $buf $mb (Get-U32 $buf ($mb + 4) $mbe) $mbe)) {
                        if ($me.Tag -eq 0x001D -and $me.Type -eq 2) {
                            Add-SerialNeedle $Set (Get-ExifAscii $buf $me) 'exif-serial'
                        }
                        elseif ($me.Tag -eq 0x00A7 -and $me.Type -eq 4) { Add-Needle $Set ([string](Get-U32 $buf $me.Off $mbe)) 'exif-shuttercount' }
                        elseif ($me.Type -eq 2) { $v = Get-ExifAscii $buf $me; if ($v -match '\d{4,}') { Add-Needle $Set $v 'exif-mn-numeric-ascii' } }
                    }
                }
            }
        }
    }
}

# Photographs (*.jpg, *.jpeg) under a folder, read only. Returns the files and whether the folder
# held more than the limit (then not everything was read).
function Get-PhotoFiles {
    param([string]$Root)
    $files = @()
    $capped = $false
    if (Test-Path -LiteralPath $Root -PathType Container) {
        $all = @(Get-ChildItem -LiteralPath $Root -Recurse -File | Where-Object { $_.Extension -in '.jpg', '.jpeg' })
        if ($all.Count -gt $script:MaxPhotosPerRoot) { $capped = $true; $all = @($all | Select-Object -First $script:MaxPhotosPerRoot) }
        $files = $all
    }
    return [pscustomobject]@{ Files = $files; Capped = $capped }
}

# Reads the local list as bytes and checks every value line. Returns the value lines (trimmed; lines that
# start with '#' or with the full-width number sign, and empty lines, skipped) and the parts that cannot be
# read as a value. A problem holds the line number (0 = the whole file) and a fixed kind, never the text of
# the line.
#   - a UTF-32 byte order mark, or bytes that are not valid in the encoding the file starts with
#     (UTF-8, with or without a byte order mark; UTF-16 with one): the whole file
#   - a control or invisible character in a line (a UTF-16 file without a byte order mark shows up as NUL;
#     the classes are control, format, line and paragraph separators, the replacement character, and the
#     tag characters of the supplementary planes, which the regular expression sees as a surrogate pair)
#   - '#' after a space of any width, or the full-width number sign anywhere in a value: a comment after a
#     value is not supported, so the line would be compared as one long value that no push contains
#     ('#' without a space before it stays a value: names of devices hold one)
function Read-LocalNeedleList {
    param([string]$ListPath)
    $values = [System.Collections.Generic.List[string]]::new()
    $problems = [System.Collections.Generic.List[object]]::new()
    $bytes = [IO.File]::ReadAllBytes($ListPath)
    $offset = 0
    $encoding = [Text.UTF8Encoding]::new($false, $true)
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) { $offset = 3 }
    elseif ($bytes.Length -ge 4 -and (($bytes[0] -eq 0xFF -and $bytes[1] -eq 0xFE -and $bytes[2] -eq 0 -and $bytes[3] -eq 0) -or ($bytes[0] -eq 0 -and $bytes[1] -eq 0 -and $bytes[2] -eq 0xFE -and $bytes[3] -eq 0xFF))) {
        $problems.Add([pscustomobject]@{ Line = 0; Kind = 'UTF-32 byte order mark' })
        return [pscustomobject]@{ Values = $values; Problems = $problems }
    }
    elseif ($bytes.Length -ge 2 -and $bytes[0] -eq 0xFF -and $bytes[1] -eq 0xFE) { $offset = 2; $encoding = [Text.UnicodeEncoding]::new($false, $false, $true) }
    elseif ($bytes.Length -ge 2 -and $bytes[0] -eq 0xFE -and $bytes[1] -eq 0xFF) { $offset = 2; $encoding = [Text.UnicodeEncoding]::new($true, $false, $true) }
    try { $text = $encoding.GetString($bytes, $offset, $bytes.Length - $offset) }
    catch {
        $problems.Add([pscustomobject]@{ Line = 0; Kind = 'not valid text in its encoding' })
        return [pscustomobject]@{ Values = $values; Problems = $problems }
    }
    $lineNumber = 0
    foreach ($line in [regex]::Split($text, '\r\n|\n|\r')) {
        $lineNumber++
        $v = $line.Trim()
        if ($v.Length -eq 0 -or $v.StartsWith('#', [StringComparison]::Ordinal) -or $v.StartsWith($script:FullWidthNumberSign, [StringComparison]::Ordinal)) { continue }
        if ($v -match '[\p{Cc}\p{Cf}\p{Zl}\p{Zp}\uFFFD]|\uDB40[\uDC00-\uDC7F]') { $problems.Add([pscustomobject]@{ Line = $lineNumber; Kind = 'invisible or control character' }); continue }
        if ($v -match '\s#|\uFF03') { $problems.Add([pscustomobject]@{ Line = $lineNumber; Kind = 'comment after a value' }); continue }
        $values.Add($v)
    }
    return [pscustomobject]@{ Values = $values; Problems = $problems }
}

function Get-LocalNeedles {
    # NoRegistry and NoEnvironment exist for the self test only: it must not depend on this PC.
    param([string]$SourceRoot, [string[]]$ExtraPhotoRoot, [bool]$NoRegistry = $false, [bool]$NoEnvironment = $false)
    $set = New-NeedleSet
    $sourceFiles = @()
    $listPath = [IO.Path]::GetFullPath((Join-Path $SourceRoot $script:LocalNeedleListName))
    if (Test-Path -LiteralPath $SourceRoot -PathType Container) {
        # The local list is not a record: its comment lines must not become needles through the record patterns.
        $sourceFiles = @(Get-ChildItem -LiteralPath $SourceRoot -Recurse -File | Where-Object { $_.FullName -ne $listPath })
    }

    # The local list: one value per line; lines that start with '#' or with the full-width number sign, and
    # empty lines, are skipped. The result tells not found / empty / present apart, counts the values it read
    # and the ones Add-Needle dropped (shorter than 4 characters, or repeated in the list, ignoring case),
    # and lists the lines that cannot be read.
    $listState = 'not-found'
    $listValues = 0; $listAdded = 0; $listShort = 0; $listDuplicate = 0
    $listProblems = @()
    if (Test-Path -LiteralPath $listPath -PathType Leaf) {
        $read = Read-LocalNeedleList $listPath
        $listProblems = @($read.Problems)
        foreach ($v in $read.Values) {
            $listValues++
            $before = $set.List.Count
            Add-Needle $set $v 'local-list'
            if ($set.List.Count -gt $before) { $listAdded++ }
            elseif ($v.Length -lt 4) { $listShort++ }
            else { $listDuplicate++ }
        }
        $listState = if ($listValues -eq 0 -and $listProblems.Count -eq 0) { 'empty' } else { 'present' }
    }

    # Records: relative paths and text content (read only).
    $texts = [System.Collections.Generic.List[string]]::new()
    foreach ($f in $sourceFiles) {
        $texts.Add($f.FullName.Substring($SourceRoot.Length))
        if ($f.Length -lt 1MB -and $script:TextExtensions -contains $f.Extension.ToLowerInvariant()) {
            $texts.Add((Read-RecordText $f.FullName))
        }
    }
    foreach ($t in @($texts)) {
        foreach ($m in [regex]::Matches($t, '"terminalResultHex"\s*:\s*"([0-9a-fA-F]+)"')) {
            if ($m.Groups[1].Value.Length % 2 -eq 0) { $texts.Add($script:Utf8.GetString([Convert]::FromHexString($m.Groups[1].Value))) }
        }
    }
    $exportDirs = [System.Collections.Generic.List[string]]::new()
    foreach ($t in $texts) { Add-NeedlesFromText $set $t $exportDirs }
    # How many camera bodies the records point to: the distinct aliases (CAM-A, CAM-B) they name.
    $aliases = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    foreach ($t in $texts) {
        foreach ($m in [regex]::Matches($t, '(?<![A-Za-z0-9])CAM-([A-Z])(?![A-Za-z0-9])')) { $null = $aliases.Add($m.Groups[1].Value) }
    }

    # Original photographs: hash, size, EXIF. The folders are the app's own data, the extra roots
    # given on the command line, and the export folders named in the records.
    $capped = $false
    $photoFiles = [System.Collections.Generic.List[object]]::new()
    $seenPhoto = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $own = Get-PhotoFiles $SourceRoot
    if ($own.Capped) { $capped = $true }
    $exportPhotoCount = 0
    $exportDirCount = 0
    foreach ($f in $own.Files) { if ($seenPhoto.Add($f.FullName)) { $photoFiles.Add($f) } }
    foreach ($root in @($ExtraPhotoRoot) + @($exportDirs | Select-Object -Unique)) {
        $isExport = $exportDirs.Contains($root)
        $r = Get-PhotoFiles $root
        if ($r.Capped) { $capped = $true }
        if ($isExport -and (Test-Path -LiteralPath $root -PathType Container)) { $exportDirCount++ }
        foreach ($f in $r.Files) {
            if ($seenPhoto.Add($f.FullName)) { $photoFiles.Add($f); if ($isExport) { $exportPhotoCount++ } }
        }
    }
    foreach ($f in $photoFiles) {
        Add-Needle $set ([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([IO.File]::ReadAllBytes($f.FullName))).ToLowerInvariant()) 'origsha-actual'
        Add-Needle $set ([string]$f.Length) 'origsize'
        Add-ExifNeedles $set $f.FullName
    }
    foreach ($n in @($set.List)) {
        if ($n.Category -in 'hex32', 'hex64', 'origsha-actual') { Add-Needle $set $n.Value.Substring(0, 8) ('prefix8-' + $n.Category) }
    }

    $usbCount = 0; $wpdCount = 0
    if (-not $NoEnvironment) {
        # Environment and account.
        Add-Needle $set $env:COMPUTERNAME 'pcname'
        Add-Needle $set $env:USERDOMAIN 'pcname'
        foreach ($v in @($env:USERPROFILE, $env:LOCALAPPDATA, $env:APPDATA, $env:HOMEPATH)) {
            if ([string]::IsNullOrWhiteSpace($v)) { continue }
            Add-Needle $set $v 'userpath'; Add-Needle $set ($v -replace '\\', '/') 'userpath'; Add-Needle $set ($v -replace '\\', '\\') 'userpath'
        }
        if (-not [string]::IsNullOrWhiteSpace($env:USERNAME)) {
            foreach ($v in @("Users\$($env:USERNAME)\", "Users/$($env:USERNAME)/", "Users\\$($env:USERNAME)\\")) { Add-Needle $set $v 'userpath' }
            if ($env:USERNAME.Length -ge 6) { Add-Needle $set $env:USERNAME 'username' }
        }
        $cv = Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion' -ErrorAction SilentlyContinue
        if ($cv) { Add-Needle $set $cv.RegisteredOwner 'regowner'; Add-Needle $set $cv.RegisteredOrganization 'regowner' }
    }

    if (-not $NoRegistry) {
        # USB / WPD device identity from the registry (read only). The serial is also tried
        # without its leading zeros.
        foreach ($k in Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Enum\USB' -ErrorAction SilentlyContinue | Where-Object { $_.PSChildName -match '^VID_04B0' }) {
            Add-Needle $set $k.PSChildName 'nikon-vidpid'
            foreach ($c in Get-ChildItem $k.PSPath -ErrorAction SilentlyContinue) {
                $usbCount++
                Add-UsbInstanceNeedle $set $c.PSChildName
                Add-Needle $set ($k.PSChildName + '\' + $c.PSChildName) 'usb-instanceid'
                Add-Needle $set ($k.PSChildName + '#' + $c.PSChildName) 'usb-instanceid'
            }
        }
        foreach ($root in @('HKLM:\SOFTWARE\Microsoft\Windows Portable Devices\Devices', 'HKLM:\SYSTEM\CurrentControlSet\Enum\SWD\WPDBUSENUM')) {
            foreach ($c in Get-ChildItem $root -ErrorAction SilentlyContinue) {
                if (Add-DeviceNameNeedles $set $c.PSChildName) { $wpdCount++ }
            }
        }
    }
    [pscustomobject]@{
        Set = $set; SourceFiles = $sourceFiles.Count; Photos = $photoFiles.Count; UsbInstances = $usbCount; WpdKeys = $wpdCount
        ExportDirs = $exportDirCount; ExportPhotos = $exportPhotoCount; Capped = $capped; RecordBodies = $aliases.Count
        ListState = $listState; ListValues = $listValues; ListAdded = $listAdded; ListShort = $listShort; ListDuplicate = $listDuplicate; ListProblems = $listProblems
    }
}

# Needles that identify the camera body: the serial from EXIF and from the USB / WPD identifiers.
function Get-BodySerialCount {
    param($Set)
    return @($Set.List | Where-Object { $_.Category -in 'exif-serial', 'usb-serial' }).Count
}

# The same serials counted per body: the padded and the unpadded form (and the EXIF and the USB
# form) of one serial are one body.
function Get-DistinctBodyCount {
    param($Set)
    $bodies = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($n in @($Set.List | Where-Object { $_.Category -in 'exif-serial', 'usb-serial' })) {
        $v = $n.Value.Trim().TrimStart('0')
        if ($v.Length -gt 0) { $null = $bodies.Add($v) }
    }
    return $bodies.Count
}

# Identifiers that come from the records themselves: 32 / 64 digit hex, run IDs, approval references.
# A source folder that yields none of them cannot be the records this check is meant to compare.
function Get-RecordIdCount {
    param($Set)
    $total = 0
    foreach ($c in 'hex32', 'hex64', 'runid', 'approvalref') { if ($Set.Count.ContainsKey($c)) { $total += $Set.Count[$c] } }
    return $total
}

# A line to print when the records are not read from the default folder (never the path itself).
function Get-SourceRootNote {
    param([string]$SourceRoot)
    if ([string]::IsNullOrWhiteSpace($SourceRoot) -or [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) { return $null }
    $default = Join-Path $env:LOCALAPPDATA 'A0CameraStitcher'
    $normalize = { param($p) try { [IO.Path]::GetFullPath($p).TrimEnd('\', '/') } catch { $p } }
    if ((& $normalize $SourceRoot) -ieq (& $normalize $default)) { return $null }
    return 'note: -SourceRoot is not the default source folder; the records of another folder are compared.'
}

# ------------------------------------------------------------------ variants

function New-Variants {
    param($Set)
    $variants = [System.Collections.Generic.List[object]]::new()
    foreach ($n in $Set.List) {
        $v = $n.Value
        $numeric = ($v -match '^\d+$')
        # Boundary: 'digit' for a number (not inside a longer number), 'word' for a short plain
        # word (a whole word, case-sensitive), otherwise none.
        $boundary = if ($n.Strict) { 'word' } elseif ($numeric) { 'digit' } else { 'none' }
        $compare = if ($n.Strict) { [StringComparison]::Ordinal } else { [StringComparison]::OrdinalIgnoreCase }
        $variants.Add([pscustomobject]@{ Needle = $n; Text = $v; Kind = 'plain'; Compare = $compare; Boundary = $boundary })
        if ($n.Category -eq 'hex32') {
            $d = $v.Substring(0, 8) + '-' + $v.Substring(8, 4) + '-' + $v.Substring(12, 4) + '-' + $v.Substring(16, 4) + '-' + $v.Substring(20)
            $variants.Add([pscustomobject]@{ Needle = $n; Text = $d; Kind = 'guid-dashed'; Compare = [StringComparison]::OrdinalIgnoreCase; Boundary = 'none' })
        }
        if ($v.Length -ge 6) {
            $bytes = $script:Utf8.GetBytes($v)
            $variants.Add([pscustomobject]@{ Needle = $n; Text = [Convert]::ToHexString($bytes); Kind = 'hex-encoded'; Compare = [StringComparison]::OrdinalIgnoreCase; Boundary = 'none' })
            $variants.Add([pscustomobject]@{ Needle = $n; Text = [Convert]::ToHexString($script:Utf16.GetBytes($v)); Kind = 'hex-utf16le'; Compare = [StringComparison]::OrdinalIgnoreCase; Boundary = 'none' })
            for ($k = 0; $k -lt 3; $k++) {
                $all = [byte[]](@([byte[]]::new($k) | ForEach-Object { [byte]0x41 }) + $bytes)
                $enc = [Convert]::ToBase64String($all)
                $start = if ($k -eq 0) { 0 } else { 4 }
                $full = [int]([math]::Floor(($k + $bytes.Length) / 3) * 4)
                if ($full - $start -ge 8) {
                    $variants.Add([pscustomobject]@{ Needle = $n; Text = $enc.Substring($start, $full - $start); Kind = "b64-align$k"; Compare = [StringComparison]::Ordinal; Boundary = 'none' })
                }
            }
        }
    }
    return $variants
}

# ------------------------------------------------------------------ targets

function Add-Target {
    param($Targets, [string]$Name, [string]$Text, $LineNumbers, [string]$Scope)
    if ([string]::IsNullOrEmpty($Text)) { return }
    $Targets.Add([pscustomobject]@{ Name = $Name; Text = $Text; Lines = $LineNumbers; Scope = $Scope })
}

function Get-LineOf($Target, [int]$Offset) {
    $line = $Target.Text.Substring(0, $Offset).Split("`n").Length
    if ($null -ne $Target.Lines -and @($Target.Lines).Count -gt 0) { return @($Target.Lines)[[math]::Min($line, @($Target.Lines).Count) - 1] }
    return $line
}

# What kind of image a byte string starts as, or $null.
function Get-ImageKind([byte[]]$Bytes) {
    if ($Bytes.Length -ge 3 -and $Bytes[0] -eq 0xFF -and $Bytes[1] -eq 0xD8 -and $Bytes[2] -eq 0xFF) { return 'jpeg' }
    if ($Bytes.Length -ge 4 -and $Bytes[0] -eq 0x89 -and $Bytes[1] -eq 0x50 -and $Bytes[2] -eq 0x4E -and $Bytes[3] -eq 0x47) { return 'png' }
    if ($Bytes.Length -ge 4 -and $Bytes[0] -eq 0x47 -and $Bytes[1] -eq 0x49 -and $Bytes[2] -eq 0x46 -and $Bytes[3] -eq 0x38) { return 'gif' }
    if ($Bytes.Length -ge 4 -and (($Bytes[0] -eq 0x49 -and $Bytes[1] -eq 0x49 -and $Bytes[2] -eq 0x2A -and $Bytes[3] -eq 0x00) -or ($Bytes[0] -eq 0x4D -and $Bytes[1] -eq 0x4D -and $Bytes[2] -eq 0x00 -and $Bytes[3] -eq 0x2A))) { return 'tiff' }
    if ($Bytes.Length -ge 12 -and $script:Latin1.GetString($Bytes, 0, 4) -eq 'RIFF' -and $script:Latin1.GetString($Bytes, 8, 4) -eq 'WEBP') { return 'webp' }
    return $null
}

# The same condition as the C# fixture check (HardwareReplayAnonymizationRules): an image is accepted
# only when its SHA-256 is one of the pinned ones AND the file sits directly in the fixture image
# folder as <name>.jpg.b64. The case is significant (git paths are).
function Test-PinnedImagePath([string]$Path) {
    return $Path -cmatch ('^' + [regex]::Escape($script:PinnedImageDirectory) + '[^/]+\.jpg\.b64$')
}

function Test-PinnedImageBytes([byte[]]$Bytes) {
    $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Bytes)).ToLowerInvariant()
    return $script:PinnedImageSha256 -contains $sha
}

# SHA-256 (upper case hex) of the pinned dummy images that sit at the pinned path in the tree at
# Head. A decoded image with one of these hashes is a fixture dummy, not a photograph, wherever it is
# embedded. A small image with the synthetic-image notice, or any image in another folder, is not
# on this list.
function Get-HeadPinnedImageHashes {
    param([string]$Root, [string]$Head)
    $hashes = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach ($p in @(Invoke-Git $Root @('ls-tree', '-r', '--name-only', $Head))) {
        if (-not (Test-PinnedImagePath ([string]$p))) { continue }
        $content = (Invoke-Git $Root @('show', '--no-textconv', '--no-ext-diff', "${Head}:$p")) -join ''
        try { $bytes = [Convert]::FromBase64String(($content -replace '\s', '')) } catch { continue }
        if ((Get-ImageKind $bytes) -and (Test-PinnedImageBytes $bytes)) {
            $null = $hashes.Add([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)))
        }
    }
    return , $hashes
}

# The pinned hash list of this script as committed at a revision (#266 L-4). The C# fixture check holds
# the same list, but only this script is required before a push, and a change to both lists in one commit
# passes both. So the push check itself reports a hash that a commit adds to this list.
# Exists: the file is in that revision. Readable: the list was found and closed. Hashes: its 64 digit values.
function Get-PinnedListAtRevision {
    param([string]$Root, [string]$Revision)
    $hashes = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    $lines = @(& git --no-replace-objects -C $Root -c core.quotepath=off show --no-textconv --no-ext-diff "${Revision}:$($script:PinnedListScript)" 2>$null)
    if ($LASTEXITCODE -ne 0) { return [pscustomobject]@{ Exists = $false; Readable = $false; Hashes = $hashes } }
    $inList = $false; $closed = $false
    foreach ($line in $lines) {
        $text = [string]$line
        if (-not $inList) {
            if ($text -match '^\$script:PinnedImageSha256\s*=\s*@\(\s*$') { $inList = $true }
            continue
        }
        if ($text -match '^\)\s*(#.*)?$') { $closed = $true; break }
        foreach ($m in [regex]::Matches($text, '(?<![0-9A-Fa-f])[0-9A-Fa-f]{64}(?![0-9A-Fa-f])')) { $null = $hashes.Add($m.Value) }
    }
    return [pscustomobject]@{ Exists = $true; Readable = $closed; Hashes = $hashes }
}

# $null when the commit does not widen the pinned list; otherwise the scope of the structural hit.
# A hash the list gains, or a list that cannot be read (so that no comparison is possible), is a hit.
# A parent that has no readable list counts as an empty list, so every hash then counts as added.
function Get-PinnedListChange {
    param([string]$Root, [string]$Commit)
    $now = Get-PinnedListAtRevision $Root $Commit
    if (-not $now.Exists) { return $null }
    if (-not $now.Readable) { return 'pinned-list-unreadable' }
    $before = Get-PinnedListAtRevision $Root "${Commit}^"
    foreach ($h in $now.Hashes) { if (-not $before.Hashes.Contains($h)) { return 'pinned-list-changed' } }
    return $null
}

function Add-DecodedBytesTargets {
    param($Targets, $Structural, [string]$Name, [string]$Kind, [byte[]]$Bytes, [bool]$NoImageCheck)
    if (-not $NoImageCheck -and $Bytes.Length -ge $script:MinEmbeddedImageBytes -and (Get-ImageKind $Bytes)) {
        $sha = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($Bytes))
        if (-not $script:AllowedImageSha256.Contains($sha)) {
            $Structural.Add([pscustomobject]@{ Scope = 'embedded-image'; Target = $Name; Line = 0; Label = 'image' })
        }
    }
    $latin1 = $script:Latin1.GetString($Bytes)
    Add-Target $Targets "$Kind-latin1 $Name" $latin1 $null "decoded-$Kind"
    Add-Target $Targets "$Kind-utf16le $Name" ($script:Utf16.GetString($Bytes)) $null "decoded-$Kind"
    if ($Bytes.Length -gt 1) { Add-Target $Targets "$Kind-utf16le+1 $Name" ($script:Utf16.GetString($Bytes, 1, $Bytes.Length - 1)) $null "decoded-$Kind" }
    # UTF-8 reads differently from Latin-1 only when a high byte is present.
    if ([regex]::IsMatch($latin1, '[\x80-\xFF]')) {
        Add-Target $Targets "$Kind-utf8 $Name" ($script:Utf8.GetString($Bytes)) $null "decoded-$Kind"
    }
}

function Add-DecodedTargets {
    # Hex and base64 strings found in published text are decoded and compared as text too. Hex
    # may be written with separators (spaces, commas, colons, hyphens) or as 0x.. / \x.. arrays.
    param($Targets, $Structural, [string]$Name, [string]$Text, [bool]$NoImageCheck = $false)
    foreach ($m in [regex]::Matches($Text, '(?<![0-9A-Za-z])(?:(?:0[xX]|\\x)?[0-9a-fA-F]{2}[\s,;:\-]*){8,}')) {
        $hex = -join ([regex]::Matches($m.Value, '(?:0[xX]|\\x)?([0-9a-fA-F]{2})') | ForEach-Object { $_.Groups[1].Value })
        if ($hex.Length -lt 16) { continue }
        Add-DecodedBytesTargets $Targets $Structural "hex $Name" 'hex' ([Convert]::FromHexString($hex)) $NoImageCheck
    }
    foreach ($m in [regex]::Matches($Text, '(?<![A-Za-z0-9+/\-_])[A-Za-z0-9+/\-_]{16,}={0,2}(?![A-Za-z0-9+/=\-_])')) {
        $s = $m.Value.TrimEnd('=').Replace('-', '+').Replace('_', '/')
        $s = $s.PadRight($s.Length + ((4 - $s.Length % 4) % 4), '=')
        try { $bytes = [Convert]::FromBase64String($s) } catch { continue }
        Add-DecodedBytesTargets $Targets $Structural "b64 $Name" 'b64' $bytes $NoImageCheck
    }
}

# JSON, URL and HTML escapes restored (A, \x41, \/, %41, &#65;). A value written escaped is
# the same value for a reader of the file.
function Restore-Escapes {
    param([string]$Text)
    $t = $Text
    $t = [regex]::Replace($t, '\\u([0-9a-fA-F]{4})', { param($m) [string][char][Convert]::ToInt32($m.Groups[1].Value, 16) })
    $t = [regex]::Replace($t, '\\x([0-9a-fA-F]{2})', { param($m) [string][char][Convert]::ToInt32($m.Groups[1].Value, 16) })
    $t = [regex]::Replace($t, '\\([\\"/bfnrt])', { param($m) switch -CaseSensitive ($m.Groups[1].Value) { '\' { '\' } '"' { '"' } '/' { '/' } default { '' } } })
    $t = [regex]::Replace($t, '&#[xX]([0-9a-fA-F]{1,6});', { param($m) try { [char]::ConvertFromUtf32([Convert]::ToInt32($m.Groups[1].Value, 16)) } catch { '' } })
    $t = [regex]::Replace($t, '&#(\d{1,7});', { param($m) try { [char]::ConvertFromUtf32([int]$m.Groups[1].Value) } catch { '' } })
    try { $t = [Uri]::UnescapeDataString($t) } catch { }
    # Named HTML entities (&amp; &lt; ...) as well.
    $t = [System.Net.WebUtility]::HtmlDecode($t)
    return $t
}

# True when line $Index follows line $Index-1 in the file (line numbers known) or when numbers are unknown.
function Test-NextLine($LineNumbers, [int]$Index) {
    if ($null -eq $LineNumbers -or @($LineNumbers).Count -le $Index) { return $true }
    return (@($LineNumbers)[$Index] -eq (@($LineNumbers)[$Index - 1] + 1))
}

# Base64 written over several lines of one width (the last one shorter): each block of such lines is
# one base64 string. The lines before and after the block (a heading, a fence) do not shift it.
function Get-WrappedBase64Blocks {
    param([string[]]$Lines, $LineNumbers)
    $blocks = [System.Collections.Generic.List[string]]::new()
    $t = @($Lines | ForEach-Object { $_.Trim() })
    $n = $t.Count
    $i = 0
    while ($i -lt $n) {
        $len = $t[$i].Length
        if ($len -lt 8 -or $len % 4 -ne 0 -or $t[$i] -notmatch '^[A-Za-z0-9+/\-_]+$') { $i++; continue }
        $end = $i
        while ($end + 1 -lt $n -and (Test-NextLine $LineNumbers ($end + 1)) -and $t[$end + 1].Length -eq $len -and $t[$end + 1] -match '^[A-Za-z0-9+/\-_]+={0,2}$') {
            $end++
            if ($t[$end].EndsWith('=')) { break }
        }
        if (-not $t[$end].EndsWith('=') -and $end + 1 -lt $n -and (Test-NextLine $LineNumbers ($end + 1)) -and $t[$end + 1].Length -lt $len -and $t[$end + 1] -match '^[A-Za-z0-9+/\-_]+={0,2}$') { $end++ }
        if ($end -gt $i) { $blocks.Add(($t[$i..$end] -join '')) }
        $i = $end + 1
    }
    return , $blocks
}

# The hex bytes of one line of a hex dump (hexdump -C, xxd, Format-Hex: an address, the bytes, then a
# character column of one character per byte), or $null when the line is no dump line. Address and
# character column are not part of the value.
function Get-HexDumpLineBytes([string]$Line) {
    $m = [regex]::Match($Line, '^\s*(?:0x)?[0-9A-Fa-f]{4,16}h?:?[ \t]+(?<rest>\S.*)$')
    if (-not $m.Success) { return $null }
    $rest = $m.Groups['rest'].Value.TrimEnd("`r")
    $bar = $rest.IndexOf('|')
    if ($bar -ge 0) { $rest = $rest.Substring(0, $bar) }
    $tokens = @([regex]::Matches($rest, '\S+'))
    $hexTokens = 0
    while ($hexTokens -lt $tokens.Count -and $tokens[$hexTokens].Value -match '^(?:[0-9A-Fa-f]{2})+$') { $hexTokens++ }
    if ($hexTokens -eq 0) { return $null }
    # With a character column, take the shortest run of tokens whose remainder is exactly one character per byte.
    $take = $hexTokens
    $bytes = 0
    for ($k = 1; $k -le $hexTokens; $k++) {
        $bytes += $tokens[$k - 1].Value.Length / 2
        $after = $tokens[$k - 1].Index + $tokens[$k - 1].Length
        $column = $rest.Substring($after).TrimStart()
        if ($column.Length -gt 0 -and $column.Length -eq $bytes) { $take = $k; break }
    }
    return -join ($tokens[0..($take - 1)] | ForEach-Object { $_.Value })
}

# Consecutive hex dump lines are one byte string.
function ConvertFrom-HexDumpLines {
    param([string[]]$Lines, $LineNumbers)
    $results = [System.Collections.Generic.List[string]]::new()
    $current = [System.Text.StringBuilder]::new()
    for ($i = 0; $i -lt $Lines.Count; $i++) {
        $hex = Get-HexDumpLineBytes $Lines[$i]
        if ($null -ne $hex -and ($current.Length -eq 0 -or (Test-NextLine $LineNumbers $i))) { $null = $current.Append($hex); continue }
        if ($current.Length -gt 0) { $results.Add($current.ToString()); $null = $current.Clear() }
        if ($null -ne $hex) { $null = $current.Append($hex) }
    }
    if ($current.Length -gt 0) { $results.Add($current.ToString()) }
    return , $results
}

# The published text as written, and in normalized forms: escapes restored, and the lines joined
# without line breaks and indentation (a value wrapped over lines, base64 wrapped at 76 columns).
function Add-TextTargets {
    param($Targets, $Structural, [string]$Name, [string[]]$Lines, $LineNumbers, [string]$Scope, [string]$DecodedName, [bool]$NoImageCheck = $false)
    $text = $Lines -join "`n"
    Add-Target $Targets "$Scope $Name" $text $LineNumbers $Scope
    Add-DecodedTargets $Targets $Structural $DecodedName $text $NoImageCheck
    $first = $null
    if ($null -ne $LineNumbers -and @($LineNumbers).Count -gt 0) { $first = @(@($LineNumbers)[0]) }
    $joined = (@($Lines | ForEach-Object { $_.Trim() })) -join ''
    $forms = [ordered]@{
        'unescaped'        = (Restore-Escapes $text)
        'joined'           = $joined
        'joined-unescaped' = (Restore-Escapes $joined)
    }
    $done = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
    $null = $done.Add($text)
    foreach ($k in $forms.Keys) {
        $v = [string]$forms[$k]
        if (-not $done.Add($v)) { continue }
        Add-Target $Targets "normalized-$k $Name" $v $first 'normalized'
        Add-DecodedTargets $Targets $Structural "$k $DecodedName" $v $NoImageCheck
    }
    # Base64 wrapped over lines is one string, apart from the lines around it.
    foreach ($block in (Get-WrappedBase64Blocks $Lines $LineNumbers)) {
        $s = $block.TrimEnd('=').Replace('-', '+').Replace('_', '/')
        $s = $s.PadRight($s.Length + ((4 - $s.Length % 4) % 4), '=')
        try { $bytes = [Convert]::FromBase64String($s) } catch { continue }
        Add-DecodedBytesTargets $Targets $Structural "b64block $DecodedName" 'b64block' $bytes $NoImageCheck
    }
    # A hex dump (address, bytes, character column) is one byte string, without the address and the characters.
    foreach ($hex in (ConvertFrom-HexDumpLines $Lines $LineNumbers)) {
        if ($hex.Length -lt 16) { continue }
        Add-DecodedBytesTargets $Targets $Structural "hexdump $DecodedName" 'hexdump' ([Convert]::FromHexString($hex)) $NoImageCheck
    }
}

# True when the last segment of a repository path is the generated header (either slash; trailing dots and
# spaces that Windows drops are dropped here too, so that the looser reading of a name only adds hits).
function Test-GeneratedHeaderPath([string]$Path) {
    if ([string]::IsNullOrEmpty($Path)) { return $false }
    $leaf = ($Path -split '[\\/]')[-1].TrimEnd('.', ' ')
    return ($leaf -ieq $script:GeneratedHeaderName)
}

function Invoke-Git {
    param([string]$Root, [string[]]$GitArgs)
    # --no-replace-objects: a refs/replace entry would make git show other content than the push
    # publishes (a push sends the real objects, not the replacements).
    $out = & git --no-replace-objects -C $Root -c core.quotepath=off @GitArgs 2>&1
    # The message is fixed text: git's own output can hold paths and the revisions given.
    if ($LASTEXITCODE -ne 0) { throw (New-SafeError "git $($GitArgs[0]) failed") }
    return $out
}

function Get-PublishTargets {
    param([string]$Root, [string]$Base, [string]$Head, [bool]$IncludeChangedFiles)
    $targets = [System.Collections.Generic.List[object]]::new()
    $structural = [System.Collections.Generic.List[object]]::new()
    $script:AllowedImageSha256 = Get-HeadPinnedImageHashes $Root $Head
    # Each line: the commit, then its parents.
    $parentCount = @{}
    $commits = @(foreach ($line in @(Invoke-Git $Root @('rev-list', '--reverse', '--parents', "$Base..$Head"))) {
            $ids = @(([string]$line).Split(' ', [StringSplitOptions]::RemoveEmptyEntries))
            if ($ids.Count -eq 0) { continue }
            $parentCount[$ids[0]] = $ids.Count - 1
            $ids[0]
        })
    Write-Host "commits in range $Base..$Head : $($commits.Count)"
    # A range with no commit compares nothing (-Base given the same commit as -Head, say): that is
    # not a clean push.
    if ($commits.Count -eq 0) { throw (New-SafeError 'the range to publish holds no commit, so nothing was compared (check -Base and -Head)') }

    foreach ($c in $commits) {
        $short = $c.Substring(0, 7)
        $message = (Invoke-Git $Root @('log', '-1', '--format=%B', $c)) -join "`n"
        Add-TextTargets $targets $structural "$short" ($message -split "`n") $null 'commit-message' "commit-message $short"

        # Author and committer (name and e-mail) are published with every commit.
        $identity = @(Invoke-Git $Root @('log', '-1', '--format=%an%n%ae%n%cn%n%ce', $c))
        Add-Target $targets "identity $short" ($identity -join "`n") $null 'author-committer'

        # A merge commit: git shows it as a combined diff, which holds no added line the parser below
        # reads, and diff-tree lists nothing for it. What a person changed while merging (a conflict
        # resolved by hand, or a change added to the merge) is the difference between the automatic
        # merge and the merge as committed. --remerge-diff (git 2.36 or later) shows that difference as
        # an ordinary two-way diff; when it is empty, the merge is the tree of the automatic merge and
        # adds nothing to compare. A merge of more than two parents gets no remerge diff from git (only
        # a warning), so it cannot be inspected; neither can a merge when the remerge diff fails.
        $parents = [int]$parentCount[$c]
        if ($parents -gt 2) { throw (New-SafeError "merge commit cannot be inspected (commit $short has more than two parents)") }
        if ($parents -eq 2) {
            $lineScope = 'merge-resolution'
            # git can fail inside the remerge and still exit 0 with no output (it cannot create its
            # temporary object directory, say): that would look like an empty resolution. So any line
            # git writes to stderr (merged in by Invoke-Git) counts as a failure as well.
            $remerge = {
                param([string[]]$DiffArgs)
                $failed = "merge commit cannot be inspected (commit $short, git show --remerge-diff failed)"
                try { $out = @(Invoke-Git $Root (@('show', '--remerge-diff', '--no-color', '--no-textconv', '--no-ext-diff', '--format=') + $DiffArgs + @($c))) }
                catch { throw (New-SafeError $failed) }
                if (@($out | Where-Object { $_ -is [System.Management.Automation.ErrorRecord] }).Count -gt 0) { throw (New-SafeError $failed) }
                return $out
            }
            $numstat = @(& $remerge @('--numstat'))
            $nameStatus = @(& $remerge @('-M', '--name-status'))
            $diffLines = @(& $remerge @('--unified=0'))
        }
        else {
            $lineScope = 'added-line'
            $numstat = @(Invoke-Git $Root @('diff-tree', '--root', '--no-commit-id', '--numstat', '-r', $c))
            # Every path the commit touches; for a rename both the old and the new path.
            $nameStatus = @(Invoke-Git $Root @('diff-tree', '--root', '-r', '-M', '--no-commit-id', '--name-status', $c))
            $diffLines = @(Invoke-Git $Root @('show', '--no-color', '--no-textconv', '--no-ext-diff', '--format=', '--unified=0', $c))
        }

        foreach ($line in $numstat) {
            if ($line -match "^-`t-`t(.+)$") { $structural.Add([pscustomobject]@{ Scope = 'binary-file'; Target = "$short $($Matches[1])"; Line = 0; Label = 'binary' }) }
        }

        $paths = [System.Collections.Generic.List[string]]::new()
        $b64Paths = [System.Collections.Generic.List[string]]::new()
        foreach ($entry in $nameStatus) {
            $fields = ([string]$entry) -split "`t"
            if ($fields.Count -lt 2) { continue }
            foreach ($p in $fields[1..($fields.Count - 1)]) {
                $paths.Add($p)
                # Both the old and the new path of a rename are read here; a merge is read from its remerge diff above.
                if (Test-GeneratedHeaderPath $p) { $structural.Add([pscustomobject]@{ Scope = 'generated-header-name'; Target = "$short $p"; Line = 0; Label = 'generated-header' }) }
            }
            if ($fields[0] -match '^[AMRC]' -and $fields[-1] -like '*.b64') { $b64Paths.Add($fields[-1]) }
        }
        Add-Target $targets "path $short" ($paths -join "`n") $null 'file-path'

        # A commit that widens the pinned image hash list of this script is judged by a person (#266 L-4):
        # the list decides which images the check lets through, and the C# copy is not required before a push.
        # (A merge whose resolution touches the script is compared with its first parent.)
        if ($paths -contains $script:PinnedListScript) {
            $listChange = Get-PinnedListChange $Root $c
            if ($listChange) { $structural.Add([pscustomobject]@{ Scope = $listChange; Target = "$short $($script:PinnedListScript)"; Line = 0; Label = 'pinned' }) }
        }

        $diff = $diffLines -join "`n"
        $file = $null; $newLine = 0; $inHunk = $false
        $buf = [System.Collections.Generic.List[string]]::new(); $nums = [System.Collections.Generic.List[int]]::new()
        $flush = {
            if ($file -and $buf.Count -gt 0) {
                Add-TextTargets $targets $structural "$short $file" $buf.ToArray() $nums.ToArray() $lineScope "$short $file" ($file -like '*.b64')
            }
        }
        foreach ($line in $diff -split "`n") {
            if ($line.StartsWith('diff --git ')) {
                & $flush
                $buf = [System.Collections.Generic.List[string]]::new(); $nums = [System.Collections.Generic.List[int]]::new()
                $file = ($line -replace '^diff --git a/.* b/', ''); $inHunk = $false; continue
            }
            if ($line -match '^@@ -\d+(?:,\d+)? \+(\d+)(?:,\d+)? @@') { $newLine = [int]$Matches[1]; $inHunk = $true; continue }
            if (-not $inHunk) { continue }
            if ($line.StartsWith('+')) { $buf.Add($line.Substring(1)); $nums.Add($newLine); $newLine++ }
        }
        & $flush

        # .b64 files are multi-line: decode the whole file as of this commit. A .b64 file is accepted
        # only as one of the pinned dummy images (by SHA-256) at the pinned path, like the C# check;
        # any other .b64 file is a hit (an image as 'image', anything else as 'b64').
        foreach ($p in $b64Paths) {
            $content = (Invoke-Git $Root @('show', '--no-textconv', '--no-ext-diff', "${c}:$p")) -join ''
            try { $bytes = [Convert]::FromBase64String(($content -replace '\s', '')) } catch {
                $structural.Add([pscustomobject]@{ Scope = 'unreadable-b64'; Target = "$short $p"; Line = 0; Label = 'b64' }); continue
            }
            $pinned = (Test-PinnedImagePath $p) -and (Get-ImageKind $bytes) -and (Test-PinnedImageBytes $bytes)
            if (-not $pinned) {
                if (Get-ImageKind $bytes) { $structural.Add([pscustomobject]@{ Scope = 'embedded-image'; Target = "$short $p"; Line = 0; Label = 'image' }) }
                else { $structural.Add([pscustomobject]@{ Scope = 'b64-not-pinned'; Target = "$short $p"; Line = 0; Label = 'b64' }) }
            }
            Add-Target $targets "b64-file-latin1 $short $p" ($script:Latin1.GetString($bytes)) $null 'decoded-b64'
            Add-Target $targets "b64-file-utf16le $short $p" ($script:Utf16.GetString($bytes)) $null 'decoded-b64'
            if ($bytes.Length -gt 1) { Add-Target $targets "b64-file-utf16le+1 $short $p" ($script:Utf16.GetString($bytes, 1, $bytes.Length - 1)) $null 'decoded-b64' }
        }
    }

    if ($IncludeChangedFiles -and $commits.Count -gt 0) {
        # Three dots: what the push adds on top of the common ancestor. Two dots would also list the
        # files that only Base changed, and read files that are not part of this push.
        # --no-renames: a file renamed and changed in the same commit would otherwise be listed as a
        # rename and be dropped by the A / M filter, and its whole content would not be compared.
        foreach ($p in @(Invoke-Git $Root @('diff', '--no-textconv', '--no-ext-diff', '--no-renames', '--name-only', '--diff-filter=AM', "$Base...$Head"))) {
            if (Test-GeneratedHeaderPath $p) { $structural.Add([pscustomobject]@{ Scope = 'generated-header-name'; Target = "tree $p"; Line = 0; Label = 'generated-header' }) }
            $full = Join-Path $Root $p
            if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { continue }
            $bytes = [IO.File]::ReadAllBytes($full)
            if ($bytes.Length -gt 3MB -or [Array]::IndexOf($bytes, [byte]0) -ge 0) { continue }
            Add-Target $targets "tree $p" ($script:Utf8.GetString($bytes)) $null 'changed-file'
        }
    }
    return [pscustomobject]@{ Targets = $targets; Structural = $structural; CommitCount = $commits.Count }
}

function Test-MatchBoundary([string]$Text, [int]$Index, [int]$Length, [string]$Mode) {
    if ($Mode -eq 'none') { return $true }
    $end = $Index + $Length
    if ($Mode -eq 'digit') {
        # Digits in front count as another number, unless they are all zeros: a value padded with
        # zeros to another width is the same value.
        $k = $Index - 1
        while ($k -ge 0 -and [char]::IsDigit($Text[$k])) {
            if ($Text[$k] -ne '0') { return $false }
            $k--
        }
        if ($end -lt $Text.Length -and [char]::IsDigit($Text[$end])) { return $false }
        return $true
    }
    # 'word': not inside a longer word
    if ($Index -gt 0 -and ([char]::IsLetterOrDigit($Text[$Index - 1]) -or $Text[$Index - 1] -eq '_')) { return $false }
    if ($end -lt $Text.Length -and ([char]::IsLetterOrDigit($Text[$end]) -or $Text[$end] -eq '_')) { return $false }
    return $true
}

function Find-NeedleHits {
    param($Variants, $Targets, $Hits)
    $seen = [System.Collections.Generic.HashSet[string]]::new()
    foreach ($t in $Targets) {
        foreach ($v in $Variants) {
            $idx = $t.Text.IndexOf($v.Text, $v.Compare)
            while ($idx -ge 0) {
                if (Test-MatchBoundary $t.Text $idx $v.Text.Length $v.Boundary) {
                    $line = Get-LineOf $t $idx
                    if ($seen.Add("$($t.Scope)|$($t.Name)|$line|$($v.Needle.Label)|$($v.Kind)")) {
                        $Hits.Add([pscustomobject]@{ Scope = $t.Scope; Target = $t.Name; Line = $line; Label = $v.Needle.Label; Kind = $v.Kind })
                    }
                }
                $idx = $t.Text.IndexOf($v.Text, $idx + 1, $v.Compare)
            }
        }
    }
}

# A location printed for a hit holds a repository path, and the path itself may hold a real value.
# Every part of the text that is one of the needle forms is replaced by asterisks (wherever it
# sits, without the boundary rules of the comparison: hiding too much is the safe side).
function Hide-NeedleText {
    param([string]$Text, $Variants)
    if ([string]::IsNullOrEmpty($Text)) { return $Text }
    $spans = [System.Collections.Generic.List[int[]]]::new()
    foreach ($v in $Variants) {
        if ([string]::IsNullOrEmpty($v.Text)) { continue }
        $idx = $Text.IndexOf($v.Text, $v.Compare)
        while ($idx -ge 0) {
            $spans.Add(@($idx, $v.Text.Length))
            $idx = $Text.IndexOf($v.Text, $idx + 1, $v.Compare)
        }
    }
    if ($spans.Count -eq 0) { return $Text }
    $mask = [bool[]]::new($Text.Length)
    foreach ($s in $spans) { for ($i = $s[0]; $i -lt $s[0] + $s[1]; $i++) { $mask[$i] = $true } }
    $sb = [System.Text.StringBuilder]::new()
    for ($i = 0; $i -lt $Text.Length; $i++) {
        if ($mask[$i]) { if ($i -eq 0 -or -not $mask[$i - 1]) { $null = $sb.Append('***') } }
        else { $null = $sb.Append($Text[$i]) }
    }
    return $sb.ToString()
}

# ------------------------------------------------------------------ main check

function Invoke-LeakCheck {
    param(
        [string]$Root, [string]$Base, [string]$Head, [string]$SourceRoot, [string[]]$ExtraNeedle,
        [string[]]$ExtraPhotoRoot, [bool]$IncludeChangedFiles, [bool]$NoLocalSources,
        [bool]$SelfTestIsolation = $false, [string]$MissingLocalList = '')

    # What to do when the records exist but the local list does not (or adds no value): one default, set at the top.
    # The default and the parameter must be exactly Require or Warn. Anything else could not be trusted to mean
    # "go on", so the check stops (exit 2) instead of choosing a side.
    if ($script:DefaultMissingLocalList -cnotin 'Require', 'Warn') {
        Write-Host 'CANNOT VERIFY: the default of -MissingLocalList in this script is neither Require nor Warn. Do not push.'
        return [pscustomobject]@{ Exit = 2; Hits = @(); Needles = 0; BodySerials = 0 }
    }
    if ($MissingLocalList -cnotin '', 'Require', 'Warn') {
        Write-Host 'CANNOT VERIFY: -MissingLocalList accepts only Require or Warn, spelled exactly. Do not push.'
        return [pscustomobject]@{ Exit = 2; Hits = @(); Needles = 0; BodySerials = 0 }
    }
    $missingListPolicy = if ([string]::IsNullOrEmpty($MissingLocalList)) { $script:DefaultMissingLocalList } else { $MissingLocalList }
    $warnings = [System.Collections.Generic.List[string]]::new()

    # Without the pinned image hashes every image would be a hit or, worse, none could be judged.
    if (@($script:PinnedImageSha256).Count -eq 0 -or @($script:PinnedImageSha256 | Where-Object { $_ -cnotmatch '^[0-9a-f]{64}$' }).Count -gt 0) {
        Write-Host 'CANNOT VERIFY: the pinned image hashes of this script are missing or malformed. Do not push.'
        return [pscustomobject]@{ Exit = 2; Hits = @(); Needles = 0; BodySerials = 0 }
    }

    $set = New-NeedleSet
    $cannotVerify = $null
    $recordBodies = 0
    if (-not $NoLocalSources) {
        $note = Get-SourceRootNote $SourceRoot
        if ($note) { Write-Host $note }
        if (-not (Test-Path -LiteralPath $SourceRoot -PathType Container)) {
            $cannotVerify = "The local source data folder does not exist: nothing real to compare against."
        }
        else {
            $local = Get-LocalNeedles $SourceRoot $ExtraPhotoRoot $SelfTestIsolation $SelfTestIsolation
            $set = $local.Set
            $recordBodies = $local.RecordBodies
            Write-Host "local sources: record files=$($local.SourceFiles), photographs=$($local.Photos) (export folders=$($local.ExportDirs), photographs there=$($local.ExportPhotos)), nikon usb instances=$($local.UsbInstances), wpd keys=$($local.WpdKeys), camera bodies named in the records=$recordBodies"
            $listUnreadable = @($local.ListProblems).Count
            switch ($local.ListState) {
                'not-found' { Write-Host "local list ($($script:LocalNeedleListName)): not found" }
                'empty' { Write-Host "local list ($($script:LocalNeedleListName)): empty (no value lines)" }
                default {
                    Write-Host "local list ($($script:LocalNeedleListName)): values=$($local.ListValues) added=$($local.ListAdded) dropped=$($local.ListValues - $local.ListAdded) (too short=$($local.ListShort), repeated in the list=$($local.ListDuplicate)), unreadable=$listUnreadable"
                }
            }
            if ($local.SourceFiles -eq 0) { $cannotVerify = 'The local source data folder holds no files.' }
            elseif ($local.Capped) { $cannotVerify = "A photograph folder holds more than $($script:MaxPhotosPerRoot) photographs and was not read completely." }
            elseif ((Get-RecordIdCount $set) -eq 0) {
                # Without any ID from the records the comparison would cover only the PC and the photographs.
                $cannotVerify = 'No ID (32 or 64 digit hex, run ID, approval reference) could be read from the records.'
            }
            elseif ($listUnreadable -gt 0) {
                # A line that cannot be read would be left out of the comparison without a word.
                $kinds = (@($local.ListProblems | Group-Object Kind | Sort-Object Name | ForEach-Object { "$($_.Name) x$($_.Count)" })) -join ', '
                $lineNumbers = @($local.ListProblems | Where-Object { $_.Line -gt 0 } | Select-Object -First 20 | ForEach-Object { $_.Line })
                $where = if (@($local.ListProblems | Where-Object { $_.Line -eq 0 }).Count -gt 0) { '; the whole file' } elseif ($lineNumbers.Count -gt 0) { "; line $($lineNumbers -join ', ')" } else { '' }
                $advice = [System.Collections.Generic.List[string]]::new()
                $problemKinds = @($local.ListProblems | ForEach-Object { $_.Kind })
                if ($problemKinds -ccontains 'invisible or control character') { $advice.Add('Type the line again by hand: a copied name can carry an invisible character, and saving the file again does not remove it. For a name that holds an emoji, write the part without the emoji.') }
                if ($problemKinds -ccontains 'comment after a value') { $advice.Add('Move the comment to a line of its own that starts with #.') }
                if (($problemKinds -ccontains 'not valid text in its encoding') -or ($problemKinds -ccontains 'UTF-32 byte order mark')) { $advice.Add('A file that is not UTF-8 should be saved again as UTF-8.') }
                $cannotVerify = "The local list ($($script:LocalNeedleListName)) has $listUnreadable part(s) that cannot be read as a value ($kinds$where). Fix or remove them. $($advice -join ' ')".TrimEnd()
            }
            elseif ($local.ListAdded -eq 0) {
                # The list adds no value: not found, empty, comments only, or only values shorter than 4 characters.
                # Only an explicit Warn goes on; anything else stops.
                $why = switch ($local.ListState) { 'not-found' { 'was not found' } 'empty' { 'is empty' } default { 'holds no value of 4 or more characters' } }
                $missingText = "The local list ($($script:LocalNeedleListName)) $why while the records exist: values that no record holds, such as the names of other PCs, are not compared"
                # An explicit -MissingLocalList Require on the command line is never loosened by EmptyLocalListAction.
                $mayGoOn = ($missingListPolicy -ceq 'Warn') -or ($local.ListState -ne 'not-found' -and $script:EmptyLocalListAction -ceq 'Warn' -and $MissingLocalList -cne 'Require')
                if ($mayGoOn) {
                    $warnings.Add("$missingText; a clean result does not cover them.")
                    Write-Host "WARNING: $($warnings[-1])"
                }
                else {
                    $cannotVerify = "$missingText. Write the names of the other PCs in the list, one per line (a list without a value stops the check as well). If this PC has no other PC, run with -MissingLocalList Warn, with the owner's approval."
                }
            }
            if (-not $cannotVerify -and $local.ListShort -gt 0) {
                # A value shorter than 4 characters is not compared; it does not stop the check.
                $warnings.Add("$($local.ListShort) value(s) of the local list ($($script:LocalNeedleListName)) are shorter than 4 characters and are not compared; a clean result does not cover them.")
                Write-Host "WARNING: $($warnings[-1])"
            }
        }
    }
    foreach ($v in $ExtraNeedle) { Add-Needle $set $v 'extra' }

    Write-Host '=== needle inventory (counts per category; values withheld) ==='
    $set.List | Group-Object Category | Sort-Object Name | ForEach-Object { Write-Host ('{0,-26} {1}' -f $_.Name, $_.Count) }
    foreach ($k in $set.Skipped.Keys) { Write-Host ('skipped (short plain word): {0} x{1}' -f $k, $set.Skipped[$k]) }
    $bodySerials = Get-BodySerialCount $set
    Write-Host "body serial needles (EXIF, USB, WPD) = $bodySerials"
    if (-not $NoLocalSources -and -not $cannotVerify -and $bodySerials -eq 0) {
        # Without a body serial number the check would pass a push that carries one.
        $cannotVerify = 'No body serial number could be read (no photograph with EXIF, no Nikon USB or WPD registry entry on this PC).'
    }
    if (-not $NoLocalSources -and -not $cannotVerify) {
        # A dual-camera record names two bodies: one serial would leave the other body unchecked.
        $distinctBodies = Get-DistinctBodyCount $set
        Write-Host "distinct body serials = $distinctBodies (camera bodies named in the records = $recordBodies)"
        if ($recordBodies -ge 2 -and $distinctBodies -lt $recordBodies) {
            $cannotVerify = "The records name $recordBodies camera bodies, but only $distinctBodies distinct body serial number(s) could be read."
        }
    }
    if ($set.List.Count -eq 0 -and -not $cannotVerify) { $cannotVerify = 'No needles could be built.' }
    if ($cannotVerify) {
        Write-Host "CANNOT VERIFY: $cannotVerify Do not push."
        return [pscustomobject]@{ Exit = 2; Hits = @(); Needles = $set.List.Count; BodySerials = $bodySerials }
    }

    $variants = New-Variants $set
    Write-Host "needles=$($set.List.Count) variants=$($variants.Count)"
    $published = Get-PublishTargets $Root $Base $Head $IncludeChangedFiles
    Write-Host "targets=$($published.Targets.Count)"

    $hits = [System.Collections.Generic.List[object]]::new()
    foreach ($s in @($published.Structural | Sort-Object Scope, Target, Label -Unique)) { $hits.Add($s) }
    Find-NeedleHits $variants $published.Targets $hits

    Write-Host '=== HITS (labels and locations only; values withheld) ==='
    foreach ($g in $hits | Group-Object Scope) {
        Write-Host "## scope=$($g.Name) hits=$($g.Count)"
        foreach ($h in ($g.Group | Sort-Object Target, Line | Select-Object -First 80)) {
            $where = if ($h.Line -gt 0) { " :$($h.Line)" } else { '' }
            Write-Host ('  {0}{1}  {2} ({3})' -f (Hide-NeedleText $h.Target $variants), $where, $h.Label, $(if ($h.PSObject.Properties['Kind']) { $h.Kind } else { '-' }))
        }
    }
    if ($hits.Count -eq 0) { Write-Host 'NO HITS in the content this push would publish.' }
    Write-Host "=== SUMMARY: hits in content this push would publish = $($hits.Count)"
    # The warnings come last, so that the end of a long output still says what was not compared.
    foreach ($w in $warnings) { Write-Host "WARNING: $w" }
    return [pscustomobject]@{ Exit = $(if ($hits.Count -eq 0) { 0 } else { 1 }); Hits = $hits; Needles = $set.List.Count; BodySerials = $bodySerials; Warnings = $warnings.Count }
}

# One run of the check as the command line asks for it. Returns the exit code; never throws, and
# prints no path and no exception message (only a fixed sentence and the kind of failure).
function Invoke-Entry {
    param(
        [string]$Base, [string]$Head, [string]$RepositoryRoot, [string]$SourceRoot, [string[]]$ExtraNeedle,
        [string[]]$ExtraPhotoRoot, [bool]$IncludeChangedFiles, [bool]$NoLocalSources, [bool]$InSelfTest, [string]$MissingLocalList = '')
    try {
        if ($NoLocalSources -and -not $InSelfTest) {
            Write-Host 'CANNOT VERIFY: -NoLocalSources is only valid together with -SelfTest. Do not push.'
            return 2
        }
        if ([string]::IsNullOrWhiteSpace($Base)) {
            & git -C $RepositoryRoot rev-parse --verify --quiet '@{u}' *> $null
            $Base = if ($LASTEXITCODE -eq 0) { '@{u}' } else { 'origin/main' }
        }
        Write-Host "base=$Base head=$Head"
        $result = Invoke-LeakCheck -Root $RepositoryRoot -Base $Base -Head $Head -SourceRoot $SourceRoot -ExtraNeedle $ExtraNeedle `
            -ExtraPhotoRoot $ExtraPhotoRoot -IncludeChangedFiles $IncludeChangedFiles -NoLocalSources $NoLocalSources -MissingLocalList $MissingLocalList
        return $result.Exit
    }
    catch {
        $safe = $_.Exception.Data['SafeMessage']
        if ($safe) { Write-Host "CANNOT VERIFY: $safe. Do not push." }
        else { Write-Host "CANNOT VERIFY: the check stopped on an error of kind $($_.Exception.GetType().Name). Do not push." }
        return 2
    }
}

# ------------------------------------------------------------------ self test (invented values only)

# A JPEG with just enough structure for the EXIF reader: APP1 with a body serial number
# (BodySerialNumber, tag A431) in the Exif IFD, and optionally a lens serial number (tag A435).
# The values are invented and at least 4 bytes long with the terminating zero (a shorter value would
# be stored inside the entry).
function New-SelfTestJpeg {
    param([string]$Serial, [string]$LensSerial = '')
    $values = [System.Collections.Generic.List[object]]::new()
    if ($Serial) { $values.Add([pscustomobject]@{ Tag = 0xA431; Bytes = [byte[]](@($script:Latin1.GetBytes($Serial)) + @([byte]0)) }) }
    if ($LensSerial) { $values.Add([pscustomobject]@{ Tag = 0xA435; Bytes = [byte[]](@($script:Latin1.GetBytes($LensSerial)) + @([byte]0)) }) }
    $tiff = [System.Collections.Generic.List[byte]]::new()
    $tiff.AddRange([byte[]](0x49, 0x49, 0x2A, 0x00, 0x08, 0x00, 0x00, 0x00))             # II, 42, IFD0 at 8
    $tiff.AddRange([byte[]](0x01, 0x00, 0x69, 0x87, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x1A, 0x00, 0x00, 0x00))  # 1 entry: ExifIFD at 26
    $tiff.AddRange([byte[]](0x00, 0x00, 0x00, 0x00))                                       # no next IFD
    $tiff.AddRange([byte[]]([BitConverter]::GetBytes([uint16]$values.Count)))              # Exif IFD at 26: the entries
    $valueOffset = 26 + 2 + 12 * $values.Count + 4
    foreach ($v in $values) {
        $tiff.AddRange([byte[]]([BitConverter]::GetBytes([uint16]$v.Tag)))
        $tiff.AddRange([byte[]](0x02, 0x00))                                               # ASCII
        $tiff.AddRange([byte[]]([BitConverter]::GetBytes([int]$v.Bytes.Length)))
        $tiff.AddRange([byte[]]([BitConverter]::GetBytes([int]$valueOffset)))
        $valueOffset += $v.Bytes.Length
    }
    $tiff.AddRange([byte[]](0x00, 0x00, 0x00, 0x00))                                       # no next IFD
    foreach ($v in $values) { $tiff.AddRange($v.Bytes) }
    $payload = [byte[]](@(0x45, 0x78, 0x69, 0x66, 0x00, 0x00) + $tiff.ToArray())
    $len = $payload.Length + 2
    return [byte[]](@(0xFF, 0xD8, 0xFF, 0xE1, [byte]($len -shr 8), [byte]($len -band 0xFF)) + $payload + @(0xFF, 0xD9))
}

# Runs the check with the given arguments and returns its result and what it printed.
function Invoke-CheckCaptured {
    param([hashtable]$Arguments)
    $all = @(Invoke-LeakCheck @Arguments 6>&1)
    $info = @($all | Where-Object { $_ -is [System.Management.Automation.InformationRecord] })
    $result = @($all | Where-Object { $_ -isnot [System.Management.Automation.InformationRecord] }) | Select-Object -Last 1
    return [pscustomobject]@{ Result = $result; Text = ($info | Out-String) }
}

function Invoke-SelfTestGit {
    param([string]$Dir, [string[]]$GitArgs)
    $o = & git -C $Dir @GitArgs 2>&1
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs[0]) failed: $($o -join ' ')" }
    return $o
}

# A throw-away repository of its own (invented identity, no signing, no line-ending conversion).
function New-SelfTestRepo {
    param([string]$Dir)
    New-Item -ItemType Directory -Path $Dir | Out-Null
    foreach ($a in @(@('init', '-q'), @('config', 'user.name', 'selftest'), @('config', 'user.email', 'selftest@example.invalid'),
            @('config', 'core.autocrlf', 'false'), @('config', 'commit.gpgsign', 'false'))) {
        $null = Invoke-SelfTestGit $Dir $a
    }
}

function Add-SelfTestCommit {
    param([string]$Dir, [string]$Message)
    $null = Invoke-SelfTestGit $Dir @('add', '-A')
    $null = Invoke-SelfTestGit $Dir @('commit', '-q', '-m', $Message)
    return (Invoke-SelfTestGit $Dir @('rev-parse', 'HEAD'))
}

# A side branch with one commit ($Theirs), one commit on the current branch ($Ours), and a merge of the
# side branch. git merge never commits here: the files of $Resolution are written over its result (over
# the conflict markers too), and the merge is committed by hand. Returns the commit before the merge on
# the current branch (Base) and the merge (Head); Base..Head holds the side commit and the merge.
function Add-SelfTestMerge {
    param([string]$Dir, [string]$Branch, [hashtable]$Ours, [hashtable]$Theirs, [hashtable]$Resolution, [bool]$ExpectConflict)
    $writeFiles = {
        param([hashtable]$Files)
        foreach ($k in $Files.Keys) {
            $p = Join-Path $Dir $k
            if ($Files[$k] -is [byte[]]) { [IO.File]::WriteAllBytes($p, $Files[$k]) } else { [IO.File]::WriteAllText($p, $Files[$k], $script:Utf8) }
        }
    }
    $current = [string](Invoke-SelfTestGit $Dir @('symbolic-ref', '--short', 'HEAD'))
    $null = Invoke-SelfTestGit $Dir @('checkout', '-q', '-b', $Branch)
    & $writeFiles $Theirs
    $null = Add-SelfTestCommit $Dir "side $Branch"
    $null = Invoke-SelfTestGit $Dir @('checkout', '-q', $current)
    & $writeFiles $Ours
    $before = [string](Add-SelfTestCommit $Dir "main $Branch")
    # Exit 1 on a conflict; whether the merge stopped as expected is checked below.
    $null = & git -C $Dir merge -q --no-ff --no-commit $Branch 2>&1
    $null = Invoke-SelfTestGit $Dir @('rev-parse', '-q', '--verify', 'MERGE_HEAD')
    $conflicted = @(Invoke-SelfTestGit $Dir @('diff', '--name-only', '--diff-filter=U') | Where-Object { $_ }).Count -gt 0
    if ($conflicted -ne $ExpectConflict) { throw "self test setup: merge of $Branch conflicted=$conflicted, expected $ExpectConflict" }
    & $writeFiles $Resolution
    $head = [string](Add-SelfTestCommit $Dir "merge $Branch")
    return [pscustomobject]@{ Base = $before; Head = $head }
}

function Invoke-SelfTest {
    $tmp = Join-Path ([IO.Path]::GetTempPath()) ("a0-leak-selftest-" + [Guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $tmp | Out-Null
    $needle = 'zz-selftest-needle-0001'
    $digits = '7654321'
    $failures = [System.Collections.Generic.List[string]]::new()
    # The pinned image hashes are those of the real fixture dummies, which an invented image cannot
    # match. The self test replaces them with the hash of its own invented dummy and puts them back.
    $savedPinned = $script:PinnedImageSha256
    $savedDefaultPolicy = $script:DefaultMissingLocalList
    $savedEmptyAction = $script:EmptyLocalListAction
    $pinnedDir = $script:PinnedImageDirectory.TrimEnd('/')
    try {
        $git = { $o = & git -C $tmp @args 2>&1; if ($LASTEXITCODE -ne 0) { throw "git $($args[0]) failed: $($o -join ' ')" } }
        & $git init -q
        & $git config user.name selftest
        & $git config user.email selftest@example.invalid
        & $git config core.autocrlf false
        & $git config commit.gpgsign false
        function Commit([string]$Message, $Identity = $null) {
            & $git add -A
            $saved = @{}
            if ($Identity) { foreach ($k in $Identity.Keys) { $saved[$k] = [Environment]::GetEnvironmentVariable($k); Set-Item -LiteralPath "Env:$k" -Value $Identity[$k] } }
            try { & $git commit -q -m $Message } finally { foreach ($k in $saved.Keys) { if ($null -eq $saved[$k]) { Remove-Item -LiteralPath "Env:$k" -ErrorAction SilentlyContinue } else { Set-Item -LiteralPath "Env:$k" -Value $saved[$k] } } }
            return (& git -C $tmp rev-parse HEAD)
        }
        $write = { param([string]$Rel, [string]$Text) $p = Join-Path $tmp $Rel; New-Item -ItemType Directory -Force -Path (Split-Path $p) | Out-Null; [IO.File]::WriteAllText($p, $Text, $script:Utf8) }
        $scenarios = [System.Collections.Generic.List[object]]::new()
        $add = {
            param([string]$Name, [scriptblock]$Setup, [string]$Message, [bool]$ExpectHit, $Identity = $null)
            & $Setup
            $c = Commit $Message $Identity
            $scenarios.Add([pscustomobject]@{ Name = $Name; Base = $script:prev; Head = $c; ExpectHit = $ExpectHit })
            $script:prev = $c
        }
        # #266 L-4: a copy of the script with a pinned hash list of invented values. Only the list matters here;
        # the self test never edits the real script.
        $listA = 'a1' * 32; $listB = 'b2' * 32; $listC = 'c3' * 32; $listD = 'd4' * 32
        $listFile = $script:PinnedListScript
        $listText = {
            param([string[]]$Hashes, [string]$Extra = '')
            "# invented copy of the script`n$Extra" + '$script:PinnedImageSha256 = @(' + "`n" +
                (($Hashes | ForEach-Object { "    '$_'   # label" }) -join "`n") + "`n)`n"
        }
        & $write 'README.txt' 'seed'
        & $write $listFile (& $listText @($listA, $listB))
        $script:prev = Commit 'seed'

        & $add 'plain added line' { & $write 'a.txt' "line one`nvalue is $needle here`n" } 'add a' $true
        & $add 'needle removed again (this commit alone is clean)' { & $write 'a.txt' "line one`n" } 'remove needle' $false
        & $add 'upper case' { & $write 'b.txt' ($needle.ToUpperInvariant()) } 'add b' $true
        $hex = [Convert]::ToHexString($script:Utf8.GetBytes("x $needle y"))
        & $add 'hex of text in JSON' { & $write 'c.json' "{`"terminalResultHex`":`"$hex`"}`n" } 'add c' $true
        $b64 = [Convert]::ToBase64String($script:Utf8.GetBytes("QQ$needle"))
        & $add 'base64 file, wrapped' { & $write 'images/d.jpg.b64' ($b64.Substring(0, 8) + "`n" + $b64.Substring(8) + "`n") } 'add d' $true
        $b64inline = [Convert]::ToBase64String($script:Utf8.GetBytes("Q$needle"))
        & $add 'base64 inside JSON' { & $write 'e.json' "{`"v`":`"$b64inline`"}`n" } 'add e' $true
        & $add 'commit message' { & $write 'f.txt' 'clean' } "message mentions $needle" $true
        & $add 'binary file' { [IO.File]::WriteAllBytes((Join-Path $tmp 'g.bin'), [byte[]](1, 0, 2, 0, 255, 254, 0, 0)) } 'add binary' $true
        & $add 'digit needle inside longer number' { & $write 'h.txt' "id 1${digits}9 only`n" } 'add h' $false
        & $add 'digit needle standalone' { & $write 'i.txt' "id $digits only`n" } 'add i' $true
        & $add 'clean commit' { & $write 'j.txt' "nothing to see`n" } 'add j' $false

        # M-2: file paths (also the old path of a rename) and author / committer fields.
        & $add 'needle in a new file path' { & $write "k-$needle.txt" "stable line one`nstable line two`nstable line three`nstable line four`n" } 'add k' $true
        & $add 'rename away from a needle path (old path)' { & $git mv "k-$needle.txt" 'k-plain.txt' } 'rename k away' $true
        & $add 'rename to a needle path (new path)' { & $git mv 'k-plain.txt' "k2-$needle.txt" } 'rename k to' $true
        & $add 'needle in a directory name' { & $write "dir-$needle/l.txt" "clean`n" } 'add l' $true
        & $add 'clean commit after path scenarios' { & $write 'm.txt' "nothing to see`n" } 'add m' $false
        & $add 'needle in the author name' { & $write 'n1.txt' "clean`n" } 'add n1' $true @{ GIT_AUTHOR_NAME = $needle }
        & $add 'needle in the author e-mail' { & $write 'n2.txt' "clean`n" } 'add n2' $true @{ GIT_AUTHOR_EMAIL = "$needle@example.invalid" }
        & $add 'needle in the committer name' { & $write 'n3.txt' "clean`n" } 'add n3' $true @{ GIT_COMMITTER_NAME = $needle }
        & $add 'needle in the committer e-mail' { & $write 'n4.txt' "clean`n" } 'add n4' $true @{ GIT_COMMITTER_EMAIL = "$needle@example.invalid" }
        & $add 'clean identity' { & $write 'n5.txt' "clean`n" } 'add n5' $false

        # M-3: images inside text.
        $jpegBytes = [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10) + @(0x41) * 100 + @(0xFF, 0xD9))
        $jpegB64 = [Convert]::ToBase64String($jpegBytes)
        & $add 'JPEG as base64 under a *Base64 key' { & $write 'o1.json' "{`"frameJpegBase64`":`"$jpegB64`"}`n" } 'add o1' $true
        $pngB64 = [Convert]::ToBase64String([byte[]](@(0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A) + @(0x41) * 80))
        & $add 'PNG as base64 in prose' { & $write 'o2.md' "preview: $pngB64`n" } 'add o2' $true
        & $add 'JPEG as spaced hex' { & $write 'o3.txt' ((($jpegBytes | ForEach-Object { $_.ToString('x2') }) -join ' ') + "`n") } 'add o3' $true
        $textB64 = [Convert]::ToBase64String($script:Utf8.GetBytes('hello world, this is only text.'))
        & $add 'base64 of plain text without the needle' { & $write 'o4.json' "{`"v`":`"$textB64`"}`n" } 'add o4' $false
        $dummy = [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10) + @(0x41) * 14 + $script:Latin1.GetBytes($script:SyntheticImageNotice) + @(0xFF, 0xD9))
        $script:PinnedImageSha256 = @([Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($dummy)).ToLowerInvariant())
        # #260: an image is accepted only as a pinned dummy (by SHA-256) in the fixture image folder. Being small
        # and carrying the notice is not enough, and neither is another folder called images/.
        $otherDummy = [byte[]]$dummy.Clone(); $otherDummy[10] = 0x42
        $bigNotice = [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10) + @(0x41) * 5000 + $script:Latin1.GetBytes($script:SyntheticImageNotice) + @(0xFF, 0xD9))
        & $add 'the pinned dummy image in the fixture image folder' { & $write "$pinnedDir/dummy.jpg.b64" ([Convert]::ToBase64String($dummy) + "`n") } 'add o5' $false
        & $add 'the pinned dummy image in another images folder' { & $write 'images/dummy.jpg.b64' ([Convert]::ToBase64String($dummy) + "`n") } 'add o5a' $true
        & $add 'the pinned dummy image in a subfolder of the fixture image folder' { & $write "$pinnedDir/sub/dummy.jpg.b64" ([Convert]::ToBase64String($dummy) + "`n") } 'add o5g' $true
        & $add 'the pinned dummy image in docs/images' { & $write 'docs/images/dummy.jpg.b64' ([Convert]::ToBase64String($dummy) + "`n") } 'add o5b' $true
        & $add 'a small image with the notice but not pinned, in the fixture image folder' { & $write "$pinnedDir/small.jpg.b64" ([Convert]::ToBase64String($otherDummy) + "`n") } 'add o5c' $true
        & $add 'an image with the notice over 4096 bytes in the fixture image folder' { & $write "$pinnedDir/big.jpg.b64" ([Convert]::ToBase64String($bigNotice) + "`n") } 'add o5d' $true
        & $add 'a small image with the notice but not pinned, in docs/images' { & $write 'docs/images/small.jpg.b64' ([Convert]::ToBase64String($otherDummy) + "`n") } 'add o5e' $true
        & $add 'text in a .b64 file in the fixture image folder' { & $write "$pinnedDir/text.jpg.b64" ([Convert]::ToBase64String($script:Utf8.GetBytes('only some harmless text')) + "`n") } 'add o5f' $true
        $real = [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10) + @(0x41) * 600 + @(0xFF, 0xD9))
        & $add 'an image without the notice in a .b64 file' { & $write 'images/real.jpg.b64' ([Convert]::ToBase64String($real) + "`n") } 'add o6' $true
        & $add 'an image without the notice in the fixture image folder' { & $write "$pinnedDir/real.jpg.b64" ([Convert]::ToBase64String($real) + "`n") } 'add o6a' $true
        $realB64 = [Convert]::ToBase64String($real)
        & $add 'an image without the notice that sits in the fixture image folder at Base, embedded' { & $write 'o6b.json' "{`"frameJpegBase64`":`"$realB64`"}`n" } 'add o6b' $true
        $smallB64 = [Convert]::ToBase64String($otherDummy)
        & $add 'an image with the notice that sits in docs/images at Base, embedded' { & $write 'o6c.json' "{`"frameJpegBase64`":`"$smallB64`"}`n" } 'add o6c' $true
        $bigNoticeB64 = [Convert]::ToBase64String($bigNotice)
        & $add 'an image with the notice over 4096 bytes, embedded' { & $write 'o6d.json' "{`"frameJpegBase64`":`"$bigNoticeB64`"}`n" } 'add o6d' $true
        $big = [byte[]](@(0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x10) + @(0x41) * 2000 + @(0xFF, 0xD9))
        $bigWrapped = [Convert]::ToBase64String($big, [Base64FormattingOptions]::InsertLineBreaks)
        & $add 'JPEG wrapped at 76 columns after a heading line' { & $write 'o7.md' "Frame`n`n``````text`n$bigWrapped`n```````n" } 'add o7' $true

        # L6: an image whose SHA-256 is that of a pinned dummy in the fixture image folder at Head is no hit,
        # wherever it is embedded; any other image still is.
        $dummyB64 = [Convert]::ToBase64String($dummy)
        & $add 'the fixture dummy image under a *Base64 key' { & $write 'q1.json' "{`"frameJpegBase64`":`"$dummyB64`"}`n" } 'add q1' $false
        $otherDummyB64 = [Convert]::ToBase64String($otherDummy)
        & $add 'a dummy-like image with one other byte under a *Base64 key' { & $write 'q2.json' "{`"frameJpegBase64`":`"$otherDummyB64`"}`n" } 'add q2' $true
        $dummyHex = [Convert]::ToHexString($dummy)
        & $add 'the fixture dummy image as hex' { & $write 'q3.txt' "dump $dummyHex`n" } 'add q3' $false

        # L3: a value padded with zeros to another width is the same value.
        & $add 'digit needle padded with zeros' { & $write 'q4.txt' "id 000${digits} only`n" } 'add q4' $true
        & $add 'digit needle behind a non-zero digit' { & $write 'q5.txt' "id 90${digits} only`n" } 'add q5' $false
        & $add 'digit needle behind zeros and a non-zero digit' { & $write 'q6.txt' "id 0900${digits} only`n" } 'add q6' $false

        # M-5: the same value written in other ways.
        $hexSep = ($script:Utf8.GetBytes($needle) | ForEach-Object { $_.ToString('x2') }) -join ' '
        & $add 'hex with spaces' { & $write 'p1.txt' "bytes: $hexSep`n" } 'add p1' $true
        $hexColon = ($script:Utf8.GetBytes($needle) | ForEach-Object { $_.ToString('x2') }) -join ':'
        & $add 'hex with colons' { & $write 'p2.txt' "bytes $hexColon`n" } 'add p2' $true
        $hex0x = ($script:Utf8.GetBytes($needle) | ForEach-Object { '0x' + $_.ToString('x2') }) -join ', '
        & $add '0x array' { & $write 'p3.c' "unsigned char v[] = { $hex0x };`n" } 'add p3' $true
        $hexBs = ($script:Utf8.GetBytes($needle) | ForEach-Object { '\x' + $_.ToString('x2') }) -join ''
        & $add '\x escapes' { & $write 'p4.c' "char v[] = `"$hexBs`";`n" } 'add p4' $true
        $hex16 = [Convert]::ToHexString($script:Utf16.GetBytes($needle))
        & $add 'hex of UTF-16LE' { & $write 'p5.txt' "wide $hex16`n" } 'add p5' $true
        $hex16sep = ($script:Utf16.GetBytes($needle) | ForEach-Object { $_.ToString('x2') }) -join ' '
        & $add 'hex of UTF-16LE with spaces' { & $write 'p6.txt' "wide $hex16sep`n" } 'add p6' $true
        $uEsc = -join ($needle.ToCharArray() | ForEach-Object { '\u{0:x4}' -f [int]$_ })
        & $add 'JSON \u escapes' { & $write 'p7.json' "{`"v`":`"$uEsc`"}`n" } 'add p7' $true
        $pctEsc = -join ($script:Utf8.GetBytes($needle) | ForEach-Object { '%{0:x2}' -f $_ })
        & $add 'URL percent escapes' { & $write 'p8.txt' "http://example.invalid/?q=$pctEsc`n" } 'add p8' $true
        & $add 'value wrapped over two lines' { & $write 'p9.md' "first part zz-selftest-`n    needle-0001 and more`n" } 'add p9' $true
        $wrapped = [Convert]::ToBase64String($script:Utf8.GetBytes("QQ$needle"))
        & $add 'base64 wrapped at 8 columns' { & $write 'p10.md' ((($wrapped -split '(?<=\G.{8})(?!$)') -join "`n") + "`n") } 'add p10' $true
        # L5: hex dumps (the address and the character column sit between the bytes), HTML entities.
        $dumpRows = {
            param([byte[]]$Bytes, [string]$Style)
            for ($o = 0; $o -lt $Bytes.Length; $o += 16) {
                $chunk = $Bytes[$o..([math]::Min($o + 15, $Bytes.Length - 1))]
                $ascii = -join ($chunk | ForEach-Object { if ($_ -ge 32 -and $_ -lt 127) { [string][char]$_ } else { '.' } })
                $pairs = @(0..15 | ForEach-Object { if ($_ -lt $chunk.Length) { '{0:x2}' -f $chunk[$_] } else { '  ' } })
                switch ($Style) {
                    'hexdump' { '{0:x8}  {1}  {2}  |{3}|' -f $o, ($pairs[0..7] -join ' '), ($pairs[8..15] -join ' '), $ascii }
                    'xxd' { '{0:x8}: {1}  {2}' -f $o, ((0..7 | ForEach-Object { ($pairs[2 * $_] + $pairs[2 * $_ + 1]).TrimEnd() } | Where-Object { $_ }) -join ' '), $ascii }
                    'formathex' { '{0:x8}   {1}   {2}' -f $o, ($pairs -join ' '), $ascii }
                }
            }
        }
        $dumpBytes = $script:Utf8.GetBytes("x $needle y")
        foreach ($style in 'hexdump', 'xxd', 'formathex') {
            $rows = @(& $dumpRows $dumpBytes $style)
            & $add "needle in a hex dump over two lines ($style)" { & $write "r-$style.txt" (($rows -join "`n") + "`n") } "add r $style" $true
        }
        $cleanRows = @(& $dumpRows $script:Utf8.GetBytes('hello world, this is a clean sentence for the dump.') 'hexdump')
        & $add 'a hex dump of clean text' { & $write 'r4.txt' (($cleanRows -join "`n") + "`n") } 'add r4' $false
        $jpegRows = @(& $dumpRows $jpegBytes 'xxd')
        & $add 'JPEG as a hex dump' { & $write 'r5.txt' (($jpegRows -join "`n") + "`n") } 'add r5' $true
        & $add 'needle behind an HTML entity (&amp;)' { & $write 'r6.html' "<p>value zz&amp;tail-needle-0002 here</p>`n" } 'add r6' $true
        $wrap16 = ($jpegB64 -split '(?<=\G.{16})(?!$)') -join "`n"
        & $add 'JPEG wrapped at 16 columns after a heading line' { & $write 'r7.md' "Frame`n$wrap16`n" } 'add r7' $true
        $needleB64 = [Convert]::ToBase64String($script:Utf8.GetBytes("QQ$needle"))
        $wrap12 = ($needleB64 -split '(?<=\G.{12})(?!$)') -join "`n"
        & $add 'needle in base64 wrapped at 12 columns after a heading line' { & $write 'r8.md' "Frame`n$wrap12`n" } 'add r8' $true
        $cleanB64 = [Convert]::ToBase64String($script:Utf8.GetBytes('hello world, this is only text, and then some more text here.'))
        $wrapClean = ($cleanB64 -split '(?<=\G.{16})(?!$)') -join "`n"
        & $add 'clean base64 wrapped at 16 columns after a heading line' { & $write 'r9.md' "Frame`n$wrapClean`n" } 'add r9' $false
        & $add 'clean commit after the normalized forms'{ & $write 'p11.txt' "12 34 56 78`nnothing here`n" } 'add p11' $false

        # #266 L-4: a commit that adds a hash to the pinned list of the script is a hit; removing one, or a change
        # elsewhere in the script, is not. A list that cannot be read cannot be compared, so it is a hit as well.
        & $add 'pinned list: the script changes elsewhere' { & $write $listFile (& $listText @($listA, $listB) "# note`n") } 'pinned 1' $false
        & $add 'pinned list: a hash is added' { & $write $listFile (& $listText @($listA, $listB, $listC)) } 'pinned 2' $true
        & $add 'pinned list: a hash is removed' { & $write $listFile (& $listText @($listA, $listC)) } 'pinned 3' $false
        & $add 'pinned list: a hash is replaced' { & $write $listFile (& $listText @($listA, $listD)) } 'pinned 4' $true
        & $add 'pinned list: the same hash in upper case' { & $write $listFile (& $listText @($listA.ToUpperInvariant(), $listD)) } 'pinned 5' $false
        & $add 'pinned list: the list is gone from the script' { & $write $listFile "# no list here`n" } 'pinned 6' $true
        & $add 'pinned list: the script is deleted' { Remove-Item -LiteralPath (Join-Path $tmp $listFile) } 'pinned 7' $false
        & $add 'pinned list: the script is back with a list' { & $write $listFile (& $listText @($listA, $listD)) } 'pinned 8' $true

        foreach ($s in $scenarios) {
            $r = Invoke-LeakCheck -Root $tmp -Base $s.Base -Head $s.Head -SourceRoot '' -ExtraNeedle @($needle, $digits, 'zz&tail-needle-0002') `
                -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
            $got = ($r.Exit -eq 1)
            if ($got -ne $s.ExpectHit) { $failures.Add("scenario '$($s.Name)': expected hit=$($s.ExpectHit), got exit=$($r.Exit)") }
        }
        # History is published too: a needle added and removed later is still found over the whole range.
        $first = ($scenarios | Where-Object { $_.Name -eq 'plain added line' }).Base
        $removed = ($scenarios | Where-Object { $_.Name -like 'needle removed*' }).Head
        $r = Invoke-LeakCheck -Root $tmp -Base $first -Head $removed -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1) { $failures.Add('a needle removed in a later commit must still be found in the range') }
        # The same for the pinned list: a hash added in one commit and removed in the next is still found over the range.
        $listAdded = $scenarios | Where-Object { $_.Name -eq 'pinned list: a hash is added' }
        $listRemoved = $scenarios | Where-Object { $_.Name -eq 'pinned list: a hash is removed' }
        $r = Invoke-LeakCheck -Root $tmp -Base $listAdded.Base -Head $listRemoved.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1) { $failures.Add('a hash added to the pinned list and removed in a later commit must still be found in the range') }
        $r = Invoke-LeakCheck -Root $tmp -Base $listRemoved.Base -Head $listRemoved.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 0) { $failures.Add('removing a hash from the pinned list must not be a hit') }
        # No sources and no needles: must refuse (exit 2), never report clean.
        $r = Invoke-LeakCheck -Root $tmp -Base $first -Head $removed -SourceRoot (Join-Path $tmp 'missing') -ExtraNeedle @() -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $false 6>$null
        if ($r.Exit -ne 2) { $failures.Add('missing source data must give exit 2 (cannot verify)') }
        $r = Invoke-LeakCheck -Root $tmp -Base $first -Head $removed -SourceRoot '' -ExtraNeedle @() -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 2) { $failures.Add('no needles must give exit 2 (cannot verify)') }

        # M-1 (a): a serial from USB / WPD is also tried without its leading zeros.
        $set = New-NeedleSet
        $null = Add-DeviceNameNeedles $set 'usb#vid_04b0&pid_0000#0012345#{00000000-0000-0000-0000-000000000000}'
        $variants = New-Variants $set
        $hits = [System.Collections.Generic.List[object]]::new()
        $targets = [System.Collections.Generic.List[object]]::new()
        Add-Target $targets 'serial without zeros' 'serial 12345 shown in the camera menu' $null 'added-line'
        Find-NeedleHits $variants $targets $hits
        if ($hits.Count -eq 0) { $failures.Add('a device serial must also be found without its leading zeros') }
        if ((Get-BodySerialCount $set) -lt 2) { $failures.Add('a USB / WPD serial must give the padded and the unpadded needle') }
        $set = New-NeedleSet
        Add-SerialNeedle $set '000098765' 'usb-serial'
        if (@($set.List | Where-Object { $_.Value -eq '98765' }).Count -ne 1) { $failures.Add('USB instance serials must also be tried without leading zeros') }

        # M-1 (b)(c): no body serial = exit 2; the export folder named in a record is read (read only).
        $source = Join-Path $tmp 'source'
        $exports = Join-Path $tmp 'zz-export-dir-0001'
        New-Item -ItemType Directory -Force -Path $source, $exports | Out-Null
        $record = Join-Path $source 'record.json'
        $exportJson = '"exportDirectory": "' + ($exports -replace '\\', '\\') + '"'
        $recordId = '0f1e2d3c4b5a69788796a5b4c3d2e1f0'   # invented
        $clean = ($scenarios | Where-Object { $_.Name -eq 'clean commit' })
        $localArgs = @{ Root = $tmp; Base = $clean.Base; Head = $clean.Head; SourceRoot = $source; ExtraNeedle = @(); ExtraPhotoRoot = @()
                        IncludeChangedFiles = $false; NoLocalSources = $false; SelfTestIsolation = $true
                        # Most of these cases have no local list; the cases about a missing list set the policy themselves.
                        MissingLocalList = 'Warn' }

        # L1 (a): records without any ID of their own (hex32 / hex64 / run ID / approval reference) cannot be verified.
        # (The export folder path holds the random name of this temporary folder, so the photograph sits in the source folder here.)
        [IO.File]::WriteAllText($record, '{"note": "x"}', $script:Utf8)
        $photo = Join-Path $source 'own.jpg'
        [IO.File]::WriteAllBytes($photo, (New-SelfTestJpeg '0012345'))
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'No ID \(') { $failures.Add("records without any ID must give exit 2 even with a photographed serial (got $($cap.Result.Exit))") }
        Remove-Item -LiteralPath $photo

        # L1 (b): another source folder than the default is said in one line, without its path.
        if ($cap.Text -notmatch 'note: -SourceRoot is not the default' -or $cap.Text.Contains($tmp)) { $failures.Add('a source folder other than the default must be noted in one line without its path') }
        if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA) -and $null -ne (Get-SourceRootNote (Join-Path $env:LOCALAPPDATA 'A0CameraStitcher'))) { $failures.Add('the default source folder must not be noted') }

        [IO.File]::WriteAllText($record, ('{' + $exportJson + ', "transactionId": "' + $recordId + '", "cameraAlias": "CAM-A"}'), $script:Utf8)
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'No body serial') { $failures.Add("a source folder without a body serial number must give exit 2 (got $($cap.Result.Exit))") }
        $photo = Join-Path $exports 'x.jpg'
        [IO.File]::WriteAllBytes($photo, (New-SelfTestJpeg '0012345'))
        $photoHash = (Get-FileHash -LiteralPath $photo -Algorithm SHA256).Hash
        $local = Get-LocalNeedles $source @() $true $true
        if ($local.ExportDirs -ne 1 -or $local.ExportPhotos -ne 1) { $failures.Add('the export folder named in a record must be read for photographs') }
        $serials = @($local.Set.List | Where-Object { $_.Category -eq 'exif-serial' } | ForEach-Object { $_.Value })
        if (($serials -notcontains '0012345') -or ($serials -notcontains '12345')) { $failures.Add('the EXIF serial must be read, with and without leading zeros') }
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 0) { $failures.Add("a source folder with a photographed serial and a clean range must give exit 0 (got $($cap.Result.Exit))") }
        if ((Get-FileHash -LiteralPath $photo -Algorithm SHA256).Hash -ne $photoHash) { $failures.Add('the export folder must be read only') }

        # #410: the local list in the source folder adds its values; '#' lines and empty lines are skipped, and
        # without the file the result does not change. The list holds the invented needle of the 'plain added line'
        # commit (with spaces around it and a BOM, as an editor may save it) and an invented hex value that sits in
        # a comment line only.
        $localListFile = Join-Path $source $script:LocalNeedleListName
        $listComment = '0a1b2c3d4e5f60718293a4b5c6d7e8f9'   # invented
        $plainRange = ($scenarios | Where-Object { $_.Name -eq 'plain added line' })
        $listArgs = $localArgs.Clone(); $listArgs.Base = $plainRange.Base; $listArgs.Head = $plainRange.Head
        $withoutList = @((Invoke-CheckCaptured $localArgs).Result.Exit, (Invoke-CheckCaptured $listArgs).Result.Exit)
        if ($withoutList[1] -ne 0) { $failures.Add("without the local list the invented value must not be known (got exit $($withoutList[1]))") }
        [IO.File]::WriteAllText($localListFile, "# other PC = $listComment`r`n`r`n  $needle  `r`n#$needle-commented`r`n", [Text.UTF8Encoding]::new($true))
        $local = Get-LocalNeedles $source @() $true $true
        $listed = @($local.Set.List | Where-Object { $_.Category -eq 'local-list' } | ForEach-Object { $_.Value })
        if ($listed.Count -ne 1 -or $listed[0] -cne $needle -or $local.ListValues -ne 1) { $failures.Add("the local list must give exactly its one value line, trimmed (got $($listed.Count))") }
        if (@($local.Set.List | Where-Object { $_.Value -like "*$listComment*" -or $_.Value -like '#*' }).Count -ne 0) { $failures.Add('a comment line of the local list must not become a needle (also not through the record patterns)') }
        $commentHits = [System.Collections.Generic.List[object]]::new()
        $commentTargets = [System.Collections.Generic.List[object]]::new()
        Add-Target $commentTargets 'comment words' "other PC = $listComment" $null 'added-line'
        Find-NeedleHits (New-Variants $local.Set) $commentTargets $commentHits
        if ($commentHits.Count -ne 0) { $failures.Add('the words of a comment line of the local list must not be found') }
        $cap = Invoke-CheckCaptured $listArgs
        if ($cap.Result.Exit -ne 1 -or @($cap.Result.Hits | Where-Object { $_.Label -like 'local-list#*' }).Count -eq 0) { $failures.Add("a value of the local list in an added line must be a hit (got exit $($cap.Result.Exit))") }
        if ($cap.Text.Contains($needle) -or $cap.Text -notmatch 'local list \([^)]*\): values=1 added=1 dropped=0 ') { $failures.Add('the local list must be counted in the output without its value') }
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne $withoutList[0]) { $failures.Add("the local list must not change the result of a clean range (got exit $($cap.Result.Exit))") }
        Remove-Item -LiteralPath $localListFile
        $cap = Invoke-CheckCaptured $listArgs
        if ($cap.Result.Exit -ne $withoutList[1] -or $cap.Text -notmatch 'local list \([^)]*\): not found') { $failures.Add("without the local list the exit must be as before (got $($cap.Result.Exit))") }

        # #304 (empty range): a range with no commit compares nothing, so it is no clean result (exit 2, a fixed sentence).
        $emptyOut = @(& { Invoke-Entry -Base $clean.Head -Head $clean.Head -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                    -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1)
        $emptyText = ($emptyOut | Out-String)
        if ($emptyOut[-1] -ne 2 -or $emptyText -notmatch 'CANNOT VERIFY: the range to publish holds no commit' -or $emptyText.Contains($tmp)) { $failures.Add("a range with no commit must give exit 2 with a fixed sentence (got $($emptyOut[-1]))") }
        $oneOut = @(& { Invoke-Entry -Base $clean.Base -Head $clean.Head -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                    -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1)
        if ($oneOut[-1] -ne 0) { $failures.Add("a range with one clean commit must still give exit 0 (got $($oneOut[-1]))") }

        # #304 (missing local list): the records exist but the list does not. The default stops (exit 2); only an
        # explicit Warn goes on, with a warning that is repeated after the summary. A default or a value that is not
        # exactly Require or Warn stops the check.
        $warnedAfterSummary = {
            param($Captured)
            $at = $Captured.Text.IndexOf('=== SUMMARY')
            return ($at -ge 0 -and $Captured.Text.LastIndexOf('WARNING:') -gt $at)
        }
        $requireArgs = $localArgs.Clone(); $requireArgs.MissingLocalList = 'Require'
        $defaultArgs = $localArgs.Clone(); $defaultArgs.Remove('MissingLocalList')
        $cap = Invoke-CheckCaptured $requireArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'CANNOT VERIFY: The local list \([^)]*\) was not found while the records exist' -or $cap.Text.Contains($tmp) -or $cap.Text -match 'Create the list') { $failures.Add("a missing local list with -MissingLocalList Require must give exit 2 with a fixed sentence that does not advise an empty file (got $($cap.Result.Exit))") }
        if ($script:DefaultMissingLocalList -cne 'Require') { $failures.Add("the default for a missing local list must be Require (got $($script:DefaultMissingLocalList))") }
        if ($savedEmptyAction -cne 'Stop') { $failures.Add("the action for a list that adds no value must be Stop (got $savedEmptyAction)") }
        $cap = Invoke-CheckCaptured $defaultArgs
        if ($cap.Result.Exit -ne 2) { $failures.Add("a missing local list without -MissingLocalList must give exit 2 (got exit $($cap.Result.Exit))") }
        foreach ($badDefault in @('Required', 'Require ', 'warn', '', $null)) {
            $script:DefaultMissingLocalList = $badDefault
            try { $cap = Invoke-CheckCaptured $defaultArgs } finally { $script:DefaultMissingLocalList = $savedDefaultPolicy }
            if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'neither Require nor Warn') { $failures.Add("a default that is not exactly Require or Warn must give exit 2 (got exit $($cap.Result.Exit))") }
        }
        $script:DefaultMissingLocalList = 'Warn'
        try { $cap = Invoke-CheckCaptured $defaultArgs } finally { $script:DefaultMissingLocalList = $savedDefaultPolicy }
        if ($cap.Result.Exit -ne 0 -or -not (& $warnedAfterSummary $cap)) { $failures.Add("a default of Warn must go on with a warning after the summary (got exit $($cap.Result.Exit))") }
        foreach ($badValue in @('zz-bad-policy', 'warn', 'Warn ', 'WARN')) {
            $badArgs = $localArgs.Clone(); $badArgs.MissingLocalList = $badValue
            $cap = Invoke-CheckCaptured $badArgs
            if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'accepts only Require or Warn' -or $cap.Text.Contains('zz-bad-policy')) { $failures.Add("a -MissingLocalList value that is not exactly Require or Warn must give exit 2, not a parameter error (got exit $($cap.Result.Exit))") }
        }
        $badOut = @(& { Invoke-Entry -Base $clean.Base -Head $clean.Head -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                    -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true -MissingLocalList 'zz-bad-policy' } 6>&1)
        if ($badOut[-1] -ne 2 -or ($badOut | Out-String) -notmatch 'accepts only Require or Warn') { $failures.Add("an unknown -MissingLocalList value given to the entry must give exit 2 (got $($badOut[-1]))") }
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 0 -or $cap.Result.Warnings -ne 1 -or -not (& $warnedAfterSummary $cap)) { $failures.Add("a missing local list with -MissingLocalList Warn must go on with one warning after the summary (got exit $($cap.Result.Exit))") }

        # #304 (values counted): the list tells not found, empty and present apart, and counts the values it dropped.
        $u8 = [Text.UTF8Encoding]::new($false)
        $listOther = 'zz-other-pc-0001'   # invented
        $local = Get-LocalNeedles $source @() $true $true
        if ($local.ListState -ne 'not-found') { $failures.Add("without the file the local list must be 'not-found' (got $($local.ListState))") }

        # A list that adds no value (empty, comments only, only values shorter than 4 characters) compares nothing that
        # the records do not already hold: it stops the check just as a missing list does. What it does is set in one
        # place ($script:EmptyLocalListAction); this run pins 'Stop' so that the cases do not depend on that setting.
        $noValueCases = @(
            @{ Name = 'an empty file'; Bytes = [byte[]]@(); State = 'empty'; Why = 'is empty'; Line = 'local list \([^)]*\): empty \(no value lines\)'; Warnings = 1 }
            @{ Name = 'comment lines only'; Bytes = $u8.GetBytes("# only a comment`r`n`r`n"); State = 'empty'; Why = 'is empty'; Line = 'local list \([^)]*\): empty \(no value lines\)'; Warnings = 1 }
            @{ Name = 'a full-width comment line only'; Bytes = $u8.GetBytes("$([char]0xFF03) only a comment`r`n"); State = 'empty'; Why = 'is empty'; Line = 'local list \([^)]*\): empty \(no value lines\)'; Warnings = 1 }
            @{ Name = 'values shorter than 4 characters only'; Bytes = $u8.GetBytes("ab`r`nabc`r`n"); State = 'present'; Why = 'holds no value of 4 or more characters'; Line = 'values=2 added=0 dropped=2 \(too short=2, repeated in the list=0\), unreadable=0'; Warnings = 2 }
        )
        $script:EmptyLocalListAction = 'Stop'
        try {
            foreach ($case in $noValueCases) {
                [IO.File]::WriteAllBytes($localListFile, $case.Bytes)
                $local = Get-LocalNeedles $source @() $true $true
                $cap = Invoke-CheckCaptured $requireArgs
                if ($local.ListState -ne $case.State -or $local.ListAdded -ne 0 -or $cap.Result.Exit -ne 2 -or $cap.Text -notmatch $case.Line -or $cap.Text -notmatch ('CANNOT VERIFY: The local list \([^)]*\) ' + [regex]::Escape($case.Why) + ' while the records exist') -or $cap.Text -match 'Create the list' -or $cap.Text.Contains($tmp)) {
                    $failures.Add("$($case.Name) must stop a run with -MissingLocalList Require, with a sentence that does not advise an empty file (got state $($local.ListState), exit $($cap.Result.Exit))")
                }
                $cap = Invoke-CheckCaptured $defaultArgs
                if ($cap.Result.Exit -ne 2) { $failures.Add("$($case.Name) must stop a run without -MissingLocalList (got exit $($cap.Result.Exit))") }
                $cap = Invoke-CheckCaptured $localArgs
                if ($cap.Result.Exit -ne 0 -or $cap.Result.Warnings -ne $case.Warnings -or -not (& $warnedAfterSummary $cap)) { $failures.Add("$($case.Name) with -MissingLocalList Warn must go on with $($case.Warnings) warning(s) after the summary (got exit $($cap.Result.Exit), $($cap.Result.Warnings) warning(s))") }
            }
            # The other setting: a list that exists but adds nothing goes on with a warning when -MissingLocalList is not
            # given. An explicit -MissingLocalList Require on the command line still stops. A list that does not exist
            # still stops, and a setting that is not exactly 'Warn' stops.
            [IO.File]::WriteAllBytes($localListFile, [byte[]]@())
            $script:EmptyLocalListAction = 'Warn'
            $cap = Invoke-CheckCaptured $defaultArgs
            if ($cap.Result.Exit -ne 0 -or $cap.Result.Warnings -ne 1 -or -not (& $warnedAfterSummary $cap)) { $failures.Add("an empty list with EmptyLocalListAction Warn and no -MissingLocalList must go on with a warning after the summary (got exit $($cap.Result.Exit))") }
            $cap = Invoke-CheckCaptured $requireArgs
            if ($cap.Result.Exit -ne 2) { $failures.Add("an explicit -MissingLocalList Require must stop an empty list even if EmptyLocalListAction is Warn (got exit $($cap.Result.Exit))") }
            Remove-Item -LiteralPath $localListFile
            $cap = Invoke-CheckCaptured $defaultArgs
            if ($cap.Result.Exit -ne 2) { $failures.Add("a missing list must stop whatever EmptyLocalListAction says (got exit $($cap.Result.Exit))") }
            [IO.File]::WriteAllBytes($localListFile, [byte[]]@())
            $script:EmptyLocalListAction = 'zz-unknown'
            $cap = Invoke-CheckCaptured $defaultArgs
            if ($cap.Result.Exit -ne 2) { $failures.Add("an EmptyLocalListAction that is not exactly Warn must stop (got exit $($cap.Result.Exit))") }
        }
        finally { $script:EmptyLocalListAction = $savedEmptyAction }

        [IO.File]::WriteAllBytes($localListFile, $u8.GetBytes("$listOther`r`nab`r`n$listOther`r`n$($listOther.ToUpperInvariant())`r`n# comment`r`n"))
        $local = Get-LocalNeedles $source @() $true $true
        if ($local.ListState -ne 'present' -or $local.ListValues -ne 4 -or $local.ListAdded -ne 1 -or $local.ListShort -ne 1 -or $local.ListDuplicate -ne 2 -or @($local.ListProblems).Count -ne 0) { $failures.Add("the local list must count the values it read (4), added (1), too short (1) and repeated in the list (2) (got $($local.ListValues), $($local.ListAdded), $($local.ListShort), $($local.ListDuplicate))") }
        $cap = Invoke-CheckCaptured $requireArgs
        if ($cap.Result.Exit -ne 0 -or $cap.Text -notmatch 'values=4 added=1 dropped=3 \(too short=1, repeated in the list=2\), unreadable=0' -or $cap.Text.Contains($listOther)) { $failures.Add("the output must say the values read, added and dropped, without a value (got exit $($cap.Result.Exit))") }
        if ($cap.Result.Warnings -ne 1 -or $cap.Text -notmatch 'WARNING: 1 value\(s\) of the local list \([^)]*\) are shorter than 4 characters' -or -not (& $warnedAfterSummary $cap)) { $failures.Add("a value shorter than 4 characters must be reported with a warning after the summary, without stopping (got $($cap.Result.Warnings) warning(s))") }

        # #304 (unreadable lines): a line that would be left out without a word makes the check unable to verify (exit 2).
        # Counts, kinds and line numbers are printed, never a value.
        $unreadableCases = @(
            @{ Name = 'a comment after a value'; Bytes = $u8.GetBytes("$listOther`r`n$listOther-2 # the other PC`r`n"); Kind = 'comment after a value x1; line 2' }
            @{ Name = 'a comment after a full-width space'; Bytes = $u8.GetBytes("$listOther`r`n$listOther-2$([char]0x3000)# the other PC`r`n"); Kind = 'comment after a value x1; line 2' }
            @{ Name = 'a comment after a no-break space'; Bytes = $u8.GetBytes("$listOther`r`n$listOther-2$([char]0xA0)# the other PC`r`n"); Kind = 'comment after a value x1; line 2' }
            @{ Name = 'a full-width number sign after a space'; Bytes = $u8.GetBytes("$listOther`r`n$listOther-2 $([char]0xFF03) the other PC`r`n"); Kind = 'comment after a value x1; line 2' }
            @{ Name = 'a full-width number sign right after a value'; Bytes = $u8.GetBytes("$listOther`r`n$listOther-2$([char]0xFF03)the other PC`r`n"); Kind = 'comment after a value x1; line 2' }
            @{ Name = 'a full-width number sign inside a value'; Bytes = $u8.GetBytes("$listOther`r`n$listOther$([char]0xFF03)2-pc`r`n"); Kind = 'comment after a value x1; line 2' }
            @{ Name = 'a tag character (U+E0041) inside a value'; Bytes = $u8.GetBytes("zz-other$([char]::ConvertFromUtf32(0xE0041))pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a cancel tag (U+E007F) after a value'; Bytes = $u8.GetBytes("zz-other-pc-0001$([char]::ConvertFromUtf32(0xE007F))`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a control character (UTF-16 without a byte order mark)'; Bytes = [Text.UnicodeEncoding]::new($false, $false).GetBytes("$listOther`r`n"); Kind = 'invisible or control character' }
            @{ Name = 'a tab inside a value'; Bytes = $u8.GetBytes("zz-other`tpc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a next-line character (U+0085) inside a value'; Bytes = $u8.GetBytes("zz-other$([char]0x85)pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a zero-width space inside a value'; Bytes = $u8.GetBytes("zz-other$([char]0x200B)pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a line separator (U+2028) inside a value'; Bytes = $u8.GetBytes("zz-other$([char]0x2028)pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a byte order mark inside a value'; Bytes = $u8.GetBytes("zz-other$([char]0xFEFF)pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a replacement character inside a value'; Bytes = $u8.GetBytes("zz-other$([char]0xFFFD)pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'an invisible character before a #'; Bytes = $u8.GetBytes("$([char]0x200B)# zz-other-pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'a NUL before a #'; Bytes = $u8.GetBytes("$([char]0)# zz-other-pc-0001`r`n"); Kind = 'invisible or control character x1; line 1' }
            @{ Name = 'bytes that are not UTF-8'; Bytes = [byte[]](0x7A, 0x7A, 0xC3, 0x28, 0x0D, 0x0A); Kind = 'not valid text in its encoding x1; the whole file' }
            @{ Name = 'a UTF-32 byte order mark'; Bytes = [byte[]](0xFF, 0xFE, 0, 0, 0x7A, 0, 0, 0); Kind = 'UTF-32 byte order mark x1; the whole file' }
        )
        foreach ($case in $unreadableCases) {
            [IO.File]::WriteAllBytes($localListFile, $case.Bytes)
            $cap = Invoke-CheckCaptured $requireArgs
            if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch ('CANNOT VERIFY: The local list \([^)]*\) has \d+ part\(s\) that cannot be read as a value \(' + [regex]::Escape($case.Kind)) -or $cap.Text.Contains('zz-other') -or $cap.Text.Contains($tmp)) {
                $failures.Add("a local list with $($case.Name) must give exit 2 with counts only (got exit $($cap.Result.Exit))")
            }
        }
        # The advice that comes with the stop must fit the kind: an invisible character is typed again by hand (saving the
        # file again does not remove it); a file that is not UTF-8 is saved again as UTF-8.
        [IO.File]::WriteAllBytes($localListFile, $u8.GetBytes("zz-other$([char]0x200B)pc-0001`r`n"))
        $cap = Invoke-CheckCaptured $requireArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'Type the line again by hand' -or $cap.Text -notmatch 'part without the emoji' -or $cap.Text -match 'saved again as UTF-8') { $failures.Add("a line with an invisible character must be answered with the advice to type it again by hand, not to save the file again (got exit $($cap.Result.Exit))") }
        [IO.File]::WriteAllBytes($localListFile, [byte[]](0x7A, 0x7A, 0xC3, 0x28, 0x0D, 0x0A))
        $cap = Invoke-CheckCaptured $requireArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'saved again as UTF-8' -or $cap.Text -match 'Type the line again by hand') { $failures.Add("a file that is not UTF-8 must be answered with the advice to save it again as UTF-8 (got exit $($cap.Result.Exit))") }
        # What is readable stays readable: a '#' with no space before it, characters of the supplementary planes that are
        # not tag characters (variation selectors, a kanji, an emoji), and UTF-16 with a byte order mark (as Windows PowerShell 5.1 writes it).
        $readableCases = @(
            @{ Name = "a '#' with no space before it (PC-#2)"; Text = "$listOther`r`nzz-pc-#2`r`n"; Added = 2 }
            @{ Name = "a '#' with no space before the rest (name#note)"; Text = "$listOther`r`n$listOther-2#note`r`n"; Added = 2 }
            @{ Name = 'a variation selector (U+FE0F)'; Text = "$listOther`r`nzz-pc-$([char]0xFE0F)0002`r`n"; Added = 2 }
            @{ Name = 'a variation selector of the supplementary plane (U+E0100)'; Text = "$listOther`r`nzz-pc-$([char]::ConvertFromUtf32(0xE0100))0002`r`n"; Added = 2 }
            @{ Name = 'a kanji of the supplementary plane (U+20BB7)'; Text = "$listOther`r`nzz-pc-$([char]::ConvertFromUtf32(0x20BB7))0002`r`n"; Added = 2 }
            @{ Name = 'an emoji (U+1F600)'; Text = "$listOther`r`nzz-pc-$([char]::ConvertFromUtf32(0x1F600))0002`r`n"; Added = 2 }
        )
        foreach ($case in $readableCases) {
            [IO.File]::WriteAllBytes($localListFile, $u8.GetBytes($case.Text))
            $local = Get-LocalNeedles $source @() $true $true
            if (@($local.ListProblems).Count -ne 0 -or $local.ListAdded -ne $case.Added) { $failures.Add("$($case.Name) must stay readable (got $(@($local.ListProblems).Count) problems, $($local.ListAdded) added)") }
        }
        # What is readable stays readable: a '#' inside a value, and UTF-16 with a byte order mark (as Windows PowerShell 5.1 writes it).
        $usbLike = 'usb#vid_04b0&pid_0000#0012345'   # invented
        [IO.File]::WriteAllBytes($localListFile, $u8.GetBytes("$listOther`r`n$usbLike`r`n"))
        $local = Get-LocalNeedles $source @() $true $true
        if (@($local.ListProblems).Count -ne 0 -or $local.ListAdded -ne 2) { $failures.Add("a '#' inside a value must stay readable (got $(@($local.ListProblems).Count) problems, $($local.ListAdded) added)") }
        [IO.File]::WriteAllText($localListFile, "$listOther`r`n$usbLike`r`n", [Text.UnicodeEncoding]::new($false, $true))
        $local = Get-LocalNeedles $source @() $true $true
        $cap = Invoke-CheckCaptured $requireArgs
        if (@($local.ListProblems).Count -ne 0 -or $local.ListAdded -ne 2 -or $cap.Result.Exit -ne 0) { $failures.Add("a UTF-16 list with a byte order mark must stay readable (got $(@($local.ListProblems).Count) problems, $($local.ListAdded) added, exit $($cap.Result.Exit))") }
        # A line that starts with the full-width number sign is a comment line, like one that starts with '#'.
        [IO.File]::WriteAllBytes($localListFile, $u8.GetBytes("$([char]0xFF03) the other PCs`r`n$listOther`r`n"))
        $local = Get-LocalNeedles $source @() $true $true
        if (@($local.ListProblems).Count -ne 0 -or $local.ListValues -ne 1 -or $local.ListAdded -ne 1) { $failures.Add("a line that starts with the full-width number sign must be a comment line (got $(@($local.ListProblems).Count) problems, $($local.ListValues) values)") }
        Remove-Item -LiteralPath $localListFile

        # L1 (c): records that name two camera bodies need two distinct body serials.
        [IO.File]::WriteAllText($record, ('{' + $exportJson + ', "transactionId": "' + $recordId + '", "legs": ["CAM-A", "CAM-B"]}'), $script:Utf8)
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'name 2 camera bodies') { $failures.Add("two camera bodies in the records and one body serial must give exit 2 (got $($cap.Result.Exit))") }
        $photo2 = Join-Path $exports 'y.jpg'
        [IO.File]::WriteAllBytes($photo2, (New-SelfTestJpeg '0054321'))
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 0) { $failures.Add("two camera bodies in the records and two body serials must give exit 0 (got $($cap.Result.Exit))") }
        Remove-Item -LiteralPath $photo2

        # #260 LOW-2: the serial of the lens (EXIF A435) is compared, but it is not a camera body. One photograph
        # with a body serial and a lens serial, and records that name two bodies: still one body, so exit 2.
        [IO.File]::WriteAllBytes($photo, (New-SelfTestJpeg '0012345' '0098765'))
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'name 2 camera bodies') { $failures.Add("a lens serial must not count as a second camera body (got exit $($cap.Result.Exit))") }
        $local = Get-LocalNeedles $source @() $true $true
        $lens = @($local.Set.List | Where-Object { $_.Category -eq 'exif-lensserial' } | ForEach-Object { $_.Value })
        $bodyOnly = @($local.Set.List | Where-Object { $_.Category -eq 'exif-serial' } | ForEach-Object { $_.Value })
        if (($lens -notcontains '0098765') -or ($lens -notcontains '98765')) { $failures.Add('the lens serial must stay a needle, in a category of its own') }
        if ($bodyOnly -contains '0098765' -or $bodyOnly -notcontains '0012345') { $failures.Add('the lens serial must not be filed as a body serial') }
        $lensHits = [System.Collections.Generic.List[object]]::new()
        $lensTargets = [System.Collections.Generic.List[object]]::new()
        Add-Target $lensTargets 'lens serial in text' 'lens 0098765 here' $null 'added-line'
        Find-NeedleHits (New-Variants $local.Set) $lensTargets $lensHits
        if (@($lensHits | Where-Object { $_.Label -like 'exif-lensserial#*' }).Count -eq 0) { $failures.Add('a lens serial in the published text must still be found') }
        # A photograph with a lens serial only has no body serial at all.
        [IO.File]::WriteAllBytes($photo, (New-SelfTestJpeg '' '0098765'))
        $cap = Invoke-CheckCaptured $localArgs
        if ($cap.Result.Exit -ne 2 -or $cap.Text -notmatch 'No body serial') { $failures.Add("a lens serial alone must not count as a body serial number (got exit $($cap.Result.Exit))") }
        # A made-up USB instance ID (with '&') is compared, but it is no body serial either; a serial is.
        $set = New-NeedleSet
        Add-UsbInstanceNeedle $set '6&1a2b3c4d&0&1'
        if ((Get-BodySerialCount $set) -ne 0 -or @($set.List | Where-Object { $_.Category -eq 'usb-instance' }).Count -lt 1) { $failures.Add('a USB instance ID with an ampersand must be a needle of its own category and no body serial') }
        $null = Add-DeviceNameNeedles $set 'usb#vid_04b0&pid_0000#7&2b3c4d5e&0&2#{00000000-0000-0000-0000-000000000000}'
        if ((Get-BodySerialCount $set) -ne 0 -or @($set.List | Where-Object { $_.Value -eq '7&2b3c4d5e&0&2' -and $_.Category -eq 'usb-instance' }).Count -ne 1) { $failures.Add('a WPD key with an instance ID instead of a serial must give no body serial') }
        Add-UsbInstanceNeedle $set '0054321'
        if ((Get-BodySerialCount $set) -lt 1) { $failures.Add('a USB instance name without an ampersand is a serial number') }

        # M-1 (d): -NoLocalSources outside the self test is refused.
        $out = & { Invoke-Entry -Base $first -Head $removed -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $false } 6>&1
        if (@($out)[-1] -ne 2) { $failures.Add('-NoLocalSources outside the self test must give exit 2') }

        # L-1: no path and no exception message in the output.
        $marker = 'zz-no-such-folder-marker'
        $text = (& { Invoke-Entry -Base $first -Head $removed -RepositoryRoot (Join-Path $tmp $marker) -SourceRoot '' -ExtraNeedle @($needle) `
                    -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1 | Out-String)
        if ($text.Contains($marker) -or $text.Contains($tmp) -or $text -notmatch 'CANNOT VERIFY') { $failures.Add('a run in a missing folder must stop with a fixed sentence and no path') }
        $text = (& { Invoke-Entry -Base 'zz-no-such-ref-marker' -Head 'HEAD' -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) `
                    -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1 | Out-String)
        if ($text -match 'unknown revision|ambiguous argument|fatal' -or $text.Contains($tmp)) { $failures.Add('a git failure must not put git output or a path into the output') }
        $exitFailing = @(& { Invoke-Entry -Base 'zz-no-such-ref-marker' -Head 'HEAD' -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) `
                    -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>$null)[-1]
        if ($exitFailing -ne 2) { $failures.Add('a git failure must give exit 2') }
        $text = (& { Invoke-Entry -Base $first -Head $removed -RepositoryRoot $tmp -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                    -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1 | Out-String)
        if ($text.Contains($tmp)) { $failures.Add('the output of a normal run must not hold an absolute path') }

        # L-3: a short plain word is skipped only as the account name or a generic word; any other
        # one is compared as a whole word, case-sensitively.
        $set = New-NeedleSet
        Add-Needle $set 'Zorb' 'regowner' -AccountName 'Quux'
        Add-Needle $set 'user' 'regowner' -AccountName 'Quux'
        Add-Needle $set 'Quux' 'username' -AccountName 'quux'
        if (@($set.List).Count -ne 1) { $failures.Add('only the short word that is neither the account name nor a generic word may be kept') }
        if ($set.Skipped.Count -ne 2) { $failures.Add('the account name and the generic word must be reported as skipped') }
        $variants = New-Variants $set
        foreach ($case in @(
                @{ Text = 'owner is Zorb here'; Hit = $true }, @{ Text = '(Zorb)'; Hit = $true }, @{ Text = 'zorb in lower case'; Hit = $false },
                @{ Text = 'Zorbing'; Hit = $false }, @{ Text = 'azorb'; Hit = $false }, @{ Text = 'ZORB'; Hit = $false })) {
            $hits = [System.Collections.Generic.List[object]]::new()
            $targets = [System.Collections.Generic.List[object]]::new()
            Add-Target $targets 'short word' $case.Text $null 'added-line'
            Find-NeedleHits $variants $targets $hits
            if (($hits.Count -gt 0) -ne $case.Hit) { $failures.Add("a short word needle: expected hit=$($case.Hit) for one of the sample texts") }
        }

        # L2, L4 and L7 run in repositories of their own: the folder above holds the files of the other tests.
        $tmp2 = "$tmp-r2"
        New-SelfTestRepo $tmp2
        [IO.File]::WriteAllText((Join-Path $tmp2 'seed.txt'), "seed`n", $script:Utf8)
        $seed2 = Add-SelfTestCommit $tmp2 'seed'

        # L2: a refs/replace entry must not change what the check reads (the push sends the real objects).
        [IO.File]::WriteAllText((Join-Path $tmp2 'zr.txt'), "replaced $needle`n", $script:Utf8)
        $replaceHead = Add-SelfTestCommit $tmp2 'add zr'
        $blob = (Invoke-SelfTestGit $tmp2 @('rev-parse', "${replaceHead}:zr.txt"))
        $cleanBlob = ('clean' | & git -C $tmp2 hash-object -w --stdin)
        $null = Invoke-SelfTestGit $tmp2 @('replace', '-f', $blob, $cleanBlob)
        try {
            if (((Invoke-SelfTestGit $tmp2 @('show', "${replaceHead}:zr.txt")) -join '').Contains($needle)) { $failures.Add('self test setup: the replacement must hide the needle from a plain git show') }
            $r = Invoke-LeakCheck -Root $tmp2 -Base $seed2 -Head $replaceHead -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                -IncludeChangedFiles $false -NoLocalSources $true 6>$null
            if ($r.Exit -ne 1) { $failures.Add("a replaced object must not hide a needle (got exit $($r.Exit))") }
        }
        finally { $null = Invoke-SelfTestGit $tmp2 @('replace', '-d', $blob) }

        # L4: the path printed for a hit hides the part of it that is a needle.
        [IO.File]::WriteAllText((Join-Path $tmp2 "n-$needle.md"), "id $digits only`n", $script:Utf8)
        $hideHead = Add-SelfTestCommit $tmp2 'add hide'
        $cap = Invoke-CheckCaptured @{ Root = $tmp2; Base = $replaceHead; Head = $hideHead; SourceRoot = ''; ExtraNeedle = @($needle, $digits); ExtraPhotoRoot = @()
                                       IncludeChangedFiles = $false; NoLocalSources = $true }
        if ($cap.Result.Exit -ne 1) { $failures.Add("a needle in a file name and in its content must give exit 1 (got $($cap.Result.Exit))") }
        if ($cap.Text.Contains($needle) -or $cap.Text.Contains($digits)) { $failures.Add('a path printed for a hit must not show the needle') }
        if ($cap.Text -notmatch 'n-\*\*\*\.md') { $failures.Add('the part of a printed path that is a needle must be replaced by asterisks') }

        # L7: -IncludeChangedFiles reads what the push adds (Base...Head), not what only Base changed.
        $tmp7 = "$tmp-l7"
        New-SelfTestRepo $tmp7
        $git7 = { Invoke-SelfTestGit $tmp7 $args | Out-Null }
        [IO.File]::WriteAllText((Join-Path $tmp7 'q.txt'), "line one`nold value $needle`n", $script:Utf8)
        & $git7 add -A
        & $git7 commit -q -m fork
        $fork = (Invoke-SelfTestGit $tmp7 @('rev-parse', 'HEAD'))
        & $git7 checkout -q -b zz-base
        [IO.File]::WriteAllText((Join-Path $tmp7 'q.txt'), "line one`nclean`n", $script:Utf8)
        & $git7 add -A
        & $git7 commit -q -m 'base changes q'
        $base7 = (Invoke-SelfTestGit $tmp7 @('rev-parse', 'HEAD'))
        & $git7 checkout -q -b zz-head $fork
        [IO.File]::WriteAllText((Join-Path $tmp7 'r.txt'), "clean`n", $script:Utf8)
        & $git7 add -A
        & $git7 commit -q -m 'head adds r'
        $head7 = (Invoke-SelfTestGit $tmp7 @('rev-parse', 'HEAD'))
        $r = Invoke-LeakCheck -Root $tmp7 -Base $base7 -Head $head7 -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
            -IncludeChangedFiles $true -NoLocalSources $true 6>$null
        if ($r.Exit -ne 0) { $failures.Add("-IncludeChangedFiles must not read a file only Base changed (got exit $($r.Exit))") }
        [IO.File]::WriteAllText((Join-Path $tmp7 'r.txt'), "uncommitted $needle`n", $script:Utf8)
        $r = Invoke-LeakCheck -Root $tmp7 -Base $base7 -Head $head7 -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
            -IncludeChangedFiles $true -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1) { $failures.Add("-IncludeChangedFiles must still read a file the push adds (got exit $($r.Exit))") }

        # #260 LOW-3: a file renamed and changed in the same commit is still read in full. The needle sits in
        # a line that did not change, so the added lines of the commit do not hold it; only the whole file does.
        $tmpL3 = "$tmp-l3"
        New-SelfTestRepo $tmpL3
        $lines = (1..12 | ForEach-Object { "stable line $_" }) + "kept value $needle" + (13..20 | ForEach-Object { "stable line $_" })
        [IO.File]::WriteAllText((Join-Path $tmpL3 'old.txt'), (($lines -join "`n") + "`n"), $script:Utf8)
        $seedL3 = Add-SelfTestCommit $tmpL3 'seed'
        $null = Invoke-SelfTestGit $tmpL3 @('mv', 'old.txt', 'new.txt')
        [IO.File]::WriteAllText((Join-Path $tmpL3 'new.txt'), ((($lines -replace '^stable line 5$', 'changed line five') -join "`n") + "`n"), $script:Utf8)
        $renameHead = Add-SelfTestCommit $tmpL3 'rename and change'
        $r = Invoke-LeakCheck -Root $tmpL3 -Base $seedL3 -Head $renameHead -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
            -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 0) { $failures.Add("self test setup: the renamed file must not hold the needle in an added line (got exit $($r.Exit))") }
        $r = Invoke-LeakCheck -Root $tmpL3 -Base $seedL3 -Head $renameHead -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
            -IncludeChangedFiles $true -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1) { $failures.Add("-IncludeChangedFiles must read the whole content of a file renamed and changed in one commit (got exit $($r.Exit))") }

        # #260 MEDIUM-1: the path counts as well as the hash. The pinned dummy image outside the fixture image
        # folder is a hit (as a file and as an embedded copy); in the folder it is not (as a file and as a copy).
        $tmpM1 = "$tmp-m1"
        New-SelfTestRepo $tmpM1
        [IO.File]::WriteAllText((Join-Path $tmpM1 'seed.txt'), "seed`n", $script:Utf8)
        $seedM1 = Add-SelfTestCommit $tmpM1 'seed'
        $dummyLine = [Convert]::ToBase64String($dummy) + "`n"
        $writeM1 = { param([string]$Rel, [string]$Text) $p = Join-Path $tmpM1 $Rel; New-Item -ItemType Directory -Force -Path (Split-Path $p) | Out-Null; [IO.File]::WriteAllText($p, $Text, $script:Utf8) }
        & $writeM1 'docs/images/p.jpg.b64' $dummyLine
        $outsideHead = Add-SelfTestCommit $tmpM1 'dummy outside the folder'
        & $writeM1 'e1.json' "{`"frameJpegBase64`":`"$($dummyLine.Trim())`"}`n"
        $embedOutsideHead = Add-SelfTestCommit $tmpM1 'embedded copy, dummy only outside the folder'
        & $writeM1 "$pinnedDir/p.jpg.b64" $dummyLine
        $insideHead = Add-SelfTestCommit $tmpM1 'dummy in the folder'
        & $writeM1 'e2.json' "{`"frameJpegBase64`":`"$($dummyLine.Trim())`"}`n"
        $embedInsideHead = Add-SelfTestCommit $tmpM1 'embedded copy, dummy in the folder'
        foreach ($case in @(
                @{ Name = 'the pinned dummy image as a file outside the fixture image folder'; Base = $seedM1; Head = $outsideHead; Exit = 1 },
                @{ Name = 'an embedded copy when the pinned dummy image is only outside the fixture image folder'; Base = $outsideHead; Head = $embedOutsideHead; Exit = 1 },
                @{ Name = 'the pinned dummy image as a file in the fixture image folder'; Base = $embedOutsideHead; Head = $insideHead; Exit = 0 },
                @{ Name = 'an embedded copy when the pinned dummy image is in the fixture image folder'; Base = $insideHead; Head = $embedInsideHead; Exit = 0 })) {
            $r = Invoke-LeakCheck -Root $tmpM1 -Base $case.Base -Head $case.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                -IncludeChangedFiles $false -NoLocalSources $true 6>$null
            if ($r.Exit -ne $case.Exit) { $failures.Add("$($case.Name): expected exit $($case.Exit), got $($r.Exit)") }
        }
        # The pinned hashes of the script itself: without them (or malformed) nothing can be judged, so exit 2.
        foreach ($bad in @('', 'abc', ('z' * 64), ('A' * 64))) {
            $script:PinnedImageSha256 = if ($bad -eq '') { @() } else { @($bad) }
            $r = Invoke-LeakCheck -Root $tmpM1 -Base $seedM1 -Head $outsideHead -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                -IncludeChangedFiles $false -NoLocalSources $true 6>$null
            if ($r.Exit -ne 2) { $failures.Add("missing or malformed pinned image hashes must give exit 2 (got $($r.Exit))") }
        }
        $script:PinnedImageSha256 = $savedPinned
        if (@($savedPinned).Count -lt 1 -or @($savedPinned | Where-Object { $_ -cnotmatch '^[0-9a-f]{64}$' }).Count -gt 0) { $failures.Add('the pinned image hashes of the script must be 64 digit lower case hex') }

        # #260 LOW-1: a path that holds the hex form of a needle is not printed with it.
        $hexName = [Convert]::ToHexString($script:Utf8.GetBytes($needle))
        $hex16Name = [Convert]::ToHexString($script:Utf16.GetBytes($needle))
        # (The content hits too, so that the location of the hit, which holds the path, is printed.)
        [IO.File]::WriteAllText((Join-Path $tmp2 "h8-$hexName.md"), "id $digits only`n", $script:Utf8)
        [IO.File]::WriteAllText((Join-Path $tmp2 "h16-$hex16Name.md"), "id $digits only`n", $script:Utf8)
        $hexHead = Add-SelfTestCommit $tmp2 'add hex names'
        $cap = Invoke-CheckCaptured @{ Root = $tmp2; Base = $hideHead; Head = $hexHead; SourceRoot = ''; ExtraNeedle = @($needle, $digits); ExtraPhotoRoot = @()
                                       IncludeChangedFiles = $false; NoLocalSources = $true }
        if ($cap.Result.Exit -ne 1) { $failures.Add("a needle written as hex in a file name must give exit 1 (got $($cap.Result.Exit))") }
        if ($cap.Text.IndexOf($hexName, [StringComparison]::OrdinalIgnoreCase) -ge 0 -or $cap.Text.IndexOf($hex16Name, [StringComparison]::OrdinalIgnoreCase) -ge 0) { $failures.Add('a path printed for a hit must not show the hex form of the needle') }
        if ($cap.Text -notmatch 'h8-\*\*\*\.md' -or $cap.Text -notmatch 'h16-\*\*\*\.md') { $failures.Add('the hex form of a needle in a printed path must be replaced by asterisks') }

        # #409: a merge commit is compared by what was changed while merging (git show --remerge-diff). Each
        # range holds the clean side commit and the merge, so every hit belongs to the merge.
        $tmpMg = "$tmp-mg"
        New-SelfTestRepo $tmpMg
        [IO.File]::WriteAllText((Join-Path $tmpMg 'm.txt'), "line one`nshared line`nline three`n", $script:Utf8)
        $null = Add-SelfTestCommit $tmpMg 'seed'
        $mergeA = Add-SelfTestMerge $tmpMg 'zz-merge-a' @{ 'm.txt' = "line one`nmain side`nline three`n" } @{ 'm.txt' = "line one`nbranch side`nline three`n" } `
            @{ 'm.txt' = "line one`nresolved $needle`nline three`n" } $true
        $mergeB = Add-SelfTestMerge $tmpMg 'zz-merge-b' @{ 'm.txt' = "line one`nmain again`nline three`n" } @{ 'm.txt' = "line one`nbranch again`nline three`n" } `
            @{ 'm.txt' = "line one`nresolved by hand`nline three`n" } $true
        $mergeC = Add-SelfTestMerge $tmpMg 'zz-merge-c' @{ 'c-main.txt' = "main file`n" } @{ 'c-side.txt' = "side file`n" } @{} $false
        # Files that only the merge adds: the paths, binary files and .b64 files of the resolution are read too
        # (from the remerge diff, not from diff-tree, which lists nothing for a merge).
        $mergeP = Add-SelfTestMerge $tmpMg 'zz-merge-p' @{ 'p-main.txt' = "main file`n" } @{ 'p-side.txt' = "side file`n" } `
            @{ "p-$needle.txt" = "clean`n" } $false
        $mergeBin = Add-SelfTestMerge $tmpMg 'zz-merge-bin' @{ 'bin-main.txt' = "main file`n" } @{ 'bin-side.txt' = "side file`n" } `
            @{ 'bin.dat' = [byte[]](1, 0, 2, 0, 255, 254, 0, 0) } $false
        $mergeB64 = Add-SelfTestMerge $tmpMg 'zz-merge-b64' @{ 'b64-main.txt' = "main file`n" } @{ 'b64-side.txt' = "side file`n" } `
            @{ 'x.b64' = ([Convert]::ToBase64String($script:Utf8.GetBytes('only some harmless text')) + "`n") } $false
        foreach ($case in @(
                @{ Name = 'a conflict resolved by hand with a needle in the resolution'; Merge = $mergeA; Exit = 1; Scope = 'merge-resolution' },
                @{ Name = 'a conflict resolved by hand without a needle'; Merge = $mergeB; Exit = 0; Scope = $null },
                @{ Name = 'a merge without a conflict (--no-ff)'; Merge = $mergeC; Exit = 0; Scope = $null },
                @{ Name = 'a file with a needle in its name added by the merge'; Merge = $mergeP; Exit = 1; Scope = 'file-path' },
                @{ Name = 'a binary file added by the merge'; Merge = $mergeBin; Exit = 1; Scope = 'binary-file' },
                @{ Name = 'a .b64 file added by the merge'; Merge = $mergeB64; Exit = 1; Scope = 'b64-not-pinned' })) {
            $r = Invoke-LeakCheck -Root $tmpMg -Base $case.Merge.Base -Head $case.Merge.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                -IncludeChangedFiles $false -NoLocalSources $true 6>$null
            if ($r.Exit -ne $case.Exit) { $failures.Add("merge, $($case.Name): expected exit $($case.Exit), got $($r.Exit)") }
            $mergeShort = $case.Merge.Head.Substring(0, 7)
            $otherHits = @($r.Hits | Where-Object { -not $_.Target.Contains($mergeShort) })
            if ($case.Scope -and @($r.Hits | Where-Object { $_.Scope -eq $case.Scope -and $_.Target.Contains($mergeShort) }).Count -eq 0) {
                $failures.Add("merge, $($case.Name): expected a $($case.Scope) hit of the merge")
            }
            if ($otherHits.Count -gt 0) { $failures.Add("merge, $($case.Name): a hit outside the merge (the side commit is clean)") }
            if (@($r.Hits | Where-Object { $_.Scope -eq 'merge-commit' }).Count -gt 0) { $failures.Add("merge, $($case.Name): a merge is not a structural hit by itself") }
        }
        # git can fail inside the remerge and still exit 0 without output: here it cannot create its temporary
        # object directory (the object directory is a plain file; objects are read through the alternates).
        # That is no empty resolution: the check cannot verify (exit 2, the fixed sentence, no path).
        $objFile = "$tmp-mgobj"
        [IO.File]::WriteAllText($objFile, "not a directory`n", $script:Utf8)
        $savedEnv = @{}
        foreach ($k in 'GIT_OBJECT_DIRECTORY', 'GIT_ALTERNATE_OBJECT_DIRECTORIES') { $savedEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
        try {
            $env:GIT_OBJECT_DIRECTORY = $objFile
            $env:GIT_ALTERNATE_OBJECT_DIRECTORIES = (Join-Path $tmpMg '.git/objects')
            $out = @(& { Invoke-Entry -Base $mergeA.Base -Head $mergeA.Head -RepositoryRoot $tmpMg -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                        -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1)
        }
        finally {
            foreach ($k in $savedEnv.Keys) {
                if ($null -eq $savedEnv[$k]) { Remove-Item -LiteralPath "Env:$k" -ErrorAction SilentlyContinue } else { Set-Item -LiteralPath "Env:$k" -Value $savedEnv[$k] }
            }
        }
        $text = ($out | Out-String)
        if ($out[-1] -ne 2) { $failures.Add("a remerge that fails inside git with exit 0 must give exit 2 (got $($out[-1]))") }
        if ($text -notmatch 'CANNOT VERIFY: merge commit cannot be inspected \(commit [0-9a-f]{7}, git show --remerge-diff failed\)' -or $text.Contains($tmp)) {
            $failures.Add('a remerge that fails inside git must stop with the fixed sentence and no path')
        }
        # More than two parents: git gives no remerge diff, so the check cannot verify (exit 2, a fixed sentence, no path).
        $octoBase = [string](Invoke-SelfTestGit $tmpMg @('rev-parse', 'HEAD'))
        $octoMain = [string](Invoke-SelfTestGit $tmpMg @('symbolic-ref', '--short', 'HEAD'))
        foreach ($b in 'zz-octo-1', 'zz-octo-2') {
            $null = Invoke-SelfTestGit $tmpMg @('checkout', '-q', '-b', $b, $octoBase)
            [IO.File]::WriteAllText((Join-Path $tmpMg "$b.txt"), "$b`n", $script:Utf8)
            $null = Add-SelfTestCommit $tmpMg "add $b"
        }
        $null = Invoke-SelfTestGit $tmpMg @('checkout', '-q', $octoMain)
        $null = Invoke-SelfTestGit $tmpMg @('merge', '-q', '--no-ff', '-m', 'octopus', 'zz-octo-1', 'zz-octo-2')
        $octoHead = [string](Invoke-SelfTestGit $tmpMg @('rev-parse', 'HEAD'))
        if (@((Invoke-SelfTestGit $tmpMg @('log', '-1', '--format=%P', $octoHead)) -split ' ' | Where-Object { $_ }).Count -ne 3) { $failures.Add('self test setup: the octopus merge must have three parents') }
        $out = @(& { Invoke-Entry -Base $octoBase -Head $octoHead -RepositoryRoot $tmpMg -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                    -IncludeChangedFiles $false -NoLocalSources $true -InSelfTest $true } 6>&1)
        $text = ($out | Out-String)
        if ($out[-1] -ne 2) { $failures.Add("a merge of more than two parents must give exit 2 (got $($out[-1]))") }
        if ($text -notmatch 'CANNOT VERIFY: merge commit cannot be inspected' -or $text.Contains($tmpMg)) { $failures.Add('a merge of more than two parents must stop with the fixed sentence and no path') }

        # The generated header of the Live View map (cmake/a0_live_view_map.cmake): a tracked file of that name is a hit by
        # its name, whatever it holds (here: invented text with no needle). Any depth, any case, the old path of a rename,
        # a delete, a side commit of a merge and the resolution of a merge all count; a similar name does not.
        $tmpGh = "$tmp-gh"
        New-SelfTestRepo $tmpGh
        $ghName = $script:GeneratedHeaderName
        $ghWrite = {
            param([string]$Rel, [string]$Text)
            $p = Join-Path $tmpGh $Rel
            New-Item -ItemType Directory -Force -Path (Split-Path $p) | Out-Null
            [IO.File]::WriteAllText($p, $Text, $script:Utf8)
        }
        $ghInvented = "// invented content, no value`n#pragma once`n"
        $ghLane = 'measured'
        $ghDeepHeader = "gen/live-view-map/$ghLane/deeper/still/$ghName"
        & $ghWrite 'README.txt' "seed`n"
        $script:ghPrev = [string](Add-SelfTestCommit $tmpGh 'seed')
        $ghCases = [System.Collections.Generic.List[object]]::new()
        $ghStep = {
            param([string]$Name, [scriptblock]$Setup, [bool]$ExpectHit)
            & $Setup
            $c = [string](Add-SelfTestCommit $tmpGh "gh $($ghCases.Count)")
            $ghCases.Add([pscustomobject]@{ Name = $Name; Base = $script:ghPrev; Head = $c; ExpectHit = $ExpectHit })
            $script:ghPrev = $c
        }
        & $ghStep 'a clean file' { & $ghWrite 'plain.txt' "clean`n" } $false
        & $ghStep 'the header at the top of the repository' { & $ghWrite $ghName $ghInvented } $true
        & $ghStep 'the header in a deep folder' { & $ghWrite $ghDeepHeader $ghInvented } $true
        & $ghStep 'the header under another case' { & $ghWrite 'case/A0_Live_View_Map_Values.HPP' $ghInvented } $true
        & $ghStep 'the header changed again' { & $ghWrite $ghDeepHeader "$ghInvented// more`n" } $true
        & $ghStep 'a name that only contains the header name (suffix)' { & $ghWrite "sim/$ghName.txt" "clean`n" } $false
        & $ghStep 'a name that only contains the header name (prefix)' { & $ghWrite "sim/my_$ghName" "clean`n" } $false
        & $ghStep 'a folder that carries the header name' { & $ghWrite "sim/$ghName/readme.txt" "clean`n" } $false
        & $ghStep 'a text that mentions the header name' { & $ghWrite 'notes.md' "The configure step writes $ghName into the build folder.`n" } $false
        & $ghStep 'a rename away from the header (the old path)' { $null = Invoke-SelfTestGit $tmpGh @('mv', $ghDeepHeader, 'gen/renamed-away.txt') } $true
        & $ghStep 'a rename to the header (the new path)' { New-Item -ItemType Directory -Force -Path (Join-Path $tmpGh 'moved') | Out-Null; $null = Invoke-SelfTestGit $tmpGh @('mv', 'plain.txt', "moved/$ghName") } $true
        & $ghStep 'a delete of the header' { $null = Invoke-SelfTestGit $tmpGh @('rm', '-q', "moved/$ghName") } $true
        & $ghStep 'a clean file after the header cases' { & $ghWrite 'after.txt' "clean`n" } $false
        foreach ($case in $ghCases) {
            $r = Invoke-LeakCheck -Root $tmpGh -Base $case.Base -Head $case.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() `
                -IncludeChangedFiles $false -NoLocalSources $true 6>$null
            $want = if ($case.ExpectHit) { 1 } else { 0 }
            if ($r.Exit -ne $want) { $failures.Add("generated header, $($case.Name): expected exit $want, got $($r.Exit)") }
            $named = @($r.Hits | Where-Object { $_.Scope -eq 'generated-header-name' }).Count
            if ($case.ExpectHit -and $named -eq 0) { $failures.Add("generated header, $($case.Name): expected a generated-header-name hit") }
            if (-not $case.ExpectHit -and $named -gt 0) { $failures.Add("generated header, $($case.Name): a similar name must not be a generated-header-name hit") }
        }
        # History is published too: a header added and deleted again inside the range is still found over the whole range.
        $ghAdded = $ghCases | Where-Object { $_.Name -eq 'the header at the top of the repository' }
        $ghDeleted = $ghCases | Where-Object { $_.Name -eq 'a delete of the header' }
        $r = Invoke-LeakCheck -Root $tmpGh -Base $ghAdded.Base -Head $ghDeleted.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1 -or @($r.Hits | Where-Object { $_.Scope -eq 'generated-header-name' }).Count -eq 0) { $failures.Add('generated header: one added and removed later must still be found over the range') }
        # The range of files that the push changes (three dots, -IncludeChangedFiles) reads the names as well.
        $ghDeep = $ghCases | Where-Object { $_.Name -eq 'the header in a deep folder' }
        $r = Invoke-LeakCheck -Root $tmpGh -Base $ghDeep.Base -Head $ghDeep.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $true -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1 -or @($r.Hits | Where-Object { $_.Scope -eq 'generated-header-name' -and $_.Target -like 'tree *' }).Count -eq 0) { $failures.Add('generated header: the changed-files range (-IncludeChangedFiles) must find it by name as well') }
        # A path printed for a hit is a repository path and may be shown; the content of the file never is.
        $cap = Invoke-CheckCaptured @{ Root = $tmpGh; Base = $ghDeep.Base; Head = $ghDeep.Head; SourceRoot = ''; ExtraNeedle = @($needle); ExtraPhotoRoot = @()
                                      IncludeChangedFiles = $false; NoLocalSources = $true }
        if ($cap.Result.Exit -ne 1 -or $cap.Text -notmatch 'scope=generated-header-name' -or $cap.Text.Contains('invented content')) { $failures.Add('generated header: the hit must be printed by scope and path only, never with the content') }
        # A merge: the side commit is in the range; a resolution that adds the header is read from the remerge diff.
        # Add-SelfTestMerge writes its files as they are named, so the folders are made first.
        foreach ($d in 'side', 'res') { New-Item -ItemType Directory -Force -Path (Join-Path $tmpGh $d) | Out-Null }
        $ghMergeSide = Add-SelfTestMerge $tmpGh 'zz-gh-side' @{ 'gh-main-1.txt' = "main file`n" } @{ "side/$ghName" = $ghInvented } @{} $false
        $ghMergeRes = Add-SelfTestMerge $tmpGh 'zz-gh-res' @{ 'gh-main-2.txt' = "main file`n" } @{ 'gh-side-2.txt' = "side file`n" } @{ "res/$ghName" = $ghInvented } $false
        $ghMergeClean = Add-SelfTestMerge $tmpGh 'zz-gh-clean' @{ 'gh-main-3.txt' = "main file`n" } @{ 'gh-side-3.txt' = "side file`n" } @{} $false
        $r = Invoke-LeakCheck -Root $tmpGh -Base $ghMergeSide.Base -Head $ghMergeSide.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 1 -or @($r.Hits | Where-Object { $_.Scope -eq 'generated-header-name' }).Count -eq 0) { $failures.Add('generated header: a side commit of a merge must be found by name') }
        $r = Invoke-LeakCheck -Root $tmpGh -Base $ghMergeRes.Base -Head $ghMergeRes.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        $ghMergeShort = $ghMergeRes.Head.Substring(0, 7)
        if ($r.Exit -ne 1 -or @($r.Hits | Where-Object { $_.Scope -eq 'generated-header-name' -and $_.Target.Contains($ghMergeShort) }).Count -eq 0) { $failures.Add('generated header: a merge resolution that adds it must be found by name') }
        $r = Invoke-LeakCheck -Root $tmpGh -Base $ghMergeClean.Base -Head $ghMergeClean.Head -SourceRoot '' -ExtraNeedle @($needle) -ExtraPhotoRoot @() -IncludeChangedFiles $false -NoLocalSources $true 6>$null
        if ($r.Exit -ne 0) { $failures.Add("generated header: a clean merge must stay clean (got exit $($r.Exit))") }
    }
    finally {
        $script:PinnedImageSha256 = $savedPinned
        $script:DefaultMissingLocalList = $savedDefaultPolicy
        $script:EmptyLocalListAction = $savedEmptyAction
        if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp -Recurse -Force -ErrorAction SilentlyContinue }
        foreach ($extra in "$tmp-r2", "$tmp-l7", "$tmp-m1", "$tmp-l3", "$tmp-mg", "$tmp-mgobj", "$tmp-gh") {
            if (Test-Path -LiteralPath $extra) { Remove-Item -LiteralPath $extra -Recurse -Force -ErrorAction SilentlyContinue }
        }
    }
    if ($failures.Count -eq 0) { Write-Host 'SELFTEST PASS (invented values only)'; return 0 }
    foreach ($f in $failures) { Write-Host "SELFTEST FAIL: $f" }
    return 1
}

# ------------------------------------------------------------------ entry point

$previousOutputEncoding = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new($false)
    $OutputEncoding = [Text.UTF8Encoding]::new($false)
    if ($SelfTest) { exit (Invoke-SelfTest) }
    $exitCode = Invoke-Entry -Base $Base -Head $Head -RepositoryRoot $RepositoryRoot -SourceRoot $SourceRoot -ExtraNeedle $ExtraNeedle `
        -ExtraPhotoRoot $ExtraPhotoRoot -IncludeChangedFiles $IncludeChangedFiles.IsPresent -NoLocalSources $NoLocalSources.IsPresent -InSelfTest $false -MissingLocalList $MissingLocalList
    exit $exitCode
}
catch {
    # The self test holds invented values only, so it may say what went wrong; a real run may not.
    if ($SelfTest) { Write-Host "SELFTEST ERROR: $($_.Exception.Message) $($_.ScriptStackTrace)" }
    Write-Host "CANNOT VERIFY: the check stopped on an error of kind $($_.Exception.GetType().Name). Do not push."
    exit 2
}
finally {
    [Console]::OutputEncoding = $previousOutputEncoding
}
