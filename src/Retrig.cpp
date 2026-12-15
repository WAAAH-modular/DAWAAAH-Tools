// RETRIGGER: el AUDIO RTRG de OidoPads y WaaahSynth como modulo de VCV Rack.
#include "Look.h"
#include "Common.h"
#include "RetrigEngine.h"
using look::hex;

struct RetrigModule : Module
{
    enum ParamId { LOOP, TEMPO, MIX, PUSH, HOLD, FRESH, NUM_PARAMS };
    enum InputId { L_IN, R_IN, PUSH_IN, CLOCK_IN, RESET_IN, LOOP_IN, MIX_IN, FRESH_IN, NUM_INPUTS };
    enum OutputId { L_OUT, R_OUT, TRIG_OUT, GATE_OUT, NUM_OUTPUTS };
    waaah::RetrigEngine engine;
    waaah::BeatClock clock;
    std::atomic<int> pulsesPerBeat { 1 }, rollNow { waaah::kDefaultRoll };
    dsp::SchmittTrigger clockTrig, resetTrig, pushTrig, freshTrig, freshButton;
    dsp::PulseGenerator pulse;

    RetrigModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, 0);
        std::vector<std::string> names;
        for (int i = 0; i < waaah::kRolls; ++i)
            names.push_back (waaah::rollName (i));
        configSwitch (LOOP, 0.f, waaah::kRolls - 1, waaah::kDefaultRoll, "Loop length (D = dotted, T = triplet)", names);
        configParam (TEMPO, 40.f, 240.f, 120.f, "Tempo, without clock", " BPM");
        configParam (MIX, 0.f, 1.f, 1.f, "Mix", " %", 0.f, 100.f);
        configButton (PUSH, "Retrigger: repeats while held");
        configSwitch (HOLD, 0.f, 1.f, 0.f, "Hold: keeps repeating", { "Off", "On" });
        configButton (FRESH, "New: grabs a new loop from here");
        paramQuantities[HOLD]->randomizeEnabled = false;
        configInput (L_IN, "Left (mono if R is unpatched)");
        configInput (R_IN, "Right");
        configInput (PUSH_IN, "Retrigger: repeats while the gate is high");
        configInput (CLOCK_IN, "Clock (when patched, loops lock to the tempo grid)");
        configInput (RESET_IN, "Reset (start of the bar)");
        configInput (LOOP_IN, "Loop length CV (1 V = next, shorter)");
        configInput (MIX_IN, "Mix CV (10 V = full range)");
        configInput (FRESH_IN, "New: trigger to grab a new loop");
        configOutput (L_OUT, "Left");
        configOutput (R_OUT, "Right");
        configOutput (TRIG_OUT, "Trigger on every repeat");
        configOutput (GATE_OUT, "Gate while retriggering");
        configBypass (L_IN, L_OUT);
        configBypass (R_IN, R_OUT);
        engine.prepare (48000.0);
    }
    void onSampleRateChange (const SampleRateChangeEvent& e) override { engine.prepare (e.sampleRate); }
    void onReset (const ResetEvent& e) override { Module::onReset (e); pulsesPerBeat = 1; engine.reset(); }
    void process (const ProcessArgs& args) override
    {
        const bool clocked = inputs[CLOCK_IN].isConnected();
        const bool tick = clockTrig.process (inputs[CLOCK_IN].getVoltage(), 0.1f, 1.f), reset = resetTrig.process (inputs[RESET_IN].getVoltage(), 0.1f, 1.f);
        clock.process (args.sampleTime, clocked, tick, reset, true, pulsesPerBeat);
        pushTrig.process (inputs[PUSH_IN].getVoltage(), 0.1f, 1.f);
        waaah::RetrigInputs in;
        in.held = params[PUSH].getValue() > 0.5f || params[HOLD].getValue() > 0.5f || (inputs[PUSH_IN].isConnected() && pushTrig.isHigh());
        const bool freshIn = freshTrig.process (inputs[FRESH_IN].getVoltage(), 0.1f, 1.f), freshPush = freshButton.process (params[FRESH].getValue(), 0.1f, 0.5f);
        in.fresh = freshIn || freshPush;
        in.roll = clamp ((int) std::round (params[LOOP].getValue() + inputs[LOOP_IN].getVoltage()), 0, waaah::kRolls - 1);
        in.mix = clamp (params[MIX].getValue() + inputs[MIX_IN].getVoltage() * 0.1f, 0.f, 1.f);
        in.beatSeconds = clocked ? clock.beatSeconds (pulsesPerBeat) : 60.0 / params[TEMPO].getValue();
        in.beat = clock.to;
        in.running = clocked && clock.to > clock.from;
        float l = inputs[L_IN].getVoltageSum(), r = inputs[R_IN].isConnected() ? inputs[R_IN].getVoltageSum() : l;
        if (! std::isfinite (l + r))
            l = r = 0.f;
        engine.process (l, r, in);
        outputs[L_OUT].setVoltage (l);
        outputs[R_OUT].setVoltage (r);
        if (engine.lapStart)
            pulse.trigger (1e-3f);
        outputs[TRIG_OUT].setVoltage (pulse.process (args.sampleTime) ? 10.f : 0.f);
        outputs[GATE_OUT].setVoltage (engine.state.load (std::memory_order_relaxed) > 0 ? 10.f : 0.f);
        rollNow.store (in.roll, std::memory_order_relaxed);
    }
    json_t* dataToJson() override
    {
        json_t* root = json_object();
        json_object_set_new (root, "pulsesPerBeat", json_integer (pulsesPerBeat));
        return root;
    }
    void dataFromJson (json_t* root) override
    {
        if (json_t* v = json_object_get (root, "pulsesPerBeat"))
            pulsesPerBeat = clamp ((int) json_integer_value (v), 1, 96);
    }
};

// La onda del trozo, por donde va y cuantas veces lo ha repetido.
struct RetrigScreen : TransparentWidget
{
    RetrigModule* m = nullptr;
    void draw (const DrawArgs& args) override { look::fill (args.vg, box.zeroPos(), hex (0x020805), 4.f); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const int state = m ? m->engine.state.load() : 2, n = waaah::RetrigEngine::kView;
        const float at = m ? m->engine.viewAt.load() : 0.62f, mid = 56.f, w = (box.size.x - 12.f) / n;
        look::frame (vg, box.zeroPos(), hex (state == 2 ? look::amber : look::dim), 1.f, 4.f);
        const unsigned colour = state == 2 ? look::amber : state == 1 ? look::phosphor : look::band;
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / n, v = m ? m->engine.view[(size_t) i].load (std::memory_order_relaxed) / 5.f : std::exp (-5.f * t) * (0.65f + 0.35f * std::sin (i * 1.9f));
            const float h = 1.f + 33.f * clamp (v, 0.f, 1.f);
            look::fill (vg, math::Rect (6 + i * w + 0.2f, mid - h, w - 0.4f, 2 * h), hex (colour, state == 0 ? 0.35f : t <= at ? 1.f : 0.45f));
        }
        look::fill (vg, math::Rect (6 + at * (box.size.x - 12.f) - 0.6f, 21, 1.2f, box.size.y - 25), hex (0xffffff, state == 0 ? 0.3f : 0.9f));
        look::txt (vg, 7, 11, state == 0 ? "LIVE" : state == 1 ? "GRABBING" : string::f ("REPEAT x%d", m ? m->engine.laps.load() : 4), 15, hex (colour), -1);
        look::txt (vg, box.size.x - 7, 11, waaah::rollName (m ? m->rollNow.load() : waaah::kDefaultRoll), 17, hex (look::text), 1);
    }
};
// Las 19 duraciones: arriba con puntillo, en medio normales, abajo tresillos.
struct LoopGrid : app::ParamWidget
{
    math::Rect cell (int i) const
    {
        const int column = (i + 2) / 3, row = i == 0 ? 1 : (i - 1) % 3;
        const float w = (box.size.x + 2.f) / 7.f, h = (box.size.y + 2.f) / 3.f;
        return math::Rect (column * w, row * h, w - 2.f, h - 2.f);
    }
    void onButton (const ButtonEvent& e) override
    {
        if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT && module)
            for (int i = 0; i < waaah::kRolls; ++i)
                if (cell (i).contains (e.pos))
                {
                    look::setParam (this, (float) i);
                    e.consume (this);
                    return;
                }
        ParamWidget::onButton (e);
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* m = dynamic_cast<RetrigModule*> (module);
        const int now = m ? m->rollNow.load() : waaah::kDefaultRoll, knob = m ? (int) std::round (m->params[RetrigModule::LOOP].getValue()) : now;
        for (int i = 0; i < waaah::kRolls; ++i)
        {
            look::button (args.vg, cell (i), waaah::rollName (i), i == now, 12.f);
            if (i == knob && i != now) // (el elegido, si el CV lo lleva a otro)
                look::frame (args.vg, cell (i), hex (look::band), 1.f, 1.5f);
        }
    }
};
// Boton que actua mientras se mantiene.
struct Momentary : app::Switch
{
    std::string name;
    float size = 13.f;
    unsigned colour = look::band;
    std::function<bool()> lit;
    Momentary() { momentary = true; }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        auto* pq = getParamQuantity();
        if (layer == 1)
            look::button (args.vg, box.zeroPos(), name, (pq && pq->getValue() > 0.5f) || (lit && lit()), size, colour);
    }
};

struct RetrigWidget : look::Panel
{
    RetrigWidget (RetrigModule* module)
    {
        using M = RetrigModule;
        setup (module, "Retrigger", "RETRIGGER");
        place (new RetrigScreen, math::Rect (10, 27, 220, 96))->m = module;
        param<LoopGrid> (math::Rect (10, 128, 220, 54), M::LOOP);
        auto* push = param<Momentary> (math::Rect (10, 190, 64, 46), M::PUSH);
        push->name = "RETRIG";
        push->size = 21.f;
        push->colour = look::amber;
        push->lit = [module] { return module && module->engine.state.load() > 0; };
        param<look::Buttons> (math::Rect (10, 240, 64, 18), M::HOLD)->names = { "HOLD" };
        knob (96, 212, M::LOOP, "LOOP", 12); // (el mismo mando que los botones de arriba)
        knob (174, 212, M::TEMPO, "TEMPO", 12)->dimmed = [module] { return module && module->inputs[M::CLOCK_IN].isConnected(); };
        knob (135, 212, M::MIX, "MIX", 12);
        param<Momentary> (math::Rect (194, 202, 36, 20), M::FRESH)->name = "NEW";
        in (96, 248, M::LOOP_IN, "");
        in (135, 248, M::MIX_IN, "");
        in (212, 248, M::FRESH_IN, "");
        const char* const ins[] = { "IN L", "IN R", "RETRIG", "CLOCK", "RESET" };
        for (int i = 0; i < 5; ++i)
            in (32.f + i * 44.f, 296, i, ins[i], 12);
        labels->boxes.push_back (math::Rect (10, 316, 220, 52));
        const char* const outs[] = { "OUT L", "OUT R", "TRIG OUT", "GATE OUT" };
        for (int i = 0; i < 4; ++i)
            out (40.f + i * 53.3f, 348, i, outs[i], 12.5f);
    }
    void appendContextMenu (Menu* menu) override
    {
        auto* m = getModule<RetrigModule>();
        if (! m)
            return;
        menu->addChild (new MenuSeparator);
        menu->addChild (createSubmenuItem ("Clock: pulses per beat (quarter note)", std::to_string (m->pulsesPerBeat), [=] (Menu* sub) {
            for (int n : { 1, 2, 4, 8, 12, 24, 48 })
                sub->addChild (createCheckMenuItem (std::to_string (n), "", [=] { return m->pulsesPerBeat == n; }, [=] { m->pulsesPerBeat = n; }));
        }));
    }
};
Model* modelRetrig = createModel<RetrigModule, RetrigWidget> ("Retrigger");
