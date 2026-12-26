#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

// Every parameter and all 18 patches live here. To add a patch, copy a line in patches().
namespace chak
{
using APVTS = juce::AudioProcessorValueTreeState;

inline const juce::StringArray waveNames { "Sine", "Square", "Triangle", "Saw" };
inline const juce::StringArray divNames  { "1/32", "1/16", "1/8", "1/4", "1/2", "1/1" };
inline const float factors[]  = { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f };
inline const float feelMul[]  = { 1.0f, 1.5f, 2.0f / 3.0f };
inline const float lfoBeats[] = { 0.25f, 0.5f, 1, 2, 3, 4, 6, 8 };

// nearest musical LFO speed, in cycles per beat
inline float snapToBeats (float hz, float bpm)
{
    const float r = hz / (bpm / 60.0f);
    float best = 1;
    for (auto b : lfoBeats)
        if (std::abs (std::log (b / r)) < std::abs (std::log (best / r))) best = b;
    return best;
}

inline juce::String hzText (float v)
{
    return v < 10 ? juce::String (v, 1) + " Hz" : v < 1000 ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000, 1) + " kHz";
}
inline juce::String pcText (float v) { return juce::String (juce::roundToInt (v)) + "%"; }
inline juce::String msText (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }
inline juce::String relText (float v) { return v < 1 ? juce::String (juce::roundToInt (v * 1000)) + " ms" : juce::String (v, 1) + " s"; }
inline juce::String dbText (float v) { return juce::String (v, 1) + " dB"; }

inline APVTS::ParameterLayout createLayout()
{
    APVTS::ParameterLayout l;
    using namespace juce;
    auto num = [&l] (const char* id, const char* name, float lo, float hi, float def, bool log, String (*text) (float))
    {
        auto range = log ? NormalisableRange<float> (lo, hi,
                               [] (float a, float b, float n) { return a * std::pow (b / a, n); },
                               [] (float a, float b, float v) { return std::log (v / a) / std::log (b / a); })
                         : NormalisableRange<float> (lo, hi);
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def,
                   AudioParameterFloatAttributes().withStringFromValueFunction ([text] (float v, int) { return text (v); })));
    };
    auto pick = [&l] (const char* id, const char* name, StringArray s, int def) { l.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, s, def)); };
    auto flag = [&l] (const char* id, const char* name) { l.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, false)); };

    flag ("play", "Play siren");
    num ("crank", "Crank", 0, 1.7f, 0, false, [] (float v) { return pcText (v * 100); });
    num ("freq", "Pitch", 40, 2400, 520, true, hzText);
    pick ("wave", "Siren wave", waveNames, 1);
    num ("rate", "LFO speed", 0.1f, 30, 0.8f, true, hzText);
    num ("depth", "LFO depth", 0, 100, 42, false, pcText);
    pick ("lfoWave", "LFO wave", waveNames, 2);
    flag ("lfoSync", "LFO sync");
    num ("tone", "Tone", 300, 16000, 16000, true, hzText);
    flag ("double", "Double hit");
    num ("rel", "Release", 0.05f, 6, 2, true, relText);
    num ("velo", "Velocity", 0, 100, 100, false, pcText);
    flag ("latch", "Latch");
    pick ("echoSync", "Echo timing", { "Free", "Sync" }, 0);
    num ("time", "Echo time (free)", 30, 1500, 375, true, msText);
    pick ("factor", "Echo factor", { "1/4", "1/2", "3/4", "1", "3/2", "2" }, 3);
    pick ("div", "Echo time (sync)", divNames, 2);
    pick ("feel", "Echo feel", { "Straight", "Dotted", "Triplet" }, 0);
    num ("fb", "Echo feedback", 0, 110, 60, false, pcText);
    num ("mix", "Echo mix", 0, 100, 45, false, pcText);
    pick ("ftype", "Filter type", { "Low", "Band", "High" }, 0);
    pick ("slope", "Filter slope", { "6 dB", "12 dB", "18 dB", "24 dB" }, 1);
    num ("cut", "Filter cutoff", 120, 12000, 2200, true, hzText);
    num ("res", "Filter resonance", 0, 100, 20, false, pcText);
    num ("drive", "Filter drive", 0, 30, 0, false, dbText);
    num ("vol", "Volume", 0, 100, 70, false, pcText);
    return l;
}

// A patch never touches these. Playing gestures, and the levels you set for your mix.
inline bool keptByPatches (const juce::String& id)
{
    return id == "play" || id == "crank" || id == "latch" || id == "vol" || id == "mix" || id == "velo";
}

enum { sine, square, triangle, saw };
enum { low, band, high };
enum { db6, db12, db18, db24 };

struct Patch { const char* name; std::vector<std::pair<const char*, float>> v; };

inline const std::vector<Patch>& patches()
{
    static const std::vector<Patch> p {
        { "Wail",      { {"freq",520},{"wave",square},{"rate",.8f},{"depth",42},{"lfoWave",triangle},{"time",375},{"fb",60},{"cut",2200} } },
        { "Two tone",  { {"freq",640},{"wave",square},{"rate",2},{"depth",18},{"lfoWave",square},{"time",330},{"fb",55},{"cut",1800},{"rel",.3f} } },
        { "Laser",     { {"freq",900},{"wave",saw},{"rate",7},{"depth",75},{"lfoWave",saw},{"time",240},{"fb",65},{"cut",3800},{"slope",db24},{"res",45},{"rel",1} } },
        { "Bubble",    { {"freq",260},{"wave",sine},{"rate",9},{"depth",60},{"lfoWave",sine},{"time",300},{"fb",62},{"cut",5000},{"rel",1.2f} } },
        { "Air raid",  { {"freq",380},{"wave",saw},{"rate",.18f},{"depth",50},{"lfoWave",sine},{"time",500},{"fb",50},{"cut",1400},{"slope",db6},{"drive",6},{"rel",5} } },
        { "Chirp",     { {"freq",1500},{"wave",triangle},{"rate",14},{"depth",45},{"lfoWave",square},{"time",190},{"fb",70},{"cut",1800},{"ftype",high},{"rel",.3f} } },
        { "Rattle",    { {"freq",120},{"wave",square},{"rate",24},{"depth",55},{"lfoWave",square},{"time",280},{"fb",58},{"cut",1600},{"slope",db18},{"drive",12},{"rel",.6f} } },
        { "Foghorn",   { {"freq",85},{"wave",saw},{"rate",.5f},{"depth",6},{"lfoWave",sine},{"time",620},{"fb",68},{"cut",900},{"slope",db24},{"drive",10},{"rel",3} } },
        { "Meltdown",  { {"freq",700},{"wave",square},{"rate",5},{"depth",90},{"lfoWave",triangle},{"time",420},{"fb",92},{"cut",1500},{"res",55},{"slope",db24},{"drive",18},{"rel",4} } },
        // Measured from the reference sample: a square wave flipping 416 / 1000 Hz every 77.5 ms, one 77 ms blip, then the long hit
        { "Wheel up",  { {"freq",645},{"wave",square},{"rate",6.45f},{"depth",31.6f},{"lfoWave",square},{"tone",1500},{"double",1},{"time",310},{"fb",50},{"cut",2000},{"rel",.05f} } },
        { "Ambulance", { {"freq",502},{"wave",triangle},{"rate",.8f},{"depth",10.4f},{"lfoWave",square},{"tone",4000},{"time",400},{"fb",45},{"cut",2400},{"rel",.4f} } },
        { "Riser",     { {"freq",420},{"wave",saw},{"rate",.35f},{"depth",60},{"lfoWave",saw},{"tone",5000},{"time",350},{"fb",66},{"cut",2600},{"res",35},{"rel",1.5f} } },
        { "Ray gun",   { {"freq",1300},{"wave",square},{"rate",13},{"depth",85},{"lfoWave",saw},{"time",160},{"fb",72},{"cut",3000},{"ftype",band},{"res",30},{"rel",.8f} } },
        { "Sub drop",  { {"freq",75},{"wave",sine},{"rate",.3f},{"depth",30},{"lfoWave",triangle},{"time",450},{"fb",55},{"cut",700},{"slope",db24},{"drive",14},{"rel",6} } },
        { "Cricket",   { {"freq",2100},{"wave",sine},{"rate",22},{"depth",12},{"lfoWave",square},{"time",210},{"fb",74},{"cut",1500},{"ftype",high},{"slope",db18},{"rel",.2f} } },
        { "Mosquito",  { {"freq",1150},{"wave",saw},{"rate",6},{"depth",4},{"lfoWave",sine},{"tone",6000},{"time",270},{"fb",60},{"cut",1700},{"ftype",band},{"res",45},{"rel",2.5f} } },
        { "Steppers",  { {"freq",330},{"wave",square},{"rate",4.67f},{"depth",25},{"lfoWave",square},{"lfoSync",1},{"tone",3500},{"echoSync",1},{"div",2},{"feel",1},{"fb",68},{"cut",1700},{"slope",db18},{"drive",8},{"rel",.5f} } },
        { "Ghost",     { {"freq",600},{"wave",sine},{"rate",.3f},{"depth",28},{"lfoWave",sine},{"time",700},{"fb",86},{"cut",800},{"ftype",band},{"res",25},{"drive",6},{"rel",6} } },
    };
    return p;
}
} // namespace chak
