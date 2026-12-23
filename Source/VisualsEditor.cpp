#include "VisualsEditor.h"
#include "LoopbackCapture.h"
#include "PbI18n.h"
#include "VisualsTheme.h"

#if JucePlugin_Build_Standalone
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#endif

using namespace juce;

namespace fhvis
{
    namespace
    {
        // Referenzen auf die aktuellen Theme-Farben (VisualsTheme.h): folgen hell/dunkel ohne Neuanlegen
        const Colour &bg = look().bg, &panel = look().panel, &line = look().line, &text = look().text, &dim = look().dim, &accent = look().accent;

        const char* globalIds[12]  { "intensity", "speed", "beatsync", "fade", "bloom", "grain", "exposure", "flash", "aberration", "hue", "strobe", "blackout" };
        const char* globalKeys[12] { "param.intensity", "param.speed", "param.beatsync", "param.fade", "param.bloom", "param.grain", "param.exposure",
                                     "param.flash", "param.aberration", "param.hue", "param.strobe", "param.blackout" };
    }

    VisualsEditor::VisualsEditor (VisualsProcessor& p)
        : AudioProcessorEditor (p), proc (p), host (p.host()),
          preview ((updateLook(), p.host())),   // Farben vor dem Anlegen von Browser/Einstellungen auf hell/dunkel stellen
          browser (p), settings (p)
    {
        setOpaque (true);
        lookAndFeel.setColourScheme (colourSchemeFor (look()));
        setLookAndFeel (&lookAndFeel);
        ds::Theme::get().addChangeListener (this);
        addAndMakeVisible (preview);
        addAndMakeVisible (browser);
        addAndMakeVisible (settings);

        const char* tabKeys[3] { "tab.scenes", "tab.live", "tab.output" };
        for (int i = 0; i < 3; ++i)
        {
            tabButtons[i].setButtonText (pb::tr (tabKeys[i]));
            tabButtons[i].setRadioGroupId (77);
            tabButtons[i].setClickingTogglesState (true);
            tabButtons[i].setColour (TextButton::buttonColourId, panel);
            tabButtons[i].setColour (TextButton::buttonOnColourId, look().tabOn);
            tabButtons[i].setColour (TextButton::textColourOffId, dim);
            tabButtons[i].setColour (TextButton::textColourOnId, text);
            tabButtons[i].setColour (ComboBox::outlineColourId, panel);
            tabButtons[i].onClick = [this, i] { if (tabButtons[i].getToggleState()) showTab ((Tab) i); };
            addAndMakeVisible (tabButtons[i]);
        }
        updateButton.setButtonText (pb::tr ("ui.update"));
        styleButton (updateButton);
        updateButton.onClick = [this] { browser.checkCatalog (true); };
        addAndMakeVisible (updateButton);
        catalogLabel.setColour (Label::textColourId, dim);
        catalogLabel.setJustificationType (Justification::centredRight);
        catalogLabel.setFont (FontOptions (12.0f));
        addAndMakeVisible (catalogLabel);
        browser.onStatusChanged = [this] { catalogLabel.setText (browser.catalogStatus(), dontSendNotification); };
        catalogLabel.setText (browser.catalogStatus(), dontSendNotification);

        auto section = [this] (Label& l, const String& key)
        {
            l.setText (pb::tr (key), dontSendNotification);
            l.setColour (Label::textColourId, dim);
            l.setFont (FontOptions (12.0f, Font::bold));
            addAndMakeVisible (l);
        };
        section (sectionSlots, "ui.slots");
        section (sectionCues, "ui.snapshots");
        section (sectionLook, "ui.look");
        section (sectionLive, "ui.live");
        section (sectionOut, "ui.output");
        section (sectionMedia, "ui.media");

        for (int i = 0; i < params::numCueSlots; ++i)
        {
            auto* b = slotButtons.add (new TextButton());
            b->setComponentID ("slot:" + String (i));
            styleButton (*b);
            b->onClick = [this, i] { proc.selectSlot (i); refreshSlots(); };
            addAndMakeVisible (b);
        }

        qualityBox.addItemList ({ pb::tr ("ui.qLow"), pb::tr ("ui.qMedium"), pb::tr ("ui.qHigh"), pb::tr ("ui.qUltra") }, 1);
        qualityBox.setSelectedItemIndex ((int) host.getQuality(), dontSendNotification);
        qualityBox.onChange = [this]
        {
            host.setQuality ((Quality) qualityBox.getSelectedItemIndex());
            proc.extra().setProperty ("quality", qualityBox.getSelectedItemIndex(), nullptr);
        };
        addAndMakeVisible (qualityBox);

        sizeBox.addItemList ({ "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160", "1080 x 1920", "1080 x 1080" }, 1);
        const auto rs = host.getRenderSize();
        const String cur = String (rs.x) + " x " + String (rs.y);
        for (int i = 0; i < sizeBox.getNumItems(); ++i)
            if (sizeBox.getItemText (i) == cur) sizeBox.setSelectedItemIndex (i, dontSendNotification);
        sizeBox.onChange = [this]
        {
            const auto t = sizeBox.getText();
            const int w = t.upToFirstOccurrenceOf (" x ", false, false).getIntValue(), h = t.fromFirstOccurrenceOf (" x ", false, false).getIntValue();
            host.setRenderSize (w, h);
            proc.extra().setProperty ("renderW", w, nullptr);
            proc.extra().setProperty ("renderH", h, nullptr);
        };
        addAndMakeVisible (sizeBox);

        for (int i = 0; i < 12; ++i)
            setupKnob (globals[i], globalIds[i], globalKeys[i]);

        for (int i = 0; i < VisualsProcessor::numCues; ++i)
        {
            auto* b = cueButtons.add (new TextButton (String (i + 1)));
            b->setComponentID ("cue:" + String (i));
            b->setTooltip (pb::tr ("ui.cueTip"));
            styleButton (*b);
            b->onClick = [this, i]
            {
                if (ModifierKeys::currentModifiers.isShiftDown() || ! proc.hasCue (i))
                    proc.storeCue (i);
                else
                    proc.recallCue (i);
                refreshCueButtons();
            };
            addAndMakeVisible (b);
        }

        tapButton.setButtonText (pb::tr ("ui.tap"));
        tapButton.setComponentID ("tap");
        tapButton.onClick = [this] { host.tap(); tempoBox.setSelectedItemIndex (2, dontSendNotification); proc.extra().setProperty ("tempo", 2, nullptr); };
        resyncButton.setButtonText (pb::tr ("ui.resync"));
        resyncButton.setComponentID ("resync");
        resyncButton.onClick = [this] { host.resync(); };
        tempoBox.addItemList ({ pb::tr ("ui.tempoHost"), pb::tr ("ui.tempoBpm"), pb::tr ("ui.tempoTap") }, 1);
        tempoBox.setSelectedItemIndex ((int) host.getTempoSource(), dontSendNotification);
        tempoBox.onChange = [this]
        {
            host.setTempoSource ((VisualHost::TempoSource) tempoBox.getSelectedItemIndex());
            proc.extra().setProperty ("tempo", tempoBox.getSelectedItemIndex(), nullptr);
        };
        bpmSlider.setRange (40.0, 240.0, 0.1);
        bpmSlider.setValue (host.getBpm(), dontSendNotification);
        bpmSlider.setTextValueSuffix (" BPM");
        bpmSlider.onValueChange = [this]
        {
            host.setBpm (bpmSlider.getValue());
            proc.extra().setProperty ("bpm", bpmSlider.getValue(), nullptr);
            if (tempoBox.getSelectedItemIndex() == 0) { tempoBox.setSelectedItemIndex (1); }
        };
        for (auto* b : { &tapButton, &resyncButton }) { styleButton (*b); addAndMakeVisible (b); }
        addAndMakeVisible (tempoBox);
        addAndMakeVisible (bpmSlider);

        const auto displays = OutputWindow::displayNames();
        for (int s = 0; s < 2; ++s)
        {
            outputBox[s].addItemList (displays, 1);
            outputBox[s].setSelectedItemIndex (jmin (displays.size() - 1, s == 0 ? (displays.size() > 1 ? 1 : 0) : 0), dontSendNotification);
            outputBox[s].onChange = [this, s] { if (outputs[s] != nullptr) outputs[s]->setDisplay (outputBox[s].getSelectedItemIndex()); };
            outputButton[s].setButtonText (pb::tr ("ui.openOutput", s + 1));
            outputButton[s].setClickingTogglesState (true);
            outputButton[s].onClick = [this, s] { openOutput (s); };
            styleButton (outputButton[s], true);
            addAndMakeVisible (outputBox[s]);
            addAndMakeVisible (outputButton[s]);
        }

        spoutButton.setButtonText (pb::tr ("ui.spout"));
       #ifndef _WIN32
        spoutButton.setEnabled (false);   // Spout gibt es nur unter Windows
       #endif
        spoutButton.setClickingTogglesState (true);
        spoutButton.setToggleState (host.isSpoutOn(), dontSendNotification);
        spoutButton.onClick = [this]
        {
            host.setSpout (spoutButton.getToggleState(), "FH Visuals");
            proc.extra().setProperty ("spout", spoutButton.getToggleState(), nullptr);
        };
        recordButton.setButtonText (pb::tr ("ui.record"));
        recordButton.setClickingTogglesState (true);
        recordButton.onClick = [this] { toggleRecord(); };
        mediaButton.setButtonText (pb::tr ("ui.loadMedia"));
        mediaButton.onClick = [this] { chooseMedia(); };
        clearMediaButton.setButtonText (pb::tr ("ui.clearMedia"));
        clearMediaButton.onClick = [this]
        {
            host.clearMedia();
            proc.setMediaFile ({});
            mediaLabel.setText ({}, dontSendNotification);
        };
        learnButton.setButtonText (pb::tr ("ui.midiLearn"));
        learnButton.setClickingTogglesState (true);
        learnButton.onClick = [this] { if (! learnButton.getToggleState()) proc.midi.arm ({}); };
        blackoutButton.setButtonText (pb::tr ("ui.blackout"));
        blackoutButton.setComponentID ("blackout");
        blackoutButton.onClick = [this]
        {
            auto* bp = proc.params.getParameter ("blackout");
            bp->setValueNotifyingHost (bp->getValue() > 0.5f ? 0.0f : 1.0f);
        };
        for (auto* b : { &spoutButton, &recordButton, &mediaButton, &clearMediaButton, &learnButton, &blackoutButton })
        {
            styleButton (*b, b == &recordButton || b == &spoutButton || b == &learnButton);
            addAndMakeVisible (b);
        }
        recordButton.setColour (TextButton::buttonOnColourId, Colour (0xffd0343f));

        mediaLabel.setColour (Label::textColourId, dim);
        mediaLabel.setText (proc.getMediaFile().getFileName(), dontSendNotification);
        addAndMakeVisible (mediaLabel);

        rebuildSourceBox();
        sourceBox.onChange = [this] { applySource(); };
        addAndMakeVisible (sourceBox);

        const bool standalone = proc.wrapperType == AudioProcessor::wrapperType_Standalone;
        audioButton.setButtonText (pb::tr ("ui.audioSettings"));
        audioButton.onClick = []
        {
           #if JucePlugin_Build_Standalone
            if (auto* holder = StandalonePluginHolder::getInstance())
                holder->showAudioSettingsDialog();
           #endif
        };
        styleButton (audioButton);
        addChildComponent (audioButton);
        audioButton.setVisible (standalone);

        for (auto* l : { &status, &learnStatus })
        {
            l->setColour (Label::textColourId, dim);
            l->setFont (FontOptions (12.0f));
            addAndMakeVisible (l);
        }
        status.setJustificationType (Justification::centredRight);

        applyColours();
        addMouseListener (this, true);   // MIDI-Learn: Klick auf ein Bedienelement wählt das Ziel
        refreshSlots();
        refreshCueButtons();
        tabButtons[0].setToggleState (true, dontSendNotification);
        setResizable (true, true);
        setResizeLimits (1080, 680, 2600, 1600);
        setSize (1360, 820);
        showTab (Tab::scenes);
        startTimerHz (20);
    }

    VisualsEditor::~VisualsEditor()
    {
        stopTimer();
        ds::Theme::get().removeChangeListener (this);
        removeMouseListener (this);
        for (auto& o : outputs) o.reset();
        setLookAndFeel (nullptr);
    }

    void VisualsEditor::changeListenerCallback (ChangeBroadcaster*)
    {
        if (! updateLook()) return;
        lookAndFeel.setColourScheme (colourSchemeFor (look()));
        applyColours();
        browser.applyColours();
        settings.applyColours();
        sendLookAndFeelChange();
        if (proc.wrapperType == AudioProcessor::wrapperType_Standalone)
            if (auto* top = getTopLevelComponent(); top != nullptr && top != this) ds::updateTitleBar (*top);
        repaint();
    }

    void VisualsEditor::applyColours()
    {
        for (auto& b : tabButtons)
        {
            b.setColour (TextButton::buttonColourId, panel);
            b.setColour (TextButton::buttonOnColourId, look().tabOn);
            b.setColour (TextButton::textColourOffId, dim);
            b.setColour (TextButton::textColourOnId, text);
            b.setColour (ComboBox::outlineColourId, panel);
        }
        for (auto* b : { &updateButton, &tapButton, &resyncButton, &mediaButton, &clearMediaButton, &blackoutButton, &audioButton })
            styleButton (*b);
        for (auto* b : { &outputButton[0], &outputButton[1], &spoutButton, &recordButton, &learnButton })
            styleButton (*b, true);
        recordButton.setColour (TextButton::buttonOnColourId, Colour (0xffd0343f));
        for (auto* b : slotButtons) styleButton (*b);
        for (auto* b : cueButtons) styleButton (*b);
        for (auto* l : { &catalogLabel, &status, &learnStatus, &mediaLabel, &sectionSlots, &sectionCues, &sectionLook, &sectionLive, &sectionOut, &sectionMedia })
            l->setColour (Label::textColourId, dim);
        for (auto& k : globals)
        {
            k.slider.setColour (Slider::rotarySliderFillColourId, accent);
            k.slider.setColour (Slider::rotarySliderOutlineColourId, line);
            k.slider.setColour (Slider::thumbColourId, look().thumb);
            k.slider.setColour (Slider::textBoxTextColourId, dim);
            k.label.setColour (Label::textColourId, text);
        }
        refreshSlots();
        refreshCueButtons();
    }

    void VisualsEditor::showTab (Tab t)
    {
        tab = t;
        const bool sc = t == Tab::scenes, live = t == Tab::live, out = t == Tab::output;
        browser.setVisible (sc);
        settings.setVisible (sc);
        for (auto* b : slotButtons) b->setVisible (live);
        for (auto* b : cueButtons) b->setVisible (live);
        for (auto& k : globals) { k.slider.setVisible (live); k.label.setVisible (live); }
        for (Component* c : std::initializer_list<Component*> { &sectionSlots, &sectionCues, &sectionLook, &sectionLive, &tempoBox, &bpmSlider, &tapButton,
                                                                 &resyncButton, &blackoutButton, &learnButton, &learnStatus })
            c->setVisible (live);
        for (Component* c : std::initializer_list<Component*> { &sectionOut, &sectionMedia, &outputBox[0], &outputBox[1], &outputButton[0], &outputButton[1],
                                                                 &spoutButton, &recordButton, &qualityBox, &sizeBox, &sourceBox, &mediaButton, &clearMediaButton, &mediaLabel })
            c->setVisible (out);
        audioButton.setVisible (out && proc.wrapperType == AudioProcessor::wrapperType_Standalone);
        tabButtons[(int) t].setToggleState (true, dontSendNotification);
        resized();
        repaint();
    }

    void VisualsEditor::styleButton (Button& b, bool acc)
    {
        b.setColour (TextButton::buttonColourId, panel);
        b.setColour (TextButton::buttonOnColourId, acc ? look().accentStrong : accent.withAlpha (look().dark ? 0.35f : 0.22f));
        b.setColour (TextButton::textColourOffId, text);
        b.setColour (TextButton::textColourOnId, acc ? look().onAccent : look().onToggle);
        b.setColour (ComboBox::outlineColourId, line);
    }

    void VisualsEditor::setupKnob (Knob& k, const String& id, const String& labelKey)
    {
        k.slider.setComponentID (id);
        k.slider.setTextBoxStyle (Slider::TextBoxBelow, false, 56, 16);
        k.slider.setColour (Slider::rotarySliderFillColourId, accent);
        k.slider.setColour (Slider::rotarySliderOutlineColourId, line);
        k.slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        k.slider.setColour (Slider::textBoxTextColourId, dim);
        k.attach = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.params, id, k.slider);
        k.label.setText (pb::tr (labelKey), dontSendNotification);
        k.label.setJustificationType (Justification::centred);
        k.label.setFont (FontOptions (11.5f));
        k.label.setColour (Label::textColourId, text);
        k.label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    }

    void VisualsEditor::refreshSlots()
    {
        const bool de = pb::i18n::current() == pb::Language::german;
        shownSlot = proc.currentSlot();
        for (int i = 0; i < slotButtons.size(); ++i)
        {
            const auto id = proc.slotScene (i);
            const int e = Engine::sceneIndex (id);
            const bool ok = e >= 0 && sceneAvailable (e);
            String name = ok ? Engine::sceneManifest (e).name.get (de) : pb::tr ("badge.missing");
            if (! ok)
            {
                const auto cat = proc.store().catalog();
                if (auto* c = cat.find (id)) name = c->name.get (de) + "  " + String::charToString (0x2193);   // im Katalog: laden
            }
            slotButtons[i]->setButtonText (String (i + 1) + "  " + name);
            slotButtons[i]->setToggleState (i == shownSlot, dontSendNotification);
            slotButtons[i]->setColour (TextButton::textColourOffId, ok ? text : dim);
        }
    }

    void VisualsEditor::refreshCueButtons()
    {
        for (int i = 0; i < cueButtons.size(); ++i)
            cueButtons[i]->setColour (TextButton::buttonColourId, proc.hasCue (i) ? accent.withAlpha (0.25f) : panel);
    }

    void VisualsEditor::rebuildSourceBox()
    {
        sourceBox.clear (dontSendNotification);
        sourceIds.clear();
        sourceBox.addItem (pb::tr ("ui.sourceInput"), 1);
        sourceIds.push_back ({});
        for (auto& d : LoopbackCapture::listDevices())
        {
            sourceBox.addItem (pb::tr ("ui.sourceLoopback", d.name) + (d.isDefault ? " *" : ""), (int) sourceIds.size() + 1);
            sourceIds.push_back (d.id);
        }
        const auto saved = proc.extra()["loopback"].toString();
        int sel = 0;
        if (proc.extra().hasProperty ("loopback"))
            for (size_t i = 1; i < sourceIds.size(); ++i)
                if (sourceIds[i] == saved) sel = (int) i;
        sourceBox.setSelectedItemIndex (sel, dontSendNotification);
        if (sel > 0) applySource();
    }

    void VisualsEditor::applySource()
    {
        const int i = sourceBox.getSelectedItemIndex();
        if (i <= 0)
        {
            host.usePluginInput();
            proc.extra().removeProperty ("loopback", nullptr);
            return;
        }
        String err;
        if (! host.useLoopback (sourceIds[(size_t) i], err))
        {
            learnStatus.setText (err, dontSendNotification);
            sourceBox.setSelectedItemIndex (0, dontSendNotification);
            return;
        }
        proc.extra().setProperty ("loopback", sourceIds[(size_t) i], nullptr);
    }

    void VisualsEditor::openOutput (int s)
    {
        if (outputs[s] != nullptr)
        {
            outputs[s].reset();
            outputButton[s].setToggleState (false, dontSendNotification);
            return;
        }
        outputs[s] = std::make_unique<OutputWindow> (host, outputBox[s].getSelectedItemIndex(), s + 1);
        outputs[s]->onClose = [this, s]
        {
            outputs[s].reset();
            outputButton[s].setToggleState (false, dontSendNotification);
        };
        outputButton[s].setToggleState (true, dontSendNotification);
    }

    void VisualsEditor::chooseMedia()
    {
        chooser = std::make_unique<FileChooser> (pb::tr ("ui.loadMedia"), File::getSpecialLocation (File::userPicturesDirectory),
                                                 "*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.mp4;*.mov;*.m4v;*.wmv;*.avi;*.mkv;*.obj;*.stl;*.ply;*.glb;*.gltf");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            String err;
            if (host.loadMedia (f, err))
            {
                proc.setMediaFile (f);
                mediaLabel.setText (f.getFileName(), dontSendNotification);
                // passende Szene vorschlagen (wenn installiert)
                const auto want = Media::kindFor (f) == Media::Kind::model ? String ("model") : String ("image");
                const int e = Engine::sceneIndex (want);
                if (e >= 0 && sceneAvailable (e) && proc.currentSceneId() != "particles") proc.activateScene (want);
                refreshSlots();
            }
            else
                mediaLabel.setText (err, dontSendNotification);
        });
    }

    void VisualsEditor::toggleRecord()
    {
        if (host.isRecording())
        {
            host.stopRecording();
            recordButton.setToggleState (false, dontSendNotification);
            learnStatus.setText (pb::tr ("ui.saved", host.recordingFile().getFullPathName()), dontSendNotification);
            return;
        }
        auto dir = File::getSpecialLocation (File::userMoviesDirectory).getChildFile ("FH Visuals");
        dir.createDirectory();
        const auto f = dir.getNonexistentChildFile ("FH Visuals " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".mp4", false);
        String err;
        if (! host.startRecording (f, 60, err))
        {
            recordButton.setToggleState (false, dontSendNotification);
            learnStatus.setText (err, dontSendNotification);
        }
        else
            recordButton.setToggleState (true, dontSendNotification);
    }

    void VisualsEditor::mouseDown (const MouseEvent& e)
    {
        if (! learnButton.getToggleState())
            return;
        for (auto* c = e.originalComponent; c != nullptr && c != this; c = c->getParentComponent())
            if (c->getComponentID().isNotEmpty())
            {
                proc.midi.arm (c->getComponentID());
                return;
            }
    }

    void VisualsEditor::timerCallback()
    {
        if (! titleBarThemed && proc.wrapperType == AudioProcessor::wrapperType_Standalone && getPeer() != nullptr)
        {
            titleBarThemed = true;   // Windows-Titelleiste der eigenständigen App hell/dunkel wie die Oberfläche
            if (auto* top = getTopLevelComponent(); top != this) ds::updateTitleBar (*top);
        }
        if (proc.currentSceneId() != shownScene || proc.currentSlot() != shownSlot)
        {
            shownScene = proc.currentSceneId();
            settings.rebuild();
            refreshSlots();
            browser.repaint();
            for (auto* c : browser.getChildren()) c->repaint();
        }

        String s = String (host.getFps(), 0) + " fps  " + String (host.getFrameMs(), 1) + " ms  " + host.getGlInfo();
        if (host.getError().isNotEmpty()) s = host.getError();
        if (host.isSpoutOn()) s << "  |  Spout: " << host.getSpoutStatus();
        status.setText (s, dontSendNotification);

        if (host.isRecording())
            recordButton.setButtonText (pb::tr ("ui.recording", String (host.recordedSeconds(), 0)));
        else
            recordButton.setButtonText (pb::tr ("ui.record"));

        if (learnButton.getToggleState())
        {
            const auto armed = proc.midi.armedTarget();
            learnStatus.setText (armed.isNotEmpty() ? pb::tr ("ui.learnArmed", armed) : pb::tr ("ui.learnHint"), dontSendNotification);
        }
        else if (learnStatus.getText().startsWith ("MIDI"))
            learnStatus.setText ({}, dontSendNotification);

        if (tempoBox.getSelectedItemIndex() != 0 && std::abs (bpmSlider.getValue() - host.getBpm()) > 0.05)
            bpmSlider.setValue (host.getBpm(), dontSendNotification);
        blackoutButton.setToggleState (proc.param ("blackout") > 0.5f, dontSendNotification);

        beatFlash = host.getBeatPhase() < 0.15f ? 1.0f : beatFlash * 0.6f;
        repaint (footer);
    }

    void VisualsEditor::paint (Graphics& g)
    {
        g.fillAll (bg);
        auto top = getLocalBounds().removeFromTop (44);
        g.setColour (panel);
        g.fillRect (top);
        g.setColour (line);
        g.fillRect (top.removeFromBottom (1));
        g.setFont (FontOptions (17.0f, Font::bold));
        g.setColour (look().accentText);
        g.drawText ("FH", 16, 10, 30, 24, Justification::centredLeft);
        g.setColour (text);
        g.drawText ("Visuals", 44, 10, 120, 24, Justification::centredLeft);
        // Unterstrich am aktiven Reiter
        auto tb = tabButtons[(int) tab].getBounds();
        g.setColour (accent);
        g.fillRect (tb.getX() + 6, tb.getBottom() - 2, tb.getWidth() - 12, 2);

        // Fußzeile: Takt-Lampe, Stem-Pegel
        g.setColour (panel);
        g.fillRect (footer);
        g.setColour (line);
        g.fillRect (footer.withHeight (1));
        auto led = ledArea.toFloat().withSizeKeepingCentre (10.0f, 10.0f);
        g.setColour (accent.withAlpha (0.15f + 0.85f * beatFlash));
        g.fillEllipse (led);
        g.setColour (dim);
        g.setFont (FontOptions (12.0f));
        int x = ledArea.getRight() + 6;
        g.drawText (String (host.getBpm(), 1) + " BPM", x, footer.getY(), 80, footer.getHeight(), Justification::centredLeft);
        x += 90;
        const float lv[3] { host.getDrumLevel(), host.getBassLevel(), host.getMelodyLevel() };
        const char* keys[3] { "react.drums", "react.bass", "react.melody" };
        for (int i = 0; i < 3; ++i)
        {
            const auto name = pb::tr (keys[i]);
            g.setColour (dim);
            g.drawText (name, x, footer.getY(), 70, footer.getHeight(), Justification::centredLeft);
            const int w = GlyphArrangement::getStringWidthInt (Font (FontOptions (12.0f)), name) + 6;
            auto bar = Rectangle<float> ((float) (x + w), (float) footer.getCentreY() - 3.0f, 56.0f, 6.0f);
            g.setColour (line);
            g.fillRoundedRectangle (bar, 3.0f);
            g.setColour (accent);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, lv[i])), 3.0f);
            x += w + 74;
        }
    }

    void VisualsEditor::resized()
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (44);
        top.removeFromLeft (140);
        for (auto& b : tabButtons) b.setBounds (top.removeFromLeft (96).reduced (2, 8));
        updateButton.setBounds (top.removeFromRight (170).reduced (8, 8));
        catalogLabel.setBounds (top.removeFromRight (300).reduced (6, 8));
        footer = r.removeFromBottom (30);
        ledArea = footer.withWidth (34).withTrimmedLeft (16);
        status.setBounds (footer.withTrimmedLeft (footer.getWidth() / 2).reduced (12, 0));

        if (tab == Tab::scenes)
        {
            auto right = r.removeFromRight (jmax (360, r.getWidth() * 28 / 100));
            browser.setBounds (r);
            const int ph = right.getWidth() * 9 / 16;
            preview.setBounds (right.removeFromTop (ph).reduced (10, 10));
            settings.setBounds (right);
            return;
        }
        if (tab == Tab::live)
        {
            auto body = r.reduced (16, 12);
            auto right = body.removeFromRight (jmax (380, body.getWidth() * 34 / 100));
            body.removeFromRight (16);
            auto left = body;
            const int ph = jmin (left.getHeight() - 200, left.getWidth() * 9 / 16);
            preview.setBounds (left.removeFromTop (ph).withSizeKeepingCentre (jmin (left.getWidth(), ph * 16 / 9), ph));
            left.removeFromTop (12);
            sectionSlots.setBounds (left.removeFromTop (18));
            for (int row = 0; row < 2; ++row)
            {
                auto rr = left.removeFromTop (32);
                const int w = rr.getWidth() / 4;
                for (int c = 0; c < 4; ++c) slotButtons[row * 4 + c]->setBounds (rr.removeFromLeft (w).reduced (2, 2));
            }
            left.removeFromTop (8);
            sectionCues.setBounds (left.removeFromTop (18));
            auto cueRow = left.removeFromTop (30);
            const int cw = cueRow.getWidth() / VisualsProcessor::numCues;
            for (auto* b : cueButtons) b->setBounds (cueRow.removeFromLeft (cw).reduced (2, 0));

            sectionLook.setBounds (right.removeFromTop (18));
            auto knobArea = right.removeFromTop (3 * 92);
            for (int row = 0; row < 3; ++row)
            {
                auto rr = knobArea.removeFromTop (92);
                const int kw = rr.getWidth() / 4;
                for (int c = 0; c < 4; ++c)
                {
                    auto cell = rr.removeFromLeft (kw);
                    auto& k = globals[row * 4 + c];
                    k.label.setBounds (cell.removeFromTop (16));
                    k.slider.setBounds (cell.reduced (4, 0));
                }
            }
            right.removeFromTop (10);
            sectionLive.setBounds (right.removeFromTop (18));
            auto tempoRow = right.removeFromTop (28);
            tempoBox.setBounds (tempoRow.removeFromLeft (90).reduced (2, 0));
            bpmSlider.setBounds (tempoRow.removeFromLeft (130).reduced (2, 0));
            tapButton.setBounds (tempoRow.removeFromLeft (60).reduced (2, 0));
            resyncButton.setBounds (tempoRow.reduced (2, 0));
            right.removeFromTop (8);
            auto liveRow = right.removeFromTop (28);
            blackoutButton.setBounds (liveRow.removeFromLeft (liveRow.getWidth() / 2).reduced (2, 0));
            learnButton.setBounds (liveRow.reduced (2, 0));
            learnStatus.setBounds (right.removeFromTop (22));
            return;
        }
        // Ausgabe
        auto body = r.reduced (16, 12);
        auto left = body.removeFromLeft (jmin (460, body.getWidth() / 2));
        body.removeFromLeft (16);
        preview.setBounds (body.withHeight (jmin (body.getHeight(), body.getWidth() * 9 / 16)));
        sectionOut.setBounds (left.removeFromTop (18));
        for (int s = 0; s < 2; ++s)
        {
            auto row = left.removeFromTop (28);
            outputButton[s].setBounds (row.removeFromLeft (130).reduced (2, 0));
            outputBox[s].setBounds (row.reduced (2, 0));
            left.removeFromTop (6);
        }
        auto outRow = left.removeFromTop (28);
        spoutButton.setBounds (outRow.removeFromLeft (outRow.getWidth() / 2).reduced (2, 0));
        recordButton.setBounds (outRow.reduced (2, 0));
        left.removeFromTop (6);
        auto qRow = left.removeFromTop (28);
        qualityBox.setBounds (qRow.removeFromLeft (qRow.getWidth() / 2).reduced (2, 0));
        sizeBox.setBounds (qRow.reduced (2, 0));
        left.removeFromTop (6);
        sourceBox.setBounds (left.removeFromTop (28).reduced (2, 0));
        left.removeFromTop (6);
        if (audioButton.isVisible()) audioButton.setBounds (left.removeFromTop (28).reduced (2, 0));
        left.removeFromTop (12);
        sectionMedia.setBounds (left.removeFromTop (18));
        auto mediaRow = left.removeFromTop (28);
        mediaButton.setBounds (mediaRow.removeFromLeft (mediaRow.getWidth() * 2 / 3).reduced (2, 0));
        clearMediaButton.setBounds (mediaRow.reduced (2, 0));
        mediaLabel.setBounds (left.removeFromTop (22));
    }
}
