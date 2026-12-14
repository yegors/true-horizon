<#
Which words the Windows spell checker knows, for approaches.py's vocabulary. Nothing is installed: this is
the Spell Checking API and dictionary that come with Windows 8 and later (ISpellCheckerFactory).

  powershell -NoProfile -ExecutionPolicy Bypass -File tools/plates/spell.ps1 -In words.txt -Out known.txt

words.txt has one word per line; known.txt gets the ones the checker accepts in any of the languages
(US and British English by default: "centreline" and "centerline"), one per line. The checker's
own user dictionary is not added to or changed.
#>
param([Parameter(Mandatory = $true)][string]$In, [Parameter(Mandatory = $true)][string]$Out,
    [string]$Language = 'en-US,en-GB')
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

[ComImport, Guid("B7C82D61-FBE8-4B47-9B27-6C0D2E0DE0A3"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface ISpellingError {
    uint StartIndex();
    uint Length();
    int CorrectiveAction();
    IntPtr Replacement();
}

[ComImport, Guid("803E3BD4-2828-4410-8290-418D1D73C762"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface IEnumSpellingError {
    [PreserveSig] int Next(out ISpellingError value);
}

[ComImport, Guid("B6FD0B71-E2BC-4653-8D05-F197E412770B"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface ISpellChecker {
    IntPtr LanguageTag();
    IEnumSpellingError Check([MarshalAs(UnmanagedType.LPWStr)] string text);
}

[ComImport, Guid("8E018A9D-2415-4677-BF08-794EA61F94BB"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
public interface ISpellCheckerFactory {
    IntPtr SupportedLanguages();
    int IsSupported([MarshalAs(UnmanagedType.LPWStr)] string languageTag);
    ISpellChecker CreateSpellChecker([MarshalAs(UnmanagedType.LPWStr)] string languageTag);
}

[ComImport, Guid("7AB36653-1796-484B-BDFA-E74F1DB7C1DC")]
public class SpellCheckerFactoryClass { }

public static class Speller {
    // The words the checker accepts as they are: Check finds no error in them.
    public static string[] Known(string[] words, string language) {
        var factory = (ISpellCheckerFactory)new SpellCheckerFactoryClass();
        ISpellChecker checker = factory.CreateSpellChecker(language);
        var known = new System.Collections.Generic.List<string>();
        foreach (var word in words) {
            if (string.IsNullOrEmpty(word)) continue;
            ISpellingError error;
            if (checker.Check(word).Next(out error) != 0) known.Add(word);  // S_FALSE: no error
        }
        return known.ToArray();
    }
}
'@
$words = [System.IO.File]::ReadAllLines($In)
$known = New-Object System.Collections.Generic.HashSet[string]
foreach ($tag in $Language.Split(',')) {
    foreach ($w in [Speller]::Known($words, $tag.Trim())) { $known.Add($w) | Out-Null }
}
[System.IO.File]::WriteAllLines($Out, $known, [System.Text.UTF8Encoding]::new($false))
