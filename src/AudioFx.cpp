// COMB y AUTOTUNE de DAWAAAH! como modulos de VCV Rack. (5 V = el tope de una pista.)
#include "Look.h"
#include "AudioTools.h"
#include <atomic>
using namespace gbastudio;
using look::hex;

static std::string noteLabel (int n) { return std::string (kRadarKeyNames[((n % 12) + 12) % 12]) + std::to_string (n / 12 - 1); }
// Las dos entradas de audio (sola la izquierda, vale para las dos). Los cables polifonicos, sumados.
static void readStereo (Module* m, int l, int r, float& x, float& y)
{
    auto read = [m] (int id) { const float v = m->inputs[id].getVoltageSum() * 0.2f; return std::isfinite (v) ? clamp (v, -4.f, 4.f) : 0.f; }; // (tope: 20 V)
    x = read (l);
    y = m->inputs[r].isConnected() ? read (r) : x;
}

// --- COMB ---
struct CombModule : Module
{
    enum ParamId { NOTE, FEEDBACK, DAMP, MIX, NUM_PARAMS };
    enum InputId { L_IN, R_IN, VOCT_IN, NOTE_IN, FEEDBACK_IN, DAMP_IN, MIX_IN, NUM_INPUTS };
    enum OutputId { L_OUT, R_OUT, NUM_OUTPUTS };
    CombDsp dsp;
    std::atomic<float> noteNow { 66.f }, feedbackNow { 0.75f }, dampNow { 0.3f };
    struct NoteQuantity : ParamQuantity { std::string getDisplayValueString() override { return noteLabel ((int) std::round (getValue())); } };
    CombModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, 0);
        configParam<NoteQuantity> (NOTE, 24.f, 108.f, 60.f, "Note")->snapEnabled = true;
        configParam (FEEDBACK, 0.f, 1.f, 0.75f, "Feedback (negative: odd harmonics only)", " %", 0.f, 196.f, -98.f);
        configParam (DAMP, 0.f, 1.f, 0.3f, "Damping filter", " %", 0.f, 100.f);
        configParam (MIX, 0.f, 1.f, 0.5f, "Mix", " %", 0.f, 100.f);
        configInput (L_IN, "Left (mono if R is unpatched)");
        configInput (R_IN, "Right");
        configInput (VOCT_IN, "V/OCT (added to the note)");
        configInput (NOTE_IN, "Note CV (1 V = 1 semitone)");
        configInput (FEEDBACK_IN, "Feedback CV (±5 V = full range)");
        configInput (DAMP_IN, "Damping CV (10 V = full range)");
        configInput (MIX_IN, "Mix CV (10 V = full range)");
        configOutput (L_OUT, "Left");
        configOutput (R_OUT, "Right");
        configBypass (L_IN, L_OUT);
        configBypass (R_IN, R_OUT);
        dsp.prepare (48000.0);
    }
    void onSampleRateChange (const SampleRateChangeEvent& e) override { dsp.prepare (e.sampleRate); }
    void onReset (const ResetEvent& e) override { Module::onReset (e); dsp.reset(); }
    void process (const ProcessArgs&) override
    {
        const float note = clamp (params[NOTE].getValue() + inputs[VOCT_IN].getVoltage() * 12.f + inputs[NOTE_IN].getVoltage(), 24.f, 120.f);
        const float fb = clamp (params[FEEDBACK].getValue() + inputs[FEEDBACK_IN].getVoltage() * 0.1f, 0.f, 1.f);
        const float damp = clamp (params[DAMP].getValue() + inputs[DAMP_IN].getVoltage() * 0.1f, 0.f, 1.f);
        const float mix = clamp (params[MIX].getValue() + inputs[MIX_IN].getVoltage() * 0.1f, 0.f, 1.f);
        float l, r;
        readStereo (this, L_IN, R_IN, l, r);
        dsp.process (&l, &r, 1, note, fb, damp, mix);
        if (! std::isfinite (l + r)) // (si entra algo roto, se limpia)
        {
            dsp.reset();
            l = r = 0.f;
        }
        outputs[L_OUT].setVoltage (l * 5.f);
        outputs[R_OUT].setVoltage (r * 5.f);
        noteNow.store (note, std::memory_order_relaxed);
        feedbackNow.store (fb, std::memory_order_relaxed);
        dampNow.store (damp, std::memory_order_relaxed);
    }
};
// Sus dientes: la nota y sus armonicos (con realimentacion negativa, solo los impares), mas bajos con FILTRO.
struct CombScreen : TransparentWidget
{
    CombModule* m = nullptr;
    void draw (const DrawArgs& args) override { look::fill (args.vg, box.zeroPos(), hex (0x020805), 4.f); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const float note = m ? m->noteNow.load() : 45.f, fb = m ? m->feedbackNow.load() : 0.9f, damp = m ? m->dampNow.load() : 0.15f;
        const float hz = 440.f * std::exp2 ((note - 69.f) / 12.f), gain = (fb - 0.5f) * 1.96f;
        look::frame (vg, box.zeroPos(), hex (look::dim), 1.f, 4.f);
        for (int h = 1; h < 96; ++h)
        {
            if (gain < 0.f && h % 2 == 0)
                continue;
            const float f = hz * h;
            if (f > 16000.f)
                break;
            const float height = (box.size.y - 26.f) * std::abs (gain) * std::pow (1.f - damp * 0.9f, (h - 1) * 0.35f);
            const float x = 5.f + (box.size.x - 10.f) * std::log (f / 25.f) / std::log (16000.f / 25.f);
            if (x < 4.f)
                continue;
            look::fill (vg, math::Rect (x - 2.5f, box.size.y - 5.f - height, 5.f, height), hex (look::band, 0.2f));
            look::fill (vg, math::Rect (x - 0.8f, box.size.y - 5.f - height, 1.6f, height), hex (look::phosphor));
        }
        look::txt (vg, 7, 11, noteLabel ((int) std::round (note)), 17, hex (look::text), -1);
        look::txt (vg, box.size.x - 7, 11, string::f ("%d Hz", (int) std::round (hz)), 14, hex (look::band), 1);
    }
};
struct CombWidget : look::Panel
{
    CombWidget (CombModule* module)
    {
        using M = CombModule;
        setup (module, "Comb", "COMB");
        place (new CombScreen, math::Rect (10, 27, 160, 108))->m = module;
        const char* const names[] = { "NOTE", "FDBK", "DAMP", "MIX" };
        for (int i = 0; i < 4; ++i)
        {
            knob (29.f + i * 40.7f, 170, M::NOTE + i, names[i], 12);
            in (29.f + i * 40.7f, 204, M::NOTE_IN + i, "");
        }
        in (36, 268, M::L_IN, "IN L", 12);
        in (90, 268, M::R_IN, "IN R", 12);
        in (144, 268, M::VOCT_IN, "V/OCT", 12);
        labels->boxes.push_back (math::Rect (10, 308, 160, 58));
        out (60, 345, M::L_OUT, "OUT L", 13);
        out (120, 345, M::R_OUT, "OUT R", 13);
    }
};
Model* modelComb = createModel<CombModule, CombWidget> ("Comb");

// --- AUTOTUNE ---
struct AutotuneModule : Module
{
    enum ParamId { ROOT, AMOUNT, SPEED, NUM_PARAMS };
    enum InputId { L_IN, R_IN, NOTES_IN, ROOT_IN, AMOUNT_IN, SPEED_IN, NUM_INPUTS };
    enum OutputId { L_OUT, R_OUT, HEARD_OUT, TARGET_OUT, GATE_OUT, NUM_OUTPUTS };
    static constexpr int kBlock = 64; // (el motor va de 64 en 64)
    AutotuneDsp dsp;
    AutotuneTool tool;
    std::atomic<int> notes { 0x0AB5 }; // las permitidas, desde el TONO
    std::atomic<float> heard { 0.f }, target { -1.f }, shift { 0.f };
    std::atomic<int> maskNow { 0x0AB5 }; // lo permitido ahora (bit = DO, DO#...)
    float inL[kBlock] {}, inR[kBlock] {}, outL[kBlock] {}, outR[kBlock] {};
    int pos = 0;
    AutotuneModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, 0);
        configSwitch (ROOT, 0.f, 11.f, 0.f, "Key", std::vector<std::string> (kRadarKeyNames, kRadarKeyNames + 12));
        configParam (AMOUNT, 0.f, 1.f, 1.f, "Amount of correction", " %", 0.f, 100.f);
        configParam (SPEED, 0.f, 1.f, 0.1f, "Retune time (0 = robot)", " ms", 0.f, 400.f);
        configInput (L_IN, "Left (mono if R is unpatched)");
        configInput (R_IN, "Right");
        configInput (NOTES_IN, "Allowed notes: polyphonic V/OCT (replaces the scale)");
        configInput (ROOT_IN, "Key: V/OCT");
        configInput (AMOUNT_IN, "Amount CV (10 V = full range)");
        configInput (SPEED_IN, "Retune time CV (10 V = full range)");
        configOutput (L_OUT, "Left");
        configOutput (R_OUT, "Right");
        configOutput (HEARD_OUT, "Detected pitch: V/OCT");
        configOutput (TARGET_OUT, "Target note: V/OCT");
        configOutput (GATE_OUT, "Gate: a pitch is detected");
        configBypass (L_IN, L_OUT);
        configBypass (R_IN, R_OUT);
        dsp.prepare (48000.0, kBlock);
    }
    void onSampleRateChange (const SampleRateChangeEvent& e) override { dsp.prepare (e.sampleRate, kBlock); }
    void onReset (const ResetEvent& e) override { Module::onReset (e); notes = 0x0AB5; }
    void process (const ProcessArgs&) override
    {
        readStereo (this, L_IN, R_IN, inL[pos], inR[pos]);
        outputs[L_OUT].setVoltage (outL[pos] * 5.f);
        outputs[R_OUT].setVoltage (outR[pos] * 5.f);
        if (++pos < kBlock)
            return;
        pos = 0;
        int root = (int) std::round (params[ROOT].getValue() + inputs[ROOT_IN].getVoltage() * 12.f);
        root = ((root % 12) + 12) % 12;
        tool.notes = (std::uint16_t) notes.load (std::memory_order_relaxed);
        if (inputs[NOTES_IN].isConnected()) // las del cable, tal cual
        {
            unsigned mask = 0;
            for (int c = 0; c < inputs[NOTES_IN].getChannels(); ++c)
                mask |= 1u << ((((int) std::round (inputs[NOTES_IN].getVoltage (c) * 12.f) % 12) + 12) % 12);
            root = 0;
            tool.notes = (std::uint16_t) mask;
        }
        for (int i = 0; i < kBlock; ++i)
        {
            outL[i] = std::isfinite (inL[i]) ? clamp (inL[i], -4.f, 4.f) : 0.f;
            outR[i] = std::isfinite (inR[i]) ? clamp (inR[i], -4.f, 4.f) : 0.f;
        }
        dsp.process (outL, outR, kBlock, tool, clamp (params[AMOUNT].getValue() + inputs[AMOUNT_IN].getVoltage() * 0.1f, 0.f, 1.f),
                     clamp (params[SPEED].getValue() + inputs[SPEED_IN].getVoltage() * 0.1f, 0.f, 1.f), root);
        tool.root = root;
        int abs = 0;
        for (int k = 0; k < 12; ++k)
            abs |= (int) tool.allows (k) << k;
        maskNow.store (abs, std::memory_order_relaxed);
        const float hz = dsp.lastPitch();
        heard.store (hz, std::memory_order_relaxed);
        target.store (dsp.targetNote(), std::memory_order_relaxed);
        shift.store (dsp.lastShift(), std::memory_order_relaxed);
        if (hz > 0.f)
        {
            outputs[HEARD_OUT].setVoltage (std::log2 (hz / dsp::FREQ_C4));
            if (dsp.targetNote() >= 0.f)
                outputs[TARGET_OUT].setVoltage ((dsp.targetNote() - 60.f) / 12.f);
        }
        outputs[GATE_OUT].setVoltage (hz > 0.f ? 10.f : 0.f);
    }
    json_t* dataToJson() override
    {
        json_t* root = json_object();
        json_object_set_new (root, "notes", json_integer (notes));
        return root;
    }
    void dataFromJson (json_t* root) override
    {
        if (json_t* v = json_object_get (root, "notes"))
            if (const int n = (int) json_integer_value (v) & 0xFFF)
                notes = n;
    }
    void change (int mask)
    {
        auto* h = new history::ModuleChange;
        h->name = "vocal tune notes";
        h->moduleId = id;
        h->oldModuleJ = APP->engine->moduleToJson (this);
        notes = mask;
        h->newModuleJ = APP->engine->moduleToJson (this);
        APP->history->push (h);
    }
};
// Las 12 notas (las permitidas, encendidas; a la que va, blanca), la escala y lo que oye.
struct AutotuneScreen : OpaqueWidget
{
    AutotuneModule* m = nullptr;
    int root() const { return m ? (int) std::round (m->params[AutotuneModule::ROOT].getValue()) : 0; }
    static bool black (int pc) { return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10; }
    math::Rect keyRect (int pc) const
    {
        static const float at[] = { 0, 0.68f, 1, 1.68f, 2, 3, 3.68f, 4, 4.68f, 5, 5.68f, 6 };
        const float w = box.size.x / 7.f;
        return black (pc) ? math::Rect (at[pc] * w, 24, w * 0.64f, 40) : math::Rect (at[pc] * w, 24, w - 1.f, 66);
    }
    math::Rect scaleRect() const { return math::Rect (72, 0, box.size.x - 72, 18); }
    void onButton (const ButtonEvent& e) override
    {
        if (! m || e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT)
            return;
        auto* o = m;
        if (scaleRect().contains (e.pos))
        {
            auto* menu = createMenu();
            menu->addChild (createMenuLabel ("Scale"));
            for (const auto& s : autotuneScales())
            {
                const int mask = s.mask;
                menu->addChild (createCheckMenuItem (s.name, "", [=] { return o->notes == mask; }, [=] { o->change (mask); }));
            }
            e.consume (this);
            return;
        }
        for (const bool first : { true, false })
            for (int pc = 0; pc < 12; ++pc)
                if (black (pc) == first && keyRect (pc).contains (e.pos))
                {
                    const int bit = 1 << (((pc - root()) % 12 + 12) % 12), next = m->notes ^ bit;
                    if (next != 0) // (siempre queda una)
                        m->change (next);
                    e.consume (this);
                    return;
                }
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const int rel = m ? m->notes.load() : 0x0AB5, mask = m ? m->maskNow.load() : 0x0AB5;
        const bool cable = m && m->inputs[AutotuneModule::NOTES_IN].isConnected();
        std::string name = "CUSTOM";
        for (const auto& s : autotuneScales())
            if (s.mask == rel)
                name = s.name;
        look::button (vg, scaleRect(), cable ? "FROM NOTES INPUT" : name, false, 14);
        const float hz = m ? m->heard.load() : 452.f, target = m ? m->target.load() : 69.f;
        const int to = hz > 0.f && target >= 0.f ? (int) target % 12 : -1;
        for (const bool drawBlack : { false, true })
            for (int pc = 0; pc < 12; ++pc)
            {
                if (black (pc) != drawBlack)
                    continue;
                const auto r = keyRect (pc);
                const bool on = (mask >> pc & 1) != 0;
                look::fill (vg, r, pc == to ? hex (0xffffff) : on ? hex (look::band) : drawBlack ? hex (0x06120b) : hex (look::panel), 1.5f);
                look::frame (vg, r, hex (on ? look::bg : look::dim), 1.f, 1.5f);
                look::txt (vg, r.getCenter().x, r.pos.y + r.size.y - 8, kRadarKeyNames[pc], drawBlack ? 12 : 14, on || pc == to ? hex (look::onBand) : hex (look::dim));
            }
        // Lo que oye y adonde la lleva.
        const math::Rect meter (0, 98, box.size.x, 50);
        look::fill (vg, meter, hex (0x020805), 4.f);
        look::frame (vg, meter, hex (look::dim), 1.f, 4.f);
        if (hz <= 0.f)
        {
            look::txt (vg, meter.getCenter().x, meter.getCenter().y, "WAITING FOR A NOTE", 15, hex (look::dim));
            return;
        }
        const float note = 69.f + 12.f * std::log2 (hz / 440.f), cents = (note - std::round (note)) * 100.f;
        look::txt (vg, 8, 112, "IN " + noteLabel ((int) std::round (note)) + string::f (" %+d", (int) std::round (cents)), 16, hex (look::text), -1);
        if (target >= 0.f)
            look::txt (vg, box.size.x - 8, 112, "TO " + noteLabel ((int) target), 16, hex (look::band), 1);
        const math::Rect bar (8, 128, box.size.x - 16, 11);
        look::fill (vg, bar, hex (look::panel), 1.f);
        const float mid = bar.getCenter().x, x = mid + cents / 50.f * bar.size.x / 2, s = m ? m->shift.load() : -0.2f;
        look::fill (vg, math::Rect (mid - 0.5f, bar.pos.y, 1, bar.size.y), hex (look::dim));
        look::fill (vg, math::Rect (clamp (x + s * 100.f / 50.f * bar.size.x / 2, bar.pos.x, bar.pos.x + bar.size.x) - 1.5f, bar.pos.y, 3, bar.size.y), hex (look::band), 1.f);
        look::fill (vg, math::Rect (x - 1, bar.pos.y - 2, 2, bar.size.y + 4), hex (look::text), 1.f);
    }
};
struct AutotuneWidget : look::Panel
{
    AutotuneWidget (AutotuneModule* module)
    {
        using M = AutotuneModule;
        setup (module, "VocalTune", "VOCAL TUNE");
        place (new AutotuneScreen, math::Rect (10, 28, 220, 150))->m = module;
        auto* root = param<look::Choice> (math::Rect (10, 28, 68, 18), M::ROOT);
        root->before = "KEY ";
        root->shown = kRadarKeyNames[0];
        root->size = 14;
        in (48, 246, M::ROOT_IN, "KEY", 12);
        knob (120, 212, M::AMOUNT, "AMOUNT", 12);
        knob (192, 212, M::SPEED, "TIME", 12);
        in (120, 246, M::AMOUNT_IN, "");
        in (192, 246, M::SPEED_IN, "");
        in (48, 292, M::L_IN, "IN L", 12);
        in (120, 292, M::R_IN, "IN R", 12);
        in (192, 292, M::NOTES_IN, "NOTES IN", 12);
        labels->boxes.push_back (math::Rect (10, 316, 220, 52));
        const char* const names[] = { "OUT L", "OUT R", "PITCH OUT", "NOTE OUT", "GATE OUT" };
        for (int i = 0; i < 5; ++i)
            out (34.f + i * 43.f, 348, i, names[i], i < 2 ? 12 : 11);
    }
};
Model* modelAutotune = createModel<AutotuneModule, AutotuneWidget> ("VocalTune");
