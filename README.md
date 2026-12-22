# FH Visuals

Audio-reactive visuals by Faderhaus for DJing, VJing and music videos. VST3 plugin and standalone app for Windows,
built with JUCE and OpenGL (4.x, with a 3.3 fallback). The audio passes through untouched (bit-exact, zero latency).

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/Z6C22C3YPM)

![FH Visuals](docs/screenshot.png)

## Features

- **Scene browser:** tiles with a moving preview, search and filters (style, energy, colour, what a scene reacts to,
  installed / available / updates / new). Built in: **Deep Fold**, **Lotus Engine** and **Ink Storm**. More scenes
  (Event Horizon, Gyre, Kleinian Bloom, Bone Arcade, Beam Hall, Transit, Coral Script, Sand Choir, Swarm Script, Melt,
  Chrome Idol) download one by one from the [scene catalog](https://github.com/Faderhaus-vst/fh-visuals-scenes).
- **Reacts to the parts of the music:** the signal is split live into drums, bass and melody. Only real drum hits
  (kick, snare, hats) trigger impacts: flashes, camera pushes, bursts. Synth and melody shape the objects: form,
  growth, rotation, glow, and the colour follows the key. Bass drives size and depth. One strength control per part.
- **Settings per scene:** every scene describes its own controls; colour, speed, reaction and text are stored per
  scene, in the project and as presets.
- **Text:** title, artist or any text over any scene (font, position, beat animations); scenes that support it weave
  the text into the animation.
- **Live:** 8 freely assignable cue slots (automatable), snapshots, crossfades, tap / host / BPM sync, MIDI learn,
  blackout and strobe.
- **Output:** two output windows (fullscreen on any display), Spout, MP4 recording with audio, system audio capture
  in the standalone app. Every scene runs endlessly and can be exported as a seamless loop.

## Scene packages

A scene package (`.fhscene`) is data only: a manifest with the settings schema, GLSL shaders and preview images. It
runs on one of the runtimes built into FH Visuals, so packages never contain native code. The catalog is signed
(Ed25519); FH Visuals only uses a catalog with a valid signature, downloads over https only and installs a package
only if its SHA-256 matches. Installed scenes live in `Documents\Faderhaus\FH Visuals\Scenes`. There is no account and
no tracking. The engine API is described in [ENGINE.md](ENGINE.md).

## Build

```powershell
git submodule update --init
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

The render tool and the full plugin test load the scene packages from a clone of
[fh-visuals-scenes](https://github.com/Faderhaus-vst/fh-visuals-scenes) next to this folder:

```powershell
git clone https://github.com/Faderhaus-vst/fh-visuals-scenes ..\fh-visuals-scenes
build\PbVisualsTest_artefacts\Release\PbVisualsTest.exe
build\Release\PbVisualsPluginTest.exe
build\FhVisualsRender_artefacts\Release\FhVisualsRender.exe --scene gyre --seconds 10 --mp4 gyre.mp4
```

`kit/` and `design/` are copies of the shared Faderhaus plugin kit and design system.

## License

AGPL-3.0, see [LICENSE](LICENSE). JUCE is used under the AGPLv3.

**Deutsch:** Audio-reaktive Visuals von Faderhaus als VST3-Plugin und Standalone-App: Szenen-Browser mit einzeln
ladbaren Szenen, Reaktion getrennt nach Drums, Bass und Melodie, Einstellungen und Text je Szene.
