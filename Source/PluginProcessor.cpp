#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr const char* Z = "0000000000000000";

    // Random pattern templates: 16 steps per lane, digit = chance/9, '9' = core hit.
    // Lanes: 0 Kick, 1 Kick 2, 2 Snare, 3 Clap, 4 Rim, 5 Closed Hat, 6 Open Hat, 7 Shaker,
    //        8 Ride, 9 Crash, 10 Tom Low, 11 Tom Mid, 12 Tom High, 13 Perc 1, 14 Perc 2, 15 Perc 3
    const char* const templates[7][16] =
    {
        // Techno
        { "9000900090009000", Z, Z, "0000900000009000", "0020002000200020", "6575657565756575",
          "0090009000900090", "3535353535353535", Z, Z, Z, Z, Z,
          "0203040302030403", "0001000200010020", Z },
        // House
        { "9000900090009000", Z, Z, "0000900000009000", Z, "3636363636363636",
          "0090009000900090", "2525252525252525", Z, Z, Z, Z, Z,
          "0001000300010003", "0200010002000100", Z },
        // Hard Groove
        { "9010900090109000", "0000000200000002", Z, "0000900000009000", "0303030403030304", "7575757575757575",
          "0090009000900090", "4545454545454545", Z, Z, "0000000000000303", "0000000000030000", "0000000000000030",
          "0304050403040504", "0002000300020003", Z },
        // Drum n Bass
        { "9000000200900000", Z, "0002900200029002", Z, Z, "8585858585858585",
          "0000000200000002", Z, "3030303030303030", Z, Z, Z, Z,
          "0000000300000003", "0003000000030000", Z },
        // Gabber
        { "9010901090109010", "0030003000300030", Z, "0000900000009000", Z, "5050505050505050",
          "0090009000900090", Z, Z, Z, Z, Z, Z, Z, Z, Z },
        // Hardcore
        { "9010901090109010", "0020002000200020", "0002900200029002", "0000900000009000", Z, "7575757575757575",
          "0090009000900090", Z, Z, Z, Z, Z, Z,
          "0003000000030000", "0000000300000003", Z },
        // Hip-hop
        { "9000002000902000", Z, "0001900000019000", "0000400000004000", "0000000000000200", "9050905090509050",
          "0000000200000020", Z, Z, Z, Z, Z, Z,
          "0001000000010000", Z, Z }
    };

    const char* const trackNames[16] = { "Kick", "Kick 2", "Snare", "Clap", "Rim", "Closed Hat", "Open Hat", "Shaker",
                                         "Ride", "Crash", "Tom Low", "Tom Mid", "Tom High", "Perc 1", "Perc 2", "Perc 3" };
    const int defaultNotes[16] = { 36, 35, 38, 39, 37, 42, 46, 70, 51, 49, 45, 47, 50, 56, 63, 75 };
    const int laneBaseVel[16]  = { 118, 105, 108, 100, 85, 78, 90, 72, 80, 105, 95, 95, 95, 85, 85, 85 };
    const int brSizes[4]       = { 1, 2, 4, 8 };
    const int stutterDivs[5]   = { 2, 3, 4, 6, 8 };

    uint64_t mix (uint64_t x)
    {
        x += 0x9E3779B97F4A7C15ULL;
        x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
        x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
        return x ^ (x >> 31);
    }

    float rand01 (uint64_t key) { return (float) ((mix (key) >> 40) & 0xFFFFFFULL) / 16777216.0f; }

    int64_t floorDiv (int64_t a, int64_t b)
    {
        int64_t q = a / b;
        if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
        return q;
    }

    int64_t mod64 (int64_t a, int64_t m) { return ((a % m) + m) % m; }
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout SequencerProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;

    auto fl = [] (float lo, float hi) { return NormalisableRange<float> (lo, hi); };

    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "style", 1 }, "Style",
        StringArray { "Techno", "House", "Hard Groove", "Drum n Bass", "Gabber", "Hardcore", "Hip-hop" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "genVar", 1 }, "Generator Variation", fl (0.f, 1.f), 0.5f));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "liveProb", 1 }, "Generate With Live Probability", false));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "bars", 1 }, "Pattern Length (Bars)", 1, 8, 4));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "rate", 1 }, "Step Rate",
        StringArray { "1/8", "1/16", "1/32" }, 1));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 }, "Swing", fl (0.f, 0.5f), 0.f));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "humanize", 1 }, "Humanize Velocity", fl (0.f, 1.f), 0.3f));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "channel", 1 }, "MIDI Channel", 1, 16, 10));
    p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "seed", 1 }, "Seed", 0, 9999, 1));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "bake", 1 }, "Bake Probability On Export", true));

    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "latch", 1 }, "Latch Effects", false));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "fxBR", 1 }, "Beat Repeat", false));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "brSize", 1 }, "Beat Repeat Size",
        StringArray { "1 step", "2 steps", "4 steps", "8 steps" }, 2));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "fxStutter", 1 }, "Stutter", false));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "stutterDiv", 1 }, "Stutter Rate",
        StringArray { "x2", "x3", "x4", "x6", "x8" }, 2));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "stutterDecay", 1 }, "Stutter Decay", fl (0.f, 1.f), 0.3f));
    p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "fxWarp", 1 }, "Warp", false));
    p.push_back (std::make_unique<AudioParameterChoice> (ParameterID { "warpMode", 1 }, "Warp Mode",
        StringArray { "Half-Time", "Double-Time", "Reverse", "Shuffle Beats", "Scatter" }, 0));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { "warpAmount", 1 }, "Warp Amount", fl (0.f, 1.f), 1.0f));

    for (int t = 0; t < numTracks; ++t)
    {
        p.push_back (std::make_unique<AudioParameterInt> (ParameterID { "note" + String (t), 1 },
                                                          String (t + 1) + " " + trackNames[t] + " Note", 0, 127, defaultNotes[t]));
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "mute" + String (t), 1 },
                                                           String (t + 1) + " " + trackNames[t] + " Mute", false));
        p.push_back (std::make_unique<AudioParameterBool> (ParameterID { "solo" + String (t), 1 },
                                                           String (t + 1) + " " + trackNames[t] + " Solo", false));
    }

    ClipCapture::addParameters (p);

    return { std::make_move_iterator (p.begin()), std::make_move_iterator (p.end()) };
}

//==============================================================================
SequencerProcessor::SequencerProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "STATE", createLayout())
{
    for (auto& c : cells) c.store (0);
    for (auto& f : midiFx) f.store (false);

    pBars         = apvts.getRawParameterValue ("bars");
    pRate         = apvts.getRawParameterValue ("rate");
    pSwing        = apvts.getRawParameterValue ("swing");
    pHumanize     = apvts.getRawParameterValue ("humanize");
    pChannel      = apvts.getRawParameterValue ("channel");
    pBrSize       = apvts.getRawParameterValue ("brSize");
    pStutterDiv   = apvts.getRawParameterValue ("stutterDiv");
    pStutterDecay = apvts.getRawParameterValue ("stutterDecay");
    pWarpMode     = apvts.getRawParameterValue ("warpMode");
    pWarpAmount   = apvts.getRawParameterValue ("warpAmount");
    pLatch        = apvts.getRawParameterValue ("latch");
    pSeed         = apvts.getRawParameterValue ("seed");
    pGenVar       = apvts.getRawParameterValue ("genVar");
    pLiveProb     = apvts.getRawParameterValue ("liveProb");
    pBake         = apvts.getRawParameterValue ("bake");
    pFx[0]        = apvts.getRawParameterValue ("fxBR");
    pFx[1]        = apvts.getRawParameterValue ("fxStutter");
    pFx[2]        = apvts.getRawParameterValue ("fxWarp");

    for (int t = 0; t < numTracks; ++t)
    {
        pNote[(size_t) t] = apvts.getRawParameterValue ("note" + juce::String (t));
        pMute[(size_t) t] = apvts.getRawParameterValue ("mute" + juce::String (t));
        pSolo[(size_t) t] = apvts.getRawParameterValue ("solo" + juce::String (t));
    }

    generatePattern (0, 1);   // start with a techno pattern so the grid is not empty
}

void SequencerProcessor::prepareToPlay (double, int)
{
    queueCount = 0;
    brK0 = std::numeric_limits<int64_t>::min();
    lastEndPpq = -1.0;
}

bool SequencerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

const char* SequencerProcessor::getTrackName (int t) { return trackNames[juce::jlimit (0, 15, t)]; }

//==============================================================================
uint32_t SequencerProcessor::pack (const Step& s)
{
    return (uint32_t) (juce::jlimit (0, 127, s.vel))
         | ((uint32_t) juce::jlimit (1, 100, s.prob) << 8)
         | ((uint32_t) juce::jlimit (1, 4, s.ratchet) << 16);
}

SequencerProcessor::Step SequencerProcessor::unpack (uint32_t v)
{
    Step s;
    s.vel     = (int) (v & 0xFF);
    s.prob    = juce::jlimit (1, 100, (int) ((v >> 8) & 0xFF));
    s.ratchet = juce::jlimit (1, 4, (int) ((v >> 16) & 0xFF));
    return s;
}

SequencerProcessor::Step SequencerProcessor::getStep (int track, int step) const
{
    if (track < 0 || track >= numTracks || step < 0 || step >= maxSteps) return {};
    return unpack (cells[(size_t) (track * maxSteps + step)].load());
}

void SequencerProcessor::setStep (int track, int step, const Step& s)
{
    if (track < 0 || track >= numTracks || step < 0 || step >= maxSteps) return;
    cells[(size_t) (track * maxSteps + step)].store (pack (s));
}

void SequencerProcessor::clearPattern()
{
    for (auto& c : cells) c.store (pack ({ 0, 100, 1 }));
}

void SequencerProcessor::copyBarToAll (int bar)
{
    const int bars = getBars();
    bar = juce::jlimit (0, bars - 1, bar);

    for (int t = 0; t < numTracks; ++t)
        for (int s = 0; s < 16; ++s)
        {
            const Step src = getStep (t, bar * 16 + s);
            for (int b = 0; b < bars; ++b)
                if (b != bar) setStep (t, b * 16 + s, src);
        }
}

int SequencerProcessor::getBars() const { return juce::jlimit (1, 8, (int) pBars->load()); }

bool SequencerProcessor::fxActive (int fx) const
{
    const size_t i = (size_t) juce::jlimit (0, 2, fx);
    return pFx[i]->load() > 0.5f || midiFx[i].load();
}

//==============================================================================
void SequencerProcessor::generatePattern (int style, int seed)
{
    style = juce::jlimit (0, 6, style);
    juce::Random r ((juce::int64) seed * 7919 + style * 31 + 5);

    const int bars = getBars();
    const float variation = pGenVar->load();
    const bool live = pLiveProb->load() > 0.5f;

    clearPattern();

    auto place = [&] (int t, int bar, int s, float chance, int baseVel)
    {
        int vel = baseVel + (s % 4 == 0 ? 8 : (s % 2 == 1 ? -8 : 0)) + r.nextInt (17) - 8;
        Step st;
        st.vel = juce::jlimit (1, 127, vel);
        st.ratchet = 1;

        if (chance >= 0.999f)
            st.prob = 100;
        else if (live)
            st.prob = juce::jlimit (5, 100, (int) (chance * 100.0f));
        else
        {
            if (r.nextFloat() >= chance) return;
            st.prob = 100;
        }

        setStep (t, bar * 16 + s, st);
    };

    for (int bar = 0; bar < bars; ++bar)
        for (int t = 0; t < numTracks; ++t)
            for (int s = 0; s < 16; ++s)
            {
                const int d = templates[style][t][s] - '0';
                if (d <= 0) continue;

                const float chance = d >= 9 ? 1.0f : juce::jmin (1.0f, (float) d / 9.0f * variation * 2.0f);
                place (t, bar, s, chance, laneBaseVel[t]);
            }

    for (int bar = 0; bar < bars; ++bar)
    {
        if ((bar + 1) % 4 == 0 || bar == bars - 1)   // fill at the end of each phrase
        {
            for (int s = 12; s < 16; ++s)
                place (2, bar, s, 0.7f, 70 + (s - 12) * 12);

            place (12, bar, 13, 0.6f, 100);
            place (11, bar, 14, 0.6f, 100);
            place (10, bar, 15, 0.6f, 100);
        }

        if (bar % 4 == 0)
            place (9, bar, 0, 0.6f, laneBaseVel[9]);
    }
}

//==============================================================================
juce::File SequencerProcessor::getTempExportFile() const
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory)
               .getChildFile ("Drum Sequencer")
               .getChildFile ("Drum Sequence.mid");
}

bool SequencerProcessor::exportPatternMidi (const juce::File& target) const
{
    static const double rateLengths[] = { 0.5, 0.25, 0.125 };
    const double L = rateLengths[juce::jlimit (0, 2, (int) pRate->load())];
    const int total = getTotalSteps();
    const double swing = pSwing->load();
    const int channel = juce::jlimit (1, 16, (int) pChannel->load());
    const bool bake = pBake->load() > 0.5f;
    const int tpq = 960;

    juce::Random rnd ((juce::int64) ((int) pSeed->load()) * 7919 + 13);

    bool soloAny = false;
    for (size_t t = 0; t < (size_t) numTracks; ++t)
        if (pSolo[t]->load() > 0.5f) soloAny = true;

    juce::MidiMessageSequence seq;
    seq.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4));

    for (int s = 0; s < total; ++s)
    {
        const double pos = s * L + ((s & 1) ? swing * L * 0.5 : 0.0);

        for (int t = 0; t < numTracks; ++t)
        {
            if (pMute[(size_t) t]->load() > 0.5f) continue;
            if (soloAny && pSolo[(size_t) t]->load() < 0.5f) continue;

            const Step st = getStep (t, s);
            if (st.vel <= 0) continue;
            if (bake && st.prob < 100 && rnd.nextFloat() * 100.0f >= (float) st.prob) continue;

            const int note = juce::jlimit (0, 127, (int) pNote[(size_t) t]->load());

            for (int j = 0; j < st.ratchet; ++j)
            {
                const double on = pos + j * L / st.ratchet;
                const double off = on + 0.45 * L / st.ratchet;

                auto mOn = juce::MidiMessage::noteOn (channel, note, (juce::uint8) juce::jlimit (1, 127, st.vel));
                mOn.setTimeStamp (on * tpq);
                auto mOff = juce::MidiMessage::noteOff (channel, note);
                mOff.setTimeStamp (off * tpq);
                seq.addEvent (mOn);
                seq.addEvent (mOff);
            }
        }
    }

    auto endMarker = juce::MidiMessage::endOfTrack();
    endMarker.setTimeStamp (total * L * tpq);
    seq.addEvent (endMarker);
    seq.updateMatchedPairs();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (tpq);
    file.addTrack (seq);

    target.getParentDirectory().createDirectory();
    target.deleteFile();

    juce::FileOutputStream out (target);
    if (! out.openedOk()) return false;
    return file.writeTo (out);
}

//==============================================================================
void SequencerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    processGenerated (buffer, midi);
    capture.processBlock (getPlayHead(), midi, buffer.getNumSamples(), getSampleRate());
}

void SequencerProcessor::processGenerated (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();

    // --- performance triggers from MIDI input: C1 = beat repeat, D1 = stutter, E1 = warp ---
    const bool latch = pLatch->load() > 0.5f;
    for (const auto metadata : midi)
    {
        const auto msg = metadata.getMessage();
        if (! msg.isNoteOnOrOff()) continue;

        const int n = msg.getNoteNumber();
        const int fx = n == 36 ? 0 : (n == 38 ? 1 : (n == 40 ? 2 : -1));
        if (fx < 0) continue;

        if (msg.isNoteOn())
            midiFx[(size_t) fx] = latch ? ! midiFx[(size_t) fx].load() : true;
        else if (! latch)
            midiFx[(size_t) fx] = false;
    }

    midi.clear();
    const int numSamples = buffer.getNumSamples();

    auto flushAll = [&] (int offset)
    {
        for (int i = 0; i < queueCount; ++i)
            if (! queue[(size_t) i].on)
                midi.addEvent (juce::MidiMessage::noteOff (queue[(size_t) i].channel, queue[(size_t) i].note), offset);
        queueCount = 0;
        brK0 = std::numeric_limits<int64_t>::min();
    };

    // --- transport -----------------------------------------------------------
    bool playing = false;
    double startPpq = 0.0, bpm = 120.0;

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            playing = pos->getIsPlaying();
            if (auto pp = pos->getPpqPosition()) startPpq = *pp; else playing = false;
            bpm = pos->getBpm().orFallback (120.0);
        }

    if (! playing)
    {
        flushAll (0);
        playStep = -1;
        lastEndPpq = -1.0;
        return;
    }

    if (bpm <= 0.0) bpm = 120.0;

    const double samplesPerPpq = getSampleRate() * 60.0 / bpm;
    const double endPpq = startPpq + numSamples / samplesPerPpq;

    if (lastEndPpq >= 0.0 && startPpq < lastEndPpq - 1e-3)   // loop or jump back
        flushAll (0);
    lastEndPpq = endPpq;

    // --- parameters ----------------------------------------------------------
    static const double rateLengths[] = { 0.5, 0.25, 0.125 };
    const double L          = rateLengths[juce::jlimit (0, 2, (int) pRate->load())];
    const int    total      = getTotalSteps();
    const double swing      = pSwing->load();
    const float  humRange   = 14.0f * pHumanize->load();
    const int    channel    = juce::jlimit (1, 16, (int) pChannel->load());
    const int    brSize     = brSizes[juce::jlimit (0, 3, (int) pBrSize->load())];
    const int    stutterDiv = stutterDivs[juce::jlimit (0, 4, (int) pStutterDiv->load())];
    const float  decay      = pStutterDecay->load();
    const int    warpMode   = juce::jlimit (0, 4, (int) pWarpMode->load());
    const float  warpAmount = pWarpAmount->load();
    const uint64_t seed     = (uint64_t) pSeed->load();

    bool soloAny = false;
    for (size_t t = 0; t < (size_t) numTracks; ++t)
        if (pSolo[t]->load() > 0.5f) soloAny = true;

    const bool brOn = fxActive (0), stutterOn = fxActive (1), warpOn = fxActive (2);
    if (! brOn) brK0 = std::numeric_limits<int64_t>::min();

    playStep = (int) mod64 ((int64_t) std::floor (startPpq / L), total);

    auto stepPos = [&] (int64_t k)
    {
        return (double) k * L + ((k & 1) ? swing * L * 0.5 : 0.0);
    };

    auto schedule = [&] (const Pending& e)
    {
        if (queueCount < queueSize)
            queue[(size_t) queueCount++] = e;
    };

    // warp: remaps which pattern step is played at this position
    auto warpIndex = [&] (int idx, int64_t k, int64_t kSrc, bool& skip) -> int
    {
        switch (warpMode)
        {
            case 0:  // half-time: pattern advances every second step
                if (k & 1) { skip = true; return idx; }
                return (int) mod64 (floorDiv (kSrc, 2), total);

            case 1:  // double-time
                return (int) mod64 (kSrc * 2, total);

            case 2:  // reverse
                return total - 1 - idx;

            case 3:  // shuffle the four beats of each bar
            {
                const int bar = idx / 16, beat = (idx % 16) / 4, within = idx % 4;
                const int newBeat = (int) (mix (mix (seed + 0x77ULL) + (uint64_t) floorDiv (kSrc, 16) * 8ULL + (uint64_t) beat) % 4ULL);
                return bar * 16 + newBeat * 4 + within;
            }

            default: // scatter: random step inside the bar
                return (idx / 16) * 16 + (int) (mix (mix (seed + 0x99ULL) + (uint64_t) kSrc) % 16ULL);
        }
    };

    // --- generate the steps that start inside this block -------------------------
    for (int64_t k = (int64_t) std::floor (startPpq / L) - 1; ; ++k)
    {
        const double pos = stepPos (k);
        if (pos >= endPpq) break;
        if (pos < startPpq) continue;

        int64_t kSrc = k;

        if (brOn)
        {
            if (brK0 == std::numeric_limits<int64_t>::min()) brK0 = k;
            kSrc = (brK0 - brSize) + mod64 (k - brK0, brSize);   // loop the slice that just played
        }

        int idx = (int) mod64 (kSrc, total);

        if (warpOn && rand01 (mix (seed + (uint64_t) k * 0x9E3779B97F4A7C15ULL) + 0x31ULL) < warpAmount)
        {
            bool skip = false;
            idx = warpIndex (idx, k, kSrc, skip);
            if (skip) continue;
            idx = (int) mod64 (idx, total);
        }

        for (int t = 0; t < numTracks; ++t)
        {
            if (pMute[(size_t) t]->load() > 0.5f) continue;
            if (soloAny && pSolo[(size_t) t]->load() < 0.5f) continue;

            const Step s = getStep (t, idx);
            if (s.vel <= 0) continue;

            const uint64_t key = mix (seed + (uint64_t) k * 0x9E3779B97F4A7C15ULL) + (uint64_t) (t + 1);

            if (s.prob < 100 && rand01 (key) * 100.0f >= (float) s.prob) continue;

            const int note = juce::jlimit (0, 127, (int) pNote[(size_t) t]->load());
            int ratchet = juce::jmax (1, s.ratchet);
            if (stutterOn) ratchet = juce::jmax (ratchet, stutterDiv);

            if (t == 5)   // closed hat chokes the open hat
                schedule ({ pos, juce::jlimit (0, 127, (int) pNote[6]->load()), 0, channel, false });

            for (int j = 0; j < ratchet; ++j)
            {
                const double onPpq = pos + j * L / ratchet;
                const double offPpq = onPpq + 0.45 * L / ratchet;

                float v = (float) s.vel;
                if (stutterOn && decay > 0.0f)
                    v *= 1.0f - decay * (float) j / (float) ratchet;

                v += (rand01 (mix (key) + (uint64_t) j + 0x55ULL) * 2.0f - 1.0f) * humRange;
                const int vel = juce::jlimit (1, 127, (int) v);

                schedule ({ onPpq, note, vel, channel, true });
                schedule ({ offPpq, note, 0, channel, false });
            }
        }
    }

    // --- emit everything that is due in this block --------------------------------
    int w = 0;
    for (int r = 0; r < queueCount; ++r)
    {
        const Pending e = queue[(size_t) r];

        if (e.ppq < endPpq)
        {
            const int offset = juce::jlimit (0, numSamples - 1, (int) ((e.ppq - startPpq) * samplesPerPpq));
            if (e.on)
                midi.addEvent (juce::MidiMessage::noteOn (e.channel, e.note, (juce::uint8) e.velocity), offset);
            else
                midi.addEvent (juce::MidiMessage::noteOff (e.channel, e.note), offset);
        }
        else
            queue[(size_t) w++] = e;
    }
    queueCount = w;
}

//==============================================================================
juce::AudioProcessorEditor* SequencerProcessor::createEditor()
{
    return createSequencerEditor (*this);
}

void SequencerProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    capture.saveToTree (state);

    auto old = state.getChildWithName ("PATTERN");
    if (old.isValid()) state.removeChild (old, nullptr);

    std::vector<juce::uint8> bytes;
    bytes.reserve ((size_t) (numTracks * maxSteps * 3));
    for (int t = 0; t < numTracks; ++t)
        for (int s = 0; s < maxSteps; ++s)
        {
            const Step st = getStep (t, s);
            bytes.push_back ((juce::uint8) st.vel);
            bytes.push_back ((juce::uint8) st.prob);
            bytes.push_back ((juce::uint8) st.ratchet);
        }

    juce::ValueTree pattern ("PATTERN");
    pattern.setProperty ("data", juce::Base64::toBase64 (bytes.data(), bytes.size()), nullptr);
    state.appendChild (pattern, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void SequencerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            apvts.replaceState (tree);
            capture.loadFromTree (tree);

            auto pattern = tree.getChildWithName ("PATTERN");
            if (pattern.isValid())
            {
                juce::MemoryOutputStream out;
                if (juce::Base64::convertFromBase64 (out, pattern["data"].toString())
                    && out.getDataSize() == (size_t) (numTracks * maxSteps * 3))
                {
                    const auto* b = static_cast<const juce::uint8*> (out.getData());
                    for (int t = 0; t < numTracks; ++t)
                        for (int s = 0; s < maxSteps; ++s)
                        {
                            const size_t i = (size_t) ((t * maxSteps + s) * 3);
                            setStep (t, s, { (int) b[i], (int) b[i + 1], (int) b[i + 2] });
                        }
                }
            }
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SequencerProcessor();
}
