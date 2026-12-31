Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

# bring the open panel to the front instead of starting a second one
Add-Type -Namespace Win -Name User32 -MemberDefinition @'
[DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(IntPtr type, string title);
[DllImport("user32.dll")] public static extern void SwitchToThisWindow(IntPtr window, bool restore);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr value);
'@
try { [void][Win.User32]::SetProcessDpiAwarenessContext([IntPtr](-4)) } catch { try { [void][Win.User32]::SetProcessDPIAware() } catch {} }
[System.Windows.Forms.Application]::EnableVisualStyles()
$open = [Win.User32]::FindWindow([IntPtr]::Zero, "RhinoGPS Control Panel")
if ($open -ne [IntPtr]::Zero) {
    [Win.User32]::SwitchToThisWindow($open, $true)
    exit
}

$regPath = "HKLM:\SOFTWARE\RhinoGPS"
$inv = [System.Globalization.CultureInfo]::InvariantCulture
$startupError = $null
try {
    if (-not (Test-Path $regPath)) {
        New-Item -Path $regPath -Force -ErrorAction Stop | Out-Null
    }
} catch {
    $startupError = $_.Exception.Message
}

$presets = @{
    "Miami, FL"        = @("25.761700",  "-80.191800")
    "New York, NY"     = @("40.712776",  "-74.005974")
    "Los Angeles, CA"  = @("34.052235", "-118.243683")
    "Chicago, IL"      = @("41.878113",  "-87.629799")
    "Seattle, WA"      = @("47.606209", "-122.332069")
    "Denver, CO"       = @("39.739235", "-104.990250")
    "Dallas, TX"       = @("32.776665",  "-96.796989")
    "Atlanta, GA"      = @("33.748997",  "-84.387985")
    "San Francisco, CA"= @("37.774929", "-122.419418")
    "London, UK"       = @("51.507351",   "-0.127758")
    "Tokyo, JP"        = @("35.689487",  "139.691711")
    "Paris, FR"        = @("48.856613",    "2.352222")
    "Sydney, AU"       = @("-33.868820", "151.209290")
    "Berlin, DE"       = @("52.520008",   "13.404954")
}

$defaults = @{ Latitude = "25.761700"; Longitude = "-80.191800"; Mode = "Fixed"; Speed = "5"; Gpsd = "Off"; Block = "Off" }
$blue = [System.Drawing.Color]::FromArgb(60, 120, 200)
$dark = [System.Drawing.Color]::FromArgb(50, 50, 60)
$darkBorder = [System.Drawing.Color]::FromArgb(80, 80, 100)

function Convert-Coord {
    param($text, [double]$min, [double]$max)
    $value = 0.0
    $styles = [System.Globalization.NumberStyles]::Float
    $text = "$text".Trim()
    if ($text -match '^-?\d+,\d+$') { $text = $text.Replace(',', '.') }
    if (-not [double]::TryParse($text, $styles, $inv, [ref]$value)) { return $null }
    if ([double]::IsNaN($value) -or $value -lt $min -or $value -gt $max) { return $null }
    return $value.ToString("0.######", $inv)
}

function Set-Coords {
    param($lat, $lon)
    try {
        if (-not (Test-Path $regPath)) {
            New-Item -Path $regPath -Force -ErrorAction Stop | Out-Null
        }
        Set-ItemProperty -Path $regPath -Name "Latitude" -Value $lat -ErrorAction Stop
        Set-ItemProperty -Path $regPath -Name "Longitude" -Value $lon -ErrorAction Stop
    } catch {
        Write-Log "Could not save coordinates: $($_.Exception.Message)"
        return $false
    }
    Write-Log "Set coordinates: $lat, $lon"
    if ((Get-Setting "Mode") -eq "Off") { Write-Log "The mode is off, pick Fixed or Moving GPS to use them" }
    $script:known = Get-All
    return $true
}

function Get-Setting {
    param($name)
    try {
        return (Get-ItemProperty -Path $regPath -Name $name -ErrorAction Stop).$name
    } catch {
        return $defaults[$name]
    }
}

function Set-Setting {
    param($name, $value, $what)
    try {
        Set-ItemProperty -Path $regPath -Name $name -Value $value -ErrorAction Stop
    } catch {
        Write-Log "Could not save ${what}: $($_.Exception.Message)"
        return $false
    }
    $script:known = Get-All
    return $true
}

function Get-All {
    return ("Latitude", "Longitude", "Mode", "Gpsd", "Block" | ForEach-Object { Get-Setting $_ }) -join " "
}

# asks Windows like any other program, the older .NET way can return a position from before the last change
function Get-Reported {
    [void][Windows.Devices.Geolocation.Geolocator, Windows.Devices.Geolocation, ContentType = WindowsRuntime]
    Add-Type -AssemblyName System.Runtime.WindowsRuntime
    $asTask = [WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq "AsTask" -and $_.ToString() -match 'IAsyncOperation`1\[TResult\]\)$' }
    $locator = New-Object Windows.Devices.Geolocation.Geolocator
    $locator.DesiredAccuracy = "High"
    $request = $locator.GetGeopositionAsync([TimeSpan]::Zero, [TimeSpan]::FromSeconds(10))
    $task = $asTask.MakeGenericMethod([Windows.Devices.Geolocation.Geoposition]).Invoke($null, @($request))
    while (-not $task.IsCompleted) {
        [System.Windows.Forms.Application]::DoEvents()
        Start-Sleep -Milliseconds 50
    }
    return $task.GetAwaiter().GetResult().Coordinate
}

function Show-Switches {
    $mode = Get-Setting "Mode"
    foreach ($btn in $modeButtons) {
        $on = $btn.Tag -eq $mode
        $btn.BackColor = if ($on) { $blue } else { $dark }
        $btn.FlatAppearance.BorderColor = if ($on) { [System.Drawing.Color]::White } else { $darkBorder }
    }
    $gpsdBtn.Text = "gpsd Feed: $(Get-Setting "Gpsd")"
    $blockBtn.Text = if ((Get-Setting "Block") -eq "On") { "Block Lookups: On" } else { "Block Lookups: Off" }
}

function Show-Current {
    $coords = Get-CurrentCoords
    $currentLabel.Text = "Current: $($coords[0]), $($coords[1])"
}

function Set-Mode {
    param($mode)
    $speed = 0.0
    [void][double]::TryParse($speedBox.Text.Replace(",", "."), [System.Globalization.NumberStyles]::Float, $inv, [ref]$speed)
    $speedBox.Text = [math]::Max(0.0, [math]::Min(2000.0, $speed)).ToString("0.######", $inv)
    $wasOff = (Get-Setting "Mode") -eq "Off"
    if ((Set-Setting "Speed" $speedBox.Text "speed") -and (Set-Setting "Mode" $mode "mode")) {
        switch ($mode) {
            "Fixed" { Write-Log "Mode: fixed location" }
            "Moving" { Write-Log "Mode: moving GPS receiver, $($speedBox.Text) km/h" }
            "Off" { Write-Log "Mode: off, programs get the normal location again" }
        }
        if ($wasOff -and $mode -ne "Off") { Write-Log "Reload pages and reopen programs that were open while it was off" }
        Show-Current
    }
    Show-Switches
}

function Write-Log {
    param($msg)
    $timestamp = Get-Date -Format "HH:mm:ss"
    $logBox.AppendText("[$timestamp] $msg`r`n")
}

function Get-CurrentCoords {
    return @((Get-Setting "Latitude"), (Get-Setting "Longitude"))
}

$form = New-Object System.Windows.Forms.Form
$form.SuspendLayout()
$form.AutoScaleDimensions = New-Object System.Drawing.SizeF(96, 96)
$form.AutoScaleMode = [System.Windows.Forms.AutoScaleMode]::Dpi
$form.Text = "RhinoGPS Control Panel"
$form.Size = New-Object System.Drawing.Size(600, 695)
$form.StartPosition = "CenterScreen"
$form.BackColor = [System.Drawing.Color]::FromArgb(30, 30, 35)
$form.ForeColor = [System.Drawing.Color]::White
$form.FormBorderStyle = "FixedSingle"
$form.MaximizeBox = $false
if (Test-Path "$PSScriptRoot\rhinogps.ico") { $form.Icon = New-Object System.Drawing.Icon "$PSScriptRoot\rhinogps.ico" }

$titleLabel = New-Object System.Windows.Forms.Label
$titleLabel.Text = "RhinoGPS"
$titleLabel.Font = New-Object System.Drawing.Font("Segoe UI", 18, [System.Drawing.FontStyle]::Bold)
$titleLabel.ForeColor = [System.Drawing.Color]::FromArgb(100, 180, 255)
$titleLabel.Location = New-Object System.Drawing.Point(20, 15)
$titleLabel.Size = New-Object System.Drawing.Size(200, 35)
$form.Controls.Add($titleLabel)

$current = Get-CurrentCoords
$currentLabel = New-Object System.Windows.Forms.Label
$currentLabel.Text = "Current: $($current[0]), $($current[1])"
$currentLabel.Font = New-Object System.Drawing.Font("Consolas", 9)
$currentLabel.ForeColor = [System.Drawing.Color]::FromArgb(150, 200, 150)
$currentLabel.Location = New-Object System.Drawing.Point(20, 55)
$currentLabel.Size = New-Object System.Drawing.Size(560, 20)
$form.Controls.Add($currentLabel)

$presetLabel = New-Object System.Windows.Forms.Label
$presetLabel.Text = "Quick Presets:"
$presetLabel.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
$presetLabel.Location = New-Object System.Drawing.Point(20, 85)
$presetLabel.Size = New-Object System.Drawing.Size(200, 20)
$form.Controls.Add($presetLabel)

$col = 0
$row = 0
foreach ($city in $presets.Keys | Sort-Object) {
    $btn = New-Object System.Windows.Forms.Button
    $btn.Text = $city
    $btn.Size = New-Object System.Drawing.Size(105, 30)
    $btn.Location = New-Object System.Drawing.Point((20 + ($col * 110)), (110 + ($row * 35)))
    $btn.BackColor = [System.Drawing.Color]::FromArgb(50, 50, 60)
    $btn.ForeColor = [System.Drawing.Color]::White
    $btn.FlatStyle = "Flat"
    $btn.Font = New-Object System.Drawing.Font("Segoe UI", 8)
    $btn.FlatAppearance.BorderColor = [System.Drawing.Color]::FromArgb(80, 80, 100)

    $cityKey = $city
    $btn.Add_Click({
        $coords = $presets[$this.Text]
        if (Set-Coords $coords[0] $coords[1]) {
            $currentLabel.Text = "Current: $($coords[0]), $($coords[1])"
        }
    }.GetNewClosure())

    $form.Controls.Add($btn)
    $col++
    if ($col -ge 5) { $col = 0; $row++ }
}

$manualLabel = New-Object System.Windows.Forms.Label
$manualLabel.Text = "Manual Entry:"
$manualLabel.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
$manualLabel.Location = New-Object System.Drawing.Point(20, 220)
$manualLabel.Size = New-Object System.Drawing.Size(200, 20)
$form.Controls.Add($manualLabel)

$latLabel = New-Object System.Windows.Forms.Label
$latLabel.Text = "Latitude:"
$latLabel.Location = New-Object System.Drawing.Point(20, 250)
$latLabel.Size = New-Object System.Drawing.Size(70, 20)
$form.Controls.Add($latLabel)

$latBox = New-Object System.Windows.Forms.TextBox
$latBox.Location = New-Object System.Drawing.Point(95, 248)
$latBox.Size = New-Object System.Drawing.Size(150, 22)
$latBox.BackColor = [System.Drawing.Color]::FromArgb(45, 45, 55)
$latBox.ForeColor = [System.Drawing.Color]::White
$latBox.BorderStyle = "FixedSingle"
$latBox.Text = $current[0]
$form.Controls.Add($latBox)

$lonLabel = New-Object System.Windows.Forms.Label
$lonLabel.Text = "Longitude:"
$lonLabel.Location = New-Object System.Drawing.Point(260, 250)
$lonLabel.Size = New-Object System.Drawing.Size(70, 20)
$form.Controls.Add($lonLabel)

$lonBox = New-Object System.Windows.Forms.TextBox
$lonBox.Location = New-Object System.Drawing.Point(335, 248)
$lonBox.Size = New-Object System.Drawing.Size(150, 22)
$lonBox.BackColor = [System.Drawing.Color]::FromArgb(45, 45, 55)
$lonBox.ForeColor = [System.Drawing.Color]::White
$lonBox.BorderStyle = "FixedSingle"
$lonBox.Text = $current[1]
$form.Controls.Add($lonBox)

$applyBtn = New-Object System.Windows.Forms.Button
$applyBtn.Text = "Apply Custom"
$applyBtn.Size = New-Object System.Drawing.Size(120, 30)
$applyBtn.Location = New-Object System.Drawing.Point(20, 285)
$applyBtn.BackColor = [System.Drawing.Color]::FromArgb(60, 120, 200)
$applyBtn.ForeColor = [System.Drawing.Color]::White
$applyBtn.FlatStyle = "Flat"
$applyBtn.Add_Click({
    $lat = Convert-Coord $latBox.Text -90 90
    $lon = Convert-Coord $lonBox.Text -180 180
    if ($null -eq $lat) {
        Write-Log "Latitude must be a number between -90 and 90"
        return
    }
    if ($null -eq $lon) {
        Write-Log "Longitude must be a number between -180 and 180"
        return
    }
    if (Set-Coords $lat $lon) {
        $latBox.Text = $lat
        $lonBox.Text = $lon
        $currentLabel.Text = "Current: $lat, $lon"
    }
})
$form.Controls.Add($applyBtn)

$randomBtn = New-Object System.Windows.Forms.Button
$randomBtn.Text = "Randomize"
$randomBtn.Size = New-Object System.Drawing.Size(120, 30)
$randomBtn.Location = New-Object System.Drawing.Point(150, 285)
$randomBtn.BackColor = [System.Drawing.Color]::FromArgb(120, 60, 180)
$randomBtn.ForeColor = [System.Drawing.Color]::White
$randomBtn.FlatStyle = "Flat"
$randomBtn.Add_Click({
    $randomCity = $presets.Keys | Get-Random
    $coords = $presets[$randomCity]
    $latJitter = [math]::Round(((Get-Random -Min -100 -Max 100) / 10000), 6)
    $lonJitter = [math]::Round(((Get-Random -Min -100 -Max 100) / 10000), 6)
    $newLat = ([math]::Max(-90.0, [math]::Min(90.0, [double]$coords[0] + $latJitter))).ToString("0.######", $inv)
    $newLon = ([math]::Max(-180.0, [math]::Min(180.0, [double]$coords[1] + $lonJitter))).ToString("0.######", $inv)
    if (Set-Coords $newLat $newLon) {
        $latBox.Text = $newLat
        $lonBox.Text = $newLon
        $currentLabel.Text = "Current: $newLat, $newLon ($randomCity)"
        Write-Log "Randomized to $randomCity"
    }
})
$form.Controls.Add($randomBtn)

$verifyBtn = New-Object System.Windows.Forms.Button
$verifyBtn.Text = "Verify Driver"
$verifyBtn.Size = New-Object System.Drawing.Size(120, 30)
$verifyBtn.Location = New-Object System.Drawing.Point(280, 285)
$verifyBtn.BackColor = [System.Drawing.Color]::FromArgb(60, 150, 80)
$verifyBtn.ForeColor = [System.Drawing.Color]::White
$verifyBtn.FlatStyle = "Flat"
$verifyBtn.Add_Click({
    try {
        $pos = Get-Reported
        Write-Log "Reported: Lat=$($pos.Point.Position.Latitude) Lon=$($pos.Point.Position.Longitude) Acc=$($pos.Accuracy)m"
    } catch {
        Write-Log "Verify failed: $($_.Exception.GetBaseException().Message.Trim())"
    }
})
$form.Controls.Add($verifyBtn)

$modeLabel = New-Object System.Windows.Forms.Label
$modeLabel.Text = "Mode:"
$modeLabel.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
$modeLabel.Location = New-Object System.Drawing.Point(20, 330)
$modeLabel.Size = New-Object System.Drawing.Size(100, 20)
$form.Controls.Add($modeLabel)

function Add-Button {
    param($text, $x, $y, $click)
    $btn = New-Object System.Windows.Forms.Button
    $btn.Text = $text
    $btn.Size = New-Object System.Drawing.Size(120, 30)
    $btn.Location = New-Object System.Drawing.Point($x, $y)
    $btn.BackColor = $dark
    $btn.ForeColor = [System.Drawing.Color]::White
    $btn.FlatStyle = "Flat"
    $btn.FlatAppearance.BorderColor = $darkBorder
    $btn.Add_Click($click)
    $form.Controls.Add($btn)
    return $btn
}

$modeButtons = @(
    Add-Button "Fixed" 20 355 { Set-Mode "Fixed" }
    Add-Button "Moving GPS" 150 355 { Set-Mode "Moving" }
    Add-Button "Off" 280 355 { Set-Mode "Off" }
)
$modeButtons[0].Tag, $modeButtons[1].Tag, $modeButtons[2].Tag = "Fixed", "Moving", "Off"

$speedLabel = New-Object System.Windows.Forms.Label
$speedLabel.Text = "Speed (km/h):"
$speedLabel.Location = New-Object System.Drawing.Point(415, 362)
$speedLabel.Size = New-Object System.Drawing.Size(80, 20)
$form.Controls.Add($speedLabel)

$speedBox = New-Object System.Windows.Forms.TextBox
$speedBox.Location = New-Object System.Drawing.Point(495, 359)
$speedBox.Size = New-Object System.Drawing.Size(80, 22)
$speedBox.BackColor = [System.Drawing.Color]::FromArgb(45, 45, 55)
$speedBox.ForeColor = [System.Drawing.Color]::White
$speedBox.BorderStyle = "FixedSingle"
$speedBox.Text = Get-Setting "Speed"
$speedBox.Add_KeyDown({
    if ($_.KeyCode -eq "Enter") {
        $_.SuppressKeyPress = $true
        if ((Get-Setting "Mode") -eq "Moving") { Set-Mode "Moving" }
    }
})
$form.Controls.Add($speedBox)

$gpsdBtn = Add-Button "" 20 395 {
    $on = (Get-Setting "Gpsd") -ne "On"
    if (Set-Setting "Gpsd" $(if ($on) { "On" } else { "Off" }) "gpsd feed") {
        Write-Log $(if ($on) { "Turning the gpsd feed on" } else { "gpsd feed is off" })
    }
    Show-Switches
}
$blockBtn = Add-Button "" 150 395 {
    $on = (Get-Setting "Block") -ne "On"
    if (Set-Setting "Block" $(if ($on) { "On" } else { "Off" }) "block") {
        Write-Log $(if ($on) { "Turning the block on" } else { "Turning the block off" })
    }
    Show-Switches
}
[void](Add-Button "Undo Block" 280 395 {
    if (Set-Setting "Block" "Undo" "block") { Write-Log "Undoing the block" }
    Show-Switches
})
Show-Switches

$logLabel = New-Object System.Windows.Forms.Label
$logLabel.Text = "Log:"
$logLabel.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
$logLabel.Location = New-Object System.Drawing.Point(20, 440)
$logLabel.Size = New-Object System.Drawing.Size(100, 20)
$form.Controls.Add($logLabel)

$logBox = New-Object System.Windows.Forms.TextBox
$logBox.Multiline = $true
$logBox.ScrollBars = "Vertical"
$logBox.Location = New-Object System.Drawing.Point(20, 465)
$logBox.Size = New-Object System.Drawing.Size(555, 170)
$logBox.BackColor = [System.Drawing.Color]::FromArgb(20, 20, 25)
$logBox.ForeColor = [System.Drawing.Color]::FromArgb(150, 220, 150)
$logBox.Font = New-Object System.Drawing.Font("Consolas", 9)
$logBox.ReadOnly = $true
$logBox.BorderStyle = "FixedSingle"
$form.Controls.Add($logBox)
$form.ResumeLayout($false)
$form.PerformLayout()

Write-Log "RhinoGPS Control Panel loaded"
Write-Log "Driver registry path: HKLM\SOFTWARE\RhinoGPS"
if ($startupError) {
    Write-Log "Could not open the registry key: $startupError"
}
if (-not (Test-Path "$regPath\Now")) {
    Write-Log "The RhinoGPS service isn't running, start it with: net start RhinoGPS"
}

# the service's own messages, the position while it moves, and changes made in the browser's menu
$driverLog = "$PSScriptRoot\log.txt"
$seen = @(Get-Content $driverLog -ErrorAction SilentlyContinue).Count
$known = Get-All
$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = 1000
$timer.Add_Tick({
    $lines = @(Get-Content $driverLog -ErrorAction SilentlyContinue)
    if ($lines.Count -lt $script:seen) { $script:seen = 0 }
    $lines | Select-Object -Skip $script:seen | ForEach-Object { Write-Log $_ }
    $script:seen = $lines.Count

    if ((Get-All) -ne $script:known) {
        $script:known = Get-All
        Show-Switches
        Show-Current
        Write-Log "Settings changed outside the panel"
    }
    $state = (Get-ItemProperty "$regPath\Now" -ErrorAction SilentlyContinue).State
    if ((Get-Setting "Mode") -eq "Moving" -and $state -match '"mode":"Moving","lat":([-0-9.]+),"lon":([-0-9.]+)') {
        $currentLabel.Text = "Current: $($Matches[1]), $($Matches[2]) (moving, $(Get-Setting "Speed") km/h)"
    }
})
$timer.Start()

[void]$form.ShowDialog()
