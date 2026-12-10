// Messprogramm für FH Visuals (Audio-Merkmale): läuft im Release-CI, Release nur wenn alles grün ist.
#include "AudioFeatures.h"
#include "Library/Crypto.h"
#include "TestTrack.h"
#include "PbTest.h"

using namespace fhvis;

int main()
{
    pbtest::Report r ("FH Visuals: Audio-Merkmale");
    constexpr double sr = 48000.0;
    const auto track = test::track (10.0, sr);

    // Kick-Erkennung: im Testsignal (124 BPM) Kicks 0–4 s und 6–10 s, keine im Breakdown 4–6 s
    FeatureExtractor fx;
    fx.prepare (sr);
    std::vector<double> kicks;
    int last = 0;
    for (int pos = 0; pos < track.getNumSamples(); pos += 256)
    {
        const int n = std::min (256, track.getNumSamples() - pos);
        fx.push (track.getReadPointer (0, pos), track.getReadPointer (1, pos), n);
        if (fx.current().kickCount != last)
        {
            kicks.push_back ((double) (pos + n) / sr);
            last = fx.current().kickCount;
        }
    }
    int inFirst = 0, inBreak = 0, inDrop = 0;
    double maxErr = 0.0;
    const double beat = 60.0 / test::bpm;
    for (double t : kicks)
    {
        if (t < 4.0) ++inFirst;
        else if (t >= 4.15 && t < 6.0) ++inBreak;
        else if (t >= 6.0) ++inDrop;
        if (t >= 6.0 && t < 6.05) continue;   // Drop setzt mitten im Schlag ein: echter Anschlag, kein Fehler
        const double phase = std::fmod (t, beat);
        const double err = std::min (phase, beat - phase);
        if (err > 0.03) std::cout << "    Kick bei " << t << " s, Abstand " << err * 1000.0 << " ms" << std::endl;
        maxErr = std::max (maxErr, err);
    }
    r.check (inFirst >= 8 && inFirst <= 9, "Kicks 0-4 s: " + juce::String (inFirst) + " (erwartet 9: Schläge bei 0 … 3,87 s)");
    r.check (inBreak == 0, "keine Kicks im Breakdown: " + juce::String (inBreak));
    r.check (inDrop >= 8 && inDrop <= 10, "Kicks 6-10 s: " + juce::String (inDrop) + " (erwartet 8 + Einsatz des Drops)");
    r.check (maxErr < 0.035, "Kick-Zeitpunkte auf dem Schlag (klicklose Kicks ein Analyseschritt spaeter) (max. Abweichung " + juce::String (maxErr * 1000.0, 1) + " ms)");

    // Stems: nur Schlagzeug / nur Synth / volle Mischung, live und offline (mit Vorausschau)
    struct StemStats { int impacts = 0, kicks = 0, notes = 0, snares = 0, hats = 0; double tonal = 0.0, pitchAmt = 0.0, mid = 0.0; };
    auto runStems = [sr] (int parts, bool offline)
    {
        const auto a = test::track (60.0, sr, 0.55f, parts);
        FeatureExtractor e;
        e.prepare (sr);
        if (offline) e.setOfflineAudio (a.getReadPointer (0), a.getReadPointer (1), a.getNumSamples());
        StemStats st;
        int steps = 0, lastImpacts = 0;
        float lastSnare = 0.0f, lastHat = 0.0f;
        for (int pos = 0; pos < a.getNumSamples(); pos += 800)   // 60 fps
        {
            e.push (a.getReadPointer (0, pos), a.getReadPointer (1, pos), std::min (800, a.getNumSamples() - pos));
            const auto& c = e.current();
            st.tonal += c.tonal; st.pitchAmt += c.pitchAmt; st.mid += c.mid;
            if (c.kickCount != lastImpacts && (parts & test::drums) == 0)
                std::cout << "    Impact ohne Schlagzeug bei " << (pos + 800) / sr << " s" << std::endl;
            lastImpacts = c.kickCount;
            if (c.snare > lastSnare + 0.2f) ++st.snares;
            if (c.hat > lastHat + 0.2f) ++st.hats;
            lastSnare = c.snare; lastHat = c.hat;
            ++steps;
        }
        st.tonal /= steps; st.pitchAmt /= steps; st.mid /= steps;
        st.impacts = e.current().kickCount; st.kicks = e.current().drumKickCount; st.notes = e.current().noteCount;
        return st;
    };
    for (bool offline : { false, true })
    {
        const juce::String mode = offline ? " (offline)" : " (live)";
        const auto d = runStems (test::drums, offline), s = runStems (test::synth, offline), m = runStems (test::all, offline), b = runStems (test::synth | test::bass, offline);
        auto line = [] (const char* name, const StemStats& x)
        {
            std::cout << "    " << name << ": Impacts " << x.impacts << ", Kicks " << x.kicks << ", Snares " << x.snares << ", Hats " << x.hats << ", Ton-Einsaetze " << x.notes
                      << ", Synth " << juce::String (x.tonal, 3) << ", Tonhoehe " << juce::String (x.pitchAmt, 3) << ", Mitten " << juce::String (x.mid, 3) << std::endl;
        };
        line ("nur Schlagzeug", d); line ("nur Synth", s); line ("Synth + Bass", b); line ("volle Mischung", m);
        r.check (s.impacts == 0, "nur Synth: keine Impacts" + mode + ": " + juce::String (s.impacts));
        r.check (b.impacts == 0, "Synth + Bass: keine Impacts" + mode + ": " + juce::String (b.impacts));
        r.check (d.kicks >= 16 && d.impacts >= d.kicks, "nur Schlagzeug: Kicks erkannt (Clap auf dem Kick = ein Impact)" + mode + ": " + juce::String (d.kicks) + " / " + juce::String (d.impacts));
        r.check (m.kicks >= 16 && std::abs (m.impacts - d.impacts) <= 3, "volle Mischung: gleiche Impacts wie das Schlagzeug allein" + mode + ": " + juce::String (m.impacts) + " / " + juce::String (d.impacts));
        r.check (d.tonal < 0.4 * s.tonal && d.pitchAmt < 0.4 * s.pitchAmt, "nur Schlagzeug: wenig Melodie-Reaktion" + mode + " (Synth " + juce::String (d.tonal, 3) + " vs " + juce::String (s.tonal, 3) + ")");
        r.check (d.snares >= 20 && d.snares <= 28 && s.snares == 0 && b.snares == 0, "Snare/Clap-Huellkurve nur bei Claps (24 im Schlagzeug)" + mode + ": " + juce::String (d.snares) + ", ohne Schlagzeug " + juce::String (s.snares + b.snares));
        r.check (d.hats >= 200 && s.hats + b.hats <= 10, "Hi-Hats erkannt, kaum Fehlfunken ohne Schlagzeug" + mode + ": " + juce::String (d.hats) + " / " + juce::String (s.hats + b.hats));
        r.check (s.notes >= 10, "nur Synth: Ton-Einsaetze erkannt" + mode + ": " + juce::String (s.notes));
    }

    // Merkmale im Wertebereich
    const auto& f = fx.current();
    bool inRange = f.loudness >= 0.0f && f.loudness <= 1.0f && f.bass >= 0.0f && f.bass <= 1.0f;
    for (float v : f.spectrum) inRange &= v >= 0.0f && v <= 1.0f && std::isfinite (v);
    r.check (inRange, "Merkmale im Bereich 0..1, endlich");

    // Deterministisch: andere Blockgrößen → gleiche Merkmale
    FeatureExtractor a, b;
    a.prepare (sr);
    b.prepare (sr);
    for (int pos = 0; pos < track.getNumSamples(); pos += 480)
        a.push (track.getReadPointer (0, pos), track.getReadPointer (1, pos), std::min (480, track.getNumSamples() - pos));
    for (int pos = 0; pos < track.getNumSamples(); pos += 1234)
        b.push (track.getReadPointer (0, pos), track.getReadPointer (1, pos), std::min (1234, track.getNumSamples() - pos));
    bool same = a.current().kickCount == b.current().kickCount && a.current().loudness == b.current().loudness;
    for (int i = 0; i < AudioFeatures::numBins; ++i)
        same &= a.current().spectrum[(size_t) i] == b.current().spectrum[(size_t) i];
    r.check (same, "gleiche Merkmale bei unterschiedlichen Blockgrößen (deterministisch)");

    // Stille: keine Kicks, Lautheit ~0
    FeatureExtractor s;
    s.prepare (sr);
    auto quiet = pbtest::silence (2.0, sr);
    s.push (quiet.getReadPointer (0), quiet.getReadPointer (1), quiet.getNumSamples());
    r.check (s.current().kickCount == 0 && s.current().loudness < 0.01f, "Stille: keine Kicks, keine Lautheit");

    // Beat-Uhr: feste BPM, Tap
    BeatClock clock;
    clock.setBpm (120.0);
    AudioFeatures ft;
    clock.fill (ft, 1.25);
    r.check (std::abs (ft.beatPhase - 0.5f) < 1e-4f && std::abs (ft.beatPosition - 2.5) < 1e-9, "Beat-Uhr 120 BPM: Phase bei 1,25 s = 0,5");
    clock.tap (10.0); clock.tap (10.5); clock.tap (11.0); clock.tap (11.5);
    r.check (std::abs (clock.getBpm() - 120.0) < 0.01, "Tap-Tempo 4 x 0,5 s = 120 BPM");

    // Ed25519 + SHA: RFC 8032 Test 1, Test 3 und ein mit OpenSSL 3.5 erzeugter Vektor
    {
        using namespace fhvis::crypto;
        auto hx = [] (const char* h) { Bytes b; fromHex (h, b); return b; };
        struct Vec { const char* seed; const char* pub; const char* msg; const char* sig; };
        const Vec vecs[] = {
            { "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60", "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
              "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b" },
            { "c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7", "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
              "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a" },
            { "40f62c5344f6c9d58449a5a806c03a74311aeca67380410af83091feb62b0054", "f697840ab28e74b2882294f522950ea7eac965b2e96045d4d58a87a88487f76b",
              "7b227363656e6573223a5b7b226964223a2267797265222c2276657273696f6e223a22312e302e30227d5d7d",
              "0537910c71486fd65931db53bbd2fcbee153d15757133158866ae02b59cf387996980cfd521a36ff60522ee57a156e699a9cdb4fc7cb58f6099b5a8896225d07" } };
        bool ok = true;
        for (auto& v : vecs)
        {
            const auto seed = hx (v.seed), pub = hx (v.pub), msg = hx (v.msg), sig = hx (v.sig);
            const auto pk = ed25519PublicKey (seed.data());
            const auto s = ed25519Sign (seed.data(), msg.data(), msg.size());
            ok &= std::equal (pk.begin(), pk.end(), pub.begin());
            ok &= std::equal (s.begin(), s.end(), sig.begin());
            ok &= ed25519Verify (pub.data(), sig.data(), msg.data(), msg.size());
            auto bad = sig; bad[5] ^= 1;
            ok &= ! ed25519Verify (pub.data(), bad.data(), msg.data(), msg.size());
            auto badMsg = msg; badMsg.push_back (0);
            ok &= ! ed25519Verify (pub.data(), sig.data(), badMsg.data(), badMsg.size());
        }
        r.check (ok, "Ed25519: RFC-8032-Vektoren und OpenSSL-Vektor (Schluessel, Signatur, Pruefung, Faelschung erkannt)");
        const auto h = sha256 ("abc", 3);
        r.check (toHex (h.data(), 32) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "SHA-256 (abc)");
    }

    return r.finish();
}
