param(
    [ValidateSet('all', 'faa', 'nav-canada')][string]$Source = 'all',
    [string]$Charts = 'all',          # all, or a comma list of approaches, diagrams, departures, arrivals, minimums, hotspots, lahso, other.
    [string]$Airports = '',           # ICAO idents or FAA LIDs, e.g. 'KPAE,KBFI,SEA'. Empty: every airport.
    [string]$Bbox = '',               # 'south,west,north,east' in degrees. Needs OurAirports' airports.csv.
    [string]$Cycles = 'current,next', # Or a cycle such as 2612.
    [double]$MaxGB = 1,               # Per cycle. A run that would download more stops before it starts.
    [switch]$Prune,                   # Remove ended cycles once the cycle in effect is complete.
    [switch]$DryRun,                  # Report what would be downloaded; fetch only the metafiles.
    [switch]$NoZips,                  # Fetch every chart singly, never a whole 1 GB zip.
    [string]$From = '',               # NAV CANADA: the folder holding the eCAP PDFs you bought and downloaded.
    [string]$Edition = '',            # NAV CANADA: the edition (2611 or 2026-10-29) if the pages do not say.
    [string]$Python = 'python'
)
# Brings the approach plates under .build/assets/plates up to date. See docs/systems/guidance/approach-data.md.
# Output also goes to .build/assets/plates/sync.log. The exit code is 1 when a cycle is left incomplete.
$ErrorActionPreference = 'Stop'
$project = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$folder = Join-Path $project '.build\assets\plates'
New-Item -ItemType Directory -Force $folder | Out-Null
$log = Join-Path $folder 'sync.log'

function Write-Log([string]$line) {
    Write-Output $line
    Add-Content -Path $log -Value $line -Encoding UTF8
}

Write-Log "---- $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss zzz') sync-plates -Source $Source -Charts $Charts -Cycles $Cycles"
$code = 0
Push-Location $project  # Run from the project root, never from inside a download folder.
try {
    if ($Source -in 'all', 'faa') {
        $arguments = @('-I', 'tools/plates/plates.py', 'faa', '--charts', $Charts, '--cycles', $Cycles,
            '--max-gb', $MaxGB.ToString([Globalization.CultureInfo]::InvariantCulture))
        if ($Airports) { $arguments += @('--airports', $Airports) }
        if ($Bbox) { $arguments += @('--bbox', $Bbox) }
        if ($Prune) { $arguments += '--prune' }
        if ($DryRun) { $arguments += '--dry-run' }
        if ($NoZips) { $arguments += '--no-zips' }
        # Python's error output arrives as error records in Windows PowerShell; turn them back into lines.
        $ErrorActionPreference = 'Continue'
        & $Python @arguments 2>&1 | ForEach-Object { Write-Log "$_" }
        $code = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
    }
    if ($Source -in 'all', 'nav-canada') {
        if ($From) {
            $arguments = @('-I', 'tools/plates/plates.py', 'nav-canada', '--from', $From)
            if ($Edition) { $arguments += @('--edition', $Edition) }
            if ($DryRun) { $arguments += '--dry-run' }
            $ErrorActionPreference = 'Continue'
            & $Python @arguments 2>&1 | ForEach-Object { Write-Log "$_" }
            if ($LASTEXITCODE -ne 0) { $code = $LASTEXITCODE }
            $ErrorActionPreference = 'Stop'
        }
        else {
            Write-Log 'NAV CANADA: nothing downloaded. Buy and download the eCAP volumes from NAV CANADA''s store yourself,'
            Write-Log 'then pass -From <folder> to index them. See docs/systems/guidance/approach-data.md.'
        }
    }
}
finally {
    Pop-Location
}
exit $code
