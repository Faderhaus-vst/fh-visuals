# FH Visuals Engine

Reusable C++ library for audio-reactive scenes (OpenGL). Used by FH Visuals (plugin + standalone) and meant
to be embedded by FH Viewer for its MP4 export. Windows only for now (WGL context, Media Foundation video).

## Include it

```cmake
include("<path to fh-visuals>/Engine/FhVisEngine.cmake")
fhvis_engine_add(MyTarget)        # adds the sources, include dir, juce_opengl + juce_dsp, embeds Engine/shaders/*.glsl
```

The target must be a JUCE target (it uses `juce::gl`, `juce_dsp` FFT, `juce_graphics` for text masks).
All engine symbols live in `namespace fhvis` (no clashes with FH Viewer's own `GlOffscreen`/`Mp4Writer`).
`Io/Mp4Writer.*` (also `fhvis`-free, global `Mp4Writer`) is *not* part of the engine – FH Viewer keeps its own writer.

## API (Engine/Engine.h)

```cpp
#include "GlContext.h"
#include "Engine.h"

fhvis::GlContext ctx;                 // offscreen WGL context, 4.6 compat → 4.3 → 3.3 core
ctx.create();                         // on the render thread; all further calls on this thread
                                      // (or use your own context: GL >= 3.3 current on this thread)
fhvis::Engine engine;
fhvis::Engine::Options opt;           // quality (low/medium/high/ultra), allowCompute, seed
juce::String error;
engine.init (opt, error);

engine.setScene (fhvis::Engine::sceneIndex ("fluid"), 0.0f);  // index, crossfade seconds
engine.setParam (slot, value01);      // 8 scene parameters (Engine::sceneInfo(i).params: id, name EN/DE, default)
fhvis::Globals g;                     // palette, hueShift, intensity, speed, beatSync, bloom, grain, exposure,
engine.setGlobals (g);                // flash, aberration, vignette, blackout, strobe
engine.media().loadFile (file, err);  // image / video (MF) / OBJ STL PLY GLB GLTF; engine.media().setText ("…")

engine.reset (seed);                  // before an export: restart simulations and clocks
for (int n = 0; n < frames; ++n)
{
    // features for frame n: feed the audio up to the end of the frame, then add the beat position
    extractor.push (left + pos, right + pos, samplesUntilEndOfFrame);
    auto f = extractor.current();     // fhvis::FeatureExtractor (AudioFeatures.h)
    clock.fill (f, n / fps);          // fhvis::BeatClock: setBpm(), or setHostPosition(ppq, bpm, time, playing)
    engine.setFeatures (f);

    engine.render (n / fps, width, height);          // HDR scene → bloom → tonemap → grain into RGBA8
    engine.readPixels (bgraTopDown);                 // or engine.blitTo (yourFbo, w, h)
                                                     // or engine.outputTexture() / outputFramebuffer()
}
engine.shutdown();
```

### Determinism

Same `Options`, same sequence of calls (setters + `render` with the same times), same GPU/driver → identical
pixels (verified by `PbVisualsPluginTest` for all scenes). Simulations (fluid, particles, feedback) depend on all
previous frames: frame N means rendering frames 0..N in order after `reset()`. `FeatureExtractor` results depend
only on the samples (any block size). Video media are read by scene time.

### Scenes (Engine/scenes, shaders in Engine/shaders)

| id          | name          | what                                                                 |
|-------------|---------------|----------------------------------------------------------------------|
| `fractal`   | Deep Fold     | raymarched folded-space flight; kick reshapes the folds              |
| `fluid`     | Ink Storm     | GPU stable-fluid smoke/ink; kick stirs with vortex jets              |
| `particles` | Swarm Script  | 128k–1M GPU particles forming text/shapes (compute, fragment fallback) |
| `image`     | Melt          | image/logo/video: zoom-fall tunnel, smear, kaleidoscope, ripples      |
| `model`     | Chrome Idol   | 3D model, chrome/gold/holo/dust in a procedural studio                |
| `arcade`    | Bone Arcade   | brutalist folded-sponge cathedral with light shafts (raymarched)      |
| `transit`   | Transit       | endless neon corridor, beat-synced light chase, glossy floor          |
| `eventhorizon` | Event Horizon | giant black hole, lensed accretion disk, photon ring, jets on the melody (package) |
| `gyre`      | Gyre          | cathedral of counter-rotating giant rings around a burning core (package) |
| `kleinian`  | Kleinian Bloom | nested foam shells around a light core, opening to the melody (package) |
| `lotus`     | Lotus Engine  | 3D mandala landscape: counter-rotating petal rings (radial EQ), glowing core with shadows and light shafts |
| `beamhall`  | Beam Hall     | concert hall: volumetric moving-head cones, laser fans, LED wall, glossy floor |
| `coral`     | Coral Script  | reaction-diffusion growth as a lit relief; wandering dissolve fronts keep it growing forever |
| `sand`      | Sand Choir    | Chladni figures: sand on a vibrating plate, modes change with the beat |

### Scene packages and catalog (Engine/Library)

Built in: Deep Fold (`fractal`), Lotus Engine (`lotus`), Ink Storm (`fluid`); their manifests are embedded
(`Engine/shaders/manifests/*.json`). Every other scene is a package from the scene repo `fh-visuals-scenes`
(`scenes/<id>/scene.json` + `shaders/*.glsl` + `preview.jpg` + `strip.jpg`). A package is data only and runs on a
built-in runtime (`raymarch`, `particles`, `image`, `model`, `coral`, `sand`).

```cpp
fhvis::loadScenesFrom (folder);            // register installed packages (stable indices; an update replaces)
fhvis::SceneStore store (fhvis::SceneStore::defaultConfig());   // Documents\Faderhaus\FH Visuals\Scenes
store.refreshCatalog (err);                // scenes.json + .sig (Ed25519), cached for offline use
store.install (*store.catalog().find ("gyre"), err, progress);   // https only, SHA-256 must match
```
`scene.json` also carries the settings schema: `slot` 0..7 = `uP[slot]` (host macros m1..m8), otherwise an own
uniform (float, colour = vec3) set with `Engine::setSceneUniform`. `Engine::setTextOverlay` draws text over any scene;
scenes that support `text3d` get the text strip as `uText`/`uTextOn` and weave it in (Lotus: glowing engraving).
`FhSceneTool catalog <scenes> <out> <key>` packs and signs; `FhVisualsRender --preview <dir>` makes the previews;
`--scenes <dir>` loads packages, `--overlay "TEXT" [--overlay-integrate]` shows text.

### Stems: drums → impacts, synth → objects, bass → size/depth

`FeatureExtractor` splits the signal live (cheap enough for real time, no neural models):
- **Drums** (`Engine/DrumDetector.*`, approach taken from FH Viewer): `kick` (impact on kick or snare/clap), `kickEnv`,
  `snare`, `hat`, `onset`, `kickCount`, `drumKickCount`. Only real drum hits: tones, synth plucks, bass notes, pads
  and pumping produce no impacts. Offline, `setOfflineAudio()` gives 160 ms look-ahead (kick vs. bass note).
- **Bass / synth / melody / vocals** (HPSS: median over time vs. median over frequency): `spectrum`, `bands`, `bass`,
  `mid`, `high`, `tonal`, `note` (tone onsets), `chroma`, `pitchHue` (circle of fifths), `pitchAmt`, `pitchHeight`.

Shader uniforms: drums `uKick uKickEnv uSnare uHat uOnset uDrums`; synth `uTonal uNote uPitch (hue, amount, height)
uMid uHigh uSpectrum`; bass `uBass`. The palette turns slightly with the key/chord. Scenes: drums give flashes, camera
pushes, particle bursts, jets and seeds; synth drives morph/bloom, rotation, growth, swirl, glow and (Sand Choir) the
Chladni mode; bass drives flight speed and size. `FhVisualsRender --stems drums|synth|bass|all` renders the test
signal with only some stems.

### Endless operation

All scenes run indefinitely: clocks are `double` on the CPU; the shader only sees wrapped values (flight
coordinates wrapped at the exact period of the world, angles at 2π, animated noise blended over a 600 s period so it
never jumps). `Engine::reset (seed, clockOffsetSeconds)` fast-forwards the clocks (used by the 10-hour test;
`FhVisualsRender --offset 36000` renders from there).

### Seamless loops (Engine/LoopExport.h)

```cpp
fhvis::LoopExport::Settings s;   // width, height, fps, frames (loop length), fadeFrames, seed, options
fhvis::LoopExport::render (s, setup /* configure scene on each engine */, featuresForFrame, sink /* bgra, outIndex */, err);
fhvis::LoopExport::mapFrame (j, frames, fade);   // which timeline frames (and blend weight) output j uses – for the audio
```
The last output frame flows into the first (also for simulations): the tail is cross-faded into a second,
identically started engine. `FhVisualsRender --loop-bars 16` / `--loop-seconds 8` uses it.

### Threading

Everything GL on one thread. `Media::loadFile/setText/setImage` may be called from any thread (upload happens in
`render`). `FeatureExtractor` is single-threaded: feed it from the thread that renders.

### Development

Set `FHVIS_SHADER_DIR` to `Engine/shaders` and shaders are read from disk at runtime (no rebuild).
`FhVisualsRender.exe --scene fluid --seconds 10 --stills 2,5,8 --mp4 out.mp4 --sheet` renders the test signal.
