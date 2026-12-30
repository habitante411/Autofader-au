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

    juce::String minusDb (double v, int decimals = 1)
    {
        return (v > 0.04 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) : juce::String())
             + juce::String (std::abs (v), decimals) + " dB";
    }

    constexpr float graphFloorDb = -60.0f;
}

//==============================================================================
namespace dbui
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
Segmented::Segmented (juce::StringArray l) : labels (std::move (l))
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
    // Cada segmento tan ancho como su texto pide, repartiendo el sobrante.
    auto inner = getLocalBounds().toFloat().reduced (3.0f);
    float total = 0.0f;
    juce::Array<float> widths;
    for (auto& l : labels)
    {
        const float w = juce::GlyphArrangement::getStringWidth (juce::Font (sans (12.0f, true)), l) + 28.0f;
        widths.add (w);
        total += w;
    }
    const float extra = juce::jmax (0.0f, inner.getWidth() - total) / (float) labels.size();
    float xPos = inner.getX();
    for (int k = 0; k < i; ++k) xPos += widths[k] + extra;
    return inner.withX (xPos).withWidth (widths[i] + extra);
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
            g.setColour (colours::amber);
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
GroupToggle::GroupToggle (juce::String t, juce::String h, juce::Colour c)
    : title (std::move (t)), hint (std::move (h)), colour (c)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void GroupToggle::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    // Interruptor a la izquierda, título y explicación a su derecha.
    auto sw = b.removeFromLeft (40.0f).withSizeKeepingCentre (36.0f, 20.0f);
    g.setColour (on ? colour : colours::track);
    g.fillRoundedRectangle (sw, 10.0f);
    const float d = 14.0f;
    const float cx = on ? sw.getRight() - 3.0f - d : sw.getX() + 3.0f;
    g.setColour (on ? colours::bg : colours::muted);
    g.fillEllipse (cx, sw.getCentreY() - d * 0.5f, d, d);

    b.removeFromLeft (10.0f);
    g.setColour (on ? colours::text : colours::dim);
    g.setFont (sans (12.0f, true));
    const float tw = juce::GlyphArrangement::getStringWidth (juce::Font (sans (12.0f, true)), title);
    g.drawText (title, b.removeFromLeft (tw + 4.0f), juce::Justification::centredLeft);
    b.removeFromLeft (10.0f);
    g.setColour (colours::dim);
    g.setFont (sans (11.0f));
    g.drawText (on ? hint : juce::String ("Apagado"), b, juce::Justification::centredLeft);

    g.setColour ((on ? colour : colours::border).withAlpha (on ? 0.6f : 1.0f));
    g.fillRect (juce::Rectangle<float> (0.0f, (float) getHeight() - 2.0f, (float) getWidth(), 2.0f));
}

void GroupToggle::mouseDown (const juce::MouseEvent&)
{
    on = ! on;
    repaint();
    if (onChange) onChange (on);
}

//==============================================================================
KnobCard::KnobCard (juce::String n, juce::String h, juce::Colour colour)
    : name (std::move (n)), hint (std::move (h))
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
    g.drawText (format ? format (v) : juce::String (v, 1), bottom.removeFromTop (20), juce::Justification::centred);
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

} // namespace dbui

//==============================================================================
DeBreathEditor::DeBreathEditor (DeBreathProcessor& p)
    : AudioProcessorEditor (&p), processor (p),
      inHistory ((size_t) historySize, 0.0f), maskHistory ((size_t) historySize, 0.0f), essHistory ((size_t) historySize, 0.0f), tkHistory ((size_t) historySize, 0.0f)
{
    setLookAndFeel (&lnf);
    auto& state = processor.getState();

    // Normal / Solo respiraciones, ligado al parámetro de escucha.
    if (auto* param = state.getParameter (ParamIDs::listen))
    {
        listenAttachment = std::make_unique<juce::ParameterAttachment> (*param,
            [this] (float v) { listenMode.setSelected (v > 0.5f ? 1 : 0); repaint (graphArea); });
        listenMode.onChange = [this] (int i) { listenAttachment->setValueAsCompleteGesture (i == 1 ? 1.0f : 0.0f); };
        listenAttachment->sendInitialUpdate();
    }
    addAndMakeVisible (listenMode);

    sensitivity.format = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    reduction.format   = [] (double v) { return minusDb (v); };
    fade.format        = [] (double v) { return juce::String (juce::roundToInt (v)) + " ms"; };
    roomTone.format    = [] (double v)
    {
        return (v > 0.04 ? juce::String ("+") : juce::String()) + (v < -0.04 ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) : juce::String())
             + juce::String (std::abs (v), 1) + " dB";
    };

    sensitivityAtt = std::make_unique<SliderAttachment> (state, ParamIDs::sensitivity, sensitivity.slider);
    reductionAtt   = std::make_unique<SliderAttachment> (state, ParamIDs::reduction,   reduction.slider);
    fadeAtt        = std::make_unique<SliderAttachment> (state, ParamIDs::fade,        fade.slider);
    reduction.slider.onValueChange = [this] { reduction.repaint(); repaint (graphArea); };

    // De-esser: baja solo los agudos (por encima de ~4,5 kHz) de cada "s" la cantidad elegida.
    essSensitivity.format = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    essReduction.format   = [] (double v) { return minusDb (v); };
    essSensAtt = std::make_unique<SliderAttachment> (state, ParamIDs::essSensitivity, essSensitivity.slider);
    essRedAtt  = std::make_unique<SliderAttachment> (state, ParamIDs::essReduction,   essReduction.slider);
    essReduction.slider.onValueChange = [this] { essReduction.repaint(); repaint (graphArea); };
    tkSensitivity.format = [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; };
    tkReduction.format   = [] (double v) { return minusDb (v); };
    tkSensAtt = std::make_unique<SliderAttachment> (state, ParamIDs::tkSensitivity, tkSensitivity.slider);
    tkRedAtt  = std::make_unique<SliderAttachment> (state, ParamIDs::tkReduction,   tkReduction.slider);
    tkReduction.slider.onValueChange = [this] { tkReduction.repaint(); repaint (graphArea); };

    auto bindToggle = [&state] (const char* id, dbui::GroupToggle& t, std::unique_ptr<juce::ParameterAttachment>& att,
                                std::function<void()> after)
    {
        if (auto* param = state.getParameter (id))
        {
            att = std::make_unique<juce::ParameterAttachment> (*param, [&t, after] (float v) { t.setOn (v > 0.5f); after(); });
            auto* a = att.get();
            t.onChange = [a, after] (bool on) { a->setValueAsCompleteGesture (on ? 1.0f : 0.0f); after(); };
            att->sendInitialUpdate();
        }
    };
    bindToggle (ParamIDs::breathsOn, breathsToggle, breathsAttachment, [this] { updateGroups(); });
    bindToggle (ParamIDs::essOn, essToggle, essAttachment, [this] { updateGroups(); });
    bindToggle (ParamIDs::tkOn, tkToggle, tkAttachment, [this] { updateGroups(); });
    addAndMakeVisible (tkToggle);
    addAndMakeVisible (breathsToggle);
    addAndMakeVisible (essToggle);

    // Room tone: rellena con ruido de la propia sala lo que quita la atenuación,
    // para que el fondo no se caiga durante la respiración.
    roomLevelAtt = std::make_unique<SliderAttachment> (state, ParamIDs::roomLevel, roomTone.slider);
    roomTone.slider.onValueChange = [this] { roomTone.repaint(); };
    roomTone.slider.setTooltip ("Nivel del relleno respecto al ruido de tu sala (0 dB = el mismo nivel).");
    if (auto* param = state.getParameter (ParamIDs::roomMode))
    {
        roomModeAttachment = std::make_unique<juce::ParameterAttachment> (*param,
            [this] (float v) { roomMode.setSelected (juce::jlimit (0, 2, juce::roundToInt (v))); updateRoomStatus(); });
        roomMode.onChange = [this] (int i) { roomModeAttachment->setValueAsCompleteGesture ((float) i); };
        roomModeAttachment->sendInitialUpdate();
    }
    learn.setColour (juce::TextButton::buttonColourId, dbui::colours::card);
    learn.setColour (juce::TextButton::buttonOnColourId, dbui::colours::teal);
    learn.setColour (juce::TextButton::textColourOffId, dbui::colours::text);
    learn.setColour (juce::TextButton::textColourOnId, dbui::colours::bg);
    learn.setTooltip (juce::CharPointer_UTF8 ("Pulsa, reproduce un trozo con solo ruido de sala (sin voz) y vuelve a pulsar."));
    learn.onClick = [this]
    {
        if (processor.isLearning() || wasLearning) processor.stopLearning();
        else processor.startLearning();
    };

    // Presets de fábrica.
    for (int i = 0; i < processor.getNumPrograms(); ++i)
        presetBox.addItem (processor.getProgramName (i), i + 1);
    presetBox.setTextWhenNothingSelected ("Presets");
    presetBox.setSelectedId (processor.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this]
    {
        if (const int id = presetBox.getSelectedId(); id > 0)
            processor.setCurrentProgram (id - 1);
    };
    presetBox.setColour (juce::ComboBox::backgroundColourId, dbui::colours::card);
    presetBox.setColour (juce::ComboBox::outlineColourId, dbui::colours::border);
    presetBox.setColour (juce::ComboBox::textColourId, dbui::colours::text);
    presetBox.setColour (juce::ComboBox::arrowColourId, dbui::colours::muted);
    lnf.setColour (juce::PopupMenu::backgroundColourId, dbui::colours::header);
    lnf.setColour (juce::PopupMenu::textColourId, dbui::colours::text);
    lnf.setColour (juce::PopupMenu::highlightedBackgroundColourId, dbui::colours::amber);
    lnf.setColour (juce::PopupMenu::highlightedTextColourId, dbui::colours::bg);
    addAndMakeVisible (presetBox);
    updateRoomStatus();

    for (auto* k : { &sensitivity, &reduction, &fade, &roomTone, &essSensitivity, &essReduction, &tkSensitivity, &tkReduction })
        addAndMakeVisible (k);
    addAndMakeVisible (roomMode);
    addAndMakeVisible (learn);
    updateGroups();

    setSize (1400, 640);
    startTimerHz (20);
}

void DeBreathEditor::updateGroups()
{
    // Un grupo apagado se ve atenuado pero sigue pudiéndose ajustar.
    const float bA = breathsToggle.isOn() ? 1.0f : 0.4f, eA = essToggle.isOn() ? 1.0f : 0.4f;
    for (auto* c : std::initializer_list<juce::Component*> { &sensitivity, &reduction, &fade, &roomTone, &roomMode, &learn })
        c->setAlpha (bA);
    essSensitivity.setAlpha (eA);
    essReduction.setAlpha (eA);
    const float tA = tkToggle.isOn() ? 1.0f : 0.4f;
    tkSensitivity.setAlpha (tA);
    tkReduction.setAlpha (tA);
    repaint();
}

DeBreathEditor::~DeBreathEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void DeBreathEditor::refresh()
{
    const auto& engine = processor.getEngine();
    const unsigned written = engine.getDisplayWriteCount();

    if (firstRead || written - readCount > debreath::BreathEngine::displayRingSize)
    {
        readCount = written - juce::jmin (written, (unsigned) historySize);
        firstRead = false;
    }

    bool changed = false;
    while (readCount != written)
    {
        const auto pt = engine.getDisplayPoint (readCount++);
        inHistory[(size_t) historyPos] = pt.inputPeak;
        maskHistory[(size_t) historyPos] = pt.mask;
        essHistory[(size_t) historyPos] = pt.essMask;
        tkHistory[(size_t) historyPos] = pt.tkMask;
        historyPos = (historyPos + 1) % historySize;
        changed = true;
    }

    // Aprender: al terminar con un perfil válido, pasa a "Aprendido".
    const bool learningNow = processor.isLearning();
    if (wasLearning && ! learningNow && processor.hasLearnedProfile())
        if (auto* param = processor.getState().getParameter (ParamIDs::roomMode))
            param->setValueNotifyingHost (param->convertTo0to1 (2.0f));
    if (learningNow != wasLearning) learn.setToggleState (learningNow, juce::dontSendNotification);
    wasLearning = learningNow;
    const auto oldStatus = roomStatus;
    updateRoomStatus();
    if (roomStatus != oldStatus) repaint (roomRowArea);

    const float red = processor.getReductionDb();
    const float in = processor.getInputDb(), out = processor.getOutputDb();
    const int count = processor.getBreathCount();
    const float essDb = processor.getEssReductionDb();
    const int essCount = processor.getEssCount();
    const float tkDb = processor.getTkReductionDb();
    const int tkCount = processor.getTkCount();
    if (changed || std::abs (red - shownReductionDb) > 0.01f || count != shownCount
        || std::abs (essDb - shownEssDb) > 0.01f || essCount != shownEssCount
        || std::abs (tkDb - shownTkDb) > 0.01f || tkCount != shownTkCount)
    {
        shownTkDb = tkDb;
        shownTkCount = tkCount;
        shownEssDb = essDb;
        shownEssCount = essCount;
        shownReductionDb = red;
        shownInputDb = in;
        shownOutputDb = out;
        shownCount = count;
        repaint (graphArea);
        repaint (meterArea);
    }
}

void DeBreathEditor::paint (juce::Graphics& g)
{
    using namespace dbui;
    g.fillAll (colours::bg);

    // Cabecera.
    g.setColour (colours::header);
    g.fillRect (headerArea);
    g.setColour (colours::border);
    g.drawHorizontalLine (headerArea.getBottom() - 1, 0.0f, (float) getWidth());

    g.setColour (colours::text);
    g.setFont (sans (18.0f, true));
    const float titleW = juce::GlyphArrangement::getStringWidth (juce::Font (sans (18.0f, true)), "DeBreath");
    g.drawText ("DeBreath", headerArea.withX (20).withWidth (120), juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (mono (11.0f));
    g.drawText ("v" JucePlugin_VersionString, headerArea.withX (20 + (int) titleW + 8).withWidth (60).translated (0, 2), juce::Justification::centredLeft);

    const double fs = processor.getSampleRate() > 0.0 ? processor.getSampleRate() : 48000.0;
    const int latencyMs = juce::roundToInt (1000.0 * processor.getLatencySamples() / fs);
    g.drawText ("Lookahead " + juce::String (latencyMs) + " ms",
                listenMode.getBounds().withWidth (150).translated (-166, 0), juce::Justification::centredRight);

    paintGraph (g, graphArea.toFloat());
    paintMeter (g, meterArea.toFloat());

    // Fila de room tone.
    auto row = roomRowArea;
    g.setColour (colours::muted);
    g.setFont (sans (11.0f, true));
    g.drawText ("ROOM TONE", row.removeFromLeft (90), juce::Justification::centredLeft);

    auto pill = juce::Rectangle<int> (0, 0, 230, 28).withRightX (roomRowArea.getRight()).withCentre ({ roomRowArea.getRight() - 115, roomRowArea.getCentreY() });
    g.setColour (colours::card);
    g.fillRoundedRectangle (pill.toFloat(), 6.0f);
    g.setColour (processor.isLearning() ? colours::teal : colours::border);
    g.drawRoundedRectangle (pill.toFloat().reduced (0.5f), 6.0f, 1.0f);
    g.setColour (colours::text);
    g.setFont (mono (12.0f, true));
    g.drawText (roomStatus, pill, juce::Justification::centred);
    g.setColour (colours::muted);
    g.setFont (sans (11.0f));
    g.drawText ("Perfil de sala", pill.withWidth (100).translated (-112, 0), juce::Justification::centredRight);
}

void DeBreathEditor::updateRoomStatus()
{
    const int mode = roomMode.getSelected();
    const float lvl = processor.getRoomLevelDb();
    const auto db = [] (float v) { return juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) + juce::String (juce::roundToInt (std::abs (v))) + " dB"; };
    if (processor.isLearning())
        roomStatus = "Escuchando sala " + juce::String (juce::roundToInt (100.0f * processor.getLearnProgress())) + " %";
    else if (mode == 0)
        roomStatus = "Sin relleno";
    else if (mode == 2 && ! processor.hasLearnedProfile())
        roomStatus = juce::CharPointer_UTF8 ("Pulsa Aprender");
    else if (lvl <= -119.0f)
        roomStatus = juce::CharPointer_UTF8 ("Auto: esperando sala");
    else
        roomStatus = juce::String (mode == 2 ? "Aprendido " : "Auto ") + db (lvl);
}

void DeBreathEditor::paintGraph (juce::Graphics& g, juce::Rectangle<float> b)
{
    using namespace dbui;
    const bool listening = processor.getState().getRawParameterValue (ParamIDs::listen)->load() > 0.5f;
    const float reductionDb = processor.getState().getRawParameterValue (ParamIDs::reduction)->load();
    const float essRedDb = processor.getState().getRawParameterValue (ParamIDs::essReduction)->load();
    const float tkRedDb = processor.getState().getRawParameterValue (ParamIDs::tkReduction)->load();

    g.setColour (colours::well);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::wellLine);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

    g.saveState();
    g.reduceClipRegion (b.reduced (1.0f).toNearestInt());

    const float top = b.getY(), h = b.getHeight();
    const float midY = top + h * 0.5f;
    const float maxHalf = h * 0.40f;
    const float dx = b.getWidth() / (float) (historySize - 1);
    auto xAt = [&] (int i) { return b.getX() + dx * (float) i; };
    auto halfAt = [&] (float peak)
    {
        const float db = juce::Decibels::gainToDecibels (peak, -100.0f);
        // Curva que comprime los niveles bajos: la voz domina y el aire se ve pequeño, como en la maqueta.
        const float norm = juce::jlimit (0.0f, 1.0f, (db - graphFloorDb) / -graphFloorDb);
        return std::pow (norm, 1.6f) * maxHalf + 1.0f;
    };

    // Columnas ámbar donde hay respiración (una por racha, sin rayas).
    g.setColour (colours::amber.withAlpha (0.08f));
    for (int i = 0; i < historySize;)
    {
        if (maskHistory[(size_t) ((historyPos + i) % historySize)] <= 0.5f) { ++i; continue; }
        const int start = i;
        while (i < historySize && maskHistory[(size_t) ((historyPos + i) % historySize)] > 0.5f) ++i;
        g.fillRect (juce::Rectangle<float> (xAt (start), top + h * 0.07f, xAt (i - 1) - xAt (start) + dx, h * 0.86f));
    }

    // Línea central.
    juce::Path centre;
    centre.startNewSubPath (b.getX(), midY);
    centre.lineTo (b.getRight(), midY);
    const float dashes[] = { 4.0f, 4.0f };
    juce::Path dashed;
    juce::PathStrokeType (1.0f).createDashedStroke (dashed, centre, dashes, 2);
    g.setColour (colours::track);
    g.fillPath (dashed);

    // Envolvente de la voz (azul) y, encima, la parte detectada como respiración (ámbar).
    juce::Path voicePath, breathPath;
    for (int k = 0; k < historySize; ++k)
    {
        const float y = midY - halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]);
        if (k == 0) voicePath.startNewSubPath (xAt (k), y);
        else voicePath.lineTo (xAt (k), y);
    }
    for (int k = historySize - 1; k >= 0; --k)
        voicePath.lineTo (xAt (k), midY + halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]));
    voicePath.closeSubPath();
    g.setColour (colours::voice.withAlpha (listening ? 0.12f : 0.55f));
    g.fillPath (voicePath);

    // Respiraciones: un tramo ámbar por cada racha de puntos con máscara.
    int i = 0;
    while (i < historySize)
    {
        if (maskHistory[(size_t) ((historyPos + i) % historySize)] <= 0.02f) { ++i; continue; }
        const int start = i;
        while (i < historySize && maskHistory[(size_t) ((historyPos + i) % historySize)] > 0.02f) ++i;
        const int end = i - 1;
        juce::Path seg;
        for (int k = start; k <= end; ++k)
        {
            const float y = midY - halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]);
            if (k == start) seg.startNewSubPath (xAt (k), y);
            else seg.lineTo (xAt (k), y);
        }
        for (int k = end; k >= start; --k)
            seg.lineTo (xAt (k), midY + halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]));
        seg.closeSubPath();
        breathPath.addPath (seg);
    }
    g.setColour (colours::amber.withAlpha (0.9f));
    g.fillPath (breathPath);

    // Eses: el mismo dibujo en lila donde actúa el de-esser.
    juce::Path essPath;
    for (int i2 = 0; i2 < historySize;)
    {
        if (essHistory[(size_t) ((historyPos + i2) % historySize)] <= 0.05f) { ++i2; continue; }
        const int start = i2;
        while (i2 < historySize && essHistory[(size_t) ((historyPos + i2) % historySize)] > 0.05f) ++i2;
        const int end = i2 - 1;
        juce::Path seg;
        for (int k = start; k <= end; ++k)
        {
            const float y = midY - halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]);
            if (k == start) seg.startNewSubPath (xAt (k), y);
            else seg.lineTo (xAt (k), y);
        }
        for (int k = end; k >= start; --k)
            seg.lineTo (xAt (k), midY + halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]));
        seg.closeSubPath();
        essPath.addPath (seg);
    }
    g.setColour (colours::ess.withAlpha (0.9f));
    g.fillPath (essPath);

    // T, K, CH: en azul claro.
    juce::Path tkPath;
    for (int i3 = 0; i3 < historySize;)
    {
        if (tkHistory[(size_t) ((historyPos + i3) % historySize)] <= 0.05f) { ++i3; continue; }
        const int start = i3;
        while (i3 < historySize && tkHistory[(size_t) ((historyPos + i3) % historySize)] > 0.05f) ++i3;
        const int end = i3 - 1;
        juce::Path seg;
        for (int k = start; k <= end + 1 && k < historySize; ++k)
        {
            const float y = midY - halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]);
            if (k == start) seg.startNewSubPath (xAt (k), y);
            else seg.lineTo (xAt (k), y);
        }
        for (int k = juce::jmin (end + 1, historySize - 1); k >= start; --k)
            seg.lineTo (xAt (k), midY + halfAt (inHistory[(size_t) ((historyPos + k) % historySize)]));
        seg.closeSubPath();
        tkPath.addPath (seg);
    }
    g.setColour (colours::tk.withAlpha (0.9f));
    g.fillPath (tkPath);

    // Línea de reducción (blanca): 0 dB arriba, 4 px por dB a la altura de la maqueta.
    if (! listening)
    {
        const float zeroY = top + h * 0.12f;
        const float pxPerDb = h * 0.016f;
        juce::Path line;
        for (int k = 0; k < historySize; ++k)
        {
            const auto idx = (size_t) ((historyPos + k) % historySize);
            const float y = zeroY + juce::jmax (maskHistory[idx] * reductionDb, juce::jmax (essHistory[idx] * essRedDb, tkHistory[idx] * tkRedDb)) * pxPerDb;
            if (k == 0) line.startNewSubPath (xAt (k), y);
            else line.lineTo (xAt (k), y);
        }
        g.setColour (colours::text.withAlpha (0.85f));
        g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.restoreState();

    // Leyenda.
    auto legend = juce::Rectangle<float> (b.getX() + 14.0f, b.getY() + 10.0f, 500.0f, 14.0f);
    auto item = [&] (juce::Colour c, float swatchH, const juce::String& label)
    {
        g.setColour (c);
        g.fillRoundedRectangle (legend.getX(), legend.getCentreY() - swatchH * 0.5f, 14.0f, swatchH, 2.0f);
        g.setColour (colours::muted);
        g.setFont (sans (11.0f));
        const float w = juce::GlyphArrangement::getStringWidth (juce::Font (sans (11.0f)), label);
        g.drawText (label, legend.withX (legend.getX() + 20.0f).withWidth (w + 4.0f), juce::Justification::centredLeft);
        legend.setX (legend.getX() + 20.0f + w + 16.0f);
    };
    item (colours::voice, 8.0f, "Voz");
    item (colours::amber, 8.0f, juce::CharPointer_UTF8 ("Respiración"));
    item (colours::ess, 8.0f, juce::CharPointer_UTF8 ("Ese (solo agudos)"));
    item (colours::tk, 8.0f, juce::CharPointer_UTF8 ("T · K · CH"));
    item (colours::text, 3.0f, juce::CharPointer_UTF8 ("Reducción"));

    g.setColour (colours::dim);
    g.setFont (mono (11.0f));
    g.drawText ("0 / " + minusDb (reductionDb, 0), juce::Rectangle<float> (b.getRight() - 164.0f, b.getY() + 10.0f, 150.0f, 14.0f),
                juce::Justification::centredRight);

    if (listening)
    {
        const auto r = juce::Rectangle<float> (b.getX() + 14.0f, b.getBottom() - 24.0f, 400.0f, 14.0f);
        g.setColour (colours::amber);
        g.fillEllipse (r.getX(), r.getCentreY() - 4.0f, 8.0f, 8.0f);
        g.setFont (sans (11.0f, true));
        g.drawText ("Escuchando solo lo detectado (respiraciones, eses y t, k, ch)", r.withTrimmedLeft (14.0f), juce::Justification::centredLeft);
    }
}

void DeBreathEditor::paintMeter (juce::Graphics& g, juce::Rectangle<float> b)
{
    using namespace dbui;
    g.setColour (colours::card);
    g.fillRoundedRectangle (b, 10.0f);
    g.setColour (colours::border);
    g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, 1.0f);

    auto area = b.reduced (12.0f, 14.0f);
    g.setColour (colours::muted);
    g.setFont (sans (11.0f, true));
    g.drawText (juce::CharPointer_UTF8 ("REDUCCIÓN"), area.removeFromTop (16.0f), juce::Justification::centred);

    auto info = area.removeFromBottom (60.0f);
    auto big = area.removeFromBottom (34.0f);
    area.removeFromTop (12.0f);
    area.removeFromBottom (10.0f);

    // Escala 0 .. -24 dB.
    const float barX = area.getCentreX() - 4.0f;
    auto scale = juce::Rectangle<float> (barX - 44.0f, area.getY(), 32.0f, area.getHeight());
    g.setColour (colours::dim);
    g.setFont (mono (10.0f));
    const char* labels[] = { "0", "-6", "-12", "-18", "-24" };
    for (int k = 0; k < 5; ++k)
    {
        const float y = scale.getY() + scale.getHeight() * (float) k / 4.0f;
        juce::String l (labels[k]);
        if (k > 0) l = juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) + l.substring (1);
        g.drawText (l, juce::Rectangle<float> (scale.getX(), y - 7.0f, scale.getWidth(), 14.0f), juce::Justification::centredRight);
    }

    // Barra de reducción.
    auto bar = juce::Rectangle<float> (barX, area.getY(), 10.0f, area.getHeight());
    g.setColour (colours::well);
    g.fillRoundedRectangle (bar, 5.0f);
    const float frac = juce::jlimit (0.0f, 1.0f, shownReductionDb / 24.0f);
    if (frac > 0.001f)
    {
        g.setColour (colours::amber);
        g.fillRoundedRectangle (bar.withHeight (juce::jmax (10.0f, bar.getHeight() * frac)), 5.0f);
    }
    // Eses: barra lila fina a la izquierda.
    auto essBar = juce::Rectangle<float> (bar.getX() - 8.0f, area.getY(), 4.0f, area.getHeight());
    g.setColour (colours::well);
    g.fillRoundedRectangle (essBar, 2.0f);
    const float efrac = juce::jlimit (0.0f, 1.0f, juce::jmax (shownEssDb, shownTkDb) / 24.0f);
    if (efrac > 0.001f)
    {
        g.setColour (shownTkDb > shownEssDb ? colours::tk : colours::ess);
        g.fillRoundedRectangle (essBar.withHeight (juce::jmax (4.0f, essBar.getHeight() * efrac)), 2.0f);
    }

    // Entrada y salida.
    auto levelBar = [&] (float x, float db, juce::Colour c)
    {
        auto r = juce::Rectangle<float> (x, area.getY(), 6.0f, area.getHeight());
        g.setColour (colours::well);
        g.fillRoundedRectangle (r, 3.0f);
        const float f = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        if (f > 0.0f)
        {
            g.setColour (c);
            g.fillRoundedRectangle (r.withTop (r.getBottom() - r.getHeight() * f), 3.0f);
        }
    };
    levelBar (bar.getRight() + 14.0f, shownInputDb, colours::voice);
    levelBar (bar.getRight() + 24.0f, shownOutputDb, colours::teal);

    g.setColour (colours::amber);
    g.setFont (mono (22.0f, true));
    g.drawText (minusDb (shownReductionDb), big, juce::Justification::centred);

    g.setColour (colours::dim);
    g.setFont (sans (10.0f));
    g.drawText ("Respiraciones: " + juce::String (shownCount), info.removeFromTop (15.0f), juce::Justification::centred);
    g.drawText ("Eses: " + juce::String (shownEssCount), info.removeFromTop (15.0f), juce::Justification::centred);
    g.drawText ("T, K, CH: " + juce::String (shownTkCount), info.removeFromTop (15.0f), juce::Justification::centred);
    g.drawText ("Entrada " + (shownInputDb <= -99.0f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92\xe2\x88\x9e dB")) : minusDb (-shownInputDb)),
                info, juce::Justification::centred);
}

void DeBreathEditor::resized()
{
    auto area = getLocalBounds();
    headerArea = area.removeFromTop (56);
    listenMode.setBounds (juce::Rectangle<int> (0, 0, 236, 36).withRightX (headerArea.getRight() - 20)
                              .withY (headerArea.getCentreY() - 18));
    presetBox.setBounds (juce::Rectangle<int> (190, headerArea.getCentreY() - 15, 240, 30));

    auto content = area.reduced (20, 16);
    meterArea = content.removeFromRight (150);
    content.removeFromRight (16);

    graphArea = content.removeFromTop (250);
    content.removeFromTop (14);

    roomRowArea = content.removeFromBottom (36);
    content.removeFromBottom (14);

    // Dos grupos: Respiraciones (4 tarjetas) y Eses (2), cada uno con su interruptor encima.
    const int gap = 12, groupGap = 24;
    const int w = (content.getWidth() - gap * 5 - groupGap * 2) / 8;
    auto toggles = content.removeFromTop (30);
    content.removeFromTop (10);
    auto cards = content;
    breathGroupArea = cards.removeFromLeft (w * 4 + gap * 3);
    cards.removeFromLeft (groupGap);
    essGroupArea = cards.removeFromLeft (w * 2 + gap);
    cards.removeFromLeft (groupGap);
    tkGroupArea = cards;
    tkToggle.setBounds (toggles.withX (tkGroupArea.getX()).withWidth (tkGroupArea.getWidth()));
    tkSensitivity.setBounds (tkGroupArea.withWidth (w));
    tkReduction.setBounds (tkGroupArea.withTrimmedLeft (w + gap).withWidth (w));
    breathsToggle.setBounds (toggles.withX (breathGroupArea.getX()).withWidth (breathGroupArea.getWidth()));
    essToggle.setBounds (toggles.withX (essGroupArea.getX()).withWidth (essGroupArea.getWidth()));
    auto bcards = breathGroupArea;
    for (auto* k : { &sensitivity, &reduction, &fade, &roomTone })
    {
        k->setBounds (bcards.removeFromLeft (w));
        bcards.removeFromLeft (gap);
    }
    auto ecards = essGroupArea;
    essSensitivity.setBounds (ecards.removeFromLeft (w));
    ecards.removeFromLeft (gap);
    essReduction.setBounds (ecards.removeFromLeft (w));

    auto row = roomRowArea;
    row.removeFromLeft (96);
    roomMode.setBounds (row.removeFromLeft (230).withSizeKeepingCentre (230, 36));
    row.removeFromLeft (12);
    learn.setBounds (row.removeFromLeft (92).withSizeKeepingCentre (92, 30));
}
