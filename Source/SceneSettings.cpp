#include "SceneSettings.h"
#include "PbI18n.h"
#include "VisualsTheme.h"

using namespace juce;

namespace fhvis
{
    namespace
    {
        // Referenzen auf die aktuellen Theme-Farben (VisualsTheme.h): folgen hell/dunkel ohne Neuanlegen
        const Colour &bg = look().bg, &panel = look().panel, &line = look().line, &text = look().text, &dim = look().dim, &accent = look().accent;
        bool german()   { return pb::i18n::current() == pb::Language::german; }

        void styleSlider (Slider& s)
        {
            s.setColour (Slider::trackColourId, accent);
            s.setColour (Slider::backgroundColourId, line);
            s.setColour (Slider::thumbColourId, look().thumb);
            s.setColour (Slider::rotarySliderFillColourId, accent);
            s.setColour (Slider::rotarySliderOutlineColourId, line);
            s.setColour (Slider::textBoxTextColourId, dim);
            s.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        }

        void styleBox (ComboBox& b)
        {
            b.setColour (ComboBox::backgroundColourId, look().field);
            b.setColour (ComboBox::arrowColourId, dim);
            b.setColour (ComboBox::outlineColourId, line);
            b.setColour (ComboBox::textColourId, text);
        }

        /** Farbknopf: zeigt die Farbe, Klick öffnet die Farbwahl. */
        class ColourButton : public TextButton
        {
        public:
            ColourButton (Colour c, std::function<void (Colour)> changed) : colour (c), onColour (std::move (changed)) {}
            void paintButton (Graphics& g, bool over, bool) override
            {
                auto r = getLocalBounds().toFloat().reduced (1.0f);
                g.setColour (colour);
                g.fillRoundedRectangle (r, 4.0f);
                g.setColour (over ? look().text : look().line); // nicht "text": wäre juce::Button::text
                g.drawRoundedRectangle (r, 4.0f, 1.0f);
            }
            void clicked() override
            {
                auto cs = std::make_unique<ColourSelector> (ColourSelector::showColourspace | ColourSelector::showSliders);
                cs->setCurrentColour (colour, dontSendNotification);
                cs->setSize (260, 260);
                struct L : ChangeListener
                {
                    ColourButton& b;
                    explicit L (ColourButton& o) : b (o) {}
                    void changeListenerCallback (ChangeBroadcaster* src) override
                    {
                        b.colour = static_cast<ColourSelector*> (src)->getCurrentColour();
                        b.repaint();
                        if (b.onColour) b.onColour (b.colour);
                    }
                };
                listener = std::make_unique<L> (*this);
                cs->addChangeListener (listener.get());
                CallOutBox::launchAsynchronously (std::move (cs), getScreenBounds(), nullptr);
            }
            Colour colour;
            std::function<void (Colour)> onColour;
            std::unique_ptr<ChangeListener> listener;
        };

        /** Zeile aus 4 Drehreglern (Regler der Szene). */
        class KnobRow : public Component
        {
        public:
            OwnedArray<Slider> knobs;
            OwnedArray<Label> labels;
            void resized() override
            {
                const int w = getWidth() / 4;
                for (int i = 0; i < knobs.size(); ++i)
                {
                    auto cell = Rectangle<int> (i * w, 0, w, getHeight());
                    labels[i]->setBounds (cell.removeFromBottom (16));
                    knobs[i]->setBounds (cell.reduced (6, 0));
                }
            }
        };
    }

    class SceneSettings::Content : public Component
    {
    public:
        explicit Content (SceneSettings& o) : owner (o) {}
        void paint (Graphics& g) override
        {
            int y = 0;
            for (auto& r : owner.rows)
            {
                if (r.section.isNotEmpty())
                {
                    g.setColour (line);
                    g.fillRect (0, y + 6, getWidth(), 1);
                    g.setColour (dim);
                    g.setFont (FontOptions (11.0f, Font::bold));
                    g.drawText (r.section.toUpperCase(), 0, y + 12, getWidth(), 16, Justification::centredLeft);
                    y += 34;
                }
                y += r.height + 6;
            }
        }
        void resized() override
        {
            int y = 0;
            for (auto& r : owner.rows)
            {
                if (r.section.isNotEmpty()) y += 34;
                auto row = Rectangle<int> (0, y, getWidth(), r.height);
                if (r.label != nullptr && ! r.knobRow)
                {
                    r.label->setBounds (row.removeFromLeft (getWidth() * 42 / 100));
                    r.control->setBounds (row);
                }
                else
                    r.control->setBounds (row);
                y += r.height + 6;
            }
        }
        int totalHeight() const
        {
            int y = 0;
            for (auto& r : owner.rows) y += (r.section.isNotEmpty() ? 34 : 0) + r.height + 6;
            return y + 12;
        }
        SceneSettings& owner;
    };

    //==================================================================================================================
    SceneSettings::SceneSettings (VisualsProcessor& p) : proc (p)
    {
        title.setFont (FontOptions (17.0f, Font::bold));
        title.setColour (Label::textColourId, text);
        addAndMakeVisible (title);
        styleBox (presetBox);
        presetBox.setTextWhenNothingSelected (pb::tr ("preset.choose"));
        presetBox.onChange = [this]
        {
            const int id = presetBox.getSelectedId();
            if (id >= 1000 && id - 1000 < presetFiles.size())
                proc.loadPreset (sceneId, presetFiles[id - 1000]);
            else if (id == 1)
            {
                auto* aw = new AlertWindow (pb::tr ("preset.saveScene"), pb::tr ("preset.name"), MessageBoxIconType::NoIcon);
                aw->addTextEditor ("name", proc.slotScene (proc.currentSlot()) + " " + Time::getCurrentTime().formatted ("%H%M"));
                aw->addButton (pb::tr ("preset.saveButton"), 1, KeyPress (KeyPress::returnKey));
                aw->addButton (pb::tr ("preset.cancel"), 0, KeyPress (KeyPress::escapeKey));
                aw->enterModalState (true, ModalCallbackFunction::create ([this, aw] (int r)
                {
                    if (r == 1) proc.savePreset (sceneId, aw->getTextEditorContents ("name"));
                    fillPresets();
                }), true);
            }
            presetBox.setSelectedId (0, dontSendNotification);
            if (id >= 1000) rebuild();
        };
        addAndMakeVisible (presetBox);
        content = std::make_unique<Content> (*this);
        viewport.setViewedComponent (content.get(), false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);
        rebuild();
    }

    SceneSettings::~SceneSettings()
    {
        sliderAttach.clear();
        comboAttach.clear();
    }

    void SceneSettings::addSection (const String& key)   { pendingSection = pb::tr (key); }

    void SceneSettings::addRow (const String& labelText, std::unique_ptr<Component> c, int height)
    {
        Row r;
        r.section = pendingSection;
        pendingSection = {};
        if (labelText.isNotEmpty())
        {
            r.label = std::make_unique<Label> (String(), labelText);
            r.label->setColour (Label::textColourId, dim);
            r.label->setFont (FontOptions (12.5f));
            content->addAndMakeVisible (*r.label);
        }
        r.height = height;
        content->addAndMakeVisible (*c);
        r.control = std::move (c);
        rows.push_back (std::move (r));
    }

    Slider* SceneSettings::attachedSlider (const String& paramId, bool horizontal)
    {
        auto s = std::make_unique<Slider> (horizontal ? Slider::LinearHorizontal : Slider::RotaryHorizontalVerticalDrag,
                                           horizontal ? Slider::TextBoxRight : Slider::NoTextBox);
        styleSlider (*s);
        if (horizontal) s->setTextBoxStyle (Slider::TextBoxRight, false, 48, 18);
        s->setComponentID (paramId);
        sliderAttach.add (new AudioProcessorValueTreeState::SliderAttachment (proc.params, paramId, *s));
        auto* raw = s.get();
        addRow (pb::tr ("param." + paramId), std::move (s));
        return raw;
    }

    void SceneSettings::fillPresets()
    {
        presetBox.clear (dontSendNotification);
        presetFiles = proc.presetsFor (sceneId);
        for (int i = 0; i < presetFiles.size(); ++i)
            presetBox.addItem (presetFiles[i].getFileNameWithoutExtension(), 1000 + i);
        if (presetFiles.size() > 0) presetBox.addSeparator();
        presetBox.addItem (pb::tr ("preset.saveScene") + String::charToString (0x2026), 1);
    }

    void SceneSettings::pushText()
    {
        if (textEdit == nullptr) return;
        TextOverlay t;
        t.enabled = textOn->getToggleState();
        t.integrate = textInt->getToggleState();
        t.text = textEdit->getText();
        t.font = fontBox->getText();
        t.bold = textBold->getToggleState();
        t.size = (float) textSize->getValue();
        t.position = (TextOverlay::Position) jmax (0, posBox->getSelectedItemIndex());
        t.animation = (TextOverlay::Animation) jmax (0, animBox->getSelectedItemIndex());
        t.colour = textColour;
        t.opacity = (float) textAlpha->getValue();
        proc.setTextFor (sceneId, t);
    }

    void SceneSettings::rebuild()
    {
        sliderAttach.clear();
        comboAttach.clear();
        rows.clear();
        content->removeAllChildren();
        textEdit = nullptr;
        sceneId = proc.currentSceneId();
        const int e = Engine::sceneIndex (sceneId);
        const bool de = german();

        if (e < 0)
        {
            title.setText (pb::tr ("settings.missing", sceneId), dontSendNotification);
            content->setSize (viewport.getMaximumVisibleWidth(), 40);
            return;
        }
        const auto& m = Engine::sceneManifest (e);
        title.setText (m.name.get (de), dontSendNotification);
        fillPresets();

        // --- Regler der Szene (m1..m8, automatisierbar)
        addSection ("settings.scene");
        std::vector<int> slots;
        for (int s = 0; s < 8; ++s) if (m.slotParam (s) != nullptr) slots.push_back (s);
        for (size_t i = 0; i < slots.size(); i += 4)
        {
            auto row = std::make_unique<KnobRow>();
            for (size_t k = i; k < std::min (slots.size(), i + 4); ++k)
            {
                const int s = slots[k];
                auto* knob = row->knobs.add (new Slider (Slider::RotaryHorizontalVerticalDrag, Slider::NoTextBox));
                styleSlider (*knob);
                knob->setComponentID ("m" + String (s + 1));
                sliderAttach.add (new AudioProcessorValueTreeState::SliderAttachment (proc.params, "m" + String (s + 1), *knob));
                auto* l = row->labels.add (new Label (String(), m.slotParam (s)->name.get (de)));
                l->setJustificationType (Justification::centred);
                l->setFont (FontOptions (11.5f));
                l->setColour (Label::textColourId, text);
                row->addAndMakeVisible (knob);
                row->addAndMakeVisible (l);
            }
            addRow ({}, std::move (row), 72);
            rows.back().knobRow = true;
        }
        // eigene Werte aus dem Schema
        for (auto& p : m.params)
        {
            if (p.slot >= 0) continue;
            const auto v = proc.sceneValue (sceneId, p.id);
            const auto pid = p.id;
            if (p.type == ParamSpec::Type::colour)
            {
                addRow (p.name.get (de), std::make_unique<ColourButton> (Colour::fromString (v.toString()),
                        [this, pid] (Colour c) { proc.setSceneValue (sceneId, pid, c.toString()); }), 24);
            }
            else if (p.type == ParamSpec::Type::boolValue)
            {
                auto t = std::make_unique<ToggleButton>();
                t->setToggleState ((double) v > 0.5, dontSendNotification);
                auto* raw = t.get();
                t->onClick = [this, pid, raw] { proc.setSceneValue (sceneId, pid, raw->getToggleState() ? 1.0 : 0.0); };
                addRow (p.name.get (de), std::move (t), 24);
            }
            else if (p.type == ParamSpec::Type::choice)
            {
                auto b = std::make_unique<ComboBox>();
                styleBox (*b);
                for (size_t i = 0; i < p.options.size(); ++i) b->addItem (p.options[i].get (de), (int) i + 1);
                b->setSelectedItemIndex (roundToInt ((double) v), dontSendNotification);
                auto* raw = b.get();
                b->onChange = [this, pid, raw] { proc.setSceneValue (sceneId, pid, (double) raw->getSelectedItemIndex()); };
                addRow (p.name.get (de), std::move (b), 26);
            }
            else
            {
                auto s = std::make_unique<Slider> (Slider::LinearHorizontal, Slider::TextBoxRight);
                styleSlider (*s);
                s->setTextBoxStyle (Slider::TextBoxRight, false, 48, 18);
                s->setRange (p.minValue, p.maxValue, p.type == ParamSpec::Type::intValue ? 1.0 : 0.001);
                s->setValue ((double) v, dontSendNotification);
                auto* raw = s.get();
                s->onValueChange = [this, pid, raw] { proc.setSceneValue (sceneId, pid, raw->getValue()); };
                addRow (p.name.get (de), std::move (s));
            }
        }

        // --- Farbe
        addSection ("settings.colour");
        {
            auto b = std::make_unique<ComboBox>();
            styleBox (*b);
            for (auto& k : params::paletteKeys()) b->addItem (pb::tr (k), b->getNumItems() + 1);
            comboAttach.add (new AudioProcessorValueTreeState::ComboBoxAttachment (proc.params, "palette", *b));
            addRow (pb::tr ("param.palette"), std::move (b), 26);
        }
        attachedSlider ("hue", true);
        {
            auto t = std::make_unique<ToggleButton>();
            t->setToggleState (proc.pitchColourFor (sceneId), dontSendNotification);
            auto* raw = t.get();
            t->onClick = [this, raw] { proc.setPitchColourFor (sceneId, raw->getToggleState()); };
            addRow (pb::tr ("settings.pitchColour"), std::move (t), 24);
        }

        // --- Bewegung und Reaktion je Stem
        addSection ("settings.reaction");
        attachedSlider ("speed", true);
        attachedSlider ("intensity", true);
        attachedSlider ("drums", true);
        attachedSlider ("bass", true);
        attachedSlider ("melody", true);

        // --- Text
        addSection ("settings.text");
        const auto t = proc.textFor (sceneId);
        {
            auto b = std::make_unique<ToggleButton>();
            b->setToggleState (t.enabled, dontSendNotification);
            textOn = b.get();
            b->onClick = [this] { pushText(); };
            addRow (pb::tr ("text.show"), std::move (b), 24);
        }
        {
            auto ed = std::make_unique<TextEditor>();
            ed->setText (t.text, dontSendNotification);
            ed->setTextToShowWhenEmpty (pb::tr ("text.placeholder"), dim);
            ed->setColour (TextEditor::backgroundColourId, look().field);
            ed->setColour (TextEditor::outlineColourId, line);
            ed->setColour (TextEditor::textColourId, text);
            textEdit = ed.get();
            ed->onTextChange = [this] { pushText(); };
            addRow (pb::tr ("text.text"), std::move (ed), 26);
        }
        {
            auto b = std::make_unique<ComboBox>();
            styleBox (*b);
            auto names = Font::findAllTypefaceNames();
            for (int i = 0; i < names.size(); ++i) b->addItem (names[i], i + 1);
            b->setText (t.font, dontSendNotification);
            fontBox = b.get();
            b->onChange = [this] { pushText(); };
            addRow (pb::tr ("text.font"), std::move (b), 26);
        }
        {
            auto b = std::make_unique<ToggleButton>();
            b->setToggleState (t.bold, dontSendNotification);
            textBold = b.get();
            b->onClick = [this] { pushText(); };
            addRow (pb::tr ("text.bold"), std::move (b), 24);
        }
        {
            auto s = std::make_unique<Slider> (Slider::LinearHorizontal, Slider::NoTextBox);
            styleSlider (*s);
            s->setRange (0.03, 0.3, 0.001);
            s->setValue (t.size, dontSendNotification);
            textSize = s.get();
            s->onValueChange = [this] { pushText(); };
            addRow (pb::tr ("text.size"), std::move (s));
        }
        {
            auto b = std::make_unique<ComboBox>();
            styleBox (*b);
            b->addItemList ({ pb::tr ("text.posCentre"), pb::tr ("text.posTop"), pb::tr ("text.posBottom"), pb::tr ("text.posThird") }, 1);
            b->setSelectedItemIndex ((int) t.position, dontSendNotification);
            posBox = b.get();
            b->onChange = [this] { pushText(); };
            addRow (pb::tr ("text.position"), std::move (b), 26);
        }
        {
            auto b = std::make_unique<ComboBox>();
            styleBox (*b);
            b->addItemList ({ pb::tr ("text.animNone"), pb::tr ("text.animBeat"), pb::tr ("text.animPulse"), pb::tr ("text.animType"), pb::tr ("text.animScroll") }, 1);
            b->setSelectedItemIndex ((int) t.animation, dontSendNotification);
            animBox = b.get();
            b->onChange = [this] { pushText(); };
            addRow (pb::tr ("text.animation"), std::move (b), 26);
        }
        textColour = t.colour;
        addRow (pb::tr ("text.colour"), std::make_unique<ColourButton> (t.colour, [this] (Colour c) { textColour = c; pushText(); }), 24);
        {
            auto s = std::make_unique<Slider> (Slider::LinearHorizontal, Slider::NoTextBox);
            styleSlider (*s);
            s->setRange (0.0, 1.0, 0.01);
            s->setValue (t.opacity, dontSendNotification);
            textAlpha = s.get();
            s->onValueChange = [this] { pushText(); };
            addRow (pb::tr ("text.opacity"), std::move (s));
        }
        {
            auto b = std::make_unique<ToggleButton>();
            b->setToggleState (t.integrate, dontSendNotification);
            b->setEnabled (m.supportsFeature ("text3d"));
            textInt = b.get();
            b->onClick = [this] { pushText(); };
            addRow (m.supportsFeature ("text3d") ? pb::tr ("text.integrate") : pb::tr ("text.integrateNo"), std::move (b), 24);
        }
        resized();
    }

    void SceneSettings::applyColours()
    {
        title.setColour (Label::textColourId, text);
        styleBox (presetBox);
        const auto pos = viewport.getViewPosition();
        rebuild();
        viewport.setViewPosition (pos);
        repaint();
    }

    void SceneSettings::paint (Graphics& g)
    {
        g.fillAll (panel);
    }

    void SceneSettings::resized()
    {
        auto r = getLocalBounds().reduced (14, 10);
        auto head = r.removeFromTop (30);
        presetBox.setBounds (head.removeFromRight (jmin (170, head.getWidth() / 2)).reduced (0, 2));
        title.setBounds (head);
        r.removeFromTop (4);
        viewport.setBounds (r);
        content->setSize (jmax (100, viewport.getMaximumVisibleWidth() - 4), 10);
        content->setSize (content->getWidth(), content->totalHeight());
    }
}
