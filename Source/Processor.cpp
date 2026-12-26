#include "Processor.h"
#include "Editor.h"
using namespace juce;

ChakProcessor::ChakProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "CHAKALAKA", chak::createLayout())
{
    apvts.addParameterListener ("play", this);
    colour = savedColour();
}
ChakProcessor::~ChakProcessor() { apvts.removeParameterListener ("play", this); }

bool ChakProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == AudioChannelSet::stereo() || l.getMainOutputChannelSet() == AudioChannelSet::mono();
}
void ChakProcessor::parameterChanged (const String&, float v) { if (v > 0.5f) ++presses; }

float ChakProcessor::echoSeconds() const
{
    if (value ("echoSync") > 0.5f)
        return jmin (10.0f, 240.0f / bpm.load() * std::pow (2.0f, value ("div") - 5) * chak::feelMul[(int) value ("feel")]);
    return value ("time") / 1000 * chak::factors[(int) value ("factor")];
}

void ChakProcessor::prepareToPlay (double sr, int block)
{
    mono.setSize (2, jmax (block, 64));
    engine.prepare (sr);
    seen = presses; playing = false;
}

void ChakProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals nd;
    const int n = buffer.getNumSamples();
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto b = pos->getBpm(); b && *b > 1) bpm = (float) jlimit (20.0, 400.0, *b);

    auto& s = engine.s;
    s.freq = value ("freq"); s.depth = value ("depth"); s.tone = value ("tone"); s.rel = value ("rel"); s.velo = value ("velo"); s.delaySec = echoSeconds();
    s.fb = value ("fb"); s.mix = value ("mix"); s.cut = value ("cut"); s.res = value ("res"); s.drive = value ("drive"); s.vol = value ("vol"); s.crank = value ("crank");
    s.wave = (int) value ("wave"); s.lfoWave = (int) value ("lfoWave"); s.ftype = (int) value ("ftype"); s.slope = (int) value ("slope");
    s.latch = value ("latch") > 0.5f; s.dbl = value ("double") > 0.5f;
    s.rate = value ("rate"); if (value ("lfoSync") > 0.5f) s.rate = chak::snapToBeats (s.rate, bpm) * bpm / 60;

    if (flush.exchange (false)) engine.clear();
    // the play button and its automation behave like a C3 note at velocity 100
    const bool down = value ("play") > 0.5f; const int count = presses;
    if (count != seen) { seen = count; engine.noteOn (60, 100); playing = true; }
    if (playing && ! down) { engine.noteOff (60); playing = false; }

    if (mono.getNumSamples() < n) mono.setSize (2, n, false, false, true);
    auto* out = mono.getWritePointer (0); auto* wetOut = mono.getWritePointer (1);
    int at = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage(); const int t = jlimit (at, n, meta.samplePosition);
        engine.process (out + at, wetOut + at, t - at); at = t;
        if (m.isNoteOn()) engine.noteOn (m.getNoteNumber(), m.getVelocity());
        else if (m.isNoteOff()) engine.noteOff (m.getNoteNumber());
        else if (m.isAllNotesOff() || m.isAllSoundOff()) engine.releaseAll();
    }
    engine.process (out + at, wetOut + at, n - at);
    midi.clear();

    for (int c = 0; c < buffer.getNumChannels(); ++c) buffer.copyFrom (c, 0, out, n);
    int p = scopePos;
    for (int i = 0; i < n; ++i) { scope[(size_t) p].store (out[i], std::memory_order_relaxed); wet[(size_t) p].store (wetOut[i], std::memory_order_relaxed); p = (p + 1) & 4095; }
    scopePos = p; spin = (float) engine.spinNow();
}

// ------------------------------------------------------------------ patches and locks
static float patchValue (int index, const String& id, const RangedAudioParameter& p)
{
    for (auto& [k, v] : chak::patches()[(size_t) index].v) if (id == k) return p.convertTo0to1 (v);
    return p.getDefaultValue();
}
void ChakProcessor::applyPatch (int index)
{
    for (auto* base : getParameters())
        if (auto* p = dynamic_cast<RangedAudioParameter*> (base))
        {
            const auto id = p->getParameterID();
            if (chak::keptByPatches (id) || isLocked (id)) continue;
            const float v = patchValue (index, id, *p);
            if (std::abs (v - p->getValue()) > 1e-6f) { p->beginChangeGesture(); p->setValueNotifyingHost (v); p->endChangeGesture(); }
        }
    patch = index; saveExtras();
}
void ChakProcessor::loadPatch (int i) { applyPatch (jlimit (0, (int) chak::patches().size() - 1, i)); }
void ChakProcessor::resetSound()
{
    for (auto* id : { "vol", "mix", "velo", "latch" })
        if (! isLocked (id)) { auto* p = apvts.getParameter (id); p->beginChangeGesture(); p->setValueNotifyingHost (p->getDefaultValue()); p->endChangeGesture(); }
    applyPatch (0); flush = true;
}
bool ChakProcessor::patchEdited() const
{
    for (auto* base : getParameters())
        if (auto* p = dynamic_cast<RangedAudioParameter*> (base))
            if (const auto id = p->getParameterID(); ! chak::keptByPatches (id) && std::abs (patchValue (patch, id, *p) - p->getValue()) > 0.002f) return true;
    return false;
}
void ChakProcessor::setLocked (const String& id, bool on) { if (on) locks.insert (id); else locks.erase (id); saveExtras(); }
void ChakProcessor::unlockAll() { locks.clear(); saveExtras(); }

// ------------------------------------------------------------------ saving with the project
void ChakProcessor::saveExtras()
{
    StringArray l; for (auto& id : locks) l.add (id);
    apvts.state.setProperty ("locks", l.joinIntoString (","), nullptr);
    apvts.state.setProperty ("patch", patch, nullptr);
}
void ChakProcessor::getStateInformation (MemoryBlock& out)
{
    saveExtras();
    auto st = apvts.copyState(); st.setProperty ("colour", colour, nullptr); st.setProperty ("width", width, nullptr);
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, out);
}
void ChakProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    apvts.replaceState (ValueTree::fromXml (*xml));
    patch = jlimit (0, (int) chak::patches().size() - 1, (int) apvts.state.getProperty ("patch", 0));
    colour = apvts.state.getProperty ("colour", 0); width = apvts.state.getProperty ("width", 600);
    locks.clear();
    for (auto& id : StringArray::fromTokens (apvts.state.getProperty ("locks").toString(), ",", "")) if (apvts.getParameter (id) != nullptr) locks.insert (id);
    // a saved project must not start with the siren held down
    for (auto* id : { "play", "crank" }) apvts.getParameter (id)->setValueNotifyingHost (0);
}

AudioProcessorEditor* ChakProcessor::createEditor() { return new ChakEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new ChakProcessor(); }
