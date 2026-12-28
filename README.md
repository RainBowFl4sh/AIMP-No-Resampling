# Prevent Resampling for AIMP

**Prevent Resampling** is an AIMP plugin by **Fl4sh** that switches your audio output to the **sample rate of every track**. A 44.1 kHz album plays at 44.1 kHz, a 96 kHz album at 96 kHz: Windows, Voicemeeter and your DAC follow the music, and nothing gets resampled on the way.

It works with **WASAPI shared**, **Voicemeeter** (engine rate and the Windows format of all hardware outputs A1–A5), **ASIO**, **WASAPI exclusive** and **DirectSound** on Windows (there it changes AIMP's own output rate on the fly, without restarting AIMP), and with **PipeWire** (also with **Pulsemeeter**, the Linux counterpart of Voicemeeter), **ALSA** and **PulseAudio** on Linux, where it changes AIMP's own rate the same way and sets PipeWire to it. Everything is set up directly in AIMP under *Preferences → Plugins → Prevent Resampling*; AIMP's menu and hotkeys switch it on and off, and the **audio chain** window shows the whole way of the playing track from the file to your headphones, with every step that changes the signal. Supported: **AIMP 4.70, 5 and 6** (Windows 32/64 bit, AIMP 6 also on Linux).

<p align="center">
  <img src="docs/screenshots/chain-bit-perfect.png" width="300" alt="Audio chain window: bit-perfect">
  <img src="docs/screenshots/chain-not-bit-perfect.png" width="300" alt="Audio chain window: AIMP resamples 44.1 kHz to 48 kHz while the plugin is disabled">
</p>

> [!WARNING]
> **The plugin is disabled after installation.** Enable it under *Preferences → Plugins → Prevent Resampling → General*.
>
> **Only use it while you are listening to music and nothing else.** The plugin changes the sample rate of your audio devices (and of Voicemeeter) with every track. If other applications play sound at the same time (games, videos, voice calls), they are affected too: short dropouts, devices re-opening, sometimes the wrong pitch. In that case disable the plugin and let Windows (on Linux PipeWire) and AIMP resample — that is what resampling is for.

## Contents

- [Installation](#installation)
- [First steps](#first-steps)
- [The settings page](#the-settings-page) — [General](#general) · [Output](#output) · [ASIO / Exclusive](#asio--exclusive) · [Voicemeeter](#voicemeeter) · [Advanced](#advanced) · [About](#about)
- [Menu and hotkeys](#menu-and-hotkeys) · [Audio chain](#audio-chain)
- [How it works](#how-it-works)
- [Bit-perfect playback — what it needs](#bit-perfect-playback--what-it-needs)
- [Known limitations](#known-limitations) · [Troubleshooting](#troubleshooting)
- [Building](#building) · [Tests](#tests) · [Changelog](CHANGELOG.md)

## Installation

**Supported AIMP versions**

| AIMP | Windows 32 bit | Windows 64 bit | Linux (native) | Tested with |
|---|---|---|---|---|
| **6.x** | ✔ | ✔ | ✔ | 6.00 RC 2 (build 3103 / 3105) |
| **5.x** | ✔ | ✔ | – | 5.40 (build 2731) |
| **4.x** (4.70 or newer) | ✔ | – (AIMP 4 is 32 bit only) | – | 4.70 (build 2254) |
| 3.x | ✘ | – | – | 3.60: its plugin interface has no settings pages and no thread service |

All functions work in AIMP 4, 5 and 6: switching, Voicemeeter, restoring on exit, the AIMP restart for ASIO / exclusive / DirectSound, the menu entries and hotkeys, the audio chain, updates and the settings page. The only differences in AIMP 4: the plugin cannot change AIMP's output device (see [Output](#output)), and the Output tab scrolls with its scroll bar only (AIMP 4 does not pass the mouse wheel on to it).

**Linux:** since 2.9 AIMP 6 for Linux has the same functions as on Windows — AIMP's own rate without restart (and native `"Auto *"` for ALSA direct on AIMP 6.00 RC 2+), the legacy restart, the highest rate, the bit-perfect mode with *Restart AIMP now*, the audio chain, menu, hotkeys and updates. Instead of Voicemeeter, **Pulsemeeter** is recognised (see [Pulsemeeter](#pulsemeeter-linux)). Only what does not exist on Linux is left out: the Windows device options, ASIO and the still image of the seamless restart. Tested with AIMP 6.00 RC 2 (`.deb`, build 3103) on PipeWire 1.0.

**Windows:** 7, 8.1, 10 and 11 (32 and 64 bit). The plugin uses no Windows functions newer than Windows 7, and every AIMP version above was tested with Windows 7, 8, 8.1, 10 and 11 emulated by Wine (AIMP 6 itself does not start under Wine in the Windows 10/11 mode, with or without the plugin).

1. Download **`PreventResampling-<version>.aimppack`** from the [releases page](https://github.com/RainBowFl4sh/AIMP-No-Resampling/releases). One package for all platforms: Windows 32-bit, Windows 64-bit and Linux.
2. Open it with AIMP (double-click it, or drag it onto the AIMP window) and confirm the installation.
3. **Restart AIMP.** AIMP only loads new plugins at start-up.

> [!IMPORTANT]
> **Always install and update with the `.aimppack`.** Copying the DLL by hand over an installed version fails while AIMP is running, because Windows does not let anyone overwrite a loaded DLL. The package contains the 32-bit and 64-bit Windows DLLs and the Linux library; AIMP picks the right one.

If you really want to install by hand, each release also has `…-win32.zip`, `…-win64.zip` and `…-linux-x64.zip` — pick the one that matches your AIMP (32 or 64 bit; *Help → About* in AIMP shows it). Each ZIP contains the folder `PreventResampling` with the plugin file directly inside. Close AIMP, extract the ZIP into AIMP's plugin folder and tick the plugin under *Preferences → Plugins* after the next start (AIMP does not enable plugins copied by hand):

| Platform | ZIP | Result |
|---|---|---|
| Windows 32 bit | `…-win32.zip` | `AIMP\Plugins\PreventResampling\PreventResampling.dll` |
| Windows 64 bit | `…-win64.zip` | `AIMP\Plugins\PreventResampling\PreventResampling.dll` |
| Linux 64 bit (AIMP 6) | `…-linux-x64.zip` | `~/.config/AIMP/Plugins/PreventResampling/PreventResampling.so` |

The plugin file must be **directly** in the `PreventResampling` folder — AIMP does not look into sub-folders such as `x64` (that layout only exists inside the `.aimppack`). On Windows you can also use the plugin folder in your profile, `%APPDATA%\AIMP\Plugins`, which is where AIMP itself installs `.aimppack` files.

**Updates** come the same way: the *About* tab finds a new release on GitHub, downloads the `.aimppack`, checks its SHA-256 checksum and opens it in AIMP. After you confirm the installation, the plugin notices the new files and **restarts AIMP by itself**, continuing the current track at the same position.

### Downloads
- `PreventResampling-<version>.aimppack` - AIMP 4.70, 5 and 6 (Windows 32 / 64-bit and Linux), install by double-click or in AIMP
- `PreventResampling-<version>.aimppack.sha256` - checksum of the package (the update check on the About tab uses it)
- `PreventResampling-<version>-win64.zip` / `PreventResampling-<version>-win32.zip` - manual install (32-bit also for AIMP 4)
- `PreventResampling-<version>-linux-x64.zip` - AIMP for Linux, manual install

If you like the plugin and want to say thanks: [Support it via PayPal](https://www.paypal.com/donate/?hosted_button_id=TNTR6BR72JZ6E) - completely optional, bug reports and translations help just as much.

## First steps

1. Open *Preferences → Plugins → Prevent Resampling* (or the gear button next to the plugin in the plugin list).
2. **General:** read the warning and tick *Enable Prevent Resampling*.
3. **Output:** leave *Output type* on *Automatic*. The plugin reads AIMP's output device and knows what to switch.
4. **Voicemeeter users:** tick *Auto restart audio engine (all devices)* in Voicemeeter's own settings (see [Voicemeeter](#voicemeeter)).
5. **ASIO / WASAPI exclusive / DirectSound users:** nothing to set up — the plugin changes AIMP's own rate for every track (see [ASIO / Exclusive](#asio--exclusive)).
6. Play some music and scroll down the *Output* tab to the status and the [audio chain](#audio-chain): *Bit-perfect* means the samples of the file reach your device unchanged. If not, it tells you what changes them. The *Advanced* tab has the details and the log.

## The settings page

The page uses AIMP's own controls, so it follows your skin and works on Windows and Linux. Its layout matches the author's Discord Rich Presence plugin.

### General

<img src="docs/screenshots/settings-general.png" width="640" alt="General tab">

- **Enable Prevent Resampling**: off after installation.
- **Fall back to integer multiples**: if a device cannot play a rate, the plugin picks a multiple of the same family (44.1 → 88.2 → 176.4 kHz, 48 → 96 → 192 kHz) instead of giving up.
- **Restore the original sample rates when AIMP closes**: Windows devices and Voicemeeter go back to the rates they had before the session — also if you disabled the plugin meanwhile. A restart by the plugin itself (ASIO / exclusive) does *not* restore, so the restarted AIMP does not have to switch again.
- **Highest sample rate**: *No limit* (default), 384, 192, 96 or 48 kHz. A track above it is played at the highest rate of its family that fits (192 → 96, 176.4 → 88.2, 352.8 → 88.2 kHz with 96 kHz) and AIMP converts it to that rate — useful for DACs, USB or Bluetooth devices and Voicemeeter set-ups that should not run at very high rates. Rates of no family (e.g. 64 kHz) become the limit itself.
- **Do not switch for lossy formats**: MP3, AAC, Ogg Vorbis, Opus, WMA, Musepack and other lossy formats play at the current rate. AIMP's codec name decides, so FLAC in an `.ogg` or ALAC in an `.m4a` file still switches.
- **Do not switch for these folders or playlists**: entries separated by `;`, e.g. `D:\Audiobooks; Podcasts; Chill-out`. A full path also covers its subfolders; a name matches every folder of that name anywhere in the path and every playlist of that name. *Folder...* adds a folder with AIMP's folder dialog. The log names the entry that matched.

### Output

<img src="docs/screenshots/settings-output.png" width="640" alt="Output tab, scrolled through: settings, bit-perfect status and the audio chain">

- **AIMP output device**: the same setting as *Playback → Output* in AIMP. It is only changed if you pick a different device here. In AIMP 4 the list is greyed out and only shows AIMP's current output — choose the device in AIMP's own settings there.
- **Output type**: *Automatic* (recommended) detects WASAPI shared, WASAPI exclusive, ASIO or DirectSound from AIMP's output — on Linux PipeWire, ALSA direct (AIMP opens the sound card itself, `hw:`) or PulseAudio. You can force a type if detection fails.
- **Windows device** (Windows only): the device whose Windows format is switched for WASAPI shared and DirectSound. *Automatic* takes it from AIMP's output, otherwise the Windows default device.
- **Additional devices to switch** (Windows only): parts of device names separated by `;` (e.g. `FiiO; Realtek Digital`), switched together with the main device.
- **Bit depth follows the track too** (off by default): in WASAPI shared mode the Windows format of the device also gets the track's bit depth (16, 24 or 32 bit), if the driver accepts it; otherwise the bit depth stays as it is. Not used with Voicemeeter (it mixes in 32-bit float) or for lossy formats, which have no bit depth of their own.
- **Bit-perfect mode**: one tick switches off everything in AIMP that changes the signal (crossfade, equalizer, sound effects incl. stereo enhancer, ReplayGain, peak normalization, loudness compensation). Two more options appear: **volume to 100 %** and **no gapless playback** (AIMP's short pause between tracks). Unticking brings your previous AIMP settings back, also after AIMP was restarted. The mode only works while the plugin is enabled: with the plugin disabled it is greyed out and AIMP keeps (or gets back) its own settings — see [below](#bit-perfect-playback--what-it-needs).
- **Status and audio chain** below the settings (the tab scrolls; the first step already shows at the bottom edge): a sign and one centred line say whether the playing track reaches your device bit-perfect — and if not, what changes it: green *Bit-perfect*, yellow *No resampling, but not bit-perfect: AIMP equalizer* (the rate is kept, but something changes the samples) or red *Not bit-perfect: AIMP resamples 96 kHz → 44.1 kHz* (resampled somewhere). Without a track it shows whether AIMP itself would change the sound. Below it follows the [audio chain](#audio-chain) with every step.
- After **Restart AIMP now** the settings open again on the same tab, and an open audio chain window comes back too.

### ASIO / Exclusive

<img src="docs/screenshots/settings-asio-exclusive.png" width="640" alt="ASIO / Exclusive tab">

With ASIO, WASAPI exclusive (event / push) and DirectSound, AIMP plays with its **own fixed rate** (*Preferences → Sound Output*, `AIMPSoundOut\DeviceFreq` in `AIMP.ini`), and AIMP gives plugins no way to change it. Since 2.8 the plugin changes it anyway, **without restarting AIMP** — the same way you would do it by hand:

1. If devices behind AIMP have to change, they go first: Voicemeeter's engine rate and its hardware outputs A1–A5, or the Windows device for DirectSound (playback pauses for a moment then, as in WASAPI shared mode).
2. The plugin opens AIMP's preferences **invisibly** in the background (no window, no taskbar button, no focus change) on the *Sound Output* page (when you open them yourself, they still show the page you used last), reads AIMP's rate list for the output, picks the track's rate, presses *Apply* and closes them again. AIMP changes its output on the fly. This takes well under a second; `AIMP.ini` is not edited.
3. It checks AIMP's setting afterwards. With *Voicemeeter Virtual ASIO*, AIMP and Voicemeeter's engine must run at exactly the same rate, otherwise the music plays too fast or too slow: the plugin compares them, and if AIMP could not take the new rate, the devices go back to AIMP's rate.

Only rates that AIMP offers for the device are used. If the device cannot play the track's rate, AIMP gets the best rate it offers: an integer multiple of the track's rate, or the next lower rate of the same family (192 → 96 → 48 kHz). While **AIMP's preferences are open** on your screen, the plugin does not touch them; AIMP's rate follows as soon as you close them. This is always on while the plugin is enabled.

**Legacy method — Switch AIMP's rate directly instead of AIMP 6 Auto (keeps gapless)** (off by default): on AIMP 6.00 RC 2+, AIMP's built-in `"Auto *"` mode disables gapless playback and crossfade even between tracks with the same sample rate. Tick this option to keep the plugin's direct live rate switching (method before 2.9.1) instead of `"Auto *"` so gapless playback and crossfade keep working on matching rates.

**Legacy method — Restart AIMP instead** (off by default): the method of earlier versions, for set-ups where the new way does not work. While ticked, it replaces the new method:

1. The plugin stops playback and remembers the track and the position.
2. It starts a small helper (`rundll32 PreventResampling.dll,RestartAimp …`) and closes AIMP. Windows and Voicemeeter keep the new rate.
3. The helper waits until AIMP has exited, writes the new rate into `AIMP.ini` (keeping the file's encoding) and starts AIMP again.
4. The track continues at the same position. A safety check prevents restart loops if AIMP does not take the new rate.

Expect a short interruption on every rate change. In rare cases AIMP may not come back by itself or settings may be lost — keep a backup of `AIMP.ini`. **Seamless restart**: right before AIMP closes, the helper takes a still image of AIMP's windows and shows it in exactly the same place, so AIMP seems to stay open. The image fades out as soon as the new AIMP window is on screen. Audio still pauses during the restart, and the taskbar button and tray icon disappear for a moment.

**ASIO driver** and **Set the ASIO driver's rate directly** are only needed if AIMP does not set the driver's rate itself.

**On Linux** the tab is called **AIMP rate**. AIMP for Linux plays *every* output with its own fixed rate (*Preferences → Sound Output → Parameters*), so the plugin changes it for every track exactly as described above: PipeWire is set to the new rate at the same time (`clock.force-rate`), AIMP's preferences are used invisibly (the window is never shown, gets no taskbar entry and never takes the focus), and the track keeps playing. Only rates the sound card offers are used: PipeWire lists them, and for a card AIMP opens directly (`hw:`) the kernel does. The legacy method works on Linux too: a small helper process waits until AIMP has closed, writes the new rate into `AIMP.ini` and starts AIMP again (without a still image).

### Voicemeeter

<img src="docs/screenshots/settings-voicemeeter.png" width="640" alt="Voicemeeter tab">

Only relevant if you use **Voicemeeter** (Standard, Banana or Potato; VB-Audio, Windows only). When AIMP plays into one of Voicemeeter's virtual devices (VAIO, AUX, VAIO3 or *Voicemeeter Virtual ASIO*), the plugin:

- sets the **engine sample rate** (`Option.sr`) to the track's rate (44.1 / 48 / 88.2 / 96 / 176.4 / 192 kHz),
- lets the **ASIO device on A1** follow that rate (`Option.ASIOsr`),
- switches the **Windows format of all hardware outputs A1–A5** that have a device (A1–A2 Standard, A1–A3 Banana, A1–A5 Potato), so every DAC runs at the track's rate. Voicemeeter often names devices differently than Windows (A1 "FiiO ASIO Driver" ↔ "Speakers (FiiO KA11)"); the plugin matches them by name,
- restarts the engine only when its rate or a device format really changed, and waits until it runs at the new rate.

With **Switch all hardware outputs** ticked, single outputs can be ticked off: **A2**, **A3** (Banana) and **A2–A5** (Potato) appear below it; A1 is always switched. Every extra output adds its own switching time (Windows needs up to a second for some devices, e.g. Realtek speakers), so untick outputs you rarely use — the tab notes this while the option is ticked.

If AIMP plays straight to a device (DirectSound or WASAPI) that a running Voicemeeter uses on one of its outputs, the plugin leaves that device's Windows format alone: changing it would make AIMP report *Device is busy*. The log names the device once.

> [!IMPORTANT]
> Tick **"Auto restart audio engine (all devices)"** in Voicemeeter's settings. Without it, outputs on WDM (e.g. A2) can turn red after a rate change. Voicemeeter's API has no parameter for this option, so the plugin cannot set it for you.

The **A1 output device** list (WDM / KS / MME / ASIO) comes straight from Voicemeeter; the choice is sent to Voicemeeter when you click *Apply*. The plugin never starts Voicemeeter. If it is not installed or not running, this part stays inactive; if Voicemeeter is started while AIMP runs, the plugin notices it within a few seconds and switches the current track. The same happens when you pick another device for A1–A5 in Voicemeeter or change its engine rate while a track plays: the plugin checks the track again within two seconds. Do not use Voicemeeter's equalizer or other effects on the bus and keep its fader at 0 dB for bit-perfect output. The tab is only shown where Voicemeeter is installed (so never on Linux); without Voicemeeter the plugin does not mention it anywhere. On Linux, Pulsemeeter takes Voicemeeter's place (below).

#### Pulsemeeter (Linux)

**Pulsemeeter** is the Linux counterpart of Voicemeeter: virtual inputs (like VAIO / AUX), hardware outputs A1, A2 … and a mixer. Unlike Voicemeeter it has no engine of its own: its virtual devices live inside PipeWire and run at PipeWire's rate, which the plugin sets anyway. So there is nothing extra to switch and no tab for it — the plugin only has to know about it:

- When AIMP plays into one of Pulsemeeter's virtual inputs (as the default output, or moved there in the desktop's sound settings), the plugin follows the route to the **real device behind it** (A1) and picks a rate that device offers, the same way as without Pulsemeeter.
- The audio chain shows a **Pulsemeeter** step: the virtual input, its volume, the volume of the route to A1 (if *per-route volume* is used) and the device it plays to. Below 100 % these volumes change the samples. Pulsemeeter's equalizer and effects are not checked; leave them off for bit-perfect output.
- If Pulsemeeter is set up but AIMP plays straight to a device, the step says *Not involved*. Virtual devices made by hand (e.g. with qpwgraph or `pw-loopback`) are shown as *Virtual devices*.

Tested with Pulsemeeter 2.2 on PipeWire 1.0.

### Advanced

<img src="docs/screenshots/settings-statistics.png" width="640" alt="Advanced tab">

- **Automatic timing based on your hardware**: the plugin detects CPU threads, clock and RAM and picks how long to wait after a switch (see [Timing](#timing-and-hardware-detection)). Turn it off to set a fixed settle time.
- **Language**: *Automatic* follows AIMP's language (English, German, Russian and Ukrainian are translated; every other language shows English), or pick one of the four. The new language is shown at once and stored with *OK* / *Apply*. The log stays English.
- **Back to the start-up rates after a pause of (s)** (off by default, 30 s): when nothing plays for this long (stopped or paused), AIMP, Voicemeeter and the Windows devices go back to the rates they had before the plugin changed them, so other programs run at your usual rate again. The next track switches as usual. Switching the plugin off (General tab, AIMP's menu or the hotkey) does the same right away.
- **Switch before the next track starts** (off by default): near the end of a track the plugin looks at the next one in AIMP's queue. If it needs another rate, AIMP stops after the current track, the plugin switches and then starts the next track, so it is never played at the old rate first. Only for automatic track changes; AIMP's own *stop after track* is left alone. With AIMP's crossfade the plugin looks before the crossfade begins, and the current track ends without being mixed into a next track with another rate.
- **Settings file**: *Export...* saves the plugin's settings (the `[PreventResampling]` section, as shown on the page) to a file of your choice, *Import...* loads such a file and saves it right away, *Open folder* opens the folder of the settings file and the log.

The rest of the tab shows the statistics:

- **Now playing**: AIMP output, detected mode, track (rate / bits / channels), AIMP's own rate, the output rate with a *bit-perfect* or *integer multiple* note, the device chain, Voicemeeter status (if it is installed) and the timing profile.
- **Counters**: analysed tracks, switches, already matching, failed, Voicemeeter restarts (if it is installed), AIMP rate changes (without restart; AIMP restarts of the legacy method are shown once there are any), switch time (last / average).
- **Track sample rates**: how your library is distributed (e.g. 44.1 kHz: 43 (86 %)).
- **Recent events**: the latest log lines.
- **Test format** switches the Windows default format back and forth once and writes every step to the log, which helps with troubleshooting.

### About

<img src="docs/screenshots/settings-about.png" width="640" alt="About tab">

Version and platform, the author, *Support this plugin* (a PayPal donation link, entirely optional), links to this repository (*GitHub page*, *All releases*, *Report a problem*), the **update check** (at every AIMP start, once a day / week / month, or off; *Check now*; *Install updates automatically*, once per version) and the complete changelog with the installed version on top. Updates are downloaded through AIMP's own HTTP client (AIMP's proxy settings apply) and only installed after the SHA-256 checksum matches.

## Menu and hotkeys

AIMP's main menu and the menu of the tray icon have a **Prevent Resampling** entry:

- **Enabled** switches the plugin on or off without opening the settings (the same as the tick on the General tab). AIMP shows *Prevent Resampling is on* or *… is off* for two seconds, and switching on checks the playing track right away.
- **Audio chain...** opens the [audio chain](#audio-chain) window.
- **Settings...** opens the plugin's settings page.

<img src="docs/screenshots/menu.png" width="300" alt="AIMP's main menu with the Prevent Resampling entry: Enabled, Audio chain..., Settings...">

For hotkeys, open *Preferences → Player → Hot keys* (or *Hotkeys* in AIMP's main menu): the group **Prevent Resampling** has *Switch on / off* and *Show the audio chain*. No keys are set by default, so nothing clashes with AIMP's own hotkeys or those of other plugins — pick the ones you like. Like every AIMP command they can be local keys (while AIMP has the focus) or global keys.

## Audio chain

The **audio chain** (at the bottom of the Output tab, and as a window of its own from the menu or by hotkey — both look the same; the window does not block AIMP, so the player stays usable while it is open) shows the way of the playing track from the file to the device you hear, one step below the other, each with its own symbol and its details:

| Step | Shows |
|---|---|
| **Track** | file name, format (codec, channels, bit rate), sample rate, bit depth; lossy formats, internet streams and exceptions are marked |
| **AIMP sound processing** | equalizer (with its strongest band), sound effects, volume levelling (ReplayGain, normalization, loudness compensation), crossfade, gapless playback and resampling to AIMP's own rate |
| **AIMP volume** | AIMP's volume: anything below 100 % changes the samples |
| **AIMP output** | the output AIMP plays into, its type (WASAPI shared / exclusive, ASIO, DirectSound, PipeWire, ALSA), the rate and who set it (the plugin or AIMP's fixed rate) |
| **Windows** | the default format of the device in WASAPI shared and DirectSound mode (rate, bit depth), how Windows mixes, its volume, muting and audio enhancements; not involved with ASIO / exclusive |
| **PipeWire** (Linux) | the graph rate (set by the plugin or chosen by PipeWire), compared with AIMP's rate; AIMP's stream volume and the device's software volume in PipeWire (below 100 % they change the samples), muting, Bluetooth (compressed again); a second conversion if the sound card runs at another rate |
| **PulseAudio** (Linux) | PulseAudio's rate and whether it follows AIMP (`avoid-resampling = yes`) |
| **ALSA** (Linux) | ALSA direct: AIMP opens the sound card itself, no sound server in between |
| **Pulsemeeter** (Linux) | the virtual input AIMP plays into, its volume and the route volume (below 100 % they change the samples), the device it plays to; runs at PipeWire's rate, so nothing is resampled |
| **Voicemeeter** | the engine rate, if AIMP plays into Voicemeeter |
| **Device** | the device that is heard (for Voicemeeter the device on A1) with its rate — on Linux the rate the sound card really runs at, read from the kernel (`/proc/asound`) |
| **Result** | green *Bit-perfect*; yellow *Almost bit-perfect* (only hints, e.g. crossfade, muted or enhancements that may be on) or *No resampling, but not bit-perfect* (e.g. equalizer, ReplayGain, volume below 100 %); red *Not bit-perfect* when the track is resampled anywhere, with all reasons |

<p align="center">
  <img src="docs/screenshots/chain-bit-perfect.png" width="270" alt="Bit-perfect">
  <img src="docs/screenshots/chain-voicemeeter.png" width="270" alt="No resampling, but not bit-perfect: ReplayGain and volume, with Voicemeeter">
  <img src="docs/screenshots/chain-not-bit-perfect.png" width="270" alt="Not bit-perfect: AIMP resamples, the plugin is disabled">
</p>

Every step has a symbol in a coloured circle: green for unchanged, red for a step that changes the signal, yellow for a hint, blue for information. Inside a step, values that change the signal are red and hints yellow (the plugin draws these itself, so the skin's accent colour does not tint them). The chain follows the playing track while the tab or the window is open and is updated at once when a track starts, pauses or stops; the window is as high as the chain and grows or shrinks with it, so nothing needs scrolling. Steps that do not take part are marked *Not involved* (Windows with exclusive / ASIO, Voicemeeter or Pulsemeeter when AIMP does not play into it); Voicemeeter and Pulsemeeter are left out only where they are not installed. If AIMP restarts (*Restart AIMP now*, legacy method), an open window comes back at the same place. Voicemeeter's equalizer, effects and faders are not visible to the plugin; the window reminds you of them.

## How it works

1. When a track starts playing, the plugin reads its sample rate, bit depth, channels and codec. A track that AIMP restored from the last session is checked as soon as you press play. Internet streams and the [exceptions](#general) are not switched, and a rate above the *highest sample rate* is lowered within its family.
2. It detects the output type from AIMP's output device:

| Output | What happens | AIMP's own rate |
|---|---|---|
| **WASAPI shared** | The Windows "default format" of the device is set to the track's rate. | Not used |
| **WASAPI exclusive** (event / push) | AIMP opens the device itself. On AIMP 6.00 RC 2+ (without exceptions or the legacy direct-rate option) the plugin switches AIMP once to its native `"Auto *"` mode and lets AIMP switch rates directly while Voicemeeter, Windows devices, bit-perfect mode and the audio chain keep running. If a maximum sample rate is set, tracks within the limit still use `"Auto *"`; tracks above the limit temporarily switch to the best integer-ratio rate within the limit (e.g. 192 → 96 kHz, 176.4 → 88.2 kHz) and return to `"Auto *"` afterwards. On AIMP 4 / 5 / older AIMP 6 builds the plugin switches AIMP's rate directly. | Native `"Auto *"` (AIMP 6 RC 2+) or changed without restart |
| **ASIO** | Works the same way as WASAPI exclusive on AIMP 6.00 RC 2+ (native `"Auto *"`, with per-track integer-ratio override above `MaxRate`). With *Voicemeeter Virtual ASIO*, Voicemeeter's engine and hardware outputs are still switched by the plugin while AIMP stays on `"Auto *"` and reopens at the new rate. With forced direct ASIO control or on AIMP 4 / 5 / older AIMP 6 builds, the plugin switches AIMP's fixed rate directly. | Native `"Auto *"` (AIMP 6 RC 2+) or changed without restart |
| **DirectSound** | The Windows default format is switched, and AIMP's own fixed rate as well. | Changed without restart |
| **PipeWire** (Linux) | AIMP for Linux plays every track with its own fixed rate (*Sound Output → Parameters*). The plugin changes that rate and sets the PipeWire graph to the same rate with `pw-metadata -n settings 0 clock.force-rate <Hz>`, so neither resamples. Released when AIMP closes or the plugin is switched off. | Changed without restart |
| **ALSA direct** (Linux) | AIMP opens the sound card itself (`hw:` / `CARD=`). On AIMP 6.00 RC 2+ (without exceptions) the plugin switches AIMP once to its native `"Auto *"` mode (with per-track integer-ratio override for tracks above a configured maximum sample rate); otherwise the plugin changes AIMP's rate without restart. | Native `"Auto *"` (AIMP 6 RC 2+) or changed without restart |
| **PulseAudio** (Linux, without PipeWire) | Nothing can be set from outside; PulseAudio follows AIMP's rate only with `avoid-resampling = yes` in `/etc/pulse/daemon.conf` (otherwise it converts everything to its default rate — the log and the chain say so). | Changed without restart |

3. It picks a rate that **all** devices in the chain support, or an integer multiple of the same family.
4. If everything already matches, **nothing** happens: albums with one rate play without any gap.
5. Otherwise it pauses briefly, switches (hardware first, the device AIMP plays into last), restarts Voicemeeter if needed and continues the track **at the same position**. Music that you paused or stopped is never started by the plugin.
6. While the track plays, the plugin watches the output: another device in AIMP, a new Windows default device (e.g. headphones plugged in), another format chosen in Windows, another device or engine rate in Voicemeeter, or (Linux) another default output in the desktop's sound settings. The track is then checked again right away instead of only with the next track — at most three times per track, so a device that keeps changing cannot start an endless loop.

### Timing and hardware detection

Every change ends with a line `Timing: ...` in the log: how long each step took (stopping playback, devices — each with its own time —, Voicemeeter, AIMP's rate, the settle time) and how long the music was silent. Since **2.8.1** the steps run at the same time where possible (devices, Voicemeeter and AIMP's rate) and without fixed waiting steps. Compared with 2.8.0, measured with the same settings on Windows 11 with a FiiO KA11 (UAC 1.0):

| Output | 2.8.0 | 2.8.1 | Faster by up to |
|---|---|---|---|
| ASIO → Voicemeeter Virtual ASIO (Banana), silence | 1.64 s | 1.03 s | **37 %** |
| DirectSound to the DAC, track start until music plays again | 1.29 s | 0.98 s | **24 %** |
| DirectSound to the DAC, silence | 1.11 s | 0.97 s | 13 % |
| WASAPI exclusive to the DAC, switching time (the track keeps playing) | 0.98 s | 0.84 s | 14 % |

With Voicemeeter, most of the remaining time is Voicemeeter's own engine restart (about 0.55 s) and AIMP applying its new rate (about 0.7 s, at the same time). AIMP's *Pre-load next track* option makes no difference (measured: 1036 vs. 1034 ms).


| Profile | Typical hardware | Settle time | Voicemeeter polling |
|---|---|---|---|
| **Fast** | ≥ 8 threads, ≥ 2.8 GHz, ≥ 8 GB RAM | ~80 ms | starts after 30 ms |
| **Normal** | everything in between | ~160 ms | starts after 60 ms |
| **Conservative** | ≤ 2 threads, < 1.8 GHz or < 4 GB RAM | ~320 ms | starts after 120 ms |

## Bit-perfect playback — what it needs

The plugin keeps the output at the track's sample rate. For a truly bit-perfect signal, AIMP must not change the samples either:

- switch off **crossfade**, the **equalizer** and **DSP effects**, **normalisation / ReplayGain**, and keep AIMP's **volume at 100 %**;
- **gapless** playback keeps working between tracks with the same rate. When the rate changes there is a short pause, because the device has to be reopened. That is intended: tracks with different rates cannot be blended bit-perfectly.

The **bit-perfect mode** on the Output tab does all of this with one tick. Crossfade, equalizer, effects, volume and the pause between tracks change at once. ReplayGain, peak normalization, loudness compensation and the voice remover are only read by AIMP at start-up: the plugin writes them into AIMP.ini after AIMP has closed, so they follow with the next start (*Restart AIMP now* does it right away). The previous values are kept in the plugin's settings file (section `[BitPerfectSaved]`) until the mode is switched off again. In Voicemeeter, do not use its equalizer or other effects on the bus and keep the fader at 0 dB.

With crossfade or effects on, playback is **not** bit-perfect, and the plugin then only prevents resampling. Voicemeeter works internally with 32-bit float, so strictly bit-perfect is only the direct path (exclusive / ASIO without Voicemeeter); with Voicemeeter there is at least no resampling.

## Settings file and log

Both files are in AIMP's profile folder, next to `AIMP.ini`:

| Platform | Settings | Log |
|---|---|---|
| Windows | `%APPDATA%\AIMP\PreventResampling.ini` | `%APPDATA%\AIMP\PreventResampling.log` |
| Windows, portable AIMP | `<AIMP folder>\Profile\PreventResampling.ini` | `<AIMP folder>\Profile\PreventResampling.log` |
| Linux | `~/.config/AIMP/PreventResampling.ini` | `~/.config/AIMP/PreventResampling.log` |

Versions before 2.6.1 kept the settings in `%APPDATA%\AIMP` even for a portable AIMP; a portable AIMP takes that file over once, on its first start with 2.6.1.

The settings file is created with all defaults on the first start (plugin **disabled**, legacy AIMP restart **off**). Its sections are `[PreventResampling]` (options), `[Statistics]` (counters), `[Updates]` (last update check) and, only for a moment during a restart by the plugin, `[Session]`. Delete the file to reset everything. The log shows start-up, detected hardware and devices, chosen rates and every switch, including the restart helper's steps.

## Known limitations

- The Windows device format can only be changed through the **undocumented** `IPolicyConfig` interface. Windows updates may break it.
- In shared mode and with Voicemeeter the track is paused briefly on a rate change, because AIMP opens the device before the plugin knows the rate.
- ASIO / WASAPI exclusive / DirectSound: AIMP's own rate is changed through AIMP's preferences window, the only way AIMP offers. It depends on that window (its page and controls); a future AIMP version may need an update of the plugin. Then tick the legacy method until it is there.
- Internet radio and other streams (URLs) are never switched: switching would interrupt the stream (and with the legacy restart method restart AIMP on every station). They play at the current rate; the log says *internet stream - not switched*.
- ASIO: most drivers allow only one client. *Set the ASIO driver's rate directly* only works if AIMP releases the driver when stopping.
- Bit depth following the track only works in WASAPI shared mode and only with drivers that accept the format; Wine (used for the tests) cannot change Windows device formats at all.
- Linux: AIMP's own rate is changed through AIMP's preferences window, as on Windows. AIMP for Linux always runs on X11 (on a Wayland desktop through XWayland), which the plugin needs for that; if a future AIMP build works differently, the plugin keeps PipeWire at AIMP's rate and says so in the log — tick the legacy method on the *AIMP rate* tab then. Plain PulseAudio cannot be switched from outside: set `avoid-resampling = yes` in `/etc/pulse/daemon.conf`. PipeWire's rate is set with `pw-metadata` (package `pipewire-bin` on Debian/Ubuntu, `pipewire-utils` on Fedora); the plugin also reads `pw-dump` and `pactl` for the audio chain.

## Troubleshooting

- **Plugin does not appear in AIMP:** check that you use AIMP 4.70 or newer. Install it with the `.aimppack` and restart AIMP. When copying by hand, the plugin file has to be directly in `Plugins/PreventResampling/` (no `x64` sub-folder), the ZIP has to match your AIMP (32 or 64 bit), and the plugin has to be ticked under *Preferences → Plugins*.
- **Installing over an older version fails:** use the `.aimppack`, not the DLL. AIMP is running and holds the old DLL.
- **Nothing happens:** the plugin is off after installation — enable it on the *General* tab. Then check the *Advanced* tab or the log. With ASIO / WASAPI exclusive / DirectSound the log shows each change of AIMP's rate (*AIMP: 44.1 kHz -> 96 kHz without restart*) or why it was not possible.
- **Linux: "pw-metadata not found"** in the log: install `pipewire-bin` (Debian/Ubuntu) or `pipewire-utils` (Fedora/Arch: part of `pipewire`).
- **A Voicemeeter output turns red:** tick *Auto restart audio engine (all devices)* in Voicemeeter.
- **"No suitable rate":** the driver reports no support for the rate (and no multiple) in exclusive mode.
- **AIMP does not come back after a restart** (legacy method): start AIMP yourself. The log shows each step of the restart helper. Untick the legacy method if it happens again.
- **Something else:** [report a problem](https://github.com/RainBowFl4sh/AIMP-No-Resmapling/issues) and attach `PreventResampling.log`.

## Building

The AIMP SDK headers (AIMP 6.00 Beta 7) are in `sdk/`. To use another SDK copy, pass `-DAIMP_SDK_DIR=<SDK>/Sources/Cpp`.

**Windows** (Visual Studio 2022 + CMake + Git):

```bat
build.bat              :: builds 32 and 64 bit into dist\PreventResampling
build.bat "C:\aimp_sdk\Sources\Cpp"   :: use your own SDK copy
```

**Linux** (native plugin and Windows DLLs via MinGW):

```sh
sudo apt install cmake g++ pkg-config libcairo2-dev git   # cairo: required by the SDK, draws the About picture
./build.sh            # Linux .so + test
./build.sh all        # additionally Windows 32/64 bit (package mingw-w64)
```

GCC/MinGW release builds are optimised for size (`-Os`, unused code removed, no RTTI). The translations (`res/translations.txt`: English, German, Russian, Ukrainian, four lines per text) and the changelog are built in gzip-compressed (`generated/EmbeddedTexts.h`, made by CMake) and unpacked by `src/Inflate.h` when first needed.

**AIMP package:** `tools/make_aimppack.py --x86 <dll> --x64 <dll> --linux <so>` builds the `.aimppack` and its `.sha256`.

**GitHub Actions:** every push builds MSVC x64/Win32 (with an export check), Linux x64 with the mock test, MinGW x64/x86 and tests the 64-bit DLL under Wine, once more with a simulated Voicemeeter. The workflow never touches GitHub releases: they are created by hand with the tested `.aimppack`, its `.sha256` and the ZIPs. The update check reads the newest release and checks the `.aimppack` against GitHub's SHA-256 digest (or the attached `.sha256`).

## Tests

`tests/MockHost.cpp` is a minimal AIMP stand-in (with the UI mock `tests/mock_ui.h` from the Discord Rich Presence plugin). It loads the plugin, "plays" tracks, and checks the defaults, PipeWire calls, configuration, statistics, the four languages (layout and complete translations), export and import of the settings, the restart helper, the update check (including the restart after an update and a failed check), AIMP 4 without the output property, the menu entries and hotkey actions, the highest rate, the exceptions, output changes during a track, the audio chain (model and window), the built-in compressed texts, and a clean shutdown.

`tests/fakevm/FakeVoicemeeterRemote.c` is a stand-in for `VoicemeeterRemote(64).dll` that simulates Voicemeeter Banana and logs every call (`running=0` in `C:\vmfake.ini` simulates a Voicemeeter that is not started yet) — used to test the Voicemeeter chain in real AIMP builds under Wine (build with MinGW and `-shared -Wl,--kill-at`, register it like the real Voicemeeter under `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\VB:Voicemeeter {17359A74-1236-5467}`). `MockHost <dll> <folder> voicemeeter` runs the Voicemeeter scenario with it (engine rate, highest rate, another device on A1, an engine rate changed in Voicemeeter, restoring on exit); the build test does this under Wine with two PulseAudio null sinks as audio devices ("Voicemeeter Input (VB-Audio Voicemeeter VAIO)" and "FiiO KA11"). It also builds the settings page and checks its layout; `tests/render_layout.py <layout.txt> <folder>` draws that layout as one PNG per tab.

```sh
cmake -S . -B build -DAR_BUILD_TESTS=ON && cmake --build build && ctest --test-dir build --output-on-failure
```

## License

[MIT](LICENSE) © 2026 Fl4sh (RainBowFl4sh). The AIMP SDK headers in `sdk/` are not covered: they are © Artem Izmaylov and subject to AIMP's license. The `.aimppack` and every download contain the license as `LICENSE.txt`.
