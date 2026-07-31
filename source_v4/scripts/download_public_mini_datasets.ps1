param(
    [string]$OutputRoot = (Join-Path (Split-Path -Parent $PSScriptRoot) "datasets\public_mini"),
    [ValidateRange(1, 100)]
    [int]$FaceImages = 100,
    [ValidateRange(1, 100)]
    [int]$PlateImages = 100
)

$ErrorActionPreference = "Stop"

function Write-Manifest {
    param([System.Collections.IEnumerable]$Rows, [string]$Path)

    $writer = [System.IO.StreamWriter]::new($Path, $false, [System.Text.UTF8Encoding]::new($false))
    try {
        $writer.WriteLine("image_path,scene,object_type,x,y,width,height")
        foreach ($row in $Rows) {
            $writer.WriteLine("$($row.image_path),$($row.scene),$($row.object_type),$($row.x),$($row.y),$($row.width),$($row.height)")
        }
    } finally {
        $writer.Dispose()
    }
}

function Export-WiderFaceMini {
    param([string]$Root, [int]$Count)

    $datasetRoot = Join-Path $Root "widerface"
    $imageRoot = Join-Path $datasetRoot "images"
    New-Item -ItemType Directory -Force -Path $imageRoot | Out-Null
    $uri = "https://datasets-server.huggingface.co/first-rows?dataset=jclian91/autotrain-wider-face&config=default&split=validation"
    $response = Invoke-RestMethod -UseBasicParsing -Uri $uri
    $annotations = [System.Collections.Generic.List[object]]::new()
    foreach ($entry in ($response.rows | Select-Object -First $Count)) {
        $name = "{0:D5}.jpg" -f [int]$entry.row_idx
        $relativePath = "images/$name"
        $destination = Join-Path $imageRoot $name
        if (-not (Test-Path -LiteralPath $destination)) {
            Invoke-WebRequest -UseBasicParsing -Uri $entry.row.image.src -OutFile $destination
        }
        foreach ($box in $entry.row.objects.bbox) {
            $annotations.Add([PSCustomObject]@{
                image_path = $relativePath
                scene = "wider_validation_first_rows"
                object_type = "face"
                x = [int][Math]::Round([double]$box[0])
                y = [int][Math]::Round([double]$box[1])
                width = [int][Math]::Round([double]$box[2])
                height = [int][Math]::Round([double]$box[3])
            })
        }
    }
    Write-Manifest -Rows $annotations -Path (Join-Path $datasetRoot "manifest.csv")
}

function Export-CcpdMini {
    param([string]$Root, [int]$Count)

    $datasetRoot = Join-Path $Root "ccpd"
    $imageRoot = Join-Path $datasetRoot "images"
    New-Item -ItemType Directory -Force -Path $imageRoot | Out-Null
    $uri = "https://datasets-server.huggingface.co/first-rows?dataset=JorgeLlorente/CCPD-Dataset&config=default&split=train"
    $response = Invoke-RestMethod -UseBasicParsing -Uri $uri
    $annotations = [System.Collections.Generic.List[object]]::new()
    foreach ($entry in ($response.rows | Select-Object -First $Count)) {
        $name = "{0:D5}.jpg" -f [int]$entry.row_idx
        $relativePath = "images/$name"
        $destination = Join-Path $imageRoot $name
        if (-not (Test-Path -LiteralPath $destination)) {
            Invoke-WebRequest -UseBasicParsing -Uri $entry.row.jpg.src -OutFile $destination
        }

        $key = [string]$entry.row.__key__
        $fileName = ($key -split '/')[-1]
        $parts = $fileName -split '-'
        if ($parts.Count -lt 3) {
            throw "Unexpected CCPD key: $key"
        }
        $corners = $parts[2] -split '_'
        $topLeft = $corners[0] -split '&'
        $bottomRight = $corners[1] -split '&'
        $x = [int]$topLeft[0]
        $y = [int]$topLeft[1]
        $right = [int]$bottomRight[0]
        $bottom = [int]$bottomRight[1]
        $scene = (($key -split '/') | Select-Object -SkipLast 1 | Select-Object -Last 1)
        $annotations.Add([PSCustomObject]@{
            image_path = $relativePath
            scene = $scene
            object_type = "license_plate"
            x = $x
            y = $y
            width = $right - $x
            height = $bottom - $y
        })
    }
    Write-Manifest -Rows $annotations -Path (Join-Path $datasetRoot "manifest.csv")
}

New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
Export-WiderFaceMini -Root $OutputRoot -Count $FaceImages
Export-CcpdMini -Root $OutputRoot -Count $PlateImages

Write-Output "Downloaded evaluation-only mini datasets to: $OutputRoot"
Write-Output "Images are intentionally excluded from release archives and GitHub."
