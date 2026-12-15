// ARPEGIADOR: el de DAWAAAH! como modulo de VCV Rack: entran notas (V/OCT y GATE polifonicos), sale el arpegio.
#include "Look.h"
#include "ArpEngine.h"
using namespace waaah;
using look::hex;

struct ArpModule : Module
{
    enum ParamId { MODE, RATE, GATE, SWING, OCTAVES, HOLD, NUM_PARAMS };
    enum InputId { VOCT_IN, GATE_IN, VEL_IN, CLOCK_IN, RESET_IN, HOLD_IN, RATE_IN, LENGTH_IN, SWING_IN, OCTAVES_IN, MODE_IN, NUM_INPUTS };
    enum OutputId { VOCT_OUT, GATE_OUT, TRIG_OUT, VEL_OUT, NUM_OUTPUTS };
    ArpEngine engine;
    std::atomic<int> pulsesPerBeat { 1 };
    dsp::SchmittTrigger clockTrig, resetTrig, gates[16];
    // Para la pantalla: lo que vale ahora, con sus CV.
    std::atomic<int> modeNow { 0 }, octavesNow { 1 };
    std::atomic<float> gateNow { 0.5f }, swingNow { 0.f };

    struct RateQuantity : ParamQuantity
    {
        std::string getDisplayValueString() override
        {
            if (module && module->inputs[CLOCK_IN].isConnected())
                return arpStepName (arpStepIndexAt (getValue()));
            return string::f ("%.3g", arpStepMsAt (getValue()));
        }
        void setDisplayValueString (std::string s) override
        {
            if (module && module->inputs[CLOCK_IN].isConnected())
            {
                for (int i = 0; i < kArpSteps; ++i)
                    if (string::uppercase (s) == arpStepName (i))
                        setValue ((float) i / (kArpSteps - 1));
                return;
            }
            const float ms = std::atof (s.c_str());
            if (ms > 0.f)
                setValue (std::log (ms / 20.f) / std::log (100.f));
        }
        std::string getUnit() override { return module && module->inputs[CLOCK_IN].isConnected() ? " of a bar" : " ms"; }
    };
    ArpModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, 0);
        std::vector<std::string> modes;
        for (int i = 0; i < kArpModes; ++i)
            modes.push_back (arpModeName (i));
        configSwitch (MODE, 0.f, kArpModes - 1, 0.f, "Mode", modes);
        configParam<RateQuantity> (RATE, 0.f, 1.f, 0.75f, "Speed");
        configParam (GATE, 0.05f, 1.f, 0.525f, "Note length", " % of step", 0.f, 100.f);
        configParam (SWING, 0.f, 1.f, 0.f, "Swing", " %", 0.f, 25.f, 50.f);
        configSwitch (OCTAVES, 0.f, 3.f, 0.f, "Octaves", { "1", "2", "3", "4" });
        configSwitch (HOLD, 0.f, 1.f, 0.f, "Hold: keeps playing after release", { "Off", "On" });
        configInput (VOCT_IN, "Notes: V/OCT (polyphonic)");
        configInput (GATE_IN, "Notes: gate (if unpatched, every incoming note plays)");
        configInput (VEL_IN, "Notes: velocity (0-10 V)");
        configInput (CLOCK_IN, "Clock (when patched, follows the tempo)");
        configInput (RESET_IN, "Reset (back to the first note)");
        configInput (HOLD_IN, "Hold while high");
        configInput (RATE_IN, "Speed CV: clocked, 1 V = next division; free, 1 V = twice as fast");
        configInput (LENGTH_IN, "Length CV (10 V = full step)");
        configInput (SWING_IN, "Swing CV (10 V = full)");
        configInput (OCTAVES_IN, "Octaves CV (1 V = one more)");
        configInput (MODE_IN, "Mode CV (1 V = next)");
        configOutput (VOCT_OUT, "V/OCT (polyphonic in CHORD mode)");
        configOutput (GATE_OUT, "Gate");
        configOutput (TRIG_OUT, "Trigger on every step");
        configOutput (VEL_OUT, "Velocity (0-10 V)");
    }
    void onReset (const ResetEvent& e) override { Module::onReset (e); pulsesPerBeat = 1; }
    void process (const ProcessArgs& args) override
    {
        ArpInputs in;
        in.clockConnected = inputs[CLOCK_IN].isConnected();
        in.clock = clockTrig.process (inputs[CLOCK_IN].getVoltage(), 0.1f, 1.f);
        in.reset = resetTrig.process (inputs[RESET_IN].getVoltage(), 0.1f, 1.f);
        in.hold = params[HOLD].getValue() > 0.5f || inputs[HOLD_IN].getVoltage() > 1.f;
        in.pulsesPerBeat = pulsesPerBeat;
        const bool gated = inputs[GATE_IN].isConnected();
        in.channels = std::max (inputs[VOCT_IN].getChannels(), gated ? inputs[GATE_IN].getChannels() : 0);
        for (int c = 0; c < 16; ++c)
        {
            if (c >= in.channels)
            {
                gates[c].reset();
                continue;
            }
            in.volts[c] = inputs[VOCT_IN].getPolyVoltage (c);
            in.velocity[c] = inputs[VEL_IN].isConnected() ? clamp (inputs[VEL_IN].getPolyVoltage (c) * 0.1f, 0.f, 1.f) : 1.f;
            if (gated)
                gates[c].process (inputs[GATE_IN].getPolyVoltage (c), 0.1f, 1.f);
            in.down[c] = ! gated || gates[c].isHigh();
        }
        in.mode = clamp ((int) std::round (params[MODE].getValue() + inputs[MODE_IN].getVoltage()), 0, kArpModes - 1);
        in.octaves = 1 + clamp ((int) std::round (params[OCTAVES].getValue() + inputs[OCTAVES_IN].getVoltage()), 0, 3);
        in.rate = clamp (params[RATE].getValue() + inputs[RATE_IN].getVoltage() * (in.clockConnected ? 0.125f : -0.1505f), 0.f, 1.f);
        in.gate = clamp (params[GATE].getValue() + inputs[LENGTH_IN].getVoltage() * 0.1f, 0.02f, 1.f);
        in.swing = clamp (params[SWING].getValue() + inputs[SWING_IN].getVoltage() * 0.1f, 0.f, 1.f);
        engine.process (args.sampleTime, in);
        modeNow.store (in.mode, std::memory_order_relaxed);
        octavesNow.store (in.octaves, std::memory_order_relaxed);
        gateNow.store (in.gate, std::memory_order_relaxed);
        swingNow.store (in.swing, std::memory_order_relaxed);

        const int n = engine.outChannels;
        for (int id : { (int) VOCT_OUT, (int) GATE_OUT, (int) VEL_OUT })
            outputs[id].setChannels (n);
        for (int c = 0; c < n; ++c)
        {
            const auto& v = engine.voices[(size_t) c];
            outputs[VOCT_OUT].setVoltage (v.volts, c);
            outputs[GATE_OUT].setVoltage (v.left > 0.0 && v.gap <= 0.0 ? 10.f : 0.f, c);
            outputs[VEL_OUT].setVoltage (v.velocity * 10.f, c);
        }
        outputs[TRIG_OUT].setVoltage (engine.trigLeft > 0.0 ? 10.f : 0.f);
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

// La pantalla: los 16 pasos del arpegio con las notas que tiene (o un acorde de ejemplo), y el que suena.
struct ArpScreen : TransparentWidget
{
    ArpModule* m = nullptr;
    unsigned seen = 0;
    float glow = 0.f;
    void draw (const DrawArgs& args) override { look::fill (args.vg, box.zeroPos(), hex (0x020805), 4.f); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const int mode = m ? m->modeNow.load() : 0, octaves = m ? m->octavesNow.load() : 2, held = m ? m->engine.held.load() : 3;
        const float gate = m ? m->gateNow.load() : 0.5f, sw = arpSwingAt (m ? m->swingNow.load() : 0.f);
        const int notes = held > 0 ? held : 3, total = notes * octaves, last = m ? m->engine.last.load() : 1;
        if (m)
        {
            const unsigned s = m->engine.steps.load();
            if (s != seen) { seen = s; glow = 1.f; }
            glow = std::max (0.f, glow - (float) APP->window->getLastFrameDuration() * 5.f);
        }
        look::frame (vg, box.zeroPos(), hex (look::dim), 1.f, 4.f);
        const auto d = box.zeroPos().shrink (math::Vec (6, 6));
        const float stepW = d.size.x / 16.f, rowH = d.size.y / total;
        unsigned rng = 0x9E3779B9u;
        const float dark = held > 0 ? 1.f : 0.35f;
        for (int j = 0; j < total; ++j) // (la fila de la que suena)
            if (held > 0 && (j == last || last == -2))
                look::fill (vg, math::Rect (d.pos.x, d.pos.y + d.size.y - (j + 1) * rowH, d.size.x, rowH), hex (look::phosphor, 0.08f + 0.3f * glow));
        for (int s = 0; s < 16; ++s)
        {
            int lo = s % total, hi;
            if (mode == 1) lo = total - 1 - s % total;
            else if (mode == 2 || mode == 3)
            {
                const int period = total > 1 ? 2 * total - 2 : 1, i = s % period;
                lo = i < total ? i : period - i;
                if (mode == 3) lo = total - 1 - lo;
            }
            else if (mode == 4)
            {
                rng = rng * 1664525u + 1013904223u;
                lo = (int) ((rng >> 8) % (unsigned) total);
            }
            hi = lo;
            if (mode == 6) { lo = 0; hi = total - 1; }
            const float x = d.pos.x + s * stepW + (s % 2 ? stepW * sw : 0.f), w = std::max (2.f, stepW * gate * (s % 2 ? 1.f - sw : 1.f + sw) - 1.f);
            for (int j = lo; j <= hi; ++j)
                look::fill (vg, math::Rect (x, d.pos.y + d.size.y - (j + 1) * rowH + 0.5f, w, std::max (1.5f, rowH - 1.f)), hex (j / notes % 2 ? 0x5fd7e8 : look::band, dark), 1.f);
        }
        if (held == 0)
            look::txt (vg, box.size.x / 2, box.size.y / 2, "WAITING FOR NOTES", 16, hex (look::text));
        nvgBeginPath (vg);
        for (float y = 0; y < box.size.y; y += 2.5f)
            nvgRect (vg, 0, y, box.size.x, 0.8f);
        nvgFillColor (vg, nvgRGBAf (0, 0, 0, 0.16f));
        nvgFill (vg);
    }
};

struct ArpWidget : look::Panel
{
    ArpWidget (ArpModule* module)
    {
        using M = ArpModule;
        setup (module, "Arpeggiator", "ARPEGGIATOR");
        place (new ArpScreen, math::Rect (10, 27, 250, 84))->m = module;
        auto* modes = param<look::Buttons> (math::Rect (10, 116, 250, 38), M::MODE);
        modes->names = { "UP", "DOWN", "UP-DOWN", "DOWN-UP", "RANDOM", "AS PLAYED", "CHORD" };
        modes->columns = 4;
        modes->size = 11.f;
        const float x0 = 33.f, dx = 51.f;
        knob (x0, 188, M::RATE, "SPEED");
        knob (x0 + dx, 188, M::GATE, "LENGTH");
        knob (x0 + 2 * dx, 188, M::SWING, "SWING");
        knob (x0 + 3 * dx, 188, M::OCTAVES, "OCTAVES");
        param<look::Buttons> (math::Rect (x0 + 4 * dx - 19, 173, 40, 20), M::HOLD)->names = { "HOLD" };
        const int cvs[] = { M::RATE_IN, M::LENGTH_IN, M::SWING_IN, M::OCTAVES_IN, M::MODE_IN };
        const char* const names[] = { "", "", "", "", "MODE" };
        for (int i = 0; i < 5; ++i)
            in (x0 + i * dx, 222, cvs[i], names[i]);
        const int ins[] = { M::VOCT_IN, M::GATE_IN, M::VEL_IN, M::CLOCK_IN, M::RESET_IN, M::HOLD_IN };
        const char* const inNames[] = { "V/OCT", "GATE", "VEL", "CLOCK", "RESET", "HOLD" };
        for (int i = 0; i < 6; ++i)
            in (28.f + i * 42.8f, 277, ins[i], inNames[i]);
        labels->boxes.push_back (math::Rect (10, 308, 250, 58));
        const char* const outNames[] = { "V/OCT OUT", "GATE OUT", "TRIG OUT", "VEL OUT" };
        for (int i = 0; i < 4; ++i)
            out (44.f + i * 60.6f, 345, i, outNames[i], 13);
    }
    void appendContextMenu (Menu* menu) override
    {
        auto* m = getModule<ArpModule>();
        if (! m)
            return;
        menu->addChild (new MenuSeparator);
        menu->addChild (createSubmenuItem ("Clock: pulses per beat (quarter note)", std::to_string (m->pulsesPerBeat), [=] (Menu* sub) {
            for (int n : { 1, 2, 4, 8, 12, 24, 48 })
                sub->addChild (createCheckMenuItem (std::to_string (n), "", [=] { return m->pulsesPerBeat == n; }, [=] { m->pulsesPerBeat = n; }));
        }));
    }
};
Model* modelArp = createModel<ArpModule, ArpWidget> ("Arpeggiator");
