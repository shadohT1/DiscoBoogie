# Build the missing Foxtail texture alias beside the mission files.
param(
    [Parameter(Mandatory, Position = 0, HelpMessage = 'Path to the game file base\Entities.zip')]
    [string]$EntitiesZip
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$destination = Join-Path $PSScriptRoot 'DBNature.zip'
if (Test-Path -LiteralPath $destination) {
    throw "Already exists. Leaving $destination unchanged."
}

$source = [IO.Compression.ZipFile]::OpenRead((Get-Item -LiteralPath $EntitiesZip).FullName)
try {
    $plant = $source.GetEntry('plant.png')
    if (!$plant) {
        throw 'Missing plant.png at the root of the archive. Choose base\Entities.zip from your game.'
    }
    $reader = [IO.BinaryReader]::new($plant.Open())
    try {
        $image = $reader.ReadBytes($plant.Length)
    } finally {
        $reader.Dispose()
    }
    if ($image.Length -ne $plant.Length -or $image.Length -lt 8 -or
        [BitConverter]::ToString($image, 0, 8) -ne '89-50-4E-47-0D-0A-1A-0A') {
        throw 'The plant.png entry is incomplete or missing its PNG signature.'
    }
} finally {
    $source.Dispose()
}

# Create mode also refuses a file that appeared after the check above.
$zip = [IO.Compression.ZipFile]::Open($destination, [IO.Compression.ZipArchiveMode]::Create)
try {
    $alias = $zip.CreateEntry('plant@.png', [IO.Compression.CompressionLevel]::NoCompression)
    $stream = $alias.Open()
    try {
        $stream.Write($image, 0, $image.Length)
    } finally {
        $stream.Dispose()
    }
} finally {
    $zip.Dispose()
}
Write-Output "Created $destination"
