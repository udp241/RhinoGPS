# RhinoGPS Control Panel
# Sets HKLM\SOFTWARE\RhinoGPS\Latitude and Longitude
# Driver reads these values and reports them as GPS position

Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing

$regPath = "HKLM:\SOFTWARE\RhinoGPS"
if (-not (Test-Path $regPath)) {
    New-Item -Path $regPath -Force | Out-Null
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

function Set-Coords {
    param($lat, $lon)
    Set-ItemProperty -Path $regPath -Name "Latitude" -Value $lat
    Set-ItemProperty -Path $regPath -Name "Longitude" -Value $lon
    Write-Log "Set coordinates: $lat, $lon"
}

function Write-Log {
    param($msg)
    $timestamp = Get-Date -Format "HH:mm:ss"
    $logBox.AppendText("[$timestamp] $msg`r`n")
}

function Get-CurrentCoords {
    try {
        $lat = (Get-ItemProperty -Path $regPath -Name "Latitude" -ErrorAction Stop).Latitude
        $lon = (Get-ItemProperty -Path $regPath -Name "Longitude" -ErrorAction Stop).Longitude
        return @($lat, $lon)
    } catch {
        return @("25.761700", "-80.191800")
    }
}

$form = New-Object System.Windows.Forms.Form
$form.Text = "RhinoGPS Control Panel"
$form.Size = New-Object System.Drawing.Size(600, 580)
$form.StartPosition = "CenterScreen"
$form.BackColor = [System.Drawing.Color]::FromArgb(30, 30, 35)
$form.ForeColor = [System.Drawing.Color]::White
$form.FormBorderStyle = "FixedSingle"
$form.MaximizeBox = $false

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
        Set-Coords $coords[0] $coords[1]
        $currentLabel.Text = "Current: $($coords[0]), $($coords[1])"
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
    Set-Coords $latBox.Text $lonBox.Text
    $currentLabel.Text = "Current: $($latBox.Text), $($lonBox.Text)"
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
    $newLat = [string]([double]$coords[0] + $latJitter)
    $newLon = [string]([double]$coords[1] + $lonJitter)
    Set-Coords $newLat $newLon
    $latBox.Text = $newLat
    $lonBox.Text = $newLon
    $currentLabel.Text = "Current: $newLat, $newLon ($randomCity)"
    Write-Log "Randomized to $randomCity"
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
        Add-Type -AssemblyName System.Device
        $w = New-Object System.Device.Location.GeoCoordinateWatcher
        $null = $w.TryStart($true, [TimeSpan]::FromSeconds(5))
        Start-Sleep 2
        $pos = $w.Position.Location
        Write-Log "Reported: Lat=$($pos.Latitude) Lon=$($pos.Longitude) Acc=$($pos.HorizontalAccuracy)m"
        $w.Stop()
    } catch {
        Write-Log "Verify failed: $_"
    }
})
$form.Controls.Add($verifyBtn)

$logLabel = New-Object System.Windows.Forms.Label
$logLabel.Text = "Log:"
$logLabel.Font = New-Object System.Drawing.Font("Segoe UI", 10, [System.Drawing.FontStyle]::Bold)
$logLabel.Location = New-Object System.Drawing.Point(20, 330)
$logLabel.Size = New-Object System.Drawing.Size(100, 20)
$form.Controls.Add($logLabel)

$logBox = New-Object System.Windows.Forms.TextBox
$logBox.Multiline = $true
$logBox.ScrollBars = "Vertical"
$logBox.Location = New-Object System.Drawing.Point(20, 355)
$logBox.Size = New-Object System.Drawing.Size(555, 170)
$logBox.BackColor = [System.Drawing.Color]::FromArgb(20, 20, 25)
$logBox.ForeColor = [System.Drawing.Color]::FromArgb(150, 220, 150)
$logBox.Font = New-Object System.Drawing.Font("Consolas", 9)
$logBox.ReadOnly = $true
$logBox.BorderStyle = "FixedSingle"
$form.Controls.Add($logBox)

Write-Log "RhinoGPS Control Panel loaded"
Write-Log "Driver registry path: HKLM\SOFTWARE\RhinoGPS"

[void]$form.ShowDialog()
