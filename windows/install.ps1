# started by install.bat and uninstall.bat
param([switch]$Remove)

$dir = "C:\RhinoGPS"
$settings = "SOFTWARE\RhinoGPS"
$browserHost = "HKLM:\SOFTWARE\Google\Chrome\NativeMessagingHosts\com.udp241.rhinogps"
$shortcut = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\RhinoGPS.lnk"
$ourCert = "CN=RhinoGPS driver on this PC"

function Stop-Driver {
    if (Get-Service RhinoGPS -ErrorAction SilentlyContinue) { Stop-Service RhinoGPS }
    # the browser keeps one running for the extension and starts it again by itself
    Get-Process rhinogpsd -ErrorAction SilentlyContinue | Stop-Process -Force
    Start-Sleep 1
}

function Remove-OurCert {
    Get-ChildItem Cert:\LocalMachine\Root, Cert:\LocalMachine\TrustedPublisher | Where-Object Subject -eq $ourCert | Remove-Item
}

if ($Remove) {
    Stop-Driver
    & "$dir\rhinogpsd.exe" --undo
    sc.exe delete RhinoGPS | Out-Null
    $device = Get-PnpDevice | Where-Object HardwareID -contains "Root\gnssUmdf"
    $inf = Get-CimInstance Win32_PnPSignedDriver | Where-Object { $device.InstanceId -contains $_.DeviceID }
    $device | ForEach-Object { pnputil /remove-device $_.InstanceId | Out-Null }
    $inf | ForEach-Object { pnputil /delete-driver $_.InfName | Out-Null }
    Remove-OurCert
    reg delete "HKLM\$settings" /f | Out-Null
    Remove-Item $browserHost, $shortcut, $dir -Recurse -Force -ErrorAction SilentlyContinue
    Restart-Service lfsvc -ErrorAction SilentlyContinue
    "RhinoGPS is gone and programs get the normal location again."
    "If you added the extension to your browser, remove it there too."
    exit
}

Stop-Driver

# the service runs as system, so only admins may change these files
[void](New-Item $dir -ItemType Directory -Force)
icacls $dir /setowner "*S-1-5-32-544" /T /C /Q | Out-Null
icacls $dir /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-545:(OI)(CI)RX" | Out-Null
if ($PSScriptRoot -ne $dir) { Copy-Item "$PSScriptRoot\*" $dir -Recurse -Force }
icacls "$dir\*" /reset /T /C /Q | Out-Null
Get-ChildItem $dir -Recurse -File | Unblock-File

if (-not (Get-ItemProperty "HKLM:\$settings" -ErrorAction SilentlyContinue).Latitude) {
    reg add "HKLM\$settings" /v Latitude /d 25.761700 /f | Out-Null
    reg add "HKLM\$settings" /v Longitude /d "-80.191800" /f | Out-Null
}

# Windows wants drivers signed. This one isn't signed by Microsoft, so if its certificate isn't trusted here,
# it's signed with a new one made for this PC only. The key is deleted, nothing else can be signed with it
$cat = "$dir\driver\gnssumdf.cat"
if ((Get-AuthenticodeSignature $cat).Status -ne "Valid") {
    Remove-OurCert
    $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $ourCert -CertStoreLocation Cert:\LocalMachine\My -NotAfter (Get-Date).AddYears(20)
    [void](Set-AuthenticodeSignature $cat $cert -HashAlgorithm SHA256)
    [void](Export-Certificate -Cert $cert -FilePath "$dir\driver\rhinogps.cer")
    foreach ($store in "Root", "TrustedPublisher") { [void](Import-Certificate -FilePath "$dir\driver\rhinogps.cer" -CertStoreLocation "Cert:\LocalMachine\$store") }
    Remove-Item $cert.PSPath -DeleteKey
}
Stop-Service lfsvc -ErrorAction SilentlyContinue
pnputil /add-driver "$dir\driver\gnssUmdf.inf" /install | Out-Null
$restart = $LASTEXITCODE -eq 3010
& "$dir\rhinogpsd.exe" --add-receiver "$dir\driver\gnssUmdf.inf"
if ($LASTEXITCODE -eq 1) { "Could not install the driver, see C:\Windows\INF\setupapi.dev.log" }
if ($restart -or $LASTEXITCODE -eq 2) { "Restart Windows to finish." }
Start-Service lfsvc -ErrorAction SilentlyContinue

if (-not (Get-Service RhinoGPS -ErrorAction SilentlyContinue)) {
    [void](New-Service RhinoGPS "$dir\rhinogpsd.exe" -Description "Gives programs the location set in the RhinoGPS panel" -StartupType Automatic)
    sc.exe failure RhinoGPS reset= 86400 actions= restart/5000 | Out-Null
}
Start-Service RhinoGPS

[void](New-Item $browserHost -Value "$dir\browser-host.json" -Force)

$link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
$link.TargetPath = "$dir\RhinoGPS.bat"
$link.IconLocation = "$dir\rhinogps.ico"
$link.WindowStyle = 7
$link.Save()

"RhinoGPS is installed in $dir, open it from the start menu."
""
"For the button in Brave, open brave://extensions, turn on Developer mode,"
"click Load unpacked and pick $dir\extension."
