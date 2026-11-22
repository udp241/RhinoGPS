# RhinoGPS

Control panel and UMDF GNSS driver that set the location Windows reports. The panel writes latitude and longitude to `HKLM\SOFTWARE\RhinoGPS`, and the driver reads those values and hands them back as the GPS fix. If the key doesn't exist, the driver creates it with downtown Miami as the default.

## Usage

Run `RhinoGPS.bat`. It asks for admin and opens the control panel.

- Click a city preset, or type a latitude and longitude and click Apply Custom.
- Randomize picks a preset and moves it a little.
- Verify Driver asks the Windows location API for the current position and logs what came back.

## Driver

The driver source is in `gnss`. It's Microsoft's gnssUmdf sample driver with the fixed location swapped for the registry values.

1. Open `gnss\gnssUmdf.sln` in Visual Studio with the WDK installed.
2. Build Release x64.
3. Install it with the built `gnssUmdf.inf` (the device id is `Root\gnssUmdf`).

The sample driver's own notes are in `gnss\ReadMe.md`.
