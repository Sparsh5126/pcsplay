<p align="center"><img src="gui/res/pcsplay.svg" width="96" alt="pcsplay logo"></p>

# pcsplay

pcsplay is a Windows Remote Play client for PlayStation 4 and PlayStation 5. It is a modified version of
[chiaki-ng](https://github.com/streetpea/chiaki-ng) built for one problem: **playing your own console from
another house or another town**. Normal Remote Play often breaks on those connections, such as mobile data,
carrier-grade NAT (common on Jio and similar ISPs) and networks where you can't open router ports.

> pcsplay is not endorsed or certified by Sony Interactive Entertainment. "PlayStation", "PS4" and "PS5"
> are trademarks of Sony Interactive Entertainment Inc. You need your own console and PSN account.

---

## What pcsplay adds to chiaki-ng

| Area | Feature | Where to find it |
|---|---|---|
| Connecting | **Two routes to a remote console**: PSN, through Sony's servers, and a direct route through a Tailscale tunnel. See [Why Tailscale?](#why-tailscale) | Home screen tiles |
| Connecting | **Connect PS5 button and tunnel status line**: shows whether Tailscale is on, whether the bridge PC at the console's house is online, and whether the route is direct or relayed | Home screen, under the top bar |
| Connecting | **Plain-language errors and automatic PSN retry**: explains *why* a connection failed (console asleep, network blocked the link, tunnel down) instead of showing error codes | Connection screens |
| Connecting | **Correct packet size over VPNs**: detects tunnel routes and shrinks packets so the stream doesn't break over Tailscale | Automatic |
| Quality | **Automatic bitrate**: after each session, adjusts the next session's starting bitrate from the packet loss it saw, never above your own setting | Settings → Audio & Wi-Fi → *Automatic Bitrate* |
| Quality | **Connection quality overlay**: good, fair or poor, the current bitrate, and whether auto bitrate lowered it | Settings → Audio & Wi-Fi → *Show Stream Stats During Gameplay* |
| Smoothness | **Frame generation**: built-in (any GPU), AMD FSR 3.1 in-app (any GPU), NVIDIA Video Frame Generation (RTX 40/50), and shortcuts to the driver features NVIDIA Smooth Motion and AMD Fluid Motion Frames. Doubles or more a 60 fps stream on screens of 120 Hz and up | Settings → Frame Gen & Network; in-stream menu |
| Recording | **Instant replay**: keeps the last 5, 10 or 15 minutes and saves them as .mkv without re-encoding | In-stream menu → *Save Replay* |
| Diagnostics | **Network check**: internet speed test, console latency, Wi-Fi signal and packet loss, with advice | Home screen → *Network* |
| Input | **Mouse capture** for keyboard and mouse play (raw input, no pointer acceleration) | Stream window |
| Extras | **Capture card viewer** for HDMI capture devices | Home screen → *Capture card* |
| Windows | **GPU choice**: runs pcsplay on the dedicated GPU of laptops that have two | Settings → Frame Gen & Network |

Everything the original chiaki-ng client does is still there. pcsplay also shows this list inside the app:
click **?** on the home screen. It opens by itself the first time you start pcsplay.

---

## Quick start (console in the same house)

1. On the console, open **Settings → System → Remote Play** and turn on **Enable Remote Play**.
2. Open pcsplay. The console appears on the home screen.
3. Click it, sign in to PSN when asked, and enter the 8-digit code shown in
   **Settings → System → Remote Play → Link Device** on the console.
4. Click the console tile to play.

## Playing a console in another house

There are two routes, and pcsplay shows both on the home screen.

### Route 1: PSN (no extra software)

Click the tile marked **Via PSN**. pcsplay asks Sony's servers to introduce your PC to the console. The two
devices then try to open a direct link through both routers.

- ✅ Nothing to install at the console's house. It opens **your own PSN profile** on the console.
- ❌ It often fails on mobile data and on ISPs that put many customers behind one shared address
  (carrier-grade NAT). The two routers can't open a path to each other.
- The console must be **on**, or in rest mode with **Stay Connected to the Internet** and
  **Enable Turning On PS5 from Network** turned on. Both are under Settings → System → Power Saving →
  Features Available in Rest Mode.

### Route 2: Tailscale tunnel (reliable)

<a id="why-tailscale"></a>
#### Why Tailscale?

Remote Play needs your PC and the console to reach each other directly. If neither side can open router ports
and PSN's introduction fails because of carrier NAT, there is no direct path. **Tailscale** is a free,
encrypted private network built on WireGuard. It works through these networks and falls back to a relay
when it has to.

The console can't run Tailscale, so **a Windows PC at the console's house acts as a bridge**. It shares only
the console's address with your Tailscale network (a "subnet route"). To pcsplay, the console then looks
like it is on your home network.

```
Your PC ── Tailscale (encrypted) ──> Bridge PC at the console's house ── home Wi-Fi/LAN ──> PS5
```

- ✅ Works on carrier NAT and mobile data. No router access needed.
- ✅ pcsplay detects the tunnel and adjusts packet size and stream settings for it.
- ❌ Needs a PC at the console's house, switched on while you play.
- ❌ This route opens the profile that generated the Link Device code. To play on **your** profile,
  generate the code while signed in to your own profile on the console.

#### Setting it up

1. Make a free account at [tailscale.com](https://tailscale.com) and install Tailscale on your PC.
2. In the Tailscale admin console, create a **tag** (for example `tag:ps5-bridge`) and a **one-time,
   expiring auth key** for it. Treat this key like a password.
3. On the bridge PC, install Tailscale and connect it with that key, sharing only the console's address:
   `tailscale up --authkey=<key> --hostname=ps5-bridge --advertise-routes=<console-ip>/32`.
   Then approve the route in the admin console.
4. On your PC, run `tailscale up --accept-routes`.
5. In pcsplay, add the console's address with **Add console by IP address (F2)**, then register it with a
   Link Device code.
6. To play, click the console tile.

The **Connect PS5** button appears only when `ps5-bridge\Play-PS5.cmd` sits next to `pcsplay.exe`. The
tunnel status line looks for a Tailscale machine named `ps5-bridge`. Helper scripts that automate steps 3–5
are planned for this repository.

#### Security notes

- Share only the console's single address (`/32`), not the whole home network.
- Never commit or share a Tailscale auth key. Use one-time, expiring keys, and revoke any key that leaks.
- PSN sign-in happens on Sony's own login page. pcsplay stores only the resulting tokens, in your
  Windows user settings.

---

## Recommended settings

| Situation | Suggestion |
|---|---|
| Good connection | 1080p, 60 fps, H.265, Automatic Bitrate on |
| Unstable or remote connection | Keep Automatic Bitrate on. It learns a safe starting bitrate after the first session that lasts 60 s or more |
| Story and single-player games | Frame generation on: NVIDIA VFG on RTX 40/50, otherwise FSR 3.1 |
| Competitive or online play with friends | Frame generation off, because it adds input latency |
| Laptop with two GPUs | Settings → Frame Gen & Network → GPU → *High Performance* |

## Troubleshooting

| Message | What it means |
|---|---|
| "The PS5 didn't answer PSN's request" | The console is off, asleep without network access, or still waking up. Turn it on and retry |
| "PSN found the PS5, but your network blocked the direct link" | Carrier NAT is blocking the link. Retry, or use the Tailscale route or a phone hotspot |
| "The console didn't answer at <address>" | The tunnel or the bridge PC is down, or the console's address changed |
| Tunnel status: "bridge laptop is offline" | Start the bridge on the PC at the console's house |

Logs are in `%APPDATA%\Chiaki\Chiaki\log` (one file per session) and in
`%LOCALAPPDATA%\Chiaki\Chiaki\log\pcsplay-startup.log`.

## Building (Windows)

pcsplay builds with MSYS2 (mingw64). See [scripts/local-msys2-setup.sh](scripts/local-msys2-setup.sh) and
[scripts/local-build-windows.sh](scripts/local-build-windows.sh).

NVIDIA Video Frame Generation needs NVIDIA's runtime files in an `nvidia-vfx` folder next to `pcsplay.exe`.
They are **not** part of this repository. Get them from NVIDIA under NVIDIA's license.

## License and credits

pcsplay is licensed under the **GNU Affero General Public License v3.0 only, with the OpenSSL exception**,
the same license as chiaki-ng. See [COPYING](COPYING) and [LICENSES](LICENSES). If you distribute pcsplay
or a modified version of it, you must also offer its source code.

- [chiaki-ng](https://github.com/streetpea/chiaki-ng) by Street Pea and contributors, based on
  [Chiaki](https://git.sr.ht/~thestr4ng3r/chiaki) by Florian Märkl and contributors.
- Built-in frame generation is ported from [PS-WRAP](https://github.com/iDevGIS/PS-WRAP) (AGPL-3.0).
- AMD FidelityFX SDK headers (MIT); see [third-party/fidelityfx](third-party/fidelityfx/LICENSE-FidelityFX-SDK.md).
- Tailscale is a separate product by Tailscale Inc. pcsplay only reads its status.
