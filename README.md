# RhinoGPS

Control panel and UMDF GNSS driver that set the location Windows reports. There is a [Linux](#linux) version too. The panel writes latitude and longitude to `HKLM\SOFTWARE\RhinoGPS`, and the driver reads those values and hands them back as the GPS fix. If the key doesn't exist, the driver creates it with downtown Miami as the default.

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

## Linux

The same panel, made with GTK 3, and a small driver service in `linux`. The panel writes `/etc/rhinogps.conf` and the driver passes the location on to:

- GeoClue, the location service Firefox and desktop programs ask
- gpsd, for navigation programs (`gpsd Feed`)
- Brave and Chromium, through a browser extension, because they don't use GeoClue. Its button shows the current spot, an on/off switch and a way to open the panel

It needs GeoClue 2.7 or newer, with a permission agent in your session. Xfce and GNOME start one. On a bare window manager run `/usr/libexec/geoclue-2.0/demos/agent`, without it GeoClue doesn't answer programs.

```
sudo apt install build-essential pkg-config libgtk-3-dev geoclue-2.0 gpsd
make
sudo make install
```

Only `sudo make install` asks for a password. After that, members of the `sudo` group can use the panel as it is (`sudo make install GROUP=wheel` for another group). Restart your browsers once so they pick up the extension and settings. `sudo make uninstall` puts everything back.

- Fixed gives every program the same spot, like on Windows.
- Moving GPS is a GPS receiver that wanders around the spot at the speed next to it. Programs that only want a rough location, like weather, get nothing in this mode because GeoClue doesn't ask a GPS for that.
- Off gives programs the normal location again. When you turn it back on, reload pages and reopen programs that were open while it was off.
- Block Lookups adds the names in `linux/blocklist.txt` to `/etc/hosts`: location lookup services and common trackers. Some sites need them, for example embedded Google maps and Facebook logins. Clicking it again removes them, and Undo Block restores the file from before.

None of this changes your IP address, so websites can still guess a location from that.

Firefox also has its own location lookup, `/etc/firefox-esr/rhinogps.js` turns that off. If your Firefox doesn't read that folder, set `geo.provider.geoclue.mls_fallback_timeout_ms` to 0 in `about:config`.

Private windows only follow the panel if you allow the extension there in the browser's extension settings. For other Chromium browsers load `linux/extension` as an unpacked extension and copy `/etc/chromium/native-messaging-hosts/com.udp241.rhinogps.json` to that browser's folder.

If AppArmor is on, GeoClue also needs this line in `/etc/apparmor.d/local/usr.libexec.geoclue` for Moving GPS:

```
/run/rhinogps/nmea.sock rw,
```
