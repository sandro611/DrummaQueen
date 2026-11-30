#include "PluginEditor.h"

namespace
{
    using APVTS = juce::AudioProcessorValueTreeState;

    juce::Colour trackColour (int t)
    {
        if (t <= 1)  return juce::Colour (0xffe5484d);   // kicks
        if (t <= 4)  return juce::Colour (0xfff5a623);   // snare, clap, rim
        if (t <= 7)  return juce::Colour (0xffffd60a);   // hats, shaker
        if (t <= 9)  return juce::Colour (0xff8bd450);   // ride, crash
        if (t <= 12) return juce::Colour (0xff30c4c9);   // toms
        return juce::Colour (0xffa371f7);                // perc
    }

    //==========================================================================
    class StepGrid : public juce::Component
    {
    public:
        explicit StepGrid (SequencerProcessor& p) : proc (p) {}

        int page = 0;          // bar shown (0..7)
        int mode = 0;          // 0 steps, 1 velocity, 2 probability, 3 ratchet
        bool follow = true;

        void paint (juce::Graphics& g) override
        {
            g.fillAll (juce::Colour (0xff121212));

            const float cw = getWidth() / 16.0f, ch = getHeight() / 16.0f;
            const int total = proc.getTotalSteps();
            const int ps = proc.getPlayStep();

            for (int r = 0; r < 16; ++r)
                for (int c = 0; c < 16; ++c)
                {
                    const int idx = page * 16 + c;
                    const bool inRange = idx < total;
                    auto cell = juce::Rectangle<float> (c * cw, r * ch, cw, ch).reduced (1.0f);

                    g.setColour (! inRange ? juce::Colour (0xff171717)
                                           : ((c / 4) % 2 == 0 ? juce::Colour (0xff2d2d2d) : juce::Colour (0xff232323)));
                    g.fillRect (cell);
                    if (! inRange) continue;

                    const auto st = proc.getStep (r, idx);
                    if (st.vel <= 0) continue;

                    const auto col = trackColour (r);
                    const auto full = cell;

                    if (mode == 1)
                    {
                        g.setColour (col);
                        g.fillRect (cell.removeFromBottom (cell.getHeight() * (float) st.vel / 127.0f));
                    }
                    else if (mode == 2)
                    {
                        g.setColour (col);
                        g.fillRect (cell.removeFromBottom (cell.getHeight() * (float) st.prob / 100.0f));
                    }
                    else
                    {
                        g.setColour (col.withAlpha (0.35f + 0.65f * (float) st.vel / 127.0f));
                        g.fillRect (cell);
                    }

                    if (mode == 0 && st.prob < 100)
                    {
                        g.setColour (juce::Colours::white.withAlpha (0.9f));
                        g.fillRect (full.getX(), full.getY(), full.getWidth() * (float) st.prob / 100.0f, 2.0f);
                    }

                    if (st.ratchet > 1)
                    {
                        g.setColour (juce::Colours::black.withAlpha (0.85f));
                        g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
                        g.drawText (juce::String (st.ratchet) + "x", full.toNearestInt(), juce::Justification::bottomRight);
                    }
                }

            if (ps >= 0 && ps / 16 == page)
            {
                g.setColour (juce::Colours::white.withAlpha (0.14f));
                g.fillRect ((float) (ps % 16) * cw, 0.0f, cw, (float) getHeight());
            }
        }

        void mouseDown (const juce::MouseEvent& e) override { edit (e, true); }
        void mouseDrag (const juce::MouseEvent& e) override { edit (e, false); }

    private:
        void edit (const juce::MouseEvent& e, bool isDown)
        {
            const float cw = getWidth() / 16.0f, ch = getHeight() / 16.0f;
            if (cw <= 0.0f || ch <= 0.0f) return;

            const auto p = e.getPosition();
            const int col = juce::jlimit (0, 15, (int) ((float) p.x / cw));
            const int row = juce::jlimit (0, 15, (int) ((float) p.y / ch));
            const int idx = page * 16 + col;
            if (idx >= proc.getTotalSteps()) return;

            auto st = proc.getStep (row, idx);

            if (e.mods.isRightButtonDown())          // right click / drag clears
            {
                proc.setStep (row, idx, { 0, 100, 1 });
                return;
            }

            const float frac = juce::jlimit (0.0f, 1.0f, 1.0f - ((float) p.y - (float) row * ch) / ch);

            switch (mode)
            {
                case 0:   // toggle steps, drag paints the same state
                    if (isDown) paintOn = (st.vel == 0);
                    if (paintOn) { if (st.vel == 0) st.vel = 100; }
                    else         st.vel = 0;
                    proc.setStep (row, idx, st);
                    break;

                case 1:   // velocity (turns the step on)
                    st.vel = juce::jlimit (1, 127, (int) (frac * 127.0f));
                    proc.setStep (row, idx, st);
                    break;

                case 2:   // probability (active steps only)
                    if (st.vel > 0)
                    {
                        st.prob = juce::jlimit (1, 100, (int) (frac * 100.0f));
                        proc.setStep (row, idx, st);
                    }
                    break;

                default:  // ratchet: click cycles 1 -> 2 -> 3 -> 4
                    if (isDown && st.vel > 0)
                    {
                        st.ratchet = st.ratchet % 4 + 1;
                        proc.setStep (row, idx, st);
                    }
                    break;
            }
        }

        SequencerProcessor& proc;
        bool paintOn = true;
    };

    //==========================================================================
    class SeqDragPad : public juce::Component
    {
    public:
        explicit SeqDragPad (SequencerProcessor& p) : proc (p) {}

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat().reduced (1.0f);
            g.setColour (juce::Colour (0xff2e6b3a));
            g.fillRoundedRectangle (b, 8.0f);
            g.setColour (juce::Colours::white);
            g.setFont (juce::FontOptions (16.0f, juce::Font::bold));
            g.drawText ("Drag the whole sequence (MIDI) into your DAW", getLocalBounds(), juce::Justification::centred);
        }

        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (dragging || e.getDistanceFromDragStart() < 8) return;

            const auto file = proc.getTempExportFile();
            if (! proc.exportPatternMidi (file)) return;

            dragging = true;
            juce::DragAndDropContainer::performExternalDragDropOfFiles (
                juce::StringArray (file.getFullPathName()), false, this,
                [safe = juce::Component::SafePointer<SeqDragPad> (this)] { if (safe != nullptr) safe->dragging = false; });
        }

        void mouseUp (const juce::MouseEvent&) override { dragging = false; }

    private:
        SequencerProcessor& proc;
        bool dragging = false;
    };

    //==========================================================================
    class TrackHeader : public juce::Component
    {
    public:
        TrackHeader (SequencerProcessor& p, int t)
        {
            name.setText (juce::String (t + 1) + "  " + SequencerProcessor::getTrackName (t), juce::dontSendNotification);
            name.setColour (juce::Label::textColourId, trackColour (t));
            name.setFont (juce::Font (juce::FontOptions (13.0f)));

            note.setSliderStyle (juce::Slider::IncDecButtons);
            note.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 32, 20);

            mute.setButtonText ("M");
            mute.setClickingTogglesState (true);
            mute.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd9534f));
            solo.setButtonText ("S");
            solo.setClickingTogglesState (true);
            solo.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffe0b400));

            addAndMakeVisible (name);
            addAndMakeVisible (note);
            addAndMakeVisible (mute);
            addAndMakeVisible (solo);

            noteAtt = std::make_unique<APVTS::SliderAttachment> (p.apvts, "note" + juce::String (t), note);
            muteAtt = std::make_unique<APVTS::ButtonAttachment> (p.apvts, "mute" + juce::String (t), mute);
            soloAtt = std::make_unique<APVTS::ButtonAttachment> (p.apvts, "solo" + juce::String (t), solo);
        }

        void resized() override
        {
            auto b = getLocalBounds().reduced (1);
            solo.setBounds (b.removeFromRight (24));
            b.removeFromRight (2);
            mute.setBounds (b.removeFromRight (24));
            b.removeFromRight (2);
            note.setBounds (b.removeFromRight (72));
            name.setBounds (b);
        }

    private:
        juce::Label name;
        juce::Slider note;
        juce::TextButton mute, solo;
        std::unique_ptr<APVTS::SliderAttachment> noteAtt;
        std::unique_ptr<APVTS::ButtonAttachment> muteAtt, soloAtt;
    };

    //==========================================================================
    class SequencerEditor : public juce::AudioProcessorEditor,
                            private juce::Timer
    {
    public:
        explicit SequencerEditor (SequencerProcessor& p)
            : AudioProcessorEditor (&p), proc (p), grid (p), pad (p), clipUI (p.capture)
        {
            // ---- row 1: generator ----
            addCombo (styleBox, "style");
            generateBtn.setButtonText ("Generate");
            generateBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff2e6b3a));
            initLabel (varLabel, "Variation");
            addBar (varSlider, "genVar");
            addToggle (liveProbBtn, "Live probability", "liveProb");
            clearBtn.setButtonText ("Clear");
            copyBtn.setButtonText ("Copy bar to all");

            // ---- row 2: global ----
            initLabel (barsLabel, "Bars");
            addSpinner (barsSlider, "bars");
            initLabel (rateLabel, "Rate");
            addCombo (rateBox, "rate");
            initLabel (swingLabel, "Swing");
            addBar (swingSlider, "swing");
            initLabel (humLabel, "Humanize");
            addBar (humSlider, "humanize");
            initLabel (chLabel, "Ch");
            addSpinner (chSlider, "channel");
            initLabel (modeLabel, "Edit");
            modeBox.addItemList ({ "Steps", "Velocity", "Probability", "Ratchet" }, 1);
            modeBox.setSelectedItemIndex (0, juce::dontSendNotification);
            followBtn.setButtonText ("Follow");
            followBtn.setToggleState (true, juce::dontSendNotification);

            // ---- row 3: performance effects ----
            addToggle (latchBtn, "Latch", "latch");
            static const char* fxNames[3] = { "Beat Repeat", "Stutter", "Warp" };
            for (int i = 0; i < 3; ++i)
            {
                fxBtn[(size_t) i].setButtonText (fxNames[i]);
                fxBtn[(size_t) i].setClickingTogglesState (false);
                fxBtn[(size_t) i].setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff7a1a));
                fxBtn[(size_t) i].onStateChange = [this, i]
                {
                    if (! latchOn()) setFx (i, fxBtn[(size_t) i].isDown());
                };
                fxBtn[(size_t) i].onClick = [this, i]
                {
                    if (latchOn()) setFx (i, ! fxParamOn (i));
                };
                addAndMakeVisible (fxBtn[(size_t) i]);
            }
            addCombo (brBox, "brSize");
            addCombo (stutterBox, "stutterDiv");
            initLabel (decayLabel, "Decay");
            addBar (decaySlider, "stutterDecay");
            addCombo (warpBox, "warpMode");
            initLabel (amountLabel, "Amount");
            addBar (amountSlider, "warpAmount");

            // ---- row 4: bar pages ----
            initLabel (pageLabel, "Bar");
            for (int i = 0; i < 8; ++i)
            {
                auto& bt = pageBtns[(size_t) i];
                bt.setButtonText (juce::String (i + 1));
                bt.setClickingTogglesState (true);
                bt.setRadioGroupId (101);
                bt.onClick = [this, i]
                {
                    grid.page = i;
                    grid.follow = false;
                    followBtn.setToggleState (false, juce::dontSendNotification);
                    grid.repaint();
                };
                addAndMakeVisible (bt);
            }
            pageBtns[0].setToggleState (true, juce::dontSendNotification);

            // ---- grid + track headers ----
            for (int t = 0; t < SequencerProcessor::numTracks; ++t)
            {
                headers.push_back (std::make_unique<TrackHeader> (p, t));
                addAndMakeVisible (*headers.back());
            }

            // ---- export panel ----
            initLabel (exportLabel, "Sequence export");
            saveBtn.setButtonText ("Save .mid...");
            addToggle (bakeBtn, "Bake probability into export", "bake");
            initLabel (hintLabel, "Beat Repeat / Stutter / Warp can also be triggered with MIDI notes C1, D1, E1.");
            hintLabel.setFont (juce::Font (juce::FontOptions (12.0f)));

            // ---- callbacks ----
            generateBtn.onClick = [this]
            {
                const int newSeed = juce::Random::getSystemRandom().nextInt (10000);
                if (auto* sp = proc.apvts.getParameter ("seed"))
                {
                    sp->beginChangeGesture();
                    sp->setValueNotifyingHost (sp->convertTo0to1 ((float) newSeed));
                    sp->endChangeGesture();
                }
                proc.generatePattern (styleBox.getSelectedItemIndex(), newSeed);
                grid.repaint();
            };
            clearBtn.onClick = [this] { proc.clearPattern(); grid.repaint(); };
            copyBtn.onClick = [this] { proc.copyBarToAll (grid.page); grid.repaint(); };
            modeBox.onChange = [this] { grid.mode = modeBox.getSelectedItemIndex(); grid.repaint(); };
            followBtn.onClick = [this] { grid.follow = followBtn.getToggleState(); };
            saveBtn.onClick = [this]
            {
                chooser = std::make_unique<juce::FileChooser> ("Save drum sequence",
                    juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Drum Sequence.mid"),
                    "*.mid");
                chooser->launchAsync (juce::FileBrowserComponent::saveMode
                                          | juce::FileBrowserComponent::canSelectFiles
                                          | juce::FileBrowserComponent::warnAboutOverwriting,
                                      [sp = &proc] (const juce::FileChooser& fc)
                                      {
                                          const auto f = fc.getResult();
                                          if (f != juce::File())
                                              sp->exportPatternMidi (f.withFileExtension ("mid"));
                                      });
            };

            for (juce::Component* c : std::initializer_list<juce::Component*> {
                     &generateBtn, &clearBtn, &copyBtn, &modeBox, &followBtn, &grid,
                     &pad, &saveBtn, &clipUI })
                addAndMakeVisible (*c);

            setResizable (true, true);
            setResizeLimits (1000, 700, 1920, 1200);
            setSize (1200, 800);
            startTimerHz (30);
        }

        ~SequencerEditor() override { stopTimer(); }

        void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff0d0d0d)); }

        void resized() override
        {
            auto b = getLocalBounds().reduced (8);

            auto place = [] (juce::Rectangle<int>& row, juce::Component& c, int w)
            {
                c.setBounds (row.removeFromLeft (w));
                row.removeFromLeft (6);
            };

            auto r1 = b.removeFromTop (30);
            place (r1, styleBox, 150);  place (r1, generateBtn, 90);
            place (r1, varLabel, 66);   place (r1, varSlider, 130);
            place (r1, liveProbBtn, 170);
            place (r1, clearBtn, 60);   place (r1, copyBtn, 120);
            b.removeFromTop (4);

            auto r2 = b.removeFromTop (30);
            place (r2, barsLabel, 34);   place (r2, barsSlider, 100);
            place (r2, rateLabel, 34);   place (r2, rateBox, 76);
            place (r2, swingLabel, 48);  place (r2, swingSlider, 120);
            place (r2, humLabel, 68);    place (r2, humSlider, 120);
            place (r2, chLabel, 24);     place (r2, chSlider, 100);
            place (r2, modeLabel, 34);   place (r2, modeBox, 110);
            place (r2, followBtn, 80);
            b.removeFromTop (4);

            auto r3 = b.removeFromTop (30);
            place (r3, latchBtn, 70);
            place (r3, fxBtn[0], 100);   place (r3, brBox, 100);
            place (r3, fxBtn[1], 80);    place (r3, stutterBox, 70);
            place (r3, decayLabel, 46);  place (r3, decaySlider, 100);
            place (r3, fxBtn[2], 70);    place (r3, warpBox, 120);
            place (r3, amountLabel, 56); place (r3, amountSlider, 100);
            b.removeFromTop (4);

            auto r4 = b.removeFromTop (26);
            place (r4, pageLabel, 34);
            for (auto& bt : pageBtns) place (r4, bt, 38);
            b.removeFromTop (4);

            // bottom panel
            auto bottom = b.removeFromBottom (210);
            b.removeFromBottom (6);

            auto exportArea = bottom.removeFromLeft (bottom.getWidth() * 45 / 100);
            exportLabel.setBounds (exportArea.removeFromTop (22));
            pad.setBounds (exportArea.removeFromTop (84).reduced (0, 2));
            exportArea.removeFromTop (6);
            auto exRow = exportArea.removeFromTop (28);
            saveBtn.setBounds (exRow.removeFromLeft (120));
            exRow.removeFromLeft (8);
            bakeBtn.setBounds (exRow);
            hintLabel.setBounds (exportArea.removeFromTop (40));
            clipUI.setBounds (bottom);

            // grid with track headers
            auto headerArea = b.removeFromLeft (216);
            grid.setBounds (b);

            const int h = b.getHeight();
            for (int t = 0; t < SequencerProcessor::numTracks; ++t)
            {
                const int y0 = headerArea.getY() + (int) ((float) t * (float) h / 16.0f);
                const int y1 = headerArea.getY() + (int) ((float) (t + 1) * (float) h / 16.0f);
                headers[(size_t) t]->setBounds (headerArea.getX(), y0, headerArea.getWidth(), y1 - y0);
            }
        }

    private:
        // ---- small helpers -----------------------------------------------------
        void initLabel (juce::Label& l, const juce::String& text)
        {
            l.setText (text, juce::dontSendNotification);
            l.setColour (juce::Label::textColourId, juce::Colours::lightgrey);
            addAndMakeVisible (l);
        }

        void addCombo (juce::ComboBox& box, const juce::String& id)
        {
            if (auto* cp = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
                box.addItemList (cp->choices, 1);
            comboAtts.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, id, box));
            addAndMakeVisible (box);
        }

        void addBar (juce::Slider& s, const juce::String& id)
        {
            s.setSliderStyle (juce::Slider::LinearBar);
            sliderAtts.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, s));
            addAndMakeVisible (s);
        }

        void addSpinner (juce::Slider& s, const juce::String& id)
        {
            s.setSliderStyle (juce::Slider::IncDecButtons);
            s.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 40, 24);
            sliderAtts.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, s));
            addAndMakeVisible (s);
        }

        void addToggle (juce::ToggleButton& b, const juce::String& text, const juce::String& id)
        {
            b.setButtonText (text);
            buttonAtts.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.apvts, id, b));
            addAndMakeVisible (b);
        }

        bool latchOn() const { return proc.apvts.getRawParameterValue ("latch")->load() > 0.5f; }

        static const char* fxId (int i)
        {
            static const char* ids[3] = { "fxBR", "fxStutter", "fxWarp" };
            return ids[juce::jlimit (0, 2, i)];
        }

        bool fxParamOn (int i) const { return proc.apvts.getRawParameterValue (fxId (i))->load() > 0.5f; }

        void setFx (int i, bool on)
        {
            if (auto* prm = proc.apvts.getParameter (fxId (i)))
            {
                if ((prm->getValue() > 0.5f) == on) return;
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (on ? 1.0f : 0.0f);
                prm->endChangeGesture();
            }
        }

        void timerCallback() override
        {
            const int bars = proc.getBars();
            for (int i = 0; i < 8; ++i)
                pageBtns[(size_t) i].setEnabled (i < bars);

            if (grid.page >= bars) grid.page = bars - 1;

            const int ps = proc.getPlayStep();
            if (grid.follow && ps >= 0) grid.page = juce::jlimit (0, bars - 1, ps / 16);

            pageBtns[(size_t) grid.page].setToggleState (true, juce::dontSendNotification);

            for (int i = 0; i < 3; ++i)
                fxBtn[(size_t) i].setToggleState (proc.fxActive (i), juce::dontSendNotification);

            grid.repaint();
        }

        // ---- members (components first, attachments last) ----------------------
        SequencerProcessor& proc;

        juce::ComboBox styleBox, rateBox, modeBox, brBox, stutterBox, warpBox;
        juce::TextButton generateBtn, clearBtn, copyBtn, saveBtn;
        juce::ToggleButton liveProbBtn, followBtn, latchBtn, bakeBtn;
        std::array<juce::TextButton, 3> fxBtn;
        std::array<juce::TextButton, 8> pageBtns;
        juce::Slider varSlider, barsSlider, swingSlider, humSlider, chSlider, decaySlider, amountSlider;
        juce::Label varLabel, barsLabel, rateLabel, swingLabel, humLabel, chLabel, modeLabel,
                    decayLabel, amountLabel, pageLabel, exportLabel, hintLabel;

        StepGrid grid;
        SeqDragPad pad;
        ClipCaptureUI clipUI;
        std::vector<std::unique_ptr<TrackHeader>> headers;
        std::unique_ptr<juce::FileChooser> chooser;

        std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> comboAtts;
        std::vector<std::unique_ptr<APVTS::SliderAttachment>> sliderAtts;
        std::vector<std::unique_ptr<APVTS::ButtonAttachment>> buttonAtts;
    };
}

juce::AudioProcessorEditor* createSequencerEditor (SequencerProcessor& p)
{
    return new SequencerEditor (p);
}
