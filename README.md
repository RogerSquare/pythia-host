# Pythia Host

The PC half of [**Pythia**](https://github.com/RogerSquare/pythia), a game streaming app for Apple Vision Pro and iPhone. Pythia opens on
your Steam library instead of a desktop: pick a game in the headset, the PC starts it, and it
plays on a big screen in your room. SteamVR games fill the headset.

![DOGWALK on a curved screen in a living room, and on an open iPhone Duo in front of it](docs/pythia/hero.webp)

Pythia Host is a fork of [Apollo](https://github.com/ClassicOldSong/Apollo), which is a fork of
[Sunshine](https://github.com/LizardByte/Sunshine). It speaks the Moonlight protocol, so ordinary
Moonlight clients can connect to it as well.

> [!NOTE]
> **This is in testing.** The headset and phone app is not out yet: testers get it through
> TestFlight. The source of both is here on GitHub to read and to build.

## Set up your PC

You need Windows 11, and a graphics card from NVIDIA, AMD or Intel with a current driver.

1. Download **PythiaHostSetup.exe** from [Releases](https://github.com/RogerSquare/pythia-host/releases).
2. Run it. It is not signed yet, so Windows may say it protected your PC: choose **More info**, then
   **Run anyway**.
3. A setup window opens by itself. It checks the PC, asks what your monitor and speakers do while
   you play, and finds your Steam games.
4. Open Pythia on the headset or phone, choose this PC, and type the four digits it shows into the
   setup window.

If you have Apollo, its settings and paired devices are carried over and Apollo is switched off. If
you have Sunshine, uninstall it first: the two use the same ports.

## What it adds to Apollo

- **Your Steam library, by itself.** A tray app offers your installed Steam games to the headset,
  with games you added to Steam by hand. There is no app list to fill in.
- **SteamVR games.** Start one from the headset and the PC does the rest: SteamVR, the game, and
  putting SteamVR back afterwards. Play with PlayStation VR2 Sense controllers or bare hands (hands
  are still being worked on).
- **Rules for your monitor and sound.** Choose, for each device, what happens at the desk while it
  streams.
- **A virtual Steam Controller**, so a Steam Controller connected to the headset is one on the PC.
- **Places.** Share a folder of 360-degree pictures, and the headset can put one around you while
  you play on a screen.
- **Settings that change while you play**, such as the video data rate and the shape of the screen.

![Inside a VR barbershop, Pythia's panel shows the frame rate, the PC's load and the controller settings](docs/pythia/vr-panel.jpg)

## How the picture gets there

| | Games on a screen | SteamVR games |
|---|---|---|
| **Goes through** | The Moonlight protocol, as in Apollo and Sunshine | Apple's Foveated Streaming and NVIDIA CloudXR |
| **Graphics card** | NVIDIA. AMD and Intel should work, and have not been played on yet | NVIDIA RTX 40 or 50 series |
| **Headset** | Vision Pro | Vision Pro with visionOS 26.4 or later |

Foveated Streaming sends full detail around the spot you are looking at and less towards the edges.
The app is never told where you look.

## Build it

You need Windows 11, [MSYS2](https://www.msys2.org) at `C:\msys64` with the UCRT64 packages from
[docs/building.md](docs/building.md) plus `mingw-w64-ucrt-x86_64-ninja`, and the .NET 10 SDK for
the tray app.

```powershell
git clone --recursive https://github.com/RogerSquare/pythia-host.git
cd pythia-host
.\scripts\fork\build.ps1
```

VR takes a few more pieces, built by [`scripts/fork/vr-proof/build.ps1`](scripts/fork/vr-proof/README.md).
It downloads NVIDIA's CloudXR files from NVIDIA once you accept their licence. They are not part of
this repository.

[FORK.md](FORK.md) explains how each part works, how to run the tests, and what differs from Apollo.
Apollo's own README is kept in [docs/apollo-readme.md](docs/apollo-readme.md).

## Not there yet

- A signed installer.
- VR set up by the installer. For now it is built by hand, so the download plays games on a screen
  only.
- A normal gamepad during a VR game.
- SteamVR games on AMD cards. NVIDIA's CloudXR only runs on NVIDIA.

## Licence and credits

GPL-3.0, like Apollo and Sunshine: see [LICENSE](LICENSE). [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES) has the
notices of the drivers and parts that come with the installer. The pieces used for VR in
`scripts/fork/vr-proof` run as separate programs.

Thank you to the people behind [Apollo](https://github.com/ClassicOldSong/Apollo),
[Sunshine](https://github.com/LizardByte/Sunshine), [Moonlight](https://moonlight-stream.org) and
[WinUHid](https://github.com/cgutman/WinUHid).

The pictures come from Apple's Vision Pro simulator, not from a headset. The phone is a 3D render:
[iPhone Duo model](https://sketchfab.com/3d-models/iphone-duo-3d-model-by-pikkme-studio-d2ca6bff92c141d1b1c5759b19d533e0)
by Pikkme Studio, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/), re-posed with new
screens. The game is DOGWALK by [Blender Studio](https://studio.blender.org). The barbershop, from
Blender Studio's *Agent 327* ([CC BY](https://www.blender.org/download/demo-files/)), stands in for a
VR game.

Pythia is an independent project. It is not affiliated with Apple, Valve, NVIDIA, Sony, or the
Moonlight, Sunshine and Apollo projects.
