#include "RaymarchScene.h"
#include "../Shaders.h"

namespace fhvis
{
    bool RaymarchScene::init (const Caps&, juce::String& error)
    {
        // rm_common ruft map(); Szenen, die nicht darüber gehen (Event Horizon), müssen es trotzdem definieren - manche
        // Treiber (Mesa) binden sonst nicht, auch wenn die Funktion nie benutzt wird
        std::string scene = shaders::get (def.shader);
        if (scene.find ("float map (") == std::string::npos && scene.find ("float map(") == std::string::npos)
            scene += "\nfloat map (vec3 p)   { return 1.0e9; }\n";
        return prog.build (def.shader, fullscreenVertexShader(), std::string (shaders::get ("rm_common")) + scene, error);
    }

    void RaymarchScene::reset (uint32_t seed)
    {
        Rng r (seed);
        flight = r.range (0.0f, (float) def.worldPeriod);
        for (int i = 0; i < 4; ++i) phase[i] = r.range (0.0f, 6.2831853f);
        colour = 0.0; beatCount = 0.0;
        morph = boost = roll = flash = bassSm = highSm = tonalSm = noteEnv = 0.0f;
        lastKick = -1;
    }

    void RaymarchScene::advanceClock (double seconds)
    {
        // wie ein langer Lauf mit mittlerem Tempo (für Langzeit-Tests)
        flight += seconds * 0.5 * (def.minSpeed + def.maxSpeed);
        for (int i = 0; i < 4; ++i) phase[i] += seconds * def.phaseSpeeds[i];
        colour += seconds * 0.004;
    }

    void RaymarchScene::render (const FrameContext& ctx, gl::Target&)
    {
        const auto& f = *ctx.features;
        const double dt = ctx.dt;
        const float k = ctx.kick();

        boost = std::max (boost * (float) std::exp (-dt / 0.35), k);
        bassSm = smoothTo (bassSm, f.bass * ctx.intensity, (float) dt, 0.15f);
        highSm = smoothTo (highSm, f.high * ctx.intensity, (float) dt, 0.08f);
        // Synth/Melodie formt die Objekte (Morph, Drehung), das Schlagzeug gibt nur Stöße (boost, flash)
        tonalSm = smoothTo (tonalSm, f.tonal * ctx.intensity, (float) dt, 0.2f);
        noteEnv = std::max (noteEnv * (float) std::exp (-dt / 0.35), f.note * ctx.intensity);
        const double base = def.minSpeed + (def.maxSpeed - def.minSpeed) * ctx.p (0) * ctx.p (0);
        flight += dt * ctx.speed * base * (1.0 + 0.6 * bassSm + 1.6 * boost * ctx.beatSync + 0.4 * boost);
        flight = wrapPeriod (flight, def.worldPeriod);

        for (int i = 0; i < 4; ++i)
        {
            const double sp = def.phaseSpeeds[i] * ctx.speed * (0.4 + 1.2 * ctx.p (3)) * (i == 3 ? 1.0 + bassSm : i == 0 ? 1.0 + 0.8 * tonalSm : 1.0);
            phase[i] = wrapPeriod (phase[i] + dt * sp, 6.283185307179586);
        }
        colour = wrapPeriod (colour + dt * 0.004 * ctx.speed, 1.0);
        const float morphTarget = ctx.p (2) * (1.1f * tonalSm + 0.5f * noteEnv);
        morph = smoothTo (morph, morphTarget, (float) dt, morphTarget > morph ? 0.08f : 0.45f);
        roll = smoothTo (roll, (float) std::sin (phase[0] * 2.0) * 0.45f + (f.mid - 0.4f) * 0.25f * ctx.intensity, (float) dt, 0.8f);
        flash = std::max (flash * (float) std::exp (-dt / 0.12), k);

        const int q = (int) ctx.quality;
        prog.use();
        ctx.apply (prog);
        prog.set ("uFlight", (float) flight);
        prog.set ("uPeriod", (float) def.worldPeriod);
        prog.set ("uPhase", (float) phase[0], (float) phase[1], (float) phase[2], (float) phase[3]);
        prog.set ("uMorph", morph);
        prog.set ("uBoost", boost);
        prog.set ("uRoll", roll);
        prog.set ("uFlash", flash);
        prog.set ("uBassSm", bassSm);
        prog.set ("uHighSm", highSm);
        prog.set ("uColShift", (float) colour + ctx.p (7));
        prog.set ("uSteps", def.steps[q]);
        prog.set ("uDetail", ctx.p (6));
        gl::drawFullscreen();
    }
}
