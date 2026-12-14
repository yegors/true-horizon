<#
Reads text from page images with the OCR engine built into Windows 10 and 11 (Windows.Media.Ocr). Nothing
is installed. approaches.py renders the plate pages it needs and calls this once for the whole batch.

  powershell -NoProfile -ExecutionPolicy Bypass -File tools/plates/ocr.ps1 -Folder <dir of PNGs>

For each <name>.png in the folder it writes <name>.json beside it: the lines found, each with its words and
their boxes in pixels: [{"words": [[text, x, y, width, height], ...]}, ...]. The images are data; nothing in
them is run.
#>
param([Parameter(Mandatory = $true)][string]$Folder, [string]$Language = 'en-US')
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$null = [Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
$null = [Windows.Media.Ocr.OcrEngine, Windows.Foundation, ContentType = WindowsRuntime]
$null = [Windows.Graphics.Imaging.BitmapDecoder, Windows.Graphics, ContentType = WindowsRuntime]
$null = [Windows.Globalization.Language, Windows.Globalization, ContentType = WindowsRuntime]

$asTask = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and
    $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } | Select-Object -First 1

function Wait-Operation($operation, [Type]$type) {
    $task = $asTask.MakeGenericMethod($type).Invoke($null, @($operation))
    $task.Wait(-1) | Out-Null
    $task.Result
}

$engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromLanguage([Windows.Globalization.Language]::new($Language))
if ($null -eq $engine) { $engine = [Windows.Media.Ocr.OcrEngine]::TryCreateFromUserProfileLanguages() }
if ($null -eq $engine) { throw "No Windows OCR language is installed." }

$invariant = [System.Globalization.CultureInfo]::InvariantCulture
foreach ($image in Get-ChildItem -LiteralPath $Folder -Filter *.png | Sort-Object Name) {
    $file = Wait-Operation ([Windows.Storage.StorageFile]::GetFileFromPathAsync($image.FullName)) ([Windows.Storage.StorageFile])
    $stream = Wait-Operation ($file.OpenAsync([Windows.Storage.FileAccessMode]::Read)) ([Windows.Storage.Streams.IRandomAccessStream])
    try {
        $decoder = Wait-Operation ([Windows.Graphics.Imaging.BitmapDecoder]::CreateAsync($stream)) ([Windows.Graphics.Imaging.BitmapDecoder])
        $bitmap = Wait-Operation ($decoder.GetSoftwareBitmapAsync()) ([Windows.Graphics.Imaging.SoftwareBitmap])
        $result = Wait-Operation ($engine.RecognizeAsync($bitmap)) ([Windows.Media.Ocr.OcrResult])
    } finally {
        $stream.Dispose()
    }
    $lines = New-Object System.Collections.Generic.List[string]
    foreach ($line in $result.Lines) {
        $words = New-Object System.Collections.Generic.List[string]
        foreach ($word in $line.Words) {
            $r = $word.BoundingRect
            $text = $word.Text.Replace('\', '\\').Replace('"', '\"')
            $words.Add(('["{0}",{1},{2},{3},{4}]' -f $text, $r.X.ToString($invariant), $r.Y.ToString($invariant),
                    $r.Width.ToString($invariant), $r.Height.ToString($invariant)))
        }
        $lines.Add('{"words":[' + ($words -join ',') + ']}')
    }
    $out = Join-Path $image.DirectoryName ($image.BaseName + '.json')
    [System.IO.File]::WriteAllText($out, '[' + ($lines -join ",`n") + ']', [System.Text.UTF8Encoding]::new($false))
}
