# Télé sans fil

**Turn a Google TV into a wireless second screen and speaker for your PC, and control it from your phone.**

English · [Français](README.fr.md)

| ![Écran sans fil](docs/images/ecran-sans-fil.png) | ![Zappette](docs/images/zappette.png) |
| :---: | :---: |
| **Écran sans fil**: your PC on the TV | **Zappette**: your phone's videos on the TV |

If this project is useful to you, please give it a **star ⭐**. It helps other people find it, and it supports my work.

> **Work in progress.** Source code only for now: there is no ready-made download yet. Tested on a single TV, a TCL 75Q7C running Google TV (Android 14).

## What it does today

- **Second screen in 4K at 60 frames per second**, over Wi-Fi, from a Windows 11 PC. Or a copy of your screen, or the TV as a speaker only.
- **Sound and picture locked together.** If one stalls, the other waits, then both resume together.
- **Three modes:** Fast to work, Locked for video, Film for a steady picture with a larger buffer.
- **TV remote support:** play, pause, skip 10 seconds, menu, volume.
- **See and control the TV from a browser on your PC**, at home or through your own Tailscale network.

Written, but **not tried on a real phone yet**: the Zappette phone app, which sends videos to the TV, in the TV's own app when there is one, and works as a remote.

## How fast is it?

| Mode | Delay | Best for |
| --- | --- | --- |
| Fast | 49 to 57 ms | Working, moving the mouse |
| Locked | about 160 ms | Videos |
| Film | about 460 ms | Long films |

Measured on the test TV in 4K, with a real video for Fast and a test picture for Locked. Estimated delay up to the display time announced by Android, TV panel not included.

## Get started

1. Read [Installation](docs/installation.md) to build the apps.
2. Pair the PC and the TV with the 6-digit code shown on the TV.
3. Pick a mode. [Usage](docs/utilisation.md) explains each one, and the remote's buttons.

You need Windows 11 on the PC and Android 11 or later on the TV. Samsung (Tizen) and LG (webOS) TVs are not supported.

## Documentation

| Page | What you will find |
| --- | --- |
| [Installation](docs/installation.md) | Tools, build, first pairing |
| [Usage](docs/utilisation.md) | Modes, remote control, phone |
| [How it works](docs/architecture.md) | Capture, encoding, network, sound and picture sync |
| [Security](docs/securite.md) | Encryption, pairing, what never to expose |
| [Compatibility](docs/compatibilite.md) | What was tested, what was not |
| [Troubleshooting](docs/depannage.md) | Frozen picture, no sound, TV not found |
| [Roadmap](docs/feuille-de-route.md) | What comes next |

The detailed pages are in French for now.

## What comes next

The goal is a TV that anyone can use entirely by voice, including people who are visually impaired or cannot use their hands. These parts are being written and are **not in this repository yet**:

- **Jarvis**, a voice assistant that reads the screen and moves around it like a person with a remote.
- **An MCP server**, so that an AI assistant can control the TV.
- **Clear voices**, to even out the volume of films.
- **More TV brands**, starting with other Google TV models.

## Contributing

Do you own another Google TV? Telling me whether it works is the most useful help. Open an [issue](https://github.com/Yormede/tele-sans-fil/issues) with your TV model, or read [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits and license

Created by **[Yormede](https://github.com/Yormede)**. Released under the [MIT license](LICENSE): you may use, change and share this code, as long as you keep the copyright notice with my name.

The few files that come from other authors keep their own license, listed in [THIRD-PARTY.md](THIRD-PARTY.md). Independent project, not affiliated with TCL, Google or any service mentioned.
