// VOCODER: el de DAWAAAH! como modulo de VCV Rack. La voz entra por cable, las notas por V/OCT y GATE (hasta 8).
#include "Look.h"
#include "AudioTools.h"
#include "Common.h"
#include <atomic>
using namespace gbastudio;
using look::hex;

static const char* const kSourceNames[kVocSources] = { "LFO 1", "LFO 2", "LFO 3", "LFO 4", "ENV (voice level)", "CV 1", "CV 2", "CV 3", "CV 4" };
static const unsigned kSourceColours[kVocSources] = { 0x1fc777, 0x3de8ff, 0xffb03a, 0xb98cff, 0xe6eeff, 0xff7aa8, 0xe8f26c, 0xff8a4c, 0x6c9cff };

struct VocoderModule : Module
{
    // Los primeros, los mandos del motor en su orden (VocParam).
    enum ParamId { BANDS = kNumVocParams, MONO, TYPE1, TYPE2, SHAPE1, SYNC1 = SHAPE1 + 4, RETRIG1 = SYNC1 + 4, ENV_ATTACK = RETRIG1 + 4, ENV_RELEASE, ENV_GAIN, NUM_PARAMS };
    enum InputId { L_IN, R_IN, VOCT_IN, GATE_IN, VEL_IN, CLOCK_IN, RESET_IN, CV1_IN, NUM_INPUTS = CV1_IN + kVocCvs };
    enum OutputId { L_OUT, R_OUT, LFO1_OUT, ENV_OUT = LFO1_OUT + kVocLfos, NUM_OUTPUTS };
    static constexpr int kBlock = 32;
    VocoderDsp dsp;
    VocoderTool tool;
    waaah::BeatClock clock;
    std::atomic<int> pulsesPerBeat { 1 };
    dsp::SchmittTrigger clockTrig, gates[16];
    bool clockTick = false, resetTick = false;
    dsp::SchmittTrigger resetTrig;
    // Lo que cada fuente mueve en cada mando (-1..1).
    std::atomic<float> amounts[kNumVocParams][kVocSources] {};
    std::atomic<unsigned> changed { 1 };
    unsigned seen = 0;
    // Las notas: la de cada canal (-1, ninguna).
    int playing[16];
    float bend[16] {};
    float inL[kBlock] {}, inR[kBlock] {}, outL[kBlock] {}, outR[kBlock] {};
    int pos = 0;
    // Para la pantalla.
    std::atomic<float> bands[VocoderDsp::kMaxBands] {}, nowValue[kNumVocParams] {};
    std::atomic<int> bandCount { 0 }, held { 0 };

    struct VocQuantity : ParamQuantity
    {
        std::string getDisplayValueString() override
        {
            const float v = getValue();
            auto hz = [] (float f) { return f < 1000.f ? string::f ("%.0f Hz", f) : string::f ("%.2g kHz", f / 1000.f); };
            switch (paramId)
            {
                case kVoO1Pitch: case kVoO2Pitch: return string::f ("%+d semitones", (int) vocmap::semis (v));
                case kVoO1Fine: case kVoO2Fine: return string::f ("%+.0f cents", vocmap::cents (v));
                case kVoO1Formant: case kVoO2Formant: return string::f ("%+.1f semitones", vocmap::formant (v));
                case kVoO1Bright: case kVoO2Bright: return hz (vocmap::brightHz (v));
                case kVoO1Cut: case kVoO2Cut: return hz (vocmap::cutHz (v));
                case kVoAttack: return string::f ("%.1f ms", vocmap::attackMs (v));
                case kVoRelease: return string::f ("%.0f ms", vocmap::releaseMs (v));
                case kVoGlide: return vocmap::glideMs (v) <= 0.f ? std::string ("Off") : string::f ("%.0f ms", vocmap::glideMs (v));
                case kVoSub: case kVoLow: case kVoMid: case kVoHiMid: case kVoHigh: case kVoAir: return string::f ("%+.1f dB", vocmap::zoneDb (v));
                case kVoGain: return string::f ("%+.1f dB", vocmap::gainDb (v));
                case kVoHighPass: return hz (vocmap::highPassHz (v));
                case kVoLowPass: return hz (vocmap::lowPassHz (v));
                case kVoPan: return string::f ("%+.0f %%", (v - 0.5f) * 200.f);
                case kVoBalance: return v < 0.02f ? std::string ("Synth only") : v > 0.98f ? std::string ("Voice only") : string::f ("%.0f %% synth", (1.f - v) * 100.f);
                case kVoLfo1Rate: case kVoLfo2Rate: case kVoLfo3Rate: case kVoLfo4Rate:
                    if (module && module->params[SYNC1 + paramId - kVoLfo1Rate].getValue() > 0.5f)
                        return string::f ("%g beats", vocmap::lfoBeats (v));
                    return string::f ("%.3g Hz", vocmap::lfoHz (v));
                default: return string::f ("%.0f %%", v * 100.f);
            }
        }
        void setDisplayValueString (std::string s) override // (escrito a mano: en %, de todo su recorrido)
        {
            setValue (std::atof (s.c_str()) / 100.f);
        }
    };

    VocoderModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, 0);
        const auto& info = vocParamInfo();
        for (int i = 0; i < kNumVocParams; ++i)
            configParam<VocQuantity> (i, 0.f, 1.f, info[(size_t) i].def, info[(size_t) i].name);
        configSwitch (BANDS, 0.f, 2.f, 1.f, "Bands", { "16", "24", "32" });
        configSwitch (MONO, 0.f, 1.f, 0.f, "Notes", { "POLY", "MONO" });
        std::vector<std::string> waves;
        for (int i = 0; i < kVocWaves; ++i)
            waves.push_back (vocWaveName (i));
        configSwitch (TYPE1, 0.f, kVocWaves - 1, 0.f, "Osc 1 waveform", waves);
        configSwitch (TYPE2, 0.f, kVocWaves - 1, 2.f, "Osc 2 waveform", waves);
        for (int i = 0; i < kVocLfos; ++i)
        {
            configSwitch (SHAPE1 + i, 0.f, 6.f, 0.f, string::f ("LFO %d shape", i + 1), { "SINE", "TRIANGLE", "SAW +", "SAW -", "SQUARE", "S&H", "RANDOM" });
            configSwitch (SYNC1 + i, 0.f, 1.f, 0.f, string::f ("LFO %d tempo sync", i + 1), { "Off", "On" });
            configSwitch (RETRIG1 + i, 0.f, 1.f, 0.f, string::f ("LFO %d: restart on every note", i + 1), { "Off", "On" });
            configOutput (LFO1_OUT + i, string::f ("LFO %d (±5 V)", i + 1));
            configInput (CV1_IN + i, string::f ("CV %d (right-click a knob to choose what it moves)", i + 1));
        }
        configParam (ENV_ATTACK, 0.f, 1.f, 0.1f, "Envelope follower attack", " ms", 100.f, 0.5f);
        configParam (ENV_RELEASE, 0.f, 1.f, 0.3f, "Envelope follower release", " ms", 100.f, 10.f);
        configParam (ENV_GAIN, 0.f, 1.f, 0.5f, "Envelope follower sensitivity", " %", 0.f, 100.f);
        configInput (L_IN, "Voice, left (mono if R is unpatched)");
        configInput (R_IN, "Voice, right");
        configInput (VOCT_IN, "Notes: V/OCT (up to 8 at once)");
        configInput (GATE_IN, "Notes: gate (if unpatched, notes always play)");
        configInput (VEL_IN, "Notes: velocity (0-10 V)");
        configInput (CLOCK_IN, "Clock, for synced LFOs");
        configInput (RESET_IN, "Clock reset");
        configOutput (L_OUT, "Left");
        configOutput (R_OUT, "Right");
        configOutput (ENV_OUT, "Voice envelope (0-10 V)");
        configBypass (L_IN, L_OUT);
        configBypass (R_IN, R_OUT);
        tool.mods.reserve (kNumVocParams * kVocSources);
        prepare (48000.0);
    }
    void prepare (double sr)
    {
        dsp.prepare (sr, kBlock);
        std::fill (playing, playing + 16, -1);
        for (auto& g : gates)
            g.reset();
    }
    void onSampleRateChange (const SampleRateChangeEvent& e) override { prepare (e.sampleRate); }
    void onReset (const ResetEvent& e) override
    {
        Module::onReset (e);
        for (auto& row : amounts)
            for (auto& a : row)
                a = 0.f;
        pulsesPerBeat = 1;
        ++changed;
        prepare (APP->engine->getSampleRate());
    }
    void process (const ProcessArgs& args) override
    {
        inL[pos] = inputs[L_IN].getVoltageSum() * 0.2f;
        inR[pos] = inputs[R_IN].isConnected() ? inputs[R_IN].getVoltageSum() * 0.2f : inL[pos];
        outputs[L_OUT].setVoltage (outL[pos] * 5.f);
        outputs[R_OUT].setVoltage (outR[pos] * 5.f);
        const bool tick = clockTrig.process (inputs[CLOCK_IN].getVoltage(), 0.1f, 1.f), reset = resetTrig.process (inputs[RESET_IN].getVoltage(), 0.1f, 1.f);
        clock.process (args.sampleTime, inputs[CLOCK_IN].isConnected(), tick, reset, true, pulsesPerBeat);
        if (++pos >= kBlock)
        {
            pos = 0;
            block();
        }
    }
    void block()
    {
        tool.bands = 16 + 8 * (int) std::round (params[BANDS].getValue());
        tool.mono = params[MONO].getValue() > 0.5f;
        for (int o = 0; o < 2; ++o)
            tool.oscType[(size_t) o] = (int) std::round (params[TYPE1 + o].getValue());
        for (int i = 0; i < kVocLfos; ++i)
        {
            tool.lfo[(size_t) i] = { (int) std::round (params[SHAPE1 + i].getValue()), params[SYNC1 + i].getValue() > 0.5f, params[RETRIG1 + i].getValue() > 0.5f };
            tool.cv[(size_t) i] = clamp (inputs[CV1_IN + i].getVoltage() * 0.1f, -1.f, 1.f);
        }
        tool.envAttack = params[ENV_ATTACK].getValue();
        tool.envRelease = params[ENV_RELEASE].getValue();
        tool.envGain = params[ENV_GAIN].getValue();
        if (const unsigned c = changed.load (std::memory_order_acquire); c != seen)
        {
            seen = c;
            tool.mods.clear();
            for (int p = 0; p < kNumVocParams; ++p)
                for (int s = 0; s < kVocSources; ++s)
                    if (const float a = amounts[p][s].load (std::memory_order_relaxed); a != 0.f)
                        tool.mods.push_back ({ s, p, a });
        }
        float p[kNumVocParams];
        for (int i = 0; i < kNumVocParams; ++i)
            p[i] = params[i].getValue();

        // Las notas que empiezan, cambian de tono o acaban.
        VocoderDsp::Note notes[64];
        int count = 0;
        const bool gated = inputs[GATE_IN].isConnected(), pitched = inputs[VOCT_IN].isConnected();
        const int channels = std::max (gated ? inputs[GATE_IN].getChannels() : 1, inputs[VOCT_IN].getChannels());
        for (int c = 0; c < 16; ++c)
        {
            if (gated)
                gates[c].process (c < channels ? inputs[GATE_IN].getPolyVoltage (c) : 0.f, 0.1f, 1.f);
            const bool down = c < channels && (! gated || gates[c].isHigh());
            const float note = pitched ? 60.f + inputs[VOCT_IN].getPolyVoltage (c) * 12.f : 48.f; // (sin cable: un DO grave)
            int& now = playing[c];
            if (now >= 0 && (! down || std::abs (note - now) > 0.75f))
            {
                bool shared = false; // (otro canal con la misma nota: sigue)
                for (int o = 0; o < 16; ++o)
                    shared |= o != c && playing[o] == now;
                if (! shared)
                    notes[count++] = { 0, now, 0.f };
                now = -1;
            }
            if (! down)
                continue;
            if (now < 0)
            {
                now = clamp ((int) std::round (note), 0, 127);
                bend[c] = 0.f;
                const float velocity = inputs[VEL_IN].isConnected() ? clamp (inputs[VEL_IN].getPolyVoltage (c) * 0.1f, 0.05f, 1.f) : 0.8f;
                notes[count++] = { 0, now, clamp (note - now, -1.f, 1.f), true };
                notes[count++] = { 0, now, velocity };
                bend[c] = note - now;
            }
            else if (std::abs (note - now - bend[c]) > 0.002f) // (la nota se mueve un poco: vibrato, afinacion)
            {
                bend[c] = note - now;
                notes[count++] = { 0, now, bend[c], true };
            }
        }
        // MONO con un solo canal: la nota nueva, antes de soltar la de antes (asi se desliza, con GLIDE).
        if (tool.mono)
            std::stable_sort (notes, notes + count, [] (const VocoderDsp::Note& a, const VocoderDsp::Note& b) { return (a.velocity == 0.f && ! a.bend) < (b.velocity == 0.f && ! b.bend); });

        for (int i = 0; i < kBlock; ++i)
        {
            outL[i] = std::isfinite (inL[i]) ? clamp (inL[i], -4.f, 4.f) : 0.f;
            outR[i] = std::isfinite (inR[i]) ? clamp (inR[i], -4.f, 4.f) : 0.f;
        }
        const bool clocked = inputs[CLOCK_IN].isConnected();
        dsp.process (outL, outR, kBlock, tool, p, clocked ? 60.0 / clock.beatSeconds (pulsesPerBeat) : 120.0, clock.to, clocked, notes, count);
        for (int i = 0; i < kVocLfos; ++i)
            outputs[LFO1_OUT + i].setVoltage (dsp.lfoNow (i) * 5.f);
        outputs[ENV_OUT].setVoltage (dsp.envNow() * 10.f);
        if (++shown >= 16)
        {
            shown = 0;
            for (int b = 0; b < dsp.bandCount(); ++b)
                bands[b].store (dsp.bandNow (b), std::memory_order_relaxed);
            for (int i = 0; i < kNumVocParams; ++i)
                nowValue[i].store (dsp.modulated (i), std::memory_order_relaxed);
            bandCount.store (dsp.bandCount(), std::memory_order_relaxed);
            held.store (dsp.heldVoices(), std::memory_order_relaxed);
        }
    }
    int shown = 0;

    json_t* dataToJson() override
    {
        json_t* root = json_object();
        json_object_set_new (root, "pulsesPerBeat", json_integer (pulsesPerBeat));
        json_t* mods = json_array();
        for (int p = 0; p < kNumVocParams; ++p)
            for (int s = 0; s < kVocSources; ++s)
                if (const float a = amounts[p][s]; a != 0.f)
                {
                    json_t* j = json_object();
                    json_object_set_new (j, "param", json_string (vocParamInfo()[(size_t) p].id));
                    json_object_set_new (j, "source", json_integer (s));
                    json_object_set_new (j, "amount", json_real (a));
                    json_array_append_new (mods, j);
                }
        json_object_set_new (root, "mods", mods);
        return root;
    }
    void dataFromJson (json_t* root) override
    {
        if (json_t* v = json_object_get (root, "pulsesPerBeat"))
            pulsesPerBeat = clamp ((int) json_integer_value (v), 1, 96);
        for (auto& row : amounts)
            for (auto& a : row)
                a = 0.f;
        size_t i;
        json_t* j;
        json_array_foreach (json_object_get (root, "mods"), i, j)
        {
            const char* id = json_string_value (json_object_get (j, "param"));
            const int s = (int) json_integer_value (json_object_get (j, "source"));
            for (int p = 0; id && p < kNumVocParams; ++p)
                if (std::string (id) == vocParamInfo()[(size_t) p].id && s >= 0 && s < kVocSources)
                    amounts[p][s] = clamp ((float) json_number_value (json_object_get (j, "amount")), -1.f, 1.f);
        }
        ++changed;
    }
};

// Cuanto mueve una fuente a un mando: la barra del menu.
struct AmountQuantity : Quantity
{
    VocoderModule* m;
    int param, source;
    AmountQuantity (VocoderModule* mod, int p, int s) : m (mod), param (p), source (s) {}
    void setValue (float v) override { m->amounts[param][source] = std::abs (v) < 0.005f ? 0.f : clamp (v, -1.f, 1.f); ++m->changed; }
    float getValue() override { return m->amounts[param][source]; }
    float getMinValue() override { return -1.f; }
    float getMaxValue() override { return 1.f; }
    float getDefaultValue() override { return 0.f; }
    float getDisplayValue() override { return getValue() * 100.f; }
    void setDisplayValue (float v) override { setValue (v / 100.f); }
    int getDisplayPrecision() override { return 3; }
    std::string getLabel() override { return kSourceNames[source]; }
    std::string getUnit() override { return " %"; }
};
struct AmountSlider : ui::Slider
{
    AmountSlider (VocoderModule* m, int p, int s) { quantity = new AmountQuantity (m, p, s); box.size.x = 200.f; }
    ~AmountSlider() override { delete quantity; }
};
// Un mando del vocoder: lo que lo mueve, en su menu; y en el aro, un punto de su color donde va ahora.
struct VocKnob : look::Knob
{
    void appendContextMenu (Menu* menu) override
    {
        auto* m = dynamic_cast<VocoderModule*> (module);
        if (! m)
            return;
        menu->addChild (new MenuSeparator);
        menu->addChild (createMenuLabel ("Modulation of this knob"));
        for (int s = 0; s < kVocSources; ++s)
            menu->addChild (new AmountSlider (m, paramId, s));
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        auto* m = dynamic_cast<VocoderModule*> (module);
        if (layer == 1 && m)
        {
            int source = -1;
            float most = 0.f;
            for (int s = 0; s < kVocSources; ++s)
                if (const float a = std::abs (m->amounts[paramId][s].load (std::memory_order_relaxed)); a > most) { most = a; source = s; }
            if (source >= 0)
            {
                const float a = math::rescale (m->nowValue[paramId].load (std::memory_order_relaxed), 0.f, 1.f, minAngle, maxAngle);
                nvgBeginPath (args.vg);
                nvgCircle (args.vg, box.size.x / 2 + 11.2f * std::sin (a), box.size.y / 2 - 11.2f * std::cos (a), 2.6f);
                nvgFillColor (args.vg, hex (kSourceColours[source]));
                nvgFill (args.vg);
            }
        }
        Knob::drawLayer (args, layer);
    }
};

// La pantalla: las bandas de la voz, por zonas.
struct VocoderScreen : TransparentWidget
{
    VocoderModule* m = nullptr;
    float level[VocoderDsp::kMaxBands] {};
    void draw (const DrawArgs& args) override { look::fill (args.vg, box.zeroPos(), hex (0x020805), 4.f); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const int n = m && m->bandCount.load() > 0 ? m->bandCount.load() : 24;
        const float w = (box.size.x - 12.f) / n, dt = (float) APP->window->getLastFrameDuration();
        look::frame (vg, box.zeroPos(), hex (look::dim), 1.f, 4.f);
        for (int b = 0; b < n; ++b)
        {
            const float v = m ? m->bands[b].load (std::memory_order_relaxed) : 0.25f + 0.6f * std::pow (std::sin (b * 0.55f + 0.6f), 2.f) * (1.f - b / 34.f);
            level[b] = std::max (v, level[b] - dt * 2.5f);
            const int cells = 10, lit = (int) std::round (std::sqrt (level[b]) * cells);
            for (int k = 0; k < cells; ++k)
            {
                const float h = (box.size.y - 10.f) / cells;
                look::fill (vg, math::Rect (6 + b * w + 0.8f, box.size.y - 5.f - (k + 1) * h + 0.8f, w - 1.6f, h - 1.6f),
                            k < lit ? hex (k >= 9 ? look::red : k >= 7 ? look::amber : look::band) : hex (look::band, 0.1f), 1.f);
            }
        }
        if (m && m->held.load() == 0)
            look::txt (vg, box.size.x / 2, box.size.y / 2, "WAITING FOR A NOTE", 16, hex (look::text));
    }
};

struct VocoderWidget : look::Panel
{
    VocoderWidget (VocoderModule* module)
    {
        using M = VocoderModule;
        setup (module, "Vocoder", "VOCODER");
        place (new VocoderScreen, math::Rect (10, 27, 408, 50))->m = module;
        param<look::Buttons> (math::Rect (424, 27, 106, 23), M::BANDS)->names = { "16", "24", "32" };
        param<look::Buttons> (math::Rect (424, 54, 106, 23), M::MONO)->names = { "POLY", "MONO" };
        auto row = [&] (float x0, float y, int first, std::initializer_list<const char*> names, float step = 32.f) {
            int i = 0;
            for (auto* n : names)
            {
                knob<VocKnob> (x0 + i * step, y + 33, first + i, n, 10.5f);
                ++i;
            }
        };
        auto title = [&] (float x, float y, const std::string& s) { label (x, y + 5, s, 14, -1, look::band); };
        const std::initializer_list<const char*> osc = { "LEVEL", "PITCH", "FINE", "FORM", "SHAPE", "BRIGHT", "CUTOFF", "RESO" };
        for (int o = 0; o < 2; ++o)
        {
            const float y = 82.f + o * 54.f;
            title (10, y, string::f ("OSC %d", o + 1));
            auto* type = param<look::Choice> (math::Rect (48, y - 1, 84, 12), M::TYPE1 + o);
            type->shown = vocWaveName (o == 0 ? 0 : 2);
            type->size = 12;
            row (24, y, o == 0 ? kVoO1Level : kVoO2Level, osc);
        }
        title (276, 82, "VOICE");
        row (290, 82, kVoBalance, { "BLEND", "SIBIL", "CONS", "VOWEL", "ATTACK", "RELEASE", "BREATH" });
        knob<VocKnob> (290 + 7 * 32, 115, kVoGlide, "GLIDE", 10.5f);
        title (276, 136, "EQ");
        row (290, 136, kVoSub, { "SUB", "LOW", "MID", "HI-MID", "HIGH", "AIR" });
        title (10, 190, "OUTPUT");
        row (24, 190, kVoHighPass, { "LO CUT", "HI CUT", "PAN", "GAIN" });
        title (154, 190, "ENV");
        for (int i = 0; i < 3; ++i)
        {
            static const char* const names[] = { "ATTACK", "RELEASE", "SENS" };
            knob (168.f + i * 32.f, 223, M::ENV_ATTACK + i, names[i], 10.5f);
        }
        for (int i = 0; i < kVocLfos; ++i)
        {
            const float x = 276.f + i * 64.5f;
            title (x, 190, string::f ("LFO %d", i + 1));
            knob<VocKnob> (x + 14, 223, kVoLfo1Rate + i, "RATE", 10.5f);
            auto* shape = param<look::Choice> (math::Rect (x, 239, 61, 13), M::SHAPE1 + i);
            shape->shown = "SINE";
            shape->size = 12;
            auto* sync = param<look::Buttons> (math::Rect (x + 30, 206, 32, 15), M::SYNC1 + i);
            sync->names = { "TEMPO" };
            sync->size = 11;
            auto* retrig = param<look::Buttons> (math::Rect (x + 30, 222, 32, 15), M::RETRIG1 + i);
            retrig->names = { "NOTE" };
            retrig->size = 11;
        }
        const char* const ins[] = { "VOICE L", "VOICE R", "V/OCT", "GATE", "VEL", "CLOCK", "RESET", "CV 1", "CV 2", "CV 3", "CV 4" };
        for (int i = 0; i < M::NUM_INPUTS; ++i)
            in (32.f + i * 47.6f, 288, i, ins[i], 12.5f);
        labels->boxes.push_back (math::Rect (10, 311, 520, 58));
        const char* const outs[] = { "OUT L", "OUT R", "LFO 1 OUT", "LFO 2 OUT", "LFO 3 OUT", "LFO 4 OUT", "ENV OUT" };
        for (int i = 0; i < M::NUM_OUTPUTS; ++i)
            out (48.f + i * 74.f, 348, i, outs[i], 13);
    }
    void appendContextMenu (Menu* menu) override
    {
        auto* m = getModule<VocoderModule>();
        if (! m)
            return;
        menu->addChild (new MenuSeparator);
        menu->addChild (createSubmenuItem ("Clock: pulses per beat (quarter note)", std::to_string (m->pulsesPerBeat), [=] (Menu* sub) {
            for (int n : { 1, 2, 4, 8, 12, 24, 48 })
                sub->addChild (createCheckMenuItem (std::to_string (n), "", [=] { return m->pulsesPerBeat == n; }, [=] { m->pulsesPerBeat = n; }));
        }));
        menu->addChild (createMenuItem ("Clear all modulation", "", [=] {
            for (auto& r : m->amounts)
                for (auto& a : r)
                    a = 0.f;
            ++m->changed;
        }));
    }
};
Model* modelVocoder = createModel<VocoderModule, VocoderWidget> ("Vocoder");
