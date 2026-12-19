# Savage Wind on PS5

The PS5 title reads your own Switch game packages and keys on your console, decrypting in memory. The release contains no game files or keys. Keep your packages, keys and generated files private. No PC build is required.

## What you need

- A jailbroken PS5 with homebrew enabled. Firmware 5.50 has been tested; other firmware is not qualified here.
- ShadowMountPlus and an ELF loader (elfldr).
- Your own base NSP or XCI, the 1.9.0 update NSP, and `prod.keys` dumped from your own Switch. Recommended: `prod.keys` dumped from a Switch on firmware 19.0.0. Optional DLC NSPs and `title.keys` may also be supplied. The game and keys are not included.
- Sufficient free console storage for the inputs, generated game code and caches.

## Install and start

1. Install the release's `PPSA90212` folder as `/data/homebrew/PPSA90212/` using your homebrew installation method.
2. Start elfldr (loopback port 9021). The title starts its bundled storage helper automatically when needed; loading
   the release's `storagebroker.elf` by hand still works. The helper serves storage over loopback port 9142.
3. Put your own base package, 1.9.0 update, optional DLC, `prod.keys`, and, if needed, `title.keys` in `/data/savagewind/import/`. Keep these inputs there: the title reads them on subsequent starts too.
4. Start Savage Wind from the PS5 home screen. The first start builds game code on the console, prepares shaders and generates home art and UI data. A progress screen shows the work. Allow roughly 11 minutes; time varies. Later starts are typically about 13–20 seconds with a warm cache.

The console generator keeps frequently used guest registers and flags in local variables by default, as the Alpha 5
desktop generator does. Updating the generator or its runtime headers invalidates the affected game-code cache, so the
next start rebuilds it on the console.

Output follows **Settings > Screen and Video > Video Output > Resolution** by default. Automatic and 2160p use 4K;
720p, 1080p and 1440p use their corresponding output sizes. Video > Output overrides this for the next start.
In `savagewind.ini`, `output` may be `auto`, `720p`, `1080p`, `1440p` or `4k`.

The home-screen icon and backgrounds are generated from your own game files and installed through the broker. The tile may not refresh until the console restarts. A custom `/data/savagewind/splash.jpg`, `.jpeg` or `.png` takes precedence over the generated splash. Set `home_art = 0` in `/data/savagewind/savagewind.ini` to restore the included neutral icon, remove the generated backgrounds and splash, and use the system background.

## Settings and storage

The game's Options menu has a PS5 Video page. Settings are stored in `/data/savagewind/savagewind.ini`; useful keys include `frame_rate` (e.g. `30`, `60`, or `off`), `vsync` (`on`, `fast`, `adaptive`, `off`), `hdr` (`auto`, `on`, `off`), `home_art` (0/1), `precompile_shaders` (0/1), `async_shaders` (0/1), and `gamecode_threads`. Changing settings can affect performance or start-up time.
Pressing Print Screen writes a screenshot to `/data/savagewind/screenshots/`.

When the game requests text entry, the PS5 inline keyboard opens with the existing text. Enter confirms the edited
text; closing the keyboard cancels and keeps the existing text. There is no global L3+R3 keyboard shortcut, so the
sticks retain their game bindings.

Video includes draw distance (Original, Medium, High) and haze; higher draw distances cost CPU and GPU time, and haze
changes apply at the next start. Their defaults are Original and 100% respectively. Colour offers grading presets,
exposure, contrast, saturation, temperature and LUTs, with three CC0 LUTs shipped in the title; your own `.cube` or
PNG LUT strips go in `/data/savagewind/luts/` (created at first use). Gameplay includes HUD size, the 1.9.0 text
languages including Thai, and Accessibility offers gameplay assists including damage multipliers, invulnerability,
unbreakable equipment, infinite arrows and infinite stamina.

The PS5 title uses the game's own Options screen (there is no F1 overlay). Desktop overlay-only features, including
Discord Rich Presence, achievements and their notifications, mods and bookmarks, are not part of this build; their
overlay tabs are absent and unsupported option rows are hidden. Save-profile conversion is also desktop-only.

The Video page's **Performance overlay** row (or **F10** on a keyboard) cycles Off, FPS and Full, and the choice is saved
as `perf_overlay` in `savagewind.ini`. FPS shows frame rate and frame time; Full adds a recent frame-time graph and the
console's CPU/SoC temperatures, CPU/GPU clocks, fan duty, power rails and CPU load, sampled by the storage helper. A
reading shows `--` when the helper or sensor is unavailable.

Asynchronous shaders are on by default on PS5: the game doesn't pause while a new shader compiles, so there is no
stutter the first time an effect appears, but that effect is skipped until its shader is ready (it pops in late) and a
picture the game draws only once, such as a save file's screenshot, can come out incomplete. Set `async_shaders = 0` (or
Video > Asynchronous shaders) to wait for every shader instead.

Sharp game text reconstructs the game's original bitmap glyphs at 4K. If you prefer the bundled Open Sans font (SIL Open
Font License 1.1) for Latin glyphs, set `sharp_text_font = 1` in `savagewind.ini` and restart; glyphs the font does not
contain retain the reconstruction. Set `sharp_text = 0` and restart to keep the untouched original bitmap glyphs.

On DualSense, Minus (the map) defaults to a touchpad click. Create is reserved by the PS5 system and cannot be
bound; an old Create binding falls back to its default. Changing Confirm in Controls updates the action prompts
immediately.

Your imports, saves, settings, generated game code, UI and caches live under `/data/savagewind/`. Generated files are derived from your own game and must not be shared. Back up your saves before removing data.

## Developer control

The developer control socket is off by default. To enable it, set `control = 1` in
`/data/savagewind/savagewind.ini` and restart. It listens on all interfaces on TCP port 7777, with one client at a time.
Fetch `/data/savagewind/control-token` over FTP after each start, then run
`python tools/swctl.py --host <PS5-address> --token-file control-token state` from a PC.
The token authenticates clients but traffic is **not encrypted**; local homebrew and FTP users can read the token.
Commands can modify game memory and saves, control input and exit the title; commands and arguments are logged.
Use only a trusted network, and set `control = 0` and restart when finished. The F12 in-game console UI is not
available on PS5; see [control commands](docs/CONTROL.md).

## Troubleshooting

- **Storage unavailable:** start elfldr on port 9021, or load `storagebroker.elf` manually, then restart the title.
  Ensure ShadowMountPlus is active.
  If the storage helper reports an error after the data folder was moved or deleted, restart the console, start elfldr,
  and then start Savage Wind. A running older helper may no longer have an accessible authentication token.
- **Missing or unsupported update:** check that the base package and the matching 1.9.0 update NSP are both in `/data/savagewind/import/`.
- **Keys or package cannot be opened:** check that your own `prod.keys` is present and corresponds to the packages; keys dumped from a Switch on firmware 19.0.0 are recommended. Add your own `title.keys` when required. Do not share keys or packages when asking for help.
- **First start takes a long time:** compilation and shader preparation are expected on first start or after relevant inputs change. Leave the console on and consult the progress screen.

## Update or uninstall

To update, replace the installed title folder with the new release. The title starts its bundled helper when needed;
if you load the helper manually, use the new release's `storagebroker.elf`. Keep `/data/savagewind/` to retain imports,
saves and caches. To uninstall, remove the homebrew title and any separately installed broker ELF; remove
`/data/savagewind/` only if you also want to delete your imports, saves, settings and generated data.

