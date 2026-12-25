#include "SceneBrowser.h"
#include "PbI18n.h"
#include "VisualsTheme.h"
#include <BinaryData.h>

using namespace juce;

namespace fhvis
{
    namespace
    {
        // Referenzen auf die aktuellen Theme-Farben (VisualsTheme.h): folgen hell/dunkel ohne Neuanlegen
        const Colour &bg = look().bg, &panel = look().panel, &line = look().line, &text = look().text, &dim = look().dim, &accent = look().accent;
        const Colour &warn = look().warn;

        const char* statusIds[] { "all", "installed", "downloadable", "updates", "new", "featured" };
        const char* styleIds[]  { "abstract", "geometric", "organic", "architecture", "particles", "media" };
        const char* reactIds[]  { "drums", "bass", "melody" };
        const char* supportIds[] { "text3d", "media", "loop" };
        const Colour swatches[] { Colour (0xffc8742c), Colour (0xffd23a6b), Colour (0xff36e0c8), Colour (0xff4a6cf0), Colour (0xffe8e8e8), Colour (0xff9b59d0) };

        bool german()   { return pb::i18n::current() == pb::Language::german; }

        Image builtInImage (const String& file)
        {
            for (int i = 0; i < BinaryData::namedResourceListSize; ++i)
                if (String (BinaryData::originalFilenames[i]) == file)
                {
                    int size = 0;
                    if (auto* d = BinaryData::getNamedResource (BinaryData::namedResourceList[i], size))
                        return ImageFileFormat::loadFrom (d, (size_t) size);
                }
            return {};
        }

        String sizeText (int64 bytes)   { return bytes >= 1024 * 1024 ? String ((double) bytes / (1024.0 * 1024.0), 1) + " MB" : String (jmax ((int64) 1, bytes / 1024)) + " KB"; }

        void styleChip (TextButton& b)
        {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonColourId, panel);
            b.setColour (TextButton::buttonOnColourId, look().chipOn);
            b.setColour (TextButton::textColourOffId, dim);
            b.setColour (TextButton::textColourOnId, look().accentText);
            b.setColour (ComboBox::outlineColourId, line);
        }
    }

    //==================================================================================================================
    class SceneBrowser::Tile : public Component
    {
    public:
        Tile (SceneBrowser& b, const String& sceneId) : owner (b), id (sceneId) {}

        void paint (Graphics& g) override
        {
            const auto* it = owner.item (id);
            if (it == nullptr) return;
            auto r = getLocalBounds().toFloat();
            const bool active = owner.proc.currentSceneId() == id;
            g.setColour (panel);
            g.fillRoundedRectangle (r, 8.0f);
            auto img = r.removeFromTop (r.getWidth() * 9.0f / 16.0f);
            {
                Graphics::ScopedSaveState s (g);
                Path clip;
                clip.addRoundedRectangle (img.getX(), img.getY(), img.getWidth(), img.getHeight(), 8.0f, 8.0f, true, true, false, false);
                g.reduceClipRegion (clip);
                const bool hover = owner.hovered == id && it->strip.isValid();
                if (hover)
                {
                    const int frames = jmax (1, it->strip.getWidth() / jmax (1, it->strip.getHeight() * 16 / 9));
                    const int fw = it->strip.getWidth() / frames;
                    g.drawImage (it->strip, img.toNearestInt().getX(), img.toNearestInt().getY(), (int) img.getWidth(), (int) img.getHeight(),
                                 (owner.frame % frames) * fw, 0, fw, it->strip.getHeight());
                }
                else if (it->preview.isValid())
                    g.drawImage (it->preview, img, RectanglePlacement::centred | RectanglePlacement::fillDestination);
                else
                {
                    g.setColour (bg);
                    g.fillRect (img);
                }
                if (! it->installed && ! it->builtIn)
                {
                    g.setColour (Colours::black.withAlpha (0.35f));
                    g.fillRect (img);
                }
                if (it->progress >= 0.0f)
                {
                    auto bar = img.removeFromBottom (5.0f).reduced (8.0f, 0.0f).translated (0.0f, -6.0f);
                    g.setColour (line); g.fillRoundedRectangle (bar, 2.0f);
                    g.setColour (accent); g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * it->progress), 2.0f);
                }
                if (it->isNew)
                {
                    auto nb = Rectangle<float> (img.getX() + 8.0f, img.getY() + 8.0f, 38.0f, 18.0f);
                    g.setColour (look().dark ? accent : look().accentStrong); g.fillRoundedRectangle (nb, 4.0f);
                    g.setColour (look().newBadgeText); g.setFont (FontOptions (10.5f, Font::bold));
                    g.drawText (pb::tr ("tile.new"), nb, Justification::centred);
                }
            }
            if (active)
            {
                g.setColour (accent);
                g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), 8.0f, 1.5f);
            }
            auto meta = r.reduced (10.0f, 6.0f);
            auto top = meta.removeFromTop (20.0f);
            // Badge
            String badge;
            Colour bc = text, bf = line;
            if (it->progress >= 0.0f)                { badge = pb::tr ("badge.loading", roundToInt (it->progress * 100.0f)); }
            else if (it->error.isNotEmpty())         { badge = pb::tr ("badge.failed"); bc = look().error; bf = look().error.withAlpha (0.2f); }
            else if (it->update)                     { badge = pb::tr ("badge.update", it->catalogVersion); bc = look().onWarn; bf = warn; }
            else if (active)                         { badge = pb::tr ("badge.active"); bc = look().accentText; bf = accent.withAlpha (0.12f); }
            else if (it->builtIn)                    { badge = pb::tr ("badge.builtin"); bc = look().accentText; bf = accent.withAlpha (0.10f); }
            else if (it->installed)                  { badge = pb::tr ("badge.installed"); bc = look().accentText; bf = accent.withAlpha (0.10f); }
            else if (it->inCatalog)                  { badge = pb::tr ("badge.download", sizeText (it->size)); }
            else                                     { badge = pb::tr ("badge.missing"); bc = dim; }
            g.setFont (FontOptions (11.0f, Font::bold));
            const float bw = GlyphArrangement::getStringWidth (g.getCurrentFont(), badge) + 14.0f;
            badgeArea = top.removeFromRight (bw).withSizeKeepingCentre (bw, 18.0f);
            g.setColour (bf); g.fillRoundedRectangle (badgeArea, 4.0f);
            g.setColour (bc); g.drawText (badge, badgeArea, Justification::centred);
            g.setColour (text);
            g.setFont (FontOptions (14.0f, Font::bold));
            g.drawText (it->name.get (german()), top, Justification::centredLeft, true);
            // Tags
            String dots;
            for (int i = 1; i <= 5; ++i) dots += i <= it->energy ? String::charToString (0x25cf) : String::charToString (0x25cb);
            StringArray parts;
            if (it->style.isNotEmpty()) parts.add (pb::tr ("style." + it->style));
            parts.add (dots);
            StringArray re;
            for (auto& x : it->reacts) re.add (pb::tr ("react." + x));
            parts.add (re.joinIntoString (" "));
            g.setColour (dim);
            g.setFont (FontOptions (11.5f));
            g.drawFittedText (parts.joinIntoString ("  " + String::charToString (0x00b7) + "  "), meta.toNearestInt(), Justification::topLeft, 2, 0.9f);
        }

        void mouseEnter (const MouseEvent&) override   { owner.hovered = id; }
        void mouseExit (const MouseEvent&) override    { if (owner.hovered == id) owner.hovered = {}; repaint(); }

        void mouseUp (const MouseEvent& e) override
        {
            const auto* it = owner.item (id);
            if (it == nullptr || ! e.mouseWasClicked()) return;
            if (e.mods.isPopupMenu()) { showMenu(); return; }
            const bool onBadge = badgeArea.contains (e.position);
            if (it->progress >= 0.0f) return;
            if ((! it->installed && ! it->builtIn && it->inCatalog) || (onBadge && it->update))
                owner.install (id);
            else if (it->installed || it->builtIn)
                owner.proc.activateScene (id);
            owner.repaint();
            for (auto* c : getParentComponent()->getChildren()) c->repaint();
        }

        void showMenu()
        {
            const auto* it = owner.item (id);
            PopupMenu m;
            if (it->installed || it->builtIn)
                for (int s = 0; s < params::numCueSlots; ++s)
                    m.addItem (100 + s, pb::tr ("menu.slot", s + 1));
            m.addSeparator();
            if (it->installed && ! it->builtIn)
            {
                m.addItem (1, pb::tr ("menu.openFolder"));
                m.addItem (2, pb::tr ("menu.uninstall"));
            }
            m.addItem (3, pb::tr ("menu.version", it->installedVersion.isNotEmpty() ? it->installedVersion : it->catalogVersion), false);
            m.showMenuAsync (PopupMenu::Options(), [safe = Component::SafePointer<Tile> (this)] (int r)
            {
                if (safe == nullptr) return;
                auto& o = safe->owner;
                if (r >= 100) { o.proc.setSlotScene (r - 100, safe->id); o.proc.selectSlot (r - 100); }
                else if (r == 1) o.proc.store().installedDir (safe->id).revealToUser();
                else if (r == 2) o.uninstall (safe->id);
                o.refresh();
            });
        }

        SceneBrowser& owner;
        String id;
        Rectangle<float> badgeArea;
    };

    class SceneBrowser::Grid : public Component
    {
    public:
        explicit Grid (SceneBrowser& b) : owner (b) {}
        void layout (const std::vector<String>& ids, int width)
        {
            tiles.clear();
            const int cols = width > 1100 ? 4 : width > 640 ? 3 : 2, gap = 12;
            const int tw = (width - gap * (cols + 1)) / cols, th = tw * 9 / 16 + 62;
            for (size_t i = 0; i < ids.size(); ++i)
            {
                auto* t = tiles.add (new Tile (owner, ids[i]));
                addAndMakeVisible (t);
                t->setBounds (gap + (int) (i % (size_t) cols) * (tw + gap), gap + (int) (i / (size_t) cols) * (th + gap), tw, th);
            }
            const int rows = ((int) ids.size() + cols - 1) / cols;
            setSize (width, gap + rows * (th + gap) + (ids.empty() ? 60 : 0));
        }
        void paint (Graphics& g) override
        {
            if (tiles.isEmpty())
            {
                g.setColour (dim);
                g.setFont (FontOptions (13.0f));
                g.drawText (pb::tr ("browse.empty"), getLocalBounds().reduced (16), Justification::centredTop);
            }
        }
        SceneBrowser& owner;
        OwnedArray<Tile> tiles;
    };

    //==================================================================================================================
    SceneBrowser::SceneBrowser (VisualsProcessor& p) : proc (p)
    {
        grid = std::make_unique<Grid> (*this);
        viewport.setViewedComponent (grid.get(), false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        search.setTextToShowWhenEmpty (pb::tr ("browse.search"), dim);
        search.setColour (TextEditor::backgroundColourId, panel);
        search.setColour (TextEditor::outlineColourId, line);
        search.setColour (TextEditor::textColourId, text);
        search.onTextChange = [this] { applyFilter(); };
        addAndMakeVisible (search);

        auto chips = [this] (OwnedArray<TextButton>& arr, const char* const* ids, int n, const String& prefix)
        {
            for (int i = 0; i < n; ++i)
            {
                auto* b = arr.add (new TextButton (pb::tr (prefix + ids[i])));
                styleChip (*b);
                b->onClick = [this] { applyFilter(); };
                addAndMakeVisible (b);
            }
        };
        chips (statusChips, statusIds, 6, "chip.");
        chips (styleChips, styleIds, 6, "style.");
        chips (reactChips, reactIds, 3, "react.");
        chips (supportChips, supportIds, 3, "support.");
        statusChips[0]->setToggleState (true, dontSendNotification);
        for (int i = 0; i < 6; ++i)
        {
            auto* b = colourChips.add (new TextButton());
            b->setClickingTogglesState (true);
            b->setColour (TextButton::buttonColourId, swatches[i]);
            b->setColour (TextButton::buttonOnColourId, swatches[i]);
            b->setColour (ComboBox::outlineColourId, line);
            b->onClick = [this] { applyFilter(); };
            addAndMakeVisible (b);
        }
        energy.setRange (1.0, 5.0, 1.0);
        energy.setMinAndMaxValues (1.0, 5.0, dontSendNotification);
        energy.setColour (Slider::trackColourId, accent);
        energy.setColour (Slider::backgroundColourId, line);
        energy.setColour (Slider::thumbColourId, text);
        energy.onValueChange = [this] { applyFilter(); };
        addAndMakeVisible (energy);

        auto head = [this] (Label& l, const String& key)
        {
            l.setText (pb::tr (key).toUpperCase(), dontSendNotification);
            l.setColour (Label::textColourId, dim);
            l.setFont (FontOptions (11.0f, Font::bold));
            addAndMakeVisible (l);
        };
        head (hStatus, "browse.status"); head (hStyle, "browse.style"); head (hEnergy, "browse.energy");
        head (hReacts, "browse.reacts"); head (hColour, "browse.colour"); head (hSupports, "browse.supports");
        for (auto* l : { &energyLo, &energyHi })
        {
            l->setColour (Label::textColourId, dim);
            l->setFont (FontOptions (11.0f));
            addAndMakeVisible (l);
        }
        energyLo.setText (pb::tr ("energy.calm"), dontSendNotification);
        energyHi.setText (pb::tr ("energy.hard"), dontSendNotification);
        energyHi.setJustificationType (Justification::centredRight);

        applyColours();
        refresh();
        checkCatalog (false);
        startTimerHz (12);
    }

    SceneBrowser::~SceneBrowser()
    {
        *alive = false;
        stopTimer();
    }

    const SceneItem* SceneBrowser::item (const String& id) const
    {
        for (auto& i : items)
            if (i.id == id) return &i;
        return nullptr;
    }

    int SceneBrowser::bucketFor (const Image& img)
    {
        if (! img.isValid()) return -1;
        double sx = 0, sy = 0, sat = 0, n = 0;
        for (int y = 0; y < img.getHeight(); y += 6)
            for (int x = 0; x < img.getWidth(); x += 6)
            {
                const auto c = img.getPixelAt (x, y);
                const float b = c.getBrightness(), s = c.getSaturation();
                if (b < 0.15f) continue;
                const double a = c.getHue() * MathConstants<double>::twoPi;
                sx += std::cos (a) * s; sy += std::sin (a) * s; sat += s; ++n;
            }
        if (n < 1.0) return -1;
        const double r = std::sqrt (sx * sx + sy * sy) / n, meanSat = sat / n;
        if (meanSat < 0.18) return 4;
        if (r < meanSat * 0.45) return 5;   // viele Farbtöne
        double hue = std::atan2 (sy, sx) / MathConstants<double>::twoPi;
        if (hue < 0) hue += 1.0;
        if (hue < 0.13 || hue > 0.97) return hue > 0.97 || hue < 0.02 ? 1 : 0;
        if (hue > 0.86) return 1;
        if (hue < 0.56) return 2;
        if (hue < 0.7) return 3;
        return 5;
    }

    void SceneBrowser::refresh()
    {
        std::vector<SceneItem> list;
        const auto cat = proc.store().catalog();
        // eingebaute und installierte
        for (int i = 0; i < Engine::sceneCount(); ++i)
        {
            const auto& m = Engine::sceneManifest (i);
            SceneItem it;
            it.id = m.id; it.name = m.name; it.description = m.description; it.style = m.style;
            it.tags = m.tags; it.reacts = m.reacts; it.supports = m.supports; it.energy = m.energy;
            it.builtIn = m.builtIn;
            it.installed = ! m.builtIn && sceneAvailable (i) && m.directory.getChildFile ("scene.json").existsAsFile();
            it.installedVersion = m.version;
            if (! it.builtIn && ! it.installed) continue;
            if (m.builtIn)
            {
                it.preview = builtInImage (m.id + "-preview.jpg");
                it.strip = builtInImage (m.id + "-strip.jpg");
            }
            else
            {
                it.preview = ImageFileFormat::loadFrom (m.directory.getChildFile ("preview.jpg"));
                it.strip = ImageFileFormat::loadFrom (m.directory.getChildFile ("strip.jpg"));
            }
            list.push_back (it);
        }
        // Katalog
        const auto cacheDir = proc.store().getConfig().root.getChildFile (".cache");
        for (auto& e : cat.scenes)
        {
            SceneItem* it = nullptr;
            for (auto& x : list) if (x.id == e.id) it = &x;
            if (it == nullptr)
            {
                list.push_back ({});
                it = &list.back();
                it->id = e.id; it->name = e.name; it->description = e.description; it->style = e.style;
                it->tags = e.tags; it->reacts = e.reacts; it->supports = e.supports; it->energy = e.energy;
                it->preview = ImageFileFormat::loadFrom (cacheDir.getChildFile (e.id + "-" + e.version + "-preview.jpg"));
                it->strip = ImageFileFormat::loadFrom (cacheDir.getChildFile (e.id + "-" + e.version + "-strip.jpg"));
            }
            it->inCatalog = true;
            it->catalogVersion = e.version;
            it->size = e.size;
            it->featured = e.featured;
            it->isNew = e.isNew;
            it->update = it->installed && compareVersions (e.version, it->installedVersion) > 0 && compareVersions (e.minEngine, engineVersion) <= 0;
        }
        // Fortschritt/Fehler laufender Downloads behalten
        for (auto& n : list)
            for (auto& o : items)
                if (o.id == n.id) { n.progress = o.progress; n.error = o.error; }
        for (auto& it : list) it.colourBucket = bucketFor (it.preview);
        // eingebaute zuerst, dann installiert, dann Katalog; je nach Name
        std::stable_sort (list.begin(), list.end(), [] (const SceneItem& a, const SceneItem& b)
        {
            const int ra = a.builtIn ? 0 : a.installed ? 1 : 2, rb = b.builtIn ? 0 : b.installed ? 1 : 2;
            return ra != rb ? ra < rb : a.name.en.compareIgnoreCase (b.name.en) < 0;
        });
        items = std::move (list);
        applyFilter();
    }

    bool SceneBrowser::matches (const SceneItem& it) const
    {
        const auto q = search.getText().trim().toLowerCase();
        if (q.isNotEmpty())
        {
            const auto hay = (it.name.en + " " + it.name.de + " " + it.tags.joinIntoString (" ") + " " + it.style + " " + it.description.get (german())).toLowerCase();
            for (auto& w : StringArray::fromTokens (q, " ", ""))
                if (! hay.contains (w)) return false;
        }
        const bool installed = it.installed || it.builtIn;
        if (statusChips[1]->getToggleState() && ! installed) return false;
        if (statusChips[2]->getToggleState() && installed) return false;
        if (statusChips[3]->getToggleState() && ! it.update) return false;
        if (statusChips[4]->getToggleState() && ! it.isNew) return false;
        if (statusChips[5]->getToggleState() && ! it.featured) return false;
        bool anyStyle = false, styleOk = false;
        for (int i = 0; i < styleChips.size(); ++i)
            if (styleChips[i]->getToggleState()) { anyStyle = true; styleOk |= it.style == styleIds[i]; }
        if (anyStyle && ! styleOk) return false;
        for (int i = 0; i < reactChips.size(); ++i)
            if (reactChips[i]->getToggleState() && ! it.reacts.contains (reactIds[i])) return false;
        for (int i = 0; i < supportChips.size(); ++i)
            if (supportChips[i]->getToggleState() && ! it.supports.contains (supportIds[i])) return false;
        bool anyColour = false, colourOk = false;
        for (int i = 0; i < colourChips.size(); ++i)
            if (colourChips[i]->getToggleState()) { anyColour = true; colourOk |= it.colourBucket == i; }
        if (anyColour && ! colourOk) return false;
        return it.energy >= (int) energy.getMinValue() && it.energy <= (int) energy.getMaxValue();
    }

    void SceneBrowser::applyFilter()
    {
        // "Alle" schließt die anderen Status-Chips aus und umgekehrt
        bool other = false;
        for (int i = 1; i < statusChips.size(); ++i) other |= statusChips[i]->getToggleState();
        statusChips[0]->setToggleState (! other, dontSendNotification);
        std::vector<String> ids;
        for (auto& it : items)
            if (matches (it)) ids.push_back (it.id);
        grid->layout (ids, jmax (200, viewport.getMaximumVisibleWidth()));
        repaint();
    }

    void SceneBrowser::checkCatalog (bool force)
    {
        if (busy.exchange (true)) return;
        const auto stamp = proc.store().getConfig().root.getChildFile ("catalog-cache.json");
        if (! force && stamp.existsAsFile() && (Time::getCurrentTime() - stamp.getLastModificationTime()).inHours() < 24)
        {
            busy = false;
            status = pb::tr ("catalog.count", (int) proc.store().catalog().scenes.size());
            return;
        }
        status = pb::tr ("catalog.checking");
        if (onStatusChanged) onStatusChanged();
        auto* st = &proc.store();
        st->runInBackground ([this, st, alive = alive]
        {
            String err;
            const bool ok = st->refreshCatalog (err);
            String prevErr;
            const auto cat = st->catalog();
            for (auto& e : cat.scenes)   // Vorschauen vorab holen
            {
                st->previewFile (e, false, prevErr);
                st->previewFile (e, true, prevErr);
            }
            MessageManager::callAsync ([this, ok, err, alive]
            {
                if (! *alive) return;
                busy = false;
                const int n = (int) proc.store().catalog().scenes.size();
                status = ok ? pb::tr ("catalog.count", n) : n > 0 ? pb::tr ("catalog.offline") : pb::tr ("catalog.error", err);
                refresh();
                if (onStatusChanged) onStatusChanged();
            });
        });
    }

    void SceneBrowser::install (const String& id)
    {
        const auto cat = proc.store().catalog();
        const auto* e = cat.find (id);
        if (e == nullptr) return;
        for (auto& it : items) if (it.id == id) { it.progress = 0.0f; it.error = {}; }
        repaint();
        auto* st = &proc.store();
        st->runInBackground ([this, st, entry = *e, alive = alive]
        {
            String err;
            const auto progress = [this, id = entry.id, alive] (float p)
            {
                MessageManager::callAsync ([this, id, p, alive] { if (! *alive) return; for (auto& it : items) if (it.id == id) it.progress = p; repaint(); });
                return (bool) *alive;
            };
            const bool ok = st->install (entry, err, progress);
            MessageManager::callAsync ([this, ok, err, id = entry.id, alive]
            {
                if (! *alive) return;
                for (auto& it : items) if (it.id == id) { it.progress = -1.0f; it.error = ok ? String() : err; }
                if (ok) proc.scenesChanged();
                refresh();
                if (! ok) { status = err; if (onStatusChanged) onStatusChanged(); }
            });
        });
    }

    void SceneBrowser::uninstall (const String& id)
    {
        String err;
        if (! proc.store().uninstall (id, err)) status = err;
        proc.scenesChanged();
        refresh();
    }

    void SceneBrowser::timerCallback()
    {
        ++frame;
        if (hovered.isNotEmpty())
            for (auto* t : grid->tiles)
                if (t->id == hovered) t->repaint();
    }

    void SceneBrowser::applyColours()
    {
        search.setTextToShowWhenEmpty (pb::tr ("browse.search"), dim);
        search.setColour (TextEditor::backgroundColourId, look().field);
        search.setColour (TextEditor::outlineColourId, line);
        search.setColour (TextEditor::focusedOutlineColourId, accent);
        search.setColour (TextEditor::textColourId, text);
        search.applyColourToAllText (text);
        for (auto* arr : { &statusChips, &styleChips, &reactChips, &supportChips })
            for (auto* b : *arr) styleChip (*b);
        for (auto* b : colourChips) b->setColour (ComboBox::outlineColourId, line);
        energy.setColour (Slider::trackColourId, accent);
        energy.setColour (Slider::backgroundColourId, line);
        energy.setColour (Slider::thumbColourId, look().thumb);
        for (auto* l : { &hStatus, &hStyle, &hEnergy, &hReacts, &hColour, &hSupports, &energyLo, &energyHi })
            l->setColour (Label::textColourId, dim);
        repaint();
        grid->repaint();
        for (auto* t : grid->tiles) t->repaint();
    }

    void SceneBrowser::paint (Graphics& g)
    {
        g.setColour (line);
        g.fillRect (220, 0, 1, getHeight());
    }

    void SceneBrowser::resized()
    {
        auto r = getLocalBounds();
        auto side = r.removeFromLeft (220).reduced (14, 12);
        r.removeFromLeft (1);
        viewport.setBounds (r);
        search.setBounds (side.removeFromTop (30));
        side.removeFromTop (12);
        auto flow = [&side] (Label& head, OwnedArray<TextButton>& chips)
        {
            head.setBounds (side.removeFromTop (18));
            int x = side.getX(), y = side.getY(), rowH = 24;
            for (auto* b : chips)
            {
                const int w = jmax (36, GlyphArrangement::getStringWidthInt (Font (FontOptions (12.0f)), b->getButtonText()) + 20);
                if (x + w > side.getRight()) { x = side.getX(); y += rowH + 5; }
                b->setBounds (x, y, w, rowH);
                x += w + 5;
            }
            side.removeFromTop (y - side.getY() + rowH + 12);
        };
        flow (hStatus, statusChips);
        flow (hStyle, styleChips);
        hEnergy.setBounds (side.removeFromTop (18));
        energy.setBounds (side.removeFromTop (22));
        auto el = side.removeFromTop (16);
        energyLo.setBounds (el.removeFromLeft (el.getWidth() / 2));
        energyHi.setBounds (el);
        side.removeFromTop (10);
        flow (hReacts, reactChips);
        hColour.setBounds (side.removeFromTop (18));
        auto sw = side.removeFromTop (22);
        for (auto* b : colourChips) b->setBounds (sw.removeFromLeft (26).reduced (2));
        side.removeFromTop (12);
        flow (hSupports, supportChips);
        applyFilter();
    }
}
