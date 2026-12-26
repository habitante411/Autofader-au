#include "PluginEditor.h"

namespace
{
    juce::FontOptions sans (float size, bool bold = false)
    {
        return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
    }

    juce::FontOptions mono (float size, bool bold = false)
    {
        return juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), size,
                                  bold ? juce::Font::bold : juce::Font::plain);
    }

    juce::String signedDb (double v, int decimals = 1)
    {
        return (v > 0.04 ? "+" : "") + juce::String (v, decimals) + " dB";
    }

    constexpr float futureAlpha = 0.4f; // controles de fases futuras
}

//==============================================================================
namespace ui
{

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 4.0f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + pos * (endAngle - startAngle);
    const auto stroke = juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path track;
    track.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::track);
    g.strokePath (track, stroke);

    juce::Path value;
    value.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, angle, true);
    g.setColour (s.findColour (juce::Slider::rotarySliderFillColourId));
    g.strokePath (value, stroke);

    const float inner = r * 0.65f;
    g.setColour (colours::knob);
    g.fillEllipse (c.x - inner, c.y - inner, inner * 2.0f, inner * 2.0f);

    const auto tip = c.getPointOnCircumference (inner * 0.72f, angle);
    g.setColour (colours::text);
    g.drawLine ({ c, tip }, 3.0f);
}

//==============================================================================
Segmented::Segmented (juce::StringArray l, juce::Colour sel) : labels (std::move (l)), selectedColour (sel)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Segmented::setSelected (int index)
{
    index = juce::jlimit (0, labels.size() - 1, index);
    if (index != selected) { selected = index; repaint(); }
}

juce::Rectangle<float> Segmented::segmentBounds (int i) const
{
    auto inner = getLocalBounds().toFloat().reduced (3.0f);
    const float w = inner.getWidth() / (float) labels.size();
    return inner.withX (inner.getX() + w * (float) i).withWidth (w);
}

void Segmented::paint (juce::Graphics& g)
{
    g.setColour (colours::well);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

    g.setFont (sans (12.0f, true));
    for (int i = 0; i < labels.size(); ++i)
    {
        const auto r = segmentBounds (i);
        const bool on = i == selected;
        if (on)
        {
            g.setColour (labels[i] == "Write" ? colours::red : selectedColour);
            g.fillRoundedRectangle (r, 6.0f);
        }
        g.setColour (on ? colours::bg : colours::muted);
        g.drawText (labels[i], r, juce::Justification::centred);
    }
}

void Segmented::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    for (int i = 0; i < labels.size(); ++i)
        if (segmentBounds (i).contains (e.position))
        {
            setSelected (i);
            if (onChange) onChange (i);
        }
}

//==============================================================================
KnobCard::KnobCard (juce::String n, juce::String h, juce::Colour colour, juce::String suf)
    : name (std::move (n)), hint (std::move (h)), suffix (std::move (suf))
{
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);
}

void KnobCard::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (colours::card);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::border);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

    auto area = getLocalBounds().reduced (8, 12);
    g.setColour (colours::muted);
    g.setFont (sans (11.0f, true));
    g.drawText (name, area.removeFromTop (16), juce::Justification::centred);

    auto bottom = area.removeFromBottom (36);
    const auto v = slider.getValue();
    g.setColour (colours::text);
    g.setFont (mono (14.0f, true));
    g.drawText (format ? format (v) : juce::String (v, 1) + suffix, bottom.removeFromTop (20), juce::Justification::centred);
    g.setColour (colours::dim);
    g.setFont (sans (10.0f));
    g.drawText (hint, bottom, juce::Justification::centred);
}

void KnobCard::resized()
{
    auto area = getLocalBounds().reduced (8, 12);
    area.removeFromTop (20);
    area.removeFromBottom (38);
    slider.setBounds (area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 90), area.getHeight()));
}

} // namespace ui

//==============================================================================
AutoFaderEditor::AutoFaderEditor (AutoFaderProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&lnf);
    auto& state = processor.getState();

    // Fases futuras: visibles con el diseño final, pero atenuadas e inactivas.
    // GAIN + LEARN: ganancia fija que acerca la voz al Target.
    music.format = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    musicAtt = std::make_unique<SliderAttachment> (state, ParamIDs::music, music.slider);
    addAndMakeVisible (music);

    // Con AUTO, la tarjeta muestra la ganancia que el plugin está aplicando.
    gain.format = [this] (double v) { return processor.isAutoGain() ? signedDb (processor.getAppliedGainDb()) : signedDb (v); };
    gainAtt = std::make_unique<SliderAttachment> (state, ParamIDs::gain, gain.slider);
    addAndMakeVisible (gain);
    autoBtn.setClickingTogglesState (true);
    autoBtn.setTooltip (juce::CharPointer_UTF8 ("AUTO: el plugin mide la voz y pone él solo la ganancia que la lleva al Target; el rider se mueve alrededor de 0 dB. Apágalo para fijar Gain a mano."));
    autoBtn.setColour (juce::TextButton::buttonColourId, ui::colours::well);
    autoBtn.setColour (juce::TextButton::buttonOnColourId, ui::colours::amber);
    autoBtn.setColour (juce::TextButton::textColourOffId, ui::colours::amber);
    autoBtn.setColour (juce::TextButton::textColourOnId, ui::colours::bg);
    autoBtnAtt = std::make_unique<juce::ButtonParameterAttachment> (*state.getParameter (ParamIDs::autoGain), autoBtn);
    gain.addAndMakeVisible (autoBtn);

    target.format    = [] (double v) { return juce::String (v, 1) + " dB"; };
    rangeUp.format   = [] (double v) { return signedDb (v); };
    rangeDown.format = [] (double v) { return signedDb (-v); };
    vocal.format     = [] (double v) { return juce::String (juce::roundToInt (v)) + " dB"; };

    targetAtt    = std::make_unique<SliderAttachment> (state, ParamIDs::target,    target.slider);
    rangeUpAtt   = std::make_unique<SliderAttachment> (state, ParamIDs::rangeUp,   rangeUp.slider);
    rangeDownAtt = std::make_unique<SliderAttachment> (state, ParamIDs::rangeDown, rangeDown.slider);
    vocalAtt     = std::make_unique<SliderAttachment> (state, ParamIDs::vocal,     vocal.slider);
    for (auto* k : { &target, &rangeUp, &rangeDown, &vocal })
        addAndMakeVisible (k);

    attachSegmented (speed, ParamIDs::speed, speedAttachment);
    attachSegmented (automation, ParamIDs::autoMode, autoAttachment);
    attachSegmented (mode, ParamIDs::mode, modeAttachment);
    attachSegmented (peaks, ParamIDs::peakGuard, peaksAttachment);
    attachSegmented (detect, ParamIDs::detection, detectAttachment);

    // Presets: de fábrica (los mismos del menú de Logic) y los del usuario.
    presets.setTextWhenNothingSelected ("Presets");
    rebuildPresetMenu();
    presets.onChange = [this] { presetChosen (presets.getSelectedId()); };
    presets.setColour (juce::ComboBox::backgroundColourId, ui::colours::well);
    presets.setColour (juce::ComboBox::outlineColourId, ui::colours::border);
    presets.setColour (juce::ComboBox::textColourId, ui::colours::text);
    presets.setColour (juce::ComboBox::arrowColourId, ui::colours::muted);
    lnf.setColour (juce::PopupMenu::backgroundColourId, ui::colours::header);
    lnf.setColour (juce::PopupMenu::textColourId, ui::colours::text);
    lnf.setColour (juce::PopupMenu::highlightedBackgroundColourId, ui::colours::amber);
    lnf.setColour (juce::PopupMenu::highlightedTextColourId, ui::colours::bg);
    addAndMakeVisible (presets);

    faderHistory.fill (0.0f);
    voiceHistory.fill (-100.0f);

    setSize (960, 600);
    startTimerHz (30);
}

void AutoFaderEditor::rebuildPresetMenu()
{
    presets.clear (juce::dontSendNotification);
    presets.addSectionHeading (juce::CharPointer_UTF8 ("De fábrica"));
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        presets.addItem (processor.getProgramName (i), i + 1);

    userPresetFiles = processor.getUserPresets();
    presets.addSeparator();
    presets.addSectionHeading ("Mis presets");
    for (int i = 0; i < userPresetFiles.size(); ++i)
        presets.addItem (userPresetFiles[i].getFileNameWithoutExtension(), userBaseId + i);
    if (userPresetFiles.isEmpty())
        presets.addItem ("(ninguno)", 8999), presets.setItemEnabled (8999, false);

    presets.addSeparator();
    presets.addItem (juce::CharPointer_UTF8 ("Guardar ajustes actuales…"), saveId);
    if (juce::isPositiveAndBelow (currentUserPreset, userPresetFiles.size()))
        presets.addItem ("Borrar \"" + userPresetFiles[currentUserPreset].getFileNameWithoutExtension() + "\"", deleteId);

    if (lastPresetId > 0)
        presets.setSelectedId (lastPresetId, juce::dontSendNotification);
}

void AutoFaderEditor::presetChosen (int id)
{
    if (id <= 0)
        return;

    if (id <= processor.getNumPrograms())
    {
        processor.setCurrentProgram (id - 1);
        return; // el temporizador actualiza la selección
    }

    if (id >= userBaseId && id < userBaseId + userPresetFiles.size())
    {
        currentUserPreset = id - userBaseId;
        processor.loadUserPreset (userPresetFiles[currentUserPreset]);
        lastPresetId = id;
        rebuildPresetMenu(); // para mostrar la opción de borrar este preset
        return;
    }

    // Acciones: volver a mostrar el preset que había mientras se resuelven.
    presets.setSelectedId (lastPresetId, juce::dontSendNotification);
    if (lastPresetId == 0)
        presets.setText ({}, juce::dontSendNotification);

    if (id == saveId)
    {
        askPresetName();
    }
    else if (id == deleteId && juce::isPositiveAndBelow (currentUserPreset, userPresetFiles.size()))
    {
        userPresetFiles[currentUserPreset].moveToTrash();
        currentUserPreset = -1;
        lastPresetId = 0;
        rebuildPresetMenu();
        presets.setText ({}, juce::dontSendNotification);
    }
}

void AutoFaderEditor::askPresetName()
{
    auto* w = new juce::AlertWindow ("Guardar preset", "Nombre del preset:", juce::MessageBoxIconType::NoIcon, this);
    w->addTextEditor ("name", {}, {});
    w->addButton ("Guardar", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancelar", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<AutoFaderEditor> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
    {
        if (safe == nullptr || result != 1)
            return;
        const auto name = w->getTextEditorContents ("name").trim();
        if (name.isEmpty() || ! safe->processor.saveUserPreset (name))
            return;

        safe->rebuildPresetMenu();
        const auto file = juce::File::createLegalFileName (name);
        for (int i = 0; i < safe->userPresetFiles.size(); ++i)
            if (safe->userPresetFiles[i].getFileNameWithoutExtension() == file)
            {
                safe->currentUserPreset = i;
                safe->lastPresetId = userBaseId + i;
                safe->rebuildPresetMenu();
            }
    }), true);
}

void AutoFaderEditor::attachSegmented (ui::Segmented& seg, const char* paramId,
                                       std::unique_ptr<juce::ParameterAttachment>& att)
{
    if (auto* param = processor.getState().getParameter (paramId))
    {
        att = std::make_unique<juce::ParameterAttachment> (
            *param, [&seg] (float v) { seg.setSelected (juce::roundToInt (v)); }, nullptr);
        att->sendInitialUpdate();
        seg.onChange = [&att] (int i) { att->setValueAsCompleteGesture ((float) i); };
    }
    addAndMakeVisible (seg);
}

AutoFaderEditor::~AutoFaderEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void AutoFaderEditor::timerCallback()
{
    faderDb = processor.getFaderDb();
    voiceDb = processor.getInputDb();
    gateDb  = processor.getGateDb();
    voiced  = processor.isVoiced();

    const float limit = (float) (faderDb >= 0.0f ? rangeUp.slider.getValue() : rangeDown.slider.getValue());
    if (voiced && limit > 0.5f && std::abs (faderDb) >= limit - 0.3f) ++pinnedTicks;
    else if (pinnedTicks > 0) pinnedTicks = juce::jmax (0, pinnedTicks - 2);
    gain.slider.setEnabled (! processor.isAutoGain());
    gain.repaint();

    if (processor.getPresetVersion() != seenPresetVersion)
    {
        // Preset de fábrica elegido (aquí o desde el menú de Logic).
        seenPresetVersion = processor.getPresetVersion();
        currentUserPreset = -1;
        lastPresetId = processor.getCurrentProgram() + 1;
        presets.setSelectedId (lastPresetId, juce::dontSendNotification);
    }

    faderHistory[(size_t) historyPos] = faderDb;
    voiceHistory[(size_t) historyPos] = gateDb;
    musicHistory[(size_t) historyPos] = processor.getMusicOffsetDb();
    historyPos = (historyPos + 1) % historySize;

    repaint (graphArea);
    repaint (riderArea);
    repaint (headerArea);
}

//==============================================================================
void AutoFaderEditor::paint (juce::Graphics& g)
{
    using namespace ui;
    g.fillAll (colours::bg);

    // Cabecera
    g.setColour (colours::header);
    g.fillRect (headerArea);
    g.setColour (colours::border);
    g.drawHorizontalLine (headerArea.getBottom() - 1, 0.0f, (float) getWidth());

    auto h = headerArea.reduced (20, 0);
    g.setColour (colours::text);
    g.setFont (sans (18.0f, true));
    g.drawText ("AutoFader", h.removeFromLeft (100), juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (mono (11.0f));
    g.drawText ("v0.7.1", h.removeFromLeft (50).withTrimmedTop (4), juce::Justification::centredLeft);

    const auto latency = mode.getBounds().withX (mode.getRight() + 14).withWidth (120);
    g.setColour (colours::dim);
    g.setFont (mono (11.0f));
    g.drawText (processor.isStudio() ? "Lookahead 30 ms" : "Latencia 0 ms", latency, juce::Justification::centredLeft);

    // Gráfica y panel Rider
    paintGraph (g, graphArea.toFloat());
    paintRider (g, riderArea.toFloat());

    // Fila Speed / Sidechain
    auto row = speedRow;
    g.setColour (colours::muted);
    g.setFont (sans (11.0f, true));
    g.drawText ("SPEED", row.removeFromLeft (56), juce::Justification::centredLeft);
    g.drawText ("PICOS", peaks.getBounds().withX (peaks.getX() - 56).withWidth (52), juce::Justification::centredLeft);

    g.setColour (colours::muted);
    g.setFont (sans (11.0f, true));
    g.drawText (juce::CharPointer_UTF8 ("DETECCIÓN"), detect.getBounds().withX (detect.getX() - 80).withWidth (76),
                juce::Justification::centredRight);
}

void AutoFaderEditor::paintGraph (juce::Graphics& g, juce::Rectangle<float> b)
{
    using namespace ui;
    g.setColour (colours::well);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::wellLine);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

    const float scaleDb = juce::jmax (6.0f, (float) rangeUp.slider.getValue(), (float) rangeDown.slider.getValue());
    const float mid = b.getCentreY(), band = b.getHeight() * 0.32f;
    const auto yForGain = [&] (float db) { return mid - juce::jlimit (-1.0f, 1.0f, db / scaleDb) * band; };

    // Zona del rango y línea de 0 dB
    const float top = yForGain ((float) rangeUp.slider.getValue());
    const float bot = yForGain (-(float) rangeDown.slider.getValue());
    g.setColour (colours::amber.withAlpha (0.05f));
    g.fillRect (b.getX(), top, b.getWidth(), bot - top);
    g.setColour (colours::wellLine);
    g.drawHorizontalLine ((int) top, b.getX(), b.getRight());
    g.drawHorizontalLine ((int) bot, b.getX(), b.getRight());
    {
        juce::Path zero;
        zero.startNewSubPath (b.getX(), mid);
        zero.lineTo (b.getRight(), mid);
        const float dashes[] = { 4.0f, 4.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (zero, zero, dashes, 2);
        g.setColour (colours::track);
        g.fillPath (zero);
    }

    // Envolvente de la voz (nivel instantáneo, -70..0 dB) y curva del fader
    const float dx = b.getWidth() / (float) (historySize - 1);
    juce::Path env, fader, musicLine;
    juce::Array<juce::Point<float>> lower;
    for (int i = 0; i < historySize; ++i)
    {
        const int idx = (historyPos + i) % historySize;
        const float x = b.getX() + dx * (float) i;
        const float amp = juce::jlimit (0.0f, 1.0f, (voiceHistory[(size_t) idx] + 70.0f) / 70.0f) * b.getHeight() * 0.38f;
        if (i == 0) env.startNewSubPath (x, mid - amp); else env.lineTo (x, mid - amp);
        lower.add ({ x, mid + amp });

        const float y = yForGain (faderHistory[(size_t) idx]);
        if (i == 0) fader.startNewSubPath (x, y); else fader.lineTo (x, y);
        const float ym = yForGain (musicHistory[(size_t) idx]);
        if (i == 0) musicLine.startNewSubPath (x, ym); else musicLine.lineTo (x, ym);
    }
    for (int i = lower.size(); --i >= 0;)
        env.lineTo (lower[i]);
    env.closeSubPath();

    g.saveState();
    g.reduceClipRegion (b.toNearestInt().reduced (1));
    g.setColour (colours::voice.withAlpha (0.55f));
    g.fillPath (env);
    if (processor.hasSidechainSignal())
    {
        juce::Path dashed;
        const float d[] = { 3.0f, 3.0f };
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, musicLine, d, 2);
        g.setColour (colours::grey);
        g.fillPath (dashed);
    }
    g.setColour (colours::amber);
    g.strokePath (fader, juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.restoreState();

    // Leyenda
    auto legend = b.toNearestInt().reduced (14, 10).removeFromTop (16);
    const auto item = [&] (juce::Colour c, float h, const juce::String& text, float alpha)
    {
        auto r = legend.removeFromLeft (juce::jmax (70, juce::GlyphArrangement::getStringWidthInt (sans (11.0f), text) + 26));
        g.setColour (c.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, h), 1.5f);
        g.setColour (colours::muted.withMultipliedAlpha (alpha));
        g.setFont (sans (11.0f));
        g.drawText (text, r.withTrimmedLeft (6), juce::Justification::centredLeft);
        legend.removeFromLeft (10);
    };
    item (colours::amber, 3.0f, "Fader virtual", 1.0f);
    item (colours::voice, 8.0f, "Voz", 1.0f);
    const bool sc = processor.hasSidechainSignal();
    item (colours::grey, 3.0f, sc ? juce::String (juce::CharPointer_UTF8 ("Música (sidechain) ")) + signedDb (processor.getMusicOffsetDb())
                                  : juce::String (juce::CharPointer_UTF8 ("Música: sin sidechain")), sc ? 1.0f : futureAlpha);

    g.setColour (colours::dim);
    g.setFont (mono (11.0f));
    g.drawText ("+" + juce::String (scaleDb, 0) + " / 0 / -" + juce::String (scaleDb, 0) + " dB",
                b.toNearestInt().reduced (14, 10).removeFromTop (16), juce::Justification::centredRight);

    // Piloto de voz
    auto status = b.toNearestInt().reduced (14, 10).removeFromBottom (16);
    const auto led = status.removeFromLeft (10).toFloat().withSizeKeepingCentre (8.0f, 8.0f);
    g.setColour (voiced ? colours::teal : colours::track);
    g.fillEllipse (led);
    g.setColour (voiced ? colours::teal : colours::dim);
    g.setFont (sans (11.0f, true));
    g.drawText (voiced ? "Voz detectada" : "Silencio o ruido: el fader no sube", status.withTrimmedLeft (8),
                juce::Justification::centredLeft);

    // Avisos de LEARN y de rider en el tope
    if (processor.isLearning())
    {
        g.setColour (colours::red);
        g.setFont (sans (11.0f, true));
        g.drawText (juce::CharPointer_UTF8 ("LEARN: reproduce la voz y pulsa otra vez para terminar"), status, juce::Justification::centredRight);
    }
    else if (pinnedTicks > 90 && ! processor.isAutoGain())
    {
        g.setColour (colours::amber);
        g.setFont (sans (11.0f, true));
        g.drawText (juce::CharPointer_UTF8 ("El rider está en el tope: activa AUTO en Gain"), status, juce::Justification::centredRight);
    }

    // Estado de la automatización
    const auto am = processor.getAutoMode();
    if (am != AutoMode::Off && ! processor.isLearning() && (pinnedTicks <= 90 || processor.isAutoGain()))
    {
        const bool w = am == AutoMode::Write;
        const bool active = processor.isWriting();
        const juce::String text = w ? (active ? juce::String ("Escribiendo Rider Gain en Logic")
                                              : juce::String (juce::CharPointer_UTF8 ("Write: pulsa Play en Logic (pista en Latch o Touch)")))
                                    : juce::String (juce::CharPointer_UTF8 ("Read: el fader sigue la automatización"));
        g.setColour (w ? colours::red : colours::amber);
        g.setFont (sans (11.0f, true));
        g.drawText (text, status, juce::Justification::centredRight);
    }
}

void AutoFaderEditor::paintRider (juce::Graphics& g, juce::Rectangle<float> b)
{
    using namespace ui;
    g.setColour (colours::card);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::border);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

    auto area = b.reduced (12.0f, 14.0f);
    g.setColour (colours::muted);
    g.setFont (sans (11.0f, true));
    g.drawText ("RIDER", area.removeFromTop (16.0f), juce::Justification::centred);

    auto footer = area.removeFromBottom (62.0f);
    area.removeFromTop (12.0f);
    area.removeFromBottom (12.0f);

    const float scaleDb = juce::jmax (6.0f, (float) rangeUp.slider.getValue(), (float) rangeDown.slider.getValue());
    const auto yFor = [&] (float db)
    {
        return juce::jmap (juce::jlimit (-scaleDb, scaleDb, db), scaleDb, -scaleDb, area.getY() + 11.0f, area.getBottom() - 11.0f);
    };

    // Escala
    auto scale = area.withWidth (28.0f).withX (area.getCentreX() - 50.0f);
    g.setColour (colours::dim);
    g.setFont (mono (10.0f));
    for (float f : { 1.0f, 0.5f, 0.0f, -0.5f, -1.0f })
    {
        const float db = f * scaleDb;
        const juce::String t = db > 0 ? "+" + juce::String (db, 0) : (db < 0 ? juce::String (db, 0) : "0");
        g.drawText (t, scale.withY (yFor (db) - 7.0f).withHeight (14.0f), juce::Justification::centredRight);
    }

    // Carril del fader, relleno desde 0 dB y tapa
    const float trackX = area.getCentreX() - 4.0f;
    auto trackR = juce::Rectangle<float> (trackX, area.getY(), 8.0f, area.getHeight());
    g.setColour (colours::well);
    g.fillRoundedRectangle (trackR, 4.0f);

    const float y0 = yFor (0.0f), yc = yFor (faderDb);
    g.setColour (colours::amber.withAlpha (0.5f));
    g.fillRoundedRectangle (trackR.withY (juce::jmin (y0, yc)).withHeight (std::abs (yc - y0)), 4.0f);

    auto cap = juce::Rectangle<float> (44.0f, 22.0f).withCentre ({ trackR.getCentreX(), yc });
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRoundedRectangle (cap.translated (0.0f, 2.0f), 4.0f);
    g.setColour (juce::Colour (0xffd9dce2));
    g.fillRoundedRectangle (cap, 4.0f);
    g.setColour (colours::bg);
    g.fillRect (cap.withSizeKeepingCentre (30.0f, 2.0f));

    // Medidores: voz (entrada) y salida estimada
    const auto meterFrac = [] (float db) { return juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
    const float gainDb = (float) gain.slider.getValue();
    const float outDb = gateDb + gainDb + faderDb;
    float mx = trackR.getRight() + 22.0f;
    for (auto [db, c] : { std::pair<float, juce::Colour> { gateDb, colours::voice },
                          std::pair<float, juce::Colour> { outDb, colours::teal } })
    {
        auto m = juce::Rectangle<float> (mx, area.getY(), 6.0f, area.getHeight());
        g.setColour (colours::well);
        g.fillRoundedRectangle (m, 3.0f);
        g.setColour (c);
        g.fillRoundedRectangle (m.withTrimmedTop (m.getHeight() * (1.0f - meterFrac (db))), 3.0f);
        mx += 10.0f;
    }

    // Lectura
    g.setColour (colours::amber);
    g.setFont (mono (22.0f, true));
    g.drawText (signedDb (faderDb), footer.removeFromTop (30.0f), juce::Justification::centred);
    g.setColour (colours::dim);
    g.setFont (sans (10.0f));
    const bool hasVoice = voiceDb > -99.0f;
    g.drawText ("Voz " + (hasVoice ? juce::String (voiceDb, 1) + " dB" : juce::String ("--")),
                footer.removeFromTop (15.0f), juce::Justification::centred);
    g.drawText ("Salida " + (hasVoice ? juce::String (voiceDb + gainDb + faderDb, 1) + " dB" : juce::String ("--")),
                footer.removeFromTop (15.0f), juce::Justification::centred);
}

//==============================================================================
void AutoFaderEditor::resized()
{
    auto b = getLocalBounds();
    headerArea = b.removeFromTop (56);

    auto h = headerArea.reduced (20, 13);
    presets.setBounds (h.withTrimmedLeft (170).withWidth (250));
    automation.setBounds (h.removeFromRight (150));
    h.removeFromRight (16);
    h.removeFromRight (120); // texto de latencia
    h.removeFromRight (8);
    mode.setBounds (h.removeFromRight (120));

    auto content = b.reduced (20, 16);
    riderArea = content.removeFromRight (150);
    content.removeFromRight (16);

    graphArea = content.removeFromTop (250);
    content.removeFromTop (16);
    speedRow = content.removeFromBottom (30);
    content.removeFromBottom (16);

    const int gap = 12;
    const int w = (content.getWidth() - gap * 5) / 6;
    for (auto* k : { &target, &rangeUp, &rangeDown, &gain, &music, &vocal })
    {
        k->setBounds (content.removeFromLeft (w));
        content.removeFromLeft (gap);
    }

    autoBtn.setBounds (gain.getLocalBounds().reduced (16, 9).removeFromBottom (20));
    speed.setBounds (speedRow.withTrimmedLeft (56).withWidth (120));
    peaks.setBounds (speedRow.withTrimmedLeft (56 + 120 + 28 + 56).withWidth (180));
    detect.setBounds (speedRow.withTrimmedLeft (speedRow.getWidth() - 180));
}
