#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "shared/MicTypes.h"
#include "dsp/Adapt.h"
#include "dsp/Pair.h"
#include "shared/Lang.h"
#include <bitset>

inline juce::String u (const char* t) { return juce::String (juce::CharPointer_UTF8 (t)); }

namespace ParamIDs
{
    inline constexpr auto phase = "phase", resolution = "resolution", character = "character", drive = "drive", scale = "scale", output = "output",
                          balance = "balance", autoGain = "autoGain", invert = "invert", qLink = "qLink", bypass = "bypass";
    // Por banda, en el orden de BandField
    inline constexpr const char* bandKeys[] = { "On", "Shape", "Hz", "Gain", "Q", "Slope", "Place", "Dyn", "Range", "Thresh", "Attack", "Release",
                                                "Relative", "Below", "React", "Ext", "Free", "ScLow", "ScHigh", "Density" };
    inline juce::String band (int i, int field) { return "b" + juce::String (i + 1) + bandKeys[field]; }
}
enum BandField { fOn, fShape, fHz, fGain, fQ, fSlope, fPlace, fDyn, fRange, fThresh, fAttack, fRelease, fRelative, fBelow, fReact, fExt, fFree, fScLow, fScHigh, fDensity, kFields };

// Frecuencias de la gráfica y del analizador
constexpr double kMinHz = 16, kMaxHz = 24000;
constexpr int kPoints = 360;
inline double pointHz (double i) { return kMinHz * std::pow (kMaxHz / kMinHz, i / (kPoints - 1)); }

juce::String hzText (double);
juce::String noteName (double hz); // "A4 +12"
double parseHz (const juce::String&); // "2k", "440", "A4", "C#2+13"

struct Spectrum
{
    std::array<float, kPoints> now, peak; std::array<double, kPoints> power {}; double seconds = 0; // potencia media acumulada
    Spectrum() { now.fill (-120); peak.fill (-120); }
};

// Lo que suena en una pista, para que otro Matiz del mismo proyecto lo escuche sin depender de la
// cadena lateral de Logic. Escribe un solo hilo (el de audio de su pista) y pueden leer varios.
struct Tap
{
    static constexpr int size = 1 << 16;
    std::vector<std::atomic<float>> data = std::vector<std::atomic<float>> ((size_t) size); std::atomic<juce::int64> head { 0 };
    void put (juce::int64 at, float v) noexcept { data[(size_t) (at & (size - 1))].store (v, std::memory_order_relaxed); }
    float get (juce::int64 at) const noexcept { return data[(size_t) (at & (size - 1))].load (std::memory_order_relaxed); }
};

class MatizProcessor : public juce::AudioProcessor, private juce::Timer, private juce::AudioProcessorListener
{
public:
    MatizProcessor();
    ~MatizProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { engine.clear(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter (ParamIDs::bypass); }
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }
    void updateTrackProperties (const TrackProperties& p) override { const juce::ScopedLock l (nameLock); trackName = p.name.value_or (juce::String()); }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Presets del usuario: ~/Library/Application Support/Matiz/Presets
    static juce::File getUserPresetFolder();
    static juce::Array<juce::File> getUserPresets();
    bool saveUserPreset (const juce::String& name);
    bool loadUserPreset (const juce::File&);
    int  getPresetVersion() const noexcept { return presetVersion.load(); }

    int  getSlot() const noexcept { return slot; }
    void switchSlot();
    void copyToOtherSlot() { otherSlot = snapshot(); otherAdapted = adapted; otherRoomed = roomed; otherPaired = paired; }
    void undo(); void redo();
    bool canUndo() const noexcept { return historyPos > 0; }
    bool canRedo() const noexcept { return historyPos + 1 < (int) history.size(); }

    // Parámetros y bandas
    void setParam (const juce::String& id, float value);
    float getParam (const juce::String& id) const { return state.getRawParameterValue (id)->load(); }
    void setBand (int b, BandField f, float v) { setParam (ParamIDs::band (b, f), v); }
    float getBand (int b, BandField f) const { return raw.band[(size_t) b][f]->load (std::memory_order_relaxed); }
    matiz::Band readBand (int) const;
    void writeBand (int, const matiz::Band&);
    int  addBand (const matiz::Band&); // -1 si están las 24 en uso
    void clearBands();
    juce::String bandsToText (const juce::Array<int>&) const;
    juce::Array<int> bandsFromText (const juce::String&);
    matiz::Settings currentSettings() const;
    juce::AudioProcessorValueTreeState& getState() { return state; }
    const matiz::Engine& getEngine() const { return engine; }
    std::atomic<int> soloBand { -1 }; std::atomic<bool> soloDelta { false };

    // Ayudas (hilo de mensajes)
    matiz::Unmasker unmasker; bool unmaskDone = false;
    void searchAgain() { unmasker.restart(); unmaskDone = roomReset = false; }
    int  applyProposals (const std::vector<matiz::Proposal>&);
    // Adaptar: EQ propuesta para lo que suena en esta pista
    matiz::Adapter adapter;
    void setKind (bool star, const matiz::Instrument* k) { if (star) unmasker.star = k; else unmasker.own = adapter.kind = k; } // qué suena en esta pista y en la que debe destacar
    int micIndex = -1; void setMic (int i); // con qué micro se grabó, en mics::all(); -1: sin indicar
    void adapt (bool fromScratch);
    int  applyAdvice (const std::vector<matiz::Advice>&);
    // Restablecer: quita solo lo que puso Adaptar y no toca las demás bandas. Lo mismo con Hacer hueco.
    bool canResetAdvice() const { return anyPlaced (adapted); } int resetAdvice() { return removePlaced (adapted); }
    bool canResetRoom() const { return anyPlaced (roomed); } int resetRoom();
    // Complementar: esta pista y la otra se reparten los medios. La otra mitad la pone el Matiz de la otra pista:
    // si está a la vista se cambia a la vez; si no, se le deja preparada en un archivo y la ofrece al pulsar allí Complementar.
    enum class PairState { waiting, copy, listening, ready };
    matiz::PairData pair; bool pairOffered = false; juce::String pairFrom; // los datos vienen de la otra pista, y de cuál
    PairState updatePair(); double pairProgress() const; // mide en cuanto ha oído bastante
    void listenPair(); void setPairMate (MatizProcessor*); MatizProcessor* pairMate() const; // nullptr: la que llega por la cadena lateral
    void setLead (int zone, matiz::Lead l) { pair.zone[(size_t) zone].lead = l; pairTouched = true; if (canResetPair()) applyPair(); }
    void setPairAmount (int a) { pair.amount = a; if (canResetPair()) applyPair(); } // ya aplicado: se oye al momento
    int  applyPair(); bool canResetPair() const { return anyPlaced (paired); } int resetPair();
    bool checkPairOffer (bool take); bool pairPending() const; // ¿hay una mitad para esta pista? ¿la que dejó esta sigue sin recoger?
    int  fitThresholds(); // lleva los umbrales relativos a esta pista; cuántos, o -1 si aún no ha oído bastante
    static const mics::MicType* micPreset (int); juce::String getProgramGroup (int) const; juce::String getProgramTip (int) const;
    bool sidechainOn() const noexcept { return scBus.load(); }
    Spectrum input, post, side; bool frozen = false; float speed = 0.5f;
    enum class Reference { sidechain, file, track };
    static std::array<float, matiz::kGrid> average (const Spectrum&);
    static bool averageFile (const juce::File&, std::array<float, matiz::kGrid>&);
    int  matchTo (const std::array<float, matiz::kGrid>& reference, int bands); // cuántas bandas ha puesto, -1 si aún no ha oído bastante
    void tick() { timerCallback(); }

    // Escuchar directamente a otra pista con Matiz, en vez de la cadena lateral de Logic (hilo de mensajes)
    void linkTo (MatizProcessor*); // nullptr: vuelve a la cadena lateral
    bool isLinked() const noexcept { return linkName.isNotEmpty(); } juce::String linkedTrack() const { return linkName; }
    bool sideSilent() const noexcept { return silentFor > 3; } // esta pista suena y por la otra no llega nada

    // Otras instancias de Matiz en el proyecto
    static juce::Array<MatizProcessor*> others (const MatizProcessor*);
    juce::String displayName() const;
    struct Watcher { virtual ~Watcher() = default; virtual void processorGoing (MatizProcessor*) = 0; };
    static juce::ListenerList<Watcher>& watchers();
    int viewW = 0, viewH = 0; bool viewSet = false; juce::NamedValueSet viewOptions; // se guardan con el proyecto

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void timerCallback() override;
    void updateLatency();
    void pullAnalyser();
    void measure (Spectrum&, const std::vector<float>& ring, double seconds);
    void remember();
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const juce::AudioProcessorListener::ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int) override { ++gestures; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { --gestures; edited = true; }
    using Snapshot = std::vector<float>;
    Snapshot snapshot() const;
    void applySnapshot (const Snapshot&);

    juce::AudioProcessorValueTreeState state;
    matiz::Engine engine;
    std::atomic<bool> prepared { false }, scBus { false };
    std::atomic<int> livePhase { 0 }, liveRes { 1 };
    int currentProgram = 0, slot = 0, number = 0;
    // Qué bandas puso Adaptar y cuáles Hacer hueco, en este juego y en el otro
    using Marks = std::bitset<matiz::kBands>; Marks adapted, otherAdapted, roomed, otherRoomed, paired, otherPaired; bool roomReset = false;
    juce::String uid { juce::Uuid().toString() }, mateId; bool pairTouched = false, mateChosen = false; std::vector<matiz::Band> pairAssumed; static juce::File pairFile(); void placePair(); void receivePair (const matiz::PairData&, const MatizProcessor&); const Spectrum* pairSource() const; MatizProcessor* findMate() const;
    bool isPlaced (const Marks&, int) const; bool anyPlaced (const Marks&) const; int removePlaced (const Marks&);
    Snapshot otherSlot; std::vector<Snapshot> history; int historyPos = -1;
    std::atomic<int> gestures { 0 }; std::atomic<bool> edited { false };
    std::atomic<int> presetVersion { 0 };
    std::vector<juce::RangedAudioParameter*> soundParams;
    struct Raw { std::array<std::array<std::atomic<float>*, kFields>, matiz::kBands> band; std::atomic<float>*phase, *resolution, *character, *drive, *scale, *output, *balance, *autoGain, *invert, *qLink, *bypass; } raw {};

    // Audio -> analizador: entrada, salida y cadena lateral, en mono
    juce::AbstractFifo fifo { 1 << 16 }; std::vector<float> fifoData; std::array<std::vector<float>, 3> scratch, ring;
    std::vector<float> monoIn; int fftSize = 4096; matiz::RealFft fft; std::vector<float> win, fr, fi, ft; double rate = 48000, unmaskRate = 0;
    std::atomic<bool> fresh { false };
    juce::String trackName; juce::CriticalSection nameLock;
    const std::shared_ptr<Tap> tap = std::make_shared<Tap>(); std::shared_ptr<Tap> heard; juce::SpinLock heardLock; juce::int64 readAt = -1; std::vector<float> linkIn;
    juce::String linkName; MatizProcessor* linked = nullptr; double silentFor = 0; void keepLink(); void listenTo (MatizProcessor*);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MatizProcessor)
};
