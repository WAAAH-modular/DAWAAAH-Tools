// REBOTES: las pelotas de DAWAAAH! que botan en un suelo de notas, como modulo de VCV Rack.
#include "Seq.h"
#include "BounceEngine.h"

struct BounceModule : SeqModule
{
    enum ParamId { RUN, BEATS, SECONDS, REST, GATE, MODE, CYCLE, RANDOM, NUM_PARAMS };
    enum InputId { CLOCK_IN, RESET_IN, RUN_IN, DROP_IN, VOCT_IN, FALL_IN, REST_IN, GATE_IN, RANDOM_IN, NUM_INPUTS };
    BounceTool tool;
    BounceEngine engine;
    dsp::SchmittTrigger clockTrig, resetTrig, runTrig, dropTrig, randomTrig;
    dsp::BooleanTrigger randomButton;

    void publish() override { engine.publish (tool); }
    int itemCount() override { return (int) tool.balls.size(); }
    OutBank& bank() override { return engine; }
    static BounceTool& demo()
    {
        static BounceTool t = [] {
            BounceTool d;
            d.scale = 3;
            const float x[] = { 0.12f, 0.45f, 0.8f }, h[] = { 1.f, 0.7f, 0.45f };
            for (int i = 0; i < 3; ++i)
            {
                BounceBall b;
                b.x = x[i]; b.h = h[i]; b.colour = i; b.outs = 1u << i;
                d.balls.push_back (b);
            }
            return d;
        }();
        return t;
    }

    BounceModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, kNumOuts, 0);
        configSwitch (RUN, 0.f, 1.f, 1.f, "Bounce", { "Stopped", "Running" });
        configSwitch (BEATS, 0.f, 4.f, 2.f, "Fall time, clocked", { "1/8 beat", "1/4 beat", "1/2 beat", "1 beat", "2 beats" });
        configParam (SECONDS, std::log2 (0.05f), 1.f, std::log2 (0.32f), "Fall time, free running", " ms", 2.f, 1000.f);
        configParam (REST, 0.4f, 0.95f, 0.73f, "Bounciness", " %", 0.f, 100.f);
        configParam (GATE, std::log2 (0.02f), 0.f, std::log2 (0.08f), "Gate length", " ms", 2.f, 1000.f);
        configSwitch (MODE, 0.f, 2.f, 0.f, "Note on each bounce", { "The key it hits", "One step up from the last note, whatever key it hits", "One step down from the last note, whatever key it hits" });
        configSwitch (CYCLE, 0.f, 3.f, 0.f, "Clocked: drop again every", { "1 bar", "2 bars", "4 bars", "8 bars" });
        configButton (RANDOM, "Randomize the direction and gravity of every ball");
        for (int i = 0; i < NUM_PARAMS; ++i)
            paramQuantities[i]->randomizeEnabled = false;
        configInput (CLOCK_IN, "Clock (when patched, balls fall in tempo)");
        configInput (RESET_IN, "Reset (every ball back to its place)");
        configInput (RUN_IN, "Run / stop (each trigger toggles)");
        configInput (DROP_IN, "Drop: each trigger drops all the balls");
        configInput (VOCT_IN, "V/OCT (transposes all notes)");
        configInput (FALL_IN, "Fall CV: clocked, 1 V = next value; free, 1 V = twice as fast");
        configInput (REST_IN, "Bounciness CV (10 V = full range)");
        configInput (GATE_IN, "Length CV (1 V = double)");
        configInput (RANDOM_IN, "Random: each trigger gives every ball a new direction and gravity");
        configOuts ("Trigger when the balls drop");
        engine.seed = random::u32() | 1u;
        tool = demo();
        publish();
    }
    void onReset (const ResetEvent& e) override
    {
        Module::onReset (e);
        resetCommon();
        tool = demo();
        publish();
    }
    double seconds = 0.3;
    float gate = 0.08f;
    void process (const ProcessArgs& args) override
    {
        BounceInputs in;
        if (runTrig.process (inputs[RUN_IN].getVoltage(), 0.1f, 1.f))
            params[RUN].setValue (params[RUN].getValue() > 0.5f ? 0.f : 1.f);
        in.run = params[RUN].getValue() > 0.5f;
        in.clockConnected = inputs[CLOCK_IN].isConnected();
        in.clock = clockTrig.process (inputs[CLOCK_IN].getVoltage(), 0.1f, 1.f);
        in.reset = resetTrig.process (inputs[RESET_IN].getVoltage(), 0.1f, 1.f);
        in.trigConnected = inputs[DROP_IN].isConnected();
        in.trig = dropTrig.process (inputs[DROP_IN].getVoltage(), 0.1f, 1.f);
        const bool cable = randomTrig.process (inputs[RANDOM_IN].getVoltage(), 0.1f, 1.f);
        in.random = randomButton.process (params[RANDOM].getValue() > 0.5f) || cable;
        in.pulsesPerBeat = pulsesPerBeat;
        in.polyVoices = polyVoices;
        if ((args.frame & 15) == 0)
        {
            seconds = clamp (std::exp2 (params[SECONDS].getValue() - inputs[FALL_IN].getVoltage()), 0.005f, 8.f);
            gate = clamp (std::exp2 (params[GATE].getValue() + inputs[GATE_IN].getVoltage()), 0.001f, 4.f);
        }
        in.fallBeats = std::exp2 (clamp (std::round (params[BEATS].getValue() + inputs[FALL_IN].getVoltage()), 0.f, 4.f) - 3.f);
        in.fallSeconds = seconds;
        in.cycleBeats = 4.0 * bounceCycleBars ((int) std::round (params[CYCLE].getValue()));
        in.restitution = clamp (params[REST].getValue() + inputs[REST_IN].getVoltage() * 0.055f, 0.2f, 0.98f);
        in.gate = gate;
        in.noteMode = (int) std::round (params[MODE].getValue());
        engine.process (args.sampleTime, in);
        writeOuts (inputs[VOCT_IN].getVoltage());
    }
    json_t* dataToJson() override
    {
        engine.copyRandom (tool);
        json_t* root = json_object();
        json_t* list = json_array();
        for (const auto& b : tool.balls)
        {
            json_t* j = json_object();
            auto f = [&] (const char* k, float v) { json_object_set_new (j, k, json_real (v)); };
            f ("x", b.x); f ("h", b.h); f ("vx", b.vx); f ("gravity", b.gravity);
            json_object_set_new (j, "colour", json_integer (b.colour));
            json_object_set_new (j, "outs", json_integer (b.outs));
            json_array_append_new (list, j);
        }
        json_object_set_new (root, "balls", list);
        auto i = [&] (const char* k, int v) { json_object_set_new (root, k, json_integer (v)); };
        json_object_set_new (root, "chord", json_boolean (tool.chord));
        i ("root", tool.root); i ("scale", tool.scale); i ("chordType", tool.chordType); i ("octave", tool.octave); i ("octaves", tool.octaves);
        commonToJson (root);
        return root;
    }
    void dataFromJson (json_t* root) override
    {
        BounceTool t;
        size_t k;
        json_t* j;
        json_array_foreach (json_object_get (root, "balls"), k, j)
        {
            if ((int) t.balls.size() >= kBounceMaxBalls)
                break;
            BounceBall b;
            b.x = jsonFloat (j, "x", 0.5f, 0.f, 1.f);
            b.h = jsonFloat (j, "h", 1.f, 0.02f, 1.f);
            b.vx = jsonFloat (j, "vx", 0.f, -2.f, 2.f);
            b.gravity = jsonFloat (j, "gravity", 0.5f, 0.f, 1.f);
            b.colour = jsonInt (j, "colour", 0, 0, 7);
            b.outs = (unsigned) jsonInt (j, "outs", 1, 0, 255);
            t.balls.push_back (b);
        }
        t.chord = json_is_true (json_object_get (root, "chord"));
        t.root = jsonInt (root, "root", 0, 0, 11);
        t.scale = jsonInt (root, "scale", 0, 0, kBounceScales - 1);
        t.chordType = jsonInt (root, "chordType", 0, 0, kBounceChords - 1);
        t.octave = jsonInt (root, "octave", 4, 1, 7);
        t.octaves = jsonInt (root, "octaves", 2, 1, 4);
        params[RANDOM].setValue (0.f); // (guardado o rehecho con el dedo en el boton: que no se quede pulsado)
        tool = t;
        commonFromJson (root);
        publish();
    }
};

static void openBounceMenu (BounceModule* m, int index)
{
    auto ball = [=] () -> BounceBall* { auto& b = m->tool.balls; return index < (int) b.size() ? &b[(size_t) index] : nullptr; };
    if (! ball())
        return;
    auto* menu = createMenu();
    menu->addChild (createMenuLabel (string::f ("Ball %d", index + 1)));
    outsMenu (menu, m, [=] () -> unsigned* { return ball() ? &ball()->outs : nullptr; });
    menu->addChild (createMenuItem ("Normal gravity, no sideways motion", "", [=] { if (ball()) { Edit ed (m, "gravity"); ball()->gravity = 0.5f; ball()->vx = 0.f; } }));
    menu->addChild (createMenuItem ("Delete", "", [=] { if (ball()) { Edit ed (m, "delete ball"); m->tool.balls.erase (m->tool.balls.begin() + index); } }));
}

// ---------------------------------------------------------------------------------------------------------
// La caja: el suelo de notas y las pelotas
struct BounceScreen : OpaqueWidget
{
    static constexpr float kRadius = 6.5f;
    BounceModule* m = nullptr;
    bool dragging = false, side = false;
    BounceBall from;
    math::Vec moved;
    std::unique_ptr<Edit> edit;
    unsigned seen[64] {};
    float glow[64] {};

    BounceTool& tool() const { return m ? m->tool : BounceModule::demo(); }
    math::Rect floorArea() const { return math::Rect (8, box.size.y - 30, box.size.x - 16, 22); }
    math::Rect air() const { return math::Rect (8 + kRadius + 2, 8 + kRadius + 2, box.size.x - 20 - 2 * kRadius, box.size.y - 38 - 2 * kRadius - 4); }
    math::Vec screen (float x, float h) const { const auto a = air(); return math::Vec (a.pos.x + x * a.size.x, a.pos.y + (1.f - h) * a.size.y); }

    void onButton (const ButtonEvent& e) override
    {
        if (! m || e.action != GLFW_PRESS || ! box.zeroPos().shrink (math::Vec (8, 8)).contains (e.pos) || e.pos.y > floorArea().pos.y)
            return;
        auto& balls = m->tool.balls;
        int at = -1;
        for (int k = 0; k < (int) balls.size(); ++k)
            if (screen (balls[(size_t) k].x, balls[(size_t) k].h).minus (e.pos).norm() < kRadius + 3.f)
                at = k;
        dragging = false;
        if (e.button == GLFW_MOUSE_BUTTON_RIGHT)
        {
            if (at < 0)
                return;
            m->selected = at;
            openBounceMenu (m, at);
            e.consume (this);
            return;
        }
        if (e.button != GLFW_MOUSE_BUTTON_LEFT)
            return;
        e.consume (this);
        if (at < 0)
        {
            if ((int) balls.size() >= kBounceMaxBalls)
                return;
            edit.reset (new Edit (m, "add ball"));
            BounceBall b;
            const auto a = air();
            b.x = clamp ((e.pos.x - a.pos.x) / a.size.x, 0.f, 1.f);
            b.h = clamp (1.f - (e.pos.y - a.pos.y) / a.size.y, 0.02f, 1.f);
            if (m->selected < (int) balls.size()) // (con la gravedad de la elegida)
                b.gravity = balls[(size_t) m->selected].gravity;
            Free free;
            for (const auto& o : balls)
                free.add (o.outs, o.colour);
            b.outs = free.outs();
            b.colour = free.colour();
            balls.push_back (b);
            at = (int) balls.size() - 1;
            m->publish();
        }
        m->selected = at;
        dragging = true;
        side = (e.mods & RACK_MOD_MASK) == GLFW_MOD_SHIFT;
        from = balls[(size_t) at];
        moved = {};
    }
    void onDragMove (const DragMoveEvent& e) override
    {
        if (! dragging || ! m || m->selected >= (int) m->tool.balls.size())
            return;
        if (! edit)
            edit.reset (new Edit (m, "move ball"));
        moved = moved.plus (e.mouseDelta.div (getAbsoluteZoom()));
        auto& b = m->tool.balls[(size_t) m->selected];
        if (side) // (Mayusculas: hacia donde va de lado)
            b.vx = clamp (from.vx + moved.x / 40.f, -2.f, 2.f);
        else
        {
            b.x = clamp (from.x + moved.x / air().size.x, 0.f, 1.f);
            b.h = clamp (from.h - moved.y / air().size.y, 0.02f, 1.f);
        }
        m->publish();
    }
    void onDragEnd (const DragEndEvent&) override { dragging = false; edit.reset(); }

    void draw (const DrawArgs& args) override
    {
        auto* vg = args.vg;
        nvgBeginPath (vg);
        nvgRoundedRect (vg, 0, 0, box.size.x, box.size.y, 10.f);
        nvgFillPaint (vg, nvgLinearGradient (vg, 0, 0, box.size.x, box.size.y, hex (0x15191a), hex (0x060807)));
        nvgFill (vg);
        look::frame (vg, box.zeroPos(), hex (0x2a302e), 1.5f, 10.f);
        look::fill (vg, box.zeroPos().shrink (math::Vec (8, 8)), hex (0x020805), 3.f);
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const auto& t = tool();
        const auto room = box.zeroPos().shrink (math::Vec (8, 8));
        const float dt = (float) APP->window->getLastFrameDuration();
        nvgBeginPath (vg);
        nvgRoundedRect (vg, room.pos.x, room.pos.y, room.size.x, room.size.y, 3.f);
        nvgFillPaint (vg, nvgLinearGradient (vg, 0, room.pos.y, 0, room.pos.y + room.size.y, hex (0x03100a), hex (0x144228)));
        nvgFill (vg);
        nvgBeginPath (vg); // la rejilla
        for (int i = 1; i < 8; ++i)
        {
            nvgMoveTo (vg, room.pos.x + room.size.x * i / 8, room.pos.y);
            nvgLineTo (vg, room.pos.x + room.size.x * i / 8, floorArea().pos.y);
            nvgMoveTo (vg, room.pos.x, room.pos.y + (floorArea().pos.y - room.pos.y) * i / 8);
            nvgLineTo (vg, room.pos.x + room.size.x, room.pos.y + (floorArea().pos.y - room.pos.y) * i / 8);
        }
        nvgStrokeColor (vg, hex (look::phosphor, 0.09f));
        nvgStrokeWidth (vg, 0.8f);
        nvgStroke (vg);
        // El suelo: cada barra, su nota (se enciende al sonar).
        int notes[64];
        const int n = t.notes (notes, 64);
        const auto fl = floorArea();
        for (int i = 0; i < n; ++i)
        {
            if (m)
            {
                const unsigned h = m->engine.view.hits[(size_t) i].load (std::memory_order_relaxed);
                if (h != seen[i]) { seen[i] = h; glow[i] = 1.f; }
                glow[i] = std::max (0.f, glow[i] - dt * 5.f);
            }
            const float w = fl.size.x / n;
            const math::Rect r (fl.pos.x + i * w + 0.5f, fl.pos.y, w - 1.f, fl.size.y);
            look::fill (vg, r, nvgLerpRGBA (hex (look::band, notes[i] % 12 == t.root ? 0.5f : 0.25f), hex (0xb9ffd2), glow[i]), 1.5f);
            if (w > 13.f)
                look::txt (vg, r.getCenter().x, r.getCenter().y, kRadarKeyNames[notes[i] % 12], w > 18.f ? 13 : 11, glow[i] > 0.4f ? hex (look::onBand) : hex (look::text));
        }
        // Las pelotas: de donde caen (un aro y su raya) y donde estan.
        const int shown = m ? m->engine.view.count.load (std::memory_order_acquire) : 0;
        for (int k = 0; k < (int) t.balls.size(); ++k)
        {
            const auto& b = t.balls[(size_t) k];
            const auto p = screen (b.x, b.h);
            const auto ink = hex (look::track (b.colour));
            const bool sel = m ? k == m->selected : k == 0;
            nvgBeginPath (vg);
            for (float y = p.y + kRadius + 2; y < fl.pos.y; y += 5.f)
                nvgRect (vg, p.x - 0.5f, y, 1.f, 2.5f);
            nvgFillColor (vg, look::alpha (ink, 0.35f));
            nvgFill (vg);
            nvgBeginPath (vg);
            nvgCircle (vg, p.x, p.y, kRadius);
            nvgStrokeColor (vg, sel ? hex (look::text) : look::alpha (ink, 0.8f));
            nvgStrokeWidth (vg, sel ? 2.f : 1.3f);
            nvgStroke (vg);
            if (std::abs (b.vx) > 0.01f)
            {
                const float len = b.vx * 40.f;
                nvgBeginPath (vg);
                nvgMoveTo (vg, p.x, p.y);
                nvgLineTo (vg, p.x + len, p.y);
                nvgMoveTo (vg, p.x + len - std::copysign (4.f, len), p.y - 3);
                nvgLineTo (vg, p.x + len, p.y);
                nvgLineTo (vg, p.x + len - std::copysign (4.f, len), p.y + 3);
                nvgStroke (vg);
            }
            const auto at = k < shown ? screen (m->engine.view.x[(size_t) k].load (std::memory_order_relaxed), m->engine.view.h[(size_t) k].load (std::memory_order_relaxed))
                                      : m ? p : screen (b.x, b.h * (0.75f - 0.3f * k));
            nvgBeginPath (vg);
            nvgCircle (vg, at.x, at.y, kRadius * 2.2f);
            nvgFillPaint (vg, nvgRadialGradient (vg, at.x, at.y, kRadius * 0.5f, kRadius * 2.2f, look::alpha (ink, 0.5f), look::alpha (ink, 0.f)));
            nvgFill (vg);
            nvgBeginPath (vg);
            nvgCircle (vg, at.x, at.y, kRadius);
            nvgFillPaint (vg, nvgRadialGradient (vg, at.x - 2, at.y - 2, 0, kRadius * 1.4f, hex (0xffffff), ink));
            nvgFill (vg);
        }
        if (t.balls.empty())
            look::txt (vg, box.size.x / 2, box.size.y / 2 - 14, "CLICK TO ADD A BALL", 15, hex (look::phosphor));
        nvgBeginPath (vg);
        for (float y = room.pos.y; y < room.pos.y + room.size.y; y += 2.5f)
            nvgRect (vg, room.pos.x, y, room.size.x, 0.8f);
        nvgFillColor (vg, nvgRGBAf (0, 0, 0, 0.16f));
        nvgFill (vg);
    }
};

// La consola: la lista de pelotas y, abajo, las notas del suelo
struct BounceConsole : ListConsole
{
    Keys keys;
    BounceModule* mod() { return static_cast<BounceModule*> (m); }
    BounceTool& tool() { return m ? mod()->tool : BounceModule::demo(); }
    BounceBall& ball (int i) { return tool().balls[(size_t) i]; }
    int count() override { return (int) tool().balls.size(); }
    int& colour (int i) override { return ball (i).colour; }
    unsigned& outs (int i) override { return ball (i).outs; }
    const char* head (int c) override { return c == 0 ? "HEIGHT" : c == 1 ? "GRAV" : "SIDE"; }
    std::string value (int i, int c) override
    {
        const auto& b = ball (i);
        return c == 0 ? string::f ("%d%%", (int) std::round (b.h * 100.f)) : c == 1 ? string::f ("x%.2g", bounceGravityScale (b.gravity)) : std::abs (b.vx) < 0.01f ? "0" : string::f ("%+.2g", b.vx);
    }
    float get (int i, int c) override { const auto& b = ball (i); return c == 0 ? b.h : c == 1 ? b.gravity : b.vx; }
    void set (int i, int c, float from, float pixels, bool) override
    {
        auto& b = ball (i);
        if (c == 0) b.h = clamp (from + pixels * 0.005f, 0.02f, 1.f);
        if (c == 1) b.gravity = clamp (from + pixels * 0.005f, 0.f, 1.f);
        if (c == 2) { b.vx = clamp (from + pixels * 0.02f, -2.f, 2.f); if (std::abs (b.vx) < 0.03f) b.vx = 0.f; }
    }
    void remove (int i) override { tool().balls.erase (tool().balls.begin() + i); }
    void openMenu (int i) override { openBounceMenu (mod(), i); }
    void icon (NVGcontext* vg, int, math::Vec c, NVGcolor ink) override { nvgBeginPath (vg); nvgCircle (vg, c.x, c.y, 5.f); nvgFillColor (vg, ink); nvgFill (vg); }
    void clickTop (math::Vec p) override
    {
        if (p.x < 246)
            return;
        Edit ed (m, "clear");
        tool().balls.clear();
    }
    void drawTop (NVGcontext* vg) override
    {
        look::txt (vg, 2, 10, "CLICK IN THE BOX TO ADD A BALL", 14, hex (look::dim), -1);
        look::button (vg, math::Rect (248, 0, 56, 20), "CLEAR", false, 14);
    }
    // 0 ESCALA/ACORDE, 1 tono, 2 cual, 3 octava, 4 cuantas octavas
    math::Rect lowRect (int i) const
    {
        static const float x[] = { 0, 50, 80, 206, 256 }, w[] = { 48, 28, 124, 48, 48 };
        return math::Rect (x[i], 167, w[i], 16);
    }
    bool clickLow (math::Vec p) override
    {
        if (keys.clickOctave (p))
            return false;
        if (const int key = keys.at (p); key >= 0) // una tecla: la nota mas grave del suelo
        {
            edit.reset (new Edit (m, "key"));
            dragLow (p);
            return true;
        }
        auto* o = mod();
        for (int i = 0; i < 5; ++i)
        {
            if (! lowRect (i).contains (p))
                continue;
            if (i == 0) { Edit ed (m, "scale / chord"); tool().chord = ! tool().chord; return false; }
            const bool chord = tool().chord;
            auto field = [=] () -> int& { auto& t = o->tool; return i == 1 ? t.root : i == 2 ? (chord ? t.chordType : t.scale) : i == 3 ? t.octave : t.octaves; };
            const int lo = i > 2 ? 1 : 0, n = i == 1 ? 12 : i == 2 ? (chord ? kBounceChords : kBounceScales) : i == 3 ? 7 : 4;
            auto* menu = createMenu();
            menu->addChild (createMenuLabel (i == 1 ? "Key" : i == 2 ? (chord ? "Chord" : "Scale") : i == 3 ? "Base octave" : "Octave range"));
            for (int k = lo; k < lo + n; ++k)
                menu->addChild (createCheckMenuItem (i == 1 ? kRadarKeyNames[k] : i == 2 ? (chord ? bounceChordName (k) : bounceScaleName (k)) : std::to_string (k), "",
                                                     [=] { return field() == k; }, [=] { Edit ed (o, "floor notes"); field() = k; }));
            return false;
        }
        return false;
    }
    void dragLow (math::Vec p) override
    {
        const int key = keys.at (p);
        if (key < 24)
            return;
        tool().root = key % 12;
        tool().octave = clamp (key / 12 - 1, 1, 7);
        m->publish();
    }
    void drawLow (NVGcontext* vg) override
    {
        const auto& t = tool();
        look::button (vg, lowRect (0), t.chord ? "CHORD" : "SCALE", true, 14);
        look::button (vg, lowRect (1), kRadarKeyNames[t.root], false, 14);
        look::button (vg, lowRect (2), t.chord ? bounceChordName (t.chordType) : bounceScaleName (t.scale), false, 14);
        look::button (vg, lowRect (3), string::f ("OCT. %d", t.octave), false, 14);
        look::button (vg, lowRect (4), string::f ("x%d OCT.", t.octaves), false, 14);
        int notes[64];
        const int n = t.notes (notes, 64);
        keys.draw (vg, hex (look::band), [&] (int key) { return std::find (notes, notes + n, key) != notes + n; });
    }
};

// El dado: pincharlo (o un trigger en su entrada) cambia la direccion y la gravedad de todas. Se enciende al hacerlo.
struct RandomButton : app::Switch
{
    BounceModule* m = nullptr;
    unsigned seen = 0, pressedAt = 0;
    float glow = 0.f, waiting = 0.f;
    int face = 4;
    std::unique_ptr<Edit> edit; // (a mano, se puede deshacer; por cable no, que llenaria el historial)
    RandomButton() { momentary = true; box.size = math::Vec (25, 25); }
    void onDragStart (const DragStartEvent& e) override
    {
        if (m && e.button == GLFW_MOUSE_BUTTON_LEFT && ! edit)
        {
            edit.reset (new Edit (m, "randomize balls"));
            pressedAt = m->engine.copyRandom (m->tool);
            waiting = 0.5f;
        }
        Switch::onDragStart (e);
    }
    void step() override
    {
        Switch::step();
        if (! m)
            return;
        const float dt = (float) APP->window->getLastFrameDuration();
        const unsigned rolls = m->engine.copyRandom (m->tool);
        glow = std::max (0.f, glow - dt * 5.f);
        if (rolls != seen)
        {
            seen = rolls;
            glow = 1.f;
            face = 1 + (face + (int) (random::u32() % 5)) % 6; // (siempre otra cara)
        }
        waiting -= dt;
        if (edit && (rolls != pressedAt || waiting < 0.f))
            edit.reset();
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        const auto r = box.zeroPos().shrink (math::Vec (2, 2));
        look::fill (args.vg, r, nvgLerpRGBA (hex (look::panel), hex (look::band), glow), 4.f);
        look::frame (args.vg, r, hex (look::band), 1.f, 4.f);
        nvgBeginPath (args.vg);
        auto dot = [&] (int x, int y) { nvgCircle (args.vg, 12.5f + 5.2f * x, 12.5f + 5.2f * y, 1.7f); };
        if (face & 1) dot (0, 0);
        if (face > 1) { dot (-1, -1); dot (1, 1); }
        if (face > 3) { dot (1, -1); dot (-1, 1); }
        if (face == 6) { dot (-1, 0); dot (1, 0); }
        nvgFillColor (args.vg, nvgLerpRGBA (hex (look::text), hex (look::onBand), glow));
        nvgFill (args.vg);
    }
};

struct BounceWidget : SeqPanel
{
    BounceWidget (BounceModule* module)
    {
        using M = BounceModule;
        setup (module, "Bounce", "BOUNCE");
        outPanel (module, true);
        place (new BounceScreen, math::Rect (10, 26, 236, 236))->m = module;
        place (new BounceConsole, math::Rect (256, 26, 304, 236))->m = module;
        label (11, 274.5f, "NOTES", 14, -1, look::band);
        param<look::Buttons> (math::Rect (66, 266, 180, 17), M::MODE)->names = { "KEY HIT", "STEP UP", "STEP DOWN" };
        label (262, 274.5f, "CLOCKED: DROP EVERY", 14, -1, look::band);
        param<look::Buttons> (math::Rect (376, 266, 110, 17), M::CYCLE)->names = { "1", "2", "4", "8" };
        label (491, 274.5f, "BARS", 14, -1, look::band);
        knob<look::RunButton> (slot (0), 312, M::RUN, "RUN");
        knob (slot (1), 312, M::BEATS, "BEATS")->dimmed = [=] { return module && ! module->inputs[M::CLOCK_IN].isConnected(); };
        knob (slot (2), 312, M::SECONDS, "FREE")->dimmed = [=] { return module && module->inputs[M::CLOCK_IN].isConnected(); };
        knob (slot (3), 312, M::REST, "BOUNCE");
        knob (slot (4), 312, M::GATE, "LENGTH");
        label (197, 294, "RANDOM");
        in (184, 314.5f, M::RANDOM_IN, "");
        auto* dice = createParamCentered<RandomButton> (math::Vec (210, 314.5f), module, M::RANDOM);
        dice->m = module;
        addParam (dice);
        label (slot (7), 289.5f, "DROP");
        label (slot (7), 297.5f, "OUT");
        out (slot (7), 314.5f, TURN_OUT, "");
        ins ({ "CLOCK", "RESET", "RUN", "DROP", "V/OCT", "FALL", "BOUNCE", "LENGTH" });
    }
};

Model* modelBounce = createModel<BounceModule, BounceWidget> ("Bounce");
