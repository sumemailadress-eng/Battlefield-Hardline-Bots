$mapNames = [ordered]@{
    'mp_bank' = 'Bank Job'; 'mp_bloodout' = 'The Block'; 'mp_desert05' = 'Dust Bowl'; 'mp_downtown' = 'Downtown'
    'mp_eastside' = 'Derailed'; 'mp_glades' = 'Everglades'; 'mp_growhouse' = 'Growhouse'; 'mp_hills' = 'Hollywood Heights'
    'mp_offshore' = 'Riptide'; 'xp1_mallcops' = 'Black Friday'; 'xp1_nights' = 'Code Blue'; 'xp1_projects' = 'The Beat'
    'xp1_sawmill' = 'Backwoods'; 'xp2_museum02' = 'Museum'; 'xp2_precinct7' = 'Precinct 7'; 'xp2_coastal' = 'Break Pointe'
    'xp2_cargoship' = 'The Docks'; 'xp25_bank' = 'Bank Job (xp25)'; 'xp25_sawmill' = 'Backwoods (xp25)'; 'xp3_border' = 'Double Cross'
    'xp3_cistern02' = 'Diversion'; 'xp3_highway' = 'Pacific Highway'; 'xp3_traindodge' = 'Train Dodge'; 'xp4_alcatraz' = 'Alcatraz'
    'xp4_cemetery' = 'Cemetery'; 'xp4_chinatown' = 'Chinatown'; 'xp4_snowcrash' = 'Snowcrash'
}

# The multiplayer maps and mode aliases reported by Hardline's dedicated server.
$hardlineModes = [ordered]@{
    'TWL0' = @('TurfWarLarge0', 'Conquest Large')
    'TWS0' = @('TurfWarSmall0', 'Conquest Small')
    'TDM0' = @('TeamDeathMatch0', 'Team Deathmatch')
    'HST0' = @('Heist0', 'Heist')
    'BM0' = @('BloodMoney0', 'Blood Money')
    'HOT0' = @('Hotwire0', 'Hotwire')
    'HIT0' = @('Hit0', 'Crosshair')
    'HOS0' = @('Hostage0', 'Rescue')
    'CG0' = @('CashGrab0', 'Bounty Hunter')
    'SQH0' = @('SquadHeist0', 'Squad Heist')
    'CTF0' = @('CaptureTheFlag0', 'Capture the Flag')
}
$hardlineMapModes = @{
    'xp3_highway' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'mp_growhouse' = 'TWL0 BM0 HIT0 TWS0 HOS0 TDM0 HST0'
    'xp2_cargoship' = 'TWL0 BM0 HIT0 TWS0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'xp1_nights' = 'TWL0 BM0 HIT0 TWS0 CG0 HOS0 TDM0 HST0'
    'xp1_sawmill' = 'TWL0 BM0 HIT0 TWS0 CG0 HOT0 HOS0 TDM0 HST0'
    'xp1_mallcops' = 'TWL0 BM0 HIT0 TWS0 CG0 HOS0 TDM0 HST0'
    'mp_glades' = 'TWL0 BM0 HIT0 TWS0 HOT0 HOS0 TDM0 HST0'
    'xp4_snowcrash' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'xp2_coastal' = 'TWL0 BM0 HIT0 TWS0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'mp_eastside' = 'TWL0 BM0 HIT0 TWS0 HOT0 HOS0 TDM0 HST0'
    'xp25_sawmill' = 'TWL0 BM0 HIT0 TWS0 HOT0 HOS0 TDM0 HST0'
    'xp3_border' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'xp3_traindodge' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'xp2_precinct7' = 'TWL0 BM0 HIT0 TWS0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'xp4_cemetery' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOT0 HOS0 TDM0 HST0'
    'xp4_chinatown' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOS0 TDM0 HST0'
    'xp2_museum02' = 'TWL0 BM0 HIT0 TWS0 CG0 SQH0 HOS0 TDM0 HST0'
    'xp4_alcatraz' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOS0 TDM0 HST0'
    'mp_offshore' = 'TWL0 BM0 HIT0 TWS0 HOT0 HOS0 TDM0 HST0'
    'mp_desert05' = 'TWL0 BM0 HIT0 TWS0 HOT0 HOS0 TDM0 HST0'
    'xp1_projects' = 'TWL0 BM0 HIT0 TWS0 CG0 HOS0 TDM0 HST0'
    'mp_hills' = 'TWL0 BM0 HIT0 TWS0 HOS0 TDM0 HST0'
    'mp_bloodout' = 'TWL0 BM0 HIT0 TWS0 HOS0 TDM0 HST0'
    'xp25_bank' = 'TWL0 BM0 HIT0 TWS0 HOS0 TDM0 HST0'
    'mp_bank' = 'TWL0 BM0 HIT0 TWS0 HOS0 TDM0 HST0'
    'mp_downtown' = 'TWL0 BM0 HIT0 TWS0 HOT0 HOS0 TDM0 HST0'
    'xp3_cistern02' = 'TWL0 BM0 HIT0 TWS0 CTF0 CG0 SQH0 HOS0 TDM0 HST0'
}

function Get-HardlineMaps([string]$serverPath, [string[]]$response = @()) {
    $installed = @{}
    $dataPath = Join-Path $serverPath 'Data\DedicatedServer'
    if (Test-Path -LiteralPath $dataPath) {
        foreach ($file in Get-ChildItem -LiteralPath $dataPath -Filter '*.toc' -Recurse -File -ErrorAction SilentlyContinue) {
            if ($hardlineMapModes.ContainsKey($file.BaseName)) { $installed[$file.BaseName] = $true }
        }
    }

    $reported = @{}
    $map = $null
    if ($response -and $response[0] -eq 'OK') {
        foreach ($word in $response | Select-Object -Skip 1) {
            if ($word -match '^(mp|xp\d+)_[a-z0-9_]+$') {
                $map = $word.ToLowerInvariant()
                $reported[$map] = @()
            } elseif ($map -and $hardlineModes.Contains($word)) {
                $reported[$map] += $word
            }
        }
    }

    $catalog = [ordered]@{}
    foreach ($code in @($mapNames.Keys) + @($reported.Keys | Sort-Object)) {
        if ($catalog.Contains($code)) { continue }
        $aliases = @($reported[$code] | Where-Object { $_ })
        if (-not $aliases.Count -and $hardlineMapModes.ContainsKey($code)) {
            if ($installed.Count -and -not $installed.ContainsKey($code)) { continue }
            $aliases = $hardlineMapModes[$code] -split ' '
        }
        if ($aliases.Count) {
            $catalog[$code] = @(foreach ($alias in $hardlineModes.Keys) {
                if ($aliases -contains $alias) { $hardlineModes[$alias][0] }
            })
        }
    }
    return $catalog
}

function ConvertFrom-HardlineRotation([string[]]$response) {
    $count = 0
    $width = 0
    if ($response.Count -lt 3 -or $response[0] -ne 'OK' -or
        -not [int]::TryParse($response[1], [ref]$count) -or
        -not [int]::TryParse($response[2], [ref]$width) -or
        $count -lt 0 -or $width -lt 3 -or $count -gt [math]::Floor(($response.Count - 3) / $width)) {
        throw 'The server did not return a valid map rotation.'
    }
    $rows = @(for ($i = 0; $i -lt $count; $i++) {
        $offset = 3 + $i * $width
        , @($response[$offset], $response[$offset + 1], $response[$offset + 2])
    })
    return , $rows
}
