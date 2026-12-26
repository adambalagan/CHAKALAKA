// Renders sounds, checks them, saves pictures of the window and loads the finished VST3.
#include "../Source/Editor.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <iostream>
using namespace juce;
static int fails = 0;
static void check (bool ok, const String& what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl; if (! ok) ++fails; }

struct Head : AudioPlayHead { double b = 120; Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (b); return i; } };

struct Rig
{
    ChakProcessor p; double sr; int bs; Head head;
    Rig (double r = 44100, int b = 512) : sr (r), bs (b) { p.setPlayHead (&head); p.enableAllBuses(); p.setRateAndBufferSizeDetails (sr, bs); p.prepareToPlay (sr, bs); }
    void set (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    float get (const char* id) { return p.value (id); }
    std::vector<float> run (double sec, std::vector<std::pair<double, MidiMessage>> ev = {})
    {
        std::vector<float> out; const int total = (int) (sec * sr);
        for (int at = 0; at < total; at += bs)
        {
            const int n = jmin (bs, total - at); AudioBuffer<float> b (2, n); MidiBuffer m;
            for (auto& [t, msg] : ev) { const int s = (int) (t * sr); if (s >= at && s < at + n) m.addEvent (msg, s - at); }
            p.processBlock (b, m); out.insert (out.end(), b.getReadPointer (0), b.getReadPointer (0) + n);
        }
        return out;
    }
};
static float peak (const std::vector<float>& v, size_t a = 0, size_t b = SIZE_MAX) { float m = 0; for (size_t i = a; i < jmin (b, v.size()); ++i) { if (! std::isfinite (v[i])) return 999; m = jmax (m, std::abs (v[i])); } return m; }
static auto on (int n, int v) { return MidiMessage::noteOn (1, n, (uint8) v); }
static auto off (int n) { return MidiMessage::noteOff (1, n); }
static void wav (const File& f, const std::vector<float>& v, double sr) { f.deleteFile(); AudioBuffer<float> b (1, (int) v.size()); b.copyFrom (0, 0, v.data(), (int) v.size()); WavAudioFormat w; std::unique_ptr<AudioFormatWriter> o (w.createWriterFor (new FileOutputStream (f), sr, 1, 24, {}, 0)); o->writeFromAudioSampleBuffer (b, 0, b.getNumSamples()); }
static void shot (ChakEditor& e, const File& f) { f.deleteFile(); PNGImageFormat png; FileOutputStream o (f); png.writeImageToStream (e.createComponentSnapshot (e.getLocalBounds()), o); }

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui; const File dir = File::getCurrentWorkingDirectory();
    {   Rig r; r.p.loadPatch (9); r.set ("mix", 0); r.set ("vol", 100); r.set ("fb", 0); wav (dir.getChildFile ("wheel.wav"), r.run (1.2, { { 0.0, on (60, 100) }, { 0.05, off (60) } }), 44100); }
    for (float rel : { 0.05f, 1.0f, 3.0f, 6.0f })
    {
        Rig r; r.set ("rel", rel); r.set ("mix", 0); r.run (0.5, { { 0.0, on (60, 100) } }); r.run (0.01, { { 0.0, off (60) } }); double t = 0.01; while (r.p.spin > 0 && t < 9) { r.run (0.01); t += 0.01; }
        check (std::abs (t - rel) < 0.05 * rel + 0.03, "MIDI release " + String (rel) + " s stops after " + String (t, 2));
    }
    { String s; for (int v : { 1, 40, 100, 127 }) { Rig r; r.run (0.1, { { 0.0, on (60, v) } }); s << v << ":" << String (r.p.spin, 2) << " "; } check (s == "1:0.36 40:0.61 100:1.00 127:1.35 ", "velocity to spin " + s); }
    {   Rig r; r.set ("velo", 0); r.run (0.1, { { 0.0, on (60, 20) } }); check (std::abs (r.p.spin - 1) < .01f, "Velocity knob at 0 ignores velocity"); }
    {   Rig r; auto* q = r.p.apvts.getParameter ("play"); q->setValueNotifyingHost (1); auto a = r.run (0.3); q->setValueNotifyingHost (0); r.run (0.05); const float s = r.p.spin; check (peak (a) > .05f && s > .5f && s < 1, "play button sounds and winds down, spin " + String (s, 2)); }
    {   Rig r; r.set ("crank", 1); auto a = r.run (2); const float s = r.p.spin; r.set ("crank", 0); r.run (0.2); check (s > .95f && peak (a) > .05f && r.p.spin < s && r.p.spin > .4f, "crank winds up to " + String (s, 2) + " then down"); }
    {   Rig r; r.set ("latch", 1); r.run (0.2, { { 0.0, on (60, 100) }, { 0.1, off (60) } }); r.run (3); const float s = r.p.spin; r.run (0.1, { { 0.0, on (60, 100) }, { 0.05, off (60) } }); r.run (3); check (s > .99f && r.p.spin == 0, "latch holds, second hit stops"); }
    // echo timing
    {   Rig r; r.head.b = 120; r.set ("echoSync", 1); r.set ("div", 2); r.set ("feel", 1); r.run (0.05); const float a = r.p.echoSeconds(); r.set ("echoSync", 0); r.set ("time", 400); check (std::abs (a - .375f) < 1e-4 && std::abs (r.p.echoSeconds() - .4f) < 1e-3, "sync 1/8 dotted at 120 BPM is " + String (a * 1000) + " ms, free is " + String (r.p.echoSeconds() * 1000)); }
    {   Rig r; r.set ("echoSync", 1); r.set ("fb", 0); r.set ("rel", .05f); r.set ("mix", 100); r.run (1); auto a = r.run (1, { { 0.1, on (60, 100) }, { 0.13, off (60) } }); size_t i = (size_t) (0.22 * 44100); while (i < a.size() && std::abs (a[i]) < .02f) ++i; check (std::abs ((double) i / 44100 - 0.35) < 0.012, "echo of a hit at 100 ms lands at " + String ((double) i / 44.1, 0) + " ms (1/8 at 120)"); }
    // stability
    for (double sr : { 44100., 48000., 96000., 192000. }) for (int bs : { 1, 37, 512, 2048 })
    {
        if (bs == 1 && sr > 50000) continue;
        float worst = 0; Rig r (sr, bs); r.set ("vol", 100); r.set ("mix", 100); r.set ("fb", 110); r.set ("res", 100); r.set ("drive", 30); r.set ("time", 60);
        for (int t = 0; t < 3; ++t) for (int s = 0; s < 4; ++s) { r.set ("ftype", (float) t); r.set ("slope", (float) s); worst = jmax (worst, peak (r.run (0.25, { { 0.0, on (48 + 7 * s, 127) }, { 0.2, off (48 + 7 * s) } }))); }
        check (worst < 1.0f, "runaway stays under 0 dB at " + String (sr) + " / " + String (bs) + ": " + String (worst, 3));
    }
    {   float worst = 0; for (int t = 0; t < 3; ++t) for (int s = 0; s < 4; ++s) { Rig r; r.set ("ftype", (float) t); r.set ("slope", (float) s); r.set ("res", 100); r.set ("drive", 30); r.set ("fb", 60); r.set ("rel", .05f); r.set ("time", 200); r.run (1, { { 0.0, on (60, 100) }, { 0.5, off (60) } }); r.run (5); worst = jmax (worst, peak (r.run (.2))); } check (worst < 1e-3f, "echo at 60% dies out in every filter mode, left over " + String (worst, 6)); }
    { String s; bool ok = true; for (int i = 0; i < 18; ++i) { Rig r; r.p.loadPatch (i); const float q = peak (r.run (1.5, { { 0.0, on (60, 100) } })); ok &= q > .05f && q < 1; s << chak::patches()[(size_t) i].name << " " << String (q, 2) << ", "; } check (ok, "patch peaks: " + s); }
    // locks
    {
        Rig r; r.p.loadPatch (0); r.set ("freq", 777); r.p.setLocked ("freq", true); r.p.setLocked ("wave", true); r.p.loadPatch (8);
        check (std::abs (r.get ("freq") - 777) < 1 && r.get ("wave") == 1 && std::abs (r.get ("fb") - 92) < .1f, "locked pitch survives a patch change, unlocked feedback follows");
        r.p.resetSound(); check (std::abs (r.get ("freq") - 777) < 1, "locked pitch survives Reset");
        MemoryBlock b; r.p.getStateInformation (b); Rig q; q.p.setStateInformation (b.getData(), (int) b.getSize());
        check (q.p.isLocked ("freq") && q.p.isLocked ("wave") && std::abs (q.get ("freq") - 777) < 1, "locks and values are saved with the project");
        q.p.unlockAll(); q.p.loadPatch (1); check (std::abs (q.get ("freq") - 640) < 1, "after Unlock all, patches change it again");
    }
    // window
    {
        Rig r; r.p.colour = 0; r.p.loadPatch (8); r.run (1.2, { { 0.0, on (60, 100) } });
        for (int c = 0; c < 4; ++c) { r.p.colour = c; ChakEditor e (r.p); e.setSize (600, 676); e.main.showTab (c); if (c == 1) r.set ("echoSync", 1);
            if (c == 2) { r.p.setLocked ("cut", true); r.p.setLocked ("slope", true); r.p.setLocked ("drive", true); }
            if (c == 0) { r.p.setLocked ("freq", true); r.p.setLocked ("lfoWave", true); r.p.setLocked ("double", true); r.p.setLocked ("rel", true); }
            e.main.refresh(); shot (e, dir.getChildFile ("win" + String (c) + ".png")); }
        // a real Ctrl-click on the Pitch knob
        r.p.unlockAll(); r.p.colour = 0; ChakEditor e (r.p); e.setSize (600, 676); auto* k = e.main.getComponentAt (Point<int> (65, 415)); auto* c = dynamic_cast<Control*> (k);
        auto click = [&] (int mods) { MouseEvent ev (Desktop::getInstance().getMainMouseSource(), { 40, 30 }, ModifierKeys (mods), 1, 0, 0, 0, 0, k, k, Time(), { 40, 30 }, Time(), 1, false); k->mouseDown (ev); k->mouseUp (ev); };
        const int cmd = ModifierKeys::commandModifier | ModifierKeys::leftButtonModifier;
        click (cmd); const bool a = c != nullptr && r.p.isLocked ("freq"); click (cmd); check (a && ! r.p.isLocked ("freq"), "Ctrl-click locks and unlocks Pitch");
        auto wheel = [&] (Point<int> at, float d, int mods) { auto* w = e.main.getComponentAt (at); MouseEvent ev (Desktop::getInstance().getMainMouseSource(), { 20, 20 }, ModifierKeys (mods), 1, 0, 0, 0, 0, w, w, Time(), { 20, 20 }, Time(), 1, false); MouseWheelDetails x {}; x.deltaY = d; w->mouseWheelMove (ev, x); };
        const float f0 = r.get ("freq"), w0 = r.get ("wave"); wheel ({ 65, 415 }, 0.2f, 0); wheel ({ 50, 545 }, 0.2f, 0); check (r.get ("freq") > f0 && r.get ("wave") == w0 + 1, "scroll moves a knob and a button row");
        e.main.showTab (2); const float c0 = r.get ("cut"), q0 = r.get ("res"); wheel ({ 300, 450 }, -0.2f, 0); wheel ({ 300, 450 }, 0.2f, ModifierKeys::shiftModifier); check (r.get ("cut") < c0 && r.get ("res") > q0, "scroll on the graph moves cutoff, Shift + scroll moves resonance");
    }
    if (argc > 1)
    {
        AudioPluginFormatManager fm; fm.addFormat (new VST3PluginFormat()); OwnedArray<PluginDescription> d; fm.getFormat (0)->findAllTypesForFile (d, argv[1]); String err;
        auto plug = d.isEmpty() ? nullptr : fm.createPluginInstance (*d[0], 48000, 256, err); check (plug != nullptr, "built VST3 loads in a host " + err);
        if (plug) { check (d[0]->isInstrument && plug->acceptsMidi(), "host sees an instrument with MIDI, " + String (plug->getParameters().size()) + " parameters"); plug->prepareToPlay (48000, 256); float q = 0; for (int i = 0; i < 100; ++i) { AudioBuffer<float> b (2, 256); b.clear(); MidiBuffer m; if (i == 0) m.addEvent (on (60, 100), 0); plug->processBlock (b, m); q = jmax (q, b.getMagnitude (0, 256)); } check (q > .05f, "host hears it, peak " + String (q, 2)); }
    }
    std::cout << (fails ? String (fails) + " FAILED" : String ("ALL PASSED")) << std::endl; return fails;
}
