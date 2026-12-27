# RhinoGPS

Sets the location that programs and websites get, on Windows and [Linux](#linux). It's a control panel, a small service and, on Windows, a UMDF GNSS driver that Windows takes for a real GPS receiver.

## Install on Windows

1. Download `RhinoGPS-windows.zip` from the [releases](https://github.com/udp241/RhinoGPS/releases) and unzip it.
2. Run `install.bat` and say yes when Windows asks for admin.
3. Open RhinoGPS from the start menu.

It goes to `C:\RhinoGPS`. Location has to be on in Windows: Settings > Privacy & security > Location. To update, run the new `install.bat`, your settings stay. `C:\RhinoGPS\uninstall.bat` takes everything out again.

The driver isn't signed by Microsoft. If Windows doesn't trust its certificate yet, the installer makes a new one on your PC, signs the driver with it and deletes the key, so nothing else can ever be signed with it. Secure Boot and the other protections stay on.

## Usage

- Click a city preset, or type a latitude and longitude and click Apply Custom. Randomize picks a preset and moves it a little.
- Fixed gives every program the same spot.
- Moving GPS wanders around the spot at the speed next to it.
- Off gives programs the normal location again. When you turn it back on, reload pages and reopen programs that were open while it was off.
- gpsd Feed is for navigation programs, see below.
- Block Lookups adds the names in `blocklist.txt` to the hosts file: location lookup services and common trackers. Some sites need them, for example embedded Google maps and Facebook logins. Clicking it again removes them, and Undo Block restores the file from before. While they are blocked, Off gives programs no location at all.
- Verify Driver asks for the current position like any other program and logs what came back.

None of this changes your IP address, so websites can still guess a location from that.

### Browser button

The extension adds a button to Brave and Chromium that shows the current spot, with an on/off switch and a way to open the panel. Only its own menu can change anything, websites can't. Chrome and Edge should take it too, but that isn't tested.

On Linux, Brave and Chromium add it by themselves. On Windows they only take extensions from the web store, so add it by hand:

1. Open `brave://extensions` (`chrome://extensions`, `edge://extensions`).
2. Turn on Developer mode and leave it on.
3. Click Load unpacked and pick `C:\RhinoGPS\extension`.

On Windows, Brave also follows RhinoGPS without it. Private windows only follow the panel if you allow the extension there.

### Navigation programs

Programs that ask Windows or GeoClue for the location need nothing else. With gpsd Feed on, programs that read a GPS receiver can use:

- gpsd on `localhost`, port 2947. On Linux that's the real gpsd, on Windows the service speaks enough of its language for programs that watch the position.
- On Windows also plain NMEA over TCP on port 10110.

Both only answer on the same computer. Programs that can only read a COM port don't work on Windows, that would need another driver.

## How it works on Windows

The panel writes to `HKLM\SOFTWARE\RhinoGPS`, which only admins can change. The driver reads latitude and longitude from there and hands them back as the GPS fix. The service moves the position, runs the feed, changes the hosts file and turns Windows' own location lookup off while RhinoGPS is on. The browser button can only tell the service one of three things: Fixed, Moving or Off.

To build it you need `gcc` from winlibs.com, and Visual Studio 2022 with the WDK for the driver. Run `mingw32-make` in a developer prompt, everything ends up in `bin\RhinoGPS`. The driver is Microsoft's gnssUmdf sample with the fixed location swapped for the registry values, its own notes are in `gnss\ReadMe.md`.

## Linux

The same panel, made with GTK 3, and a service that passes the location on to:

- GeoClue, the location service Firefox and desktop programs ask
- gpsd, for navigation programs
- Brave and Chromium, through the extension, because they don't use GeoClue

It needs GeoClue 2.7 or newer, with a permission agent in your session. Xfce and GNOME start one. On a bare window manager run `/usr/libexec/geoclue-2.0/demos/agent`, without it GeoClue doesn't answer programs.

Download `RhinoGPS-linux-amd64.tar.gz` from the [releases](https://github.com/udp241/RhinoGPS/releases), then:

```
sudo apt install make geoclue-2.0 gpsd
tar xf RhinoGPS-linux-amd64.tar.gz
cd RhinoGPS
sudo make install
```

To build it yourself, also install `build-essential pkg-config libgtk-3-dev` and run `make` in the source folder before `sudo make install`.

Only `sudo make install` asks for a password. After that, members of the `sudo` group can use the panel as it is (`sudo make install GROUP=wheel` for another group). Restart your browsers once so they pick up the extension and settings. `sudo make uninstall` puts everything back.

Programs that only want a rough location, like weather, get nothing while the mode is Moving GPS, because GeoClue doesn't ask a GPS for that.

Firefox also has its own location lookup, `/etc/firefox-esr/rhinogps.js` turns that off. If your Firefox doesn't read that folder, set `geo.provider.geoclue.mls_fallback_timeout_ms` to 0 in `about:config`.

For other Chromium browsers load `extension` as an unpacked extension and copy `/etc/chromium/native-messaging-hosts/com.udp241.rhinogps.json` to that browser's folder.

If AppArmor is on, GeoClue also needs this line in `/etc/apparmor.d/local/usr.libexec.geoclue` for Moving GPS:

```
/run/rhinogps/nmea.sock rw,
```
