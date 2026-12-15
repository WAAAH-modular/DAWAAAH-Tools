// RADAR: el secuenciador circular de DAWAAAH! como modulo de VCV Rack.
#include "Seq.h"
#include "RadarEngine.h"

static const char* const kKindNames[] = { "POINT", "LINE", "TRIANGLE", "SQUARE", "RECTANGLE", "PENTAGON", "HEXAGON", "HEPTAGON", "OCTAGON", "NONAGON", "DECAGON", "DODECAGON", "HEXADECAGON" };
static constexpr int kMaxShapes = 32;

struct RadarModule : SeqModule
{
    enum ParamId { RUN, BEATS, SECONDS, GATE, NUM_PARAMS };
    enum InputId { CLOCK_IN, RESET_IN, RUN_IN, TRIG_IN, VOCT_IN, TURN_IN, GATE_IN, SEQ_IN, NUM_INPUTS };

    Radar radar;              // lo que se edita (hilo de la interfaz)
    RadarEngine engine;       // lo que suena
    dsp::SchmittTrigger clockTrig, resetTrig, runTrig, trigTrig;

    void publish() override { engine.publish (radar); }
    int itemCount() override { return (int) radar.editShapes().size(); }
    OutBank& bank() override { return engine; }
    Radar& data() { return radar; }
    static Radar& demo();
    void cloned (RadarSequence&) {}

    RadarModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, kNumOuts, 0);
        configSwitch (RUN, 0.f, 1.f, 1.f, "Radar", { "Stopped", "Running" });
        configParam<TurnQuantity> (BEATS, 0.f, 9.f, 4.f, "Turn length, clocked", " beats")->snapEnabled = true;
        configParam<TurnQuantity> (SECONDS, 0.f, 1.f, 0.7373f, "Turn length, free running");
        configParam (GATE, 0.01f, 1.f, 0.06f, "Gate length", " % of turn", 0.f, 100.f);
        for (int i = 0; i < NUM_PARAMS; ++i)
            paramQuantities[i]->randomizeEnabled = false;
        configInput (CLOCK_IN, "Clock (when patched, turns in tempo)");
        configInput (RESET_IN, "Reset (to the top, chain back to the start)");
        configInput (RUN_IN, "Run / stop (each trigger toggles)");
        configInput (TRIG_IN, "Trigger: one full turn each time");
        configInput (VOCT_IN, "V/OCT (transposes all notes)");
        configInput (TURN_IN, "Turn CV: clocked, 1 V = next value; free, 1 V/OCT speed");
        configInput (GATE_IN, "Length CV (10 V = full turn)");
        configInput (SEQ_IN, "Sequence (0 V = 1, 1 V = 2...)");
        configOuts ("Trigger at the start of each turn");
        start();
    }
    void start()
    {
        radar = Radar {};
        RadarShape s;
        radar.editShapes().push_back (s);
        selected = 0;
        publish();
    }
    void onReset (const ResetEvent& e) override
    {
        Module::onReset (e);
        resetCommon();
        start();
    }

    void process (const ProcessArgs& args) override
    {
        RadarInputs in;
        if (runTrig.process (inputs[RUN_IN].getVoltage(), 0.1f, 1.f))
            params[RUN].setValue (params[RUN].getValue() > 0.5f ? 0.f : 1.f);
        in.run = params[RUN].getValue() > 0.5f;
        in.clockConnected = inputs[CLOCK_IN].isConnected();
        in.clock = clockTrig.process (inputs[CLOCK_IN].getVoltage(), 0.1f, 1.f);
        in.reset = resetTrig.process (inputs[RESET_IN].getVoltage(), 0.1f, 1.f);
        in.trigConnected = inputs[TRIG_IN].isConnected();
        in.trig = trigTrig.process (inputs[TRIG_IN].getVoltage(), 0.1f, 1.f);
        in.pulsesPerBeat = pulsesPerBeat;
        in.polyVoices = polyVoices;
        const float turnCv = inputs[TURN_IN].getVoltage();
        in.beats = kRadarTurnSteps[clamp ((int) std::round (params[BEATS].getValue() + turnCv), 0, 9)];
        if (! in.clockConnected)
            in.seconds = radarTurnSecondsAt (params[SECONDS].getValue()) * (turnCv != 0.f ? std::exp2 (-turnCv) : 1.0);
        in.gate = clamp (params[GATE].getValue() + inputs[GATE_IN].getVoltage() * 0.1f, 0.005f, 1.f);
        if (inputs[SEQ_IN].isConnected())
            in.sequence = std::max (0, (int) std::floor (inputs[SEQ_IN].getVoltage() + 0.05f));
        engine.process (args.sampleTime, in);

        writeOuts (inputs[VOCT_IN].getVoltage());
    }

    // --- Guardar ---
    json_t* dataToJson() override
    {
        json_t* root = json_object();
        json_t* seqs = json_array();
        for (const auto& q : radar.sequences)
        {
            json_t* list = json_array();
            for (const auto& s : q.shapes)
            {
                json_t* j = json_object();
                json_object_set_new (j, "kind", json_integer ((int) s.kind));
                json_object_set_new (j, "rotation", json_real (s.rotation));
                soundToJson (j, s);
                json_array_append_new (list, j);
            }
            json_array_append_new (seqs, list);
        }
        json_object_set_new (root, "sequences", seqs);
        chainToJson (root, radar);
        commonToJson (root);
        return root;
    }
    void dataFromJson (json_t* root) override
    {
        Radar r;
        r.sequences.clear();
        size_t a, b;
        json_t *list, *j;
        json_array_foreach (json_object_get (root, "sequences"), a, list)
        {
            if ((int) r.sequences.size() >= kMaxSequences)
                break;
            RadarSequence q;
            json_array_foreach (list, b, j)
            {
                if ((int) q.shapes.size() >= kMaxShapes)
                    break;
                RadarShape s;
                s.kind = (RadarKind) jsonInt (j, "kind", 3, 0, (int) RadarKind::Count - 1);
                s.rotation = jsonFloat (j, "rotation", 0.f, -100.f, 100.f);
                soundFromJson (j, s);
                q.shapes.push_back (s);
            }
            r.sequences.push_back (q);
        }
        chainFromJson (root, r);
        radar = r;
        commonFromJson (root);
        publish();
    }
};

// Lo que se ve en el buscador de modulos (sin modulo de verdad).
Radar& RadarModule::demo()
{
    static Radar r = [] {
        Radar d;
        auto add = [&] (RadarKind k, float rot, int note, unsigned outs, int colour) {
            RadarShape s;
            s.kind = k; s.rotation = rot; s.note = note; s.outs = outs; s.colour = colour;
            d.editShapes().push_back (s);
        };
        add (RadarKind::Square, 0.f, 36, 1, 0);
        add (RadarKind::Triangle, 1.f / 12, 48, 2, 1);
        add (RadarKind::Pentagon, 0.5f, 55, 4, 2);
        add (RadarKind::Point, 0.6875f, 72, 8 | 16, 4);
        d.editShapes()[2].chord = true;
        d.chainText = "1 1 2x2 3";
        return d;
    }();
    return r;
}

static math::Vec onCircle (math::Vec c, float radius, double turn)
{
    const double a = turn * 2.0 * M_PI;
    return c.plus (math::Vec ((float) std::sin (a), (float) -std::cos (a)).mult (radius));
}
static void shapePath (NVGcontext* vg, const RadarShape& s, math::Vec c, float radius)
{
    double at[kRadarMaxCorners];
    const int n = radarCorners (s, at);
    nvgBeginPath (vg);
    for (int i = 0; i < n; ++i)
    {
        const auto p = onCircle (c, radius, at[i]);
        i == 0 ? nvgMoveTo (vg, p.x, p.y) : nvgLineTo (vg, p.x, p.y);
    }
    if (n > 2)
        nvgClosePath (vg);
}
static void openShapeMenu (RadarModule* m, int index);

// ---------------------------------------------------------------------------------------------------------
// La pantalla
struct RadarScreen : OpaqueWidget
{
    RadarModule* m = nullptr;
    int dragShape = -1, dragCorner = 0;
    math::Vec dragPos;
    std::unique_ptr<Edit> edit;

    const Radar& radar() const { return m ? m->radar : RadarModule::demo(); }
    math::Vec centre() const { return box.size.div (2); }
    float outer() const { return box.size.x * 0.5f - 9.f; }

    // Las figuras que coinciden en algun punto van en anillos distintos.
    static std::vector<int> rings (const std::vector<RadarShape>& shapes)
    {
        std::vector<int> ring;
        std::vector<std::vector<double>> used;
        for (const auto& sh : shapes)
        {
            double c[kRadarMaxCorners];
            const int n = radarCorners (sh, c);
            int r = 0;
            for (;; ++r)
            {
                if (r >= (int) used.size())
                    used.emplace_back();
                bool clash = false;
                for (int i = 0; i < n && ! clash; ++i)
                    for (const double u : used[(size_t) r])
                    {
                        const double d = std::abs (c[i] - u);
                        if (std::min (d, 1.0 - d) < 0.012) { clash = true; break; }
                    }
                if (! clash)
                    break;
            }
            used[(size_t) r].insert (used[(size_t) r].end(), c, c + n);
            ring.push_back (r);
        }
        return ring;
    }
    float ringRadius (int ring, int num) const
    {
        const float out = outer() - 14.f, in = out * 0.42f;
        return in + (num <= 1 ? out * 0.28f : std::min (out * 0.16f, (out - in) / (float) (num - 1)) * (float) ring);
    }
    bool dotAt (math::Vec p, int& shape, int& corner) const
    {
        const auto& shapes = radar().editShapes();
        const auto ring = rings (shapes);
        int num = 0;
        for (int r : ring) num = std::max (num, r + 1);
        float best = 9.f;
        shape = -1;
        for (int i = 0; i < (int) shapes.size(); ++i)
        {
            double at[kRadarMaxCorners];
            const int n = radarCorners (shapes[(size_t) i], at);
            for (int k = 0; k < n; ++k)
            {
                const float d = onCircle (centre(), ringRadius (ring[(size_t) i], num), at[k]).minus (p).norm();
                if (d < best) { best = d; shape = i; corner = k; }
            }
        }
        return shape >= 0;
    }
    // La esquina agarrada se pega a un punto de otra figura o a la rejilla de 1/48 de vuelta.
    static double snap (const std::vector<RadarShape>& shapes, int shape, double at)
    {
        double best = std::round (at * 48.0) / 48.0, dist = 0.75 / 48.0;
        for (int i = 0; i < (int) shapes.size(); ++i)
        {
            if (i == shape)
                continue;
            double o[kRadarMaxCorners];
            const int n = radarCorners (shapes[(size_t) i], o);
            for (int k = 0; k < n; ++k)
            {
                double d = o[k] - (at - std::floor (at));
                d -= std::round (d);
                if (std::abs (d) < dist) { dist = std::abs (d); best = at + d; }
            }
        }
        return best;
    }
    void onButton (const ButtonEvent& e) override
    {
        int s, k;
        if (! m || e.action != GLFW_PRESS || ! dotAt (e.pos, s, k))
            return; // (fuera de los puntos: se arrastra el modulo, como siempre en Rack)
        m->selected = s;
        dragShape = -1;
        if (e.button == GLFW_MOUSE_BUTTON_RIGHT)
            openShapeMenu (m, s);
        else if (e.button == GLFW_MOUSE_BUTTON_LEFT)
        {
            dragShape = s;
            dragCorner = k;
            dragPos = e.pos;
        }
        e.consume (this);
    }
    void onDragMove (const DragMoveEvent& e) override
    {
        if (! m || dragShape < 0 || dragShape >= (int) m->radar.editShapes().size())
            return;
        if (! edit)
            edit.reset (new Edit (m, "rotate shape"));
        dragPos = dragPos.plus (e.mouseDelta.div (getAbsoluteZoom()));
        auto& shapes = m->radar.editShapes();
        auto& sh = shapes[(size_t) dragShape];
        auto base = sh;
        base.rotation = 0.f;
        double at[kRadarMaxCorners];
        radarCorners (base, at);
        const auto d = dragPos.minus (centre());
        double turn = std::atan2 (d.x, -d.y) / (2.0 * M_PI);
        if ((APP->window->getMods() & RACK_MOD_MASK) != RACK_MOD_CTRL) // (con Cmd, libre)
            turn = snap (shapes, dragShape, turn);
        const double rot = turn - at[dragCorner];
        sh.rotation = (float) (rot - std::floor (rot));
        m->publish();
    }
    void onDragEnd (const DragEndEvent&) override { edit.reset(); dragShape = -1; }

    void draw (const DrawArgs& args) override
    {
        auto* vg = args.vg;
        nvgBeginPath (vg);
        nvgRoundedRect (vg, 0, 0, box.size.x, box.size.y, 10.f);
        nvgFillPaint (vg, nvgLinearGradient (vg, 0, 0, box.size.x, box.size.y, hex (0x15191a), hex (0x060807)));
        nvgFill (vg);
        look::frame (vg, box.zeroPos(), hex (0x2a302e), 1.5f, 10.f);
        nvgBeginPath (vg);
        nvgCircle (vg, centre().x, centre().y, outer());
        nvgFillColor (vg, hex (0x020704));
        nvgFill (vg);
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const auto& r = radar();
        const auto c = centre();
        const float out = outer();
        const bool running = ! m || m->params[RadarModule::RUN].getValue() > 0.5f;
        const float phase = m ? m->engine.phase.load() : 0.1f;
        const int playing = m ? m->engine.playing.load() : 0;
        const bool synced = ! m || m->inputs[RadarModule::CLOCK_IN].isConnected();
        const float flick = 0.94f + 0.06f * random::uniform();
        auto ph = [&] (float a) { return hex (look::phosphor, a * flick); };
        auto line = [&] (math::Vec a, math::Vec b, float al, float w) {
            for (int pass = 0; pass < 2; ++pass)
            {
                nvgBeginPath (vg);
                nvgMoveTo (vg, a.x, a.y);
                nvgLineTo (vg, b.x, b.y);
                nvgStrokeWidth (vg, pass ? w : w + 3.f);
                nvgStrokeColor (vg, ph (pass ? al : al * 0.22f));
                nvgStroke (vg);
            }
        };
        // Los pilotos rojos del marco: se enciende el que esta a la altura del barrido.
        for (int i = 0; i < 28; ++i)
        {
            const int side = i / 7;
            const float f = 24.f + ((float) (i % 7) + 0.5f) / 7.f * (box.size.x - 48.f), W = box.size.x;
            const bool vertical = side < 2;
            const math::Vec p = side == 0 ? math::Vec (4.5f, f) : side == 1 ? math::Vec (W - 4.5f, f) : side == 2 ? math::Vec (f, 4.5f) : math::Vec (f, W - 4.5f);
            double d = std::atan2 (p.x - c.x, c.y - p.y) / (2.0 * M_PI) - phase;
            d = std::abs (d - std::round (d));
            const float lit = running ? clamp (1.f - (float) d * 14.f, 0.f, 1.f) : 0.f;
            const auto size = vertical ? math::Vec (5, 2.4f) : math::Vec (2.4f, 5);
            look::fill (vg, math::Rect (p.minus (size.div (2)), size), hex (look::red, 0.25f + 0.75f * lit), 1.f);
        }
        look::txt (vg, 12, box.size.y - 13, synced ? "SYNC" : "FREE", 12.f, hex (look::red), -1);
        look::txt (vg, box.size.x - 12, box.size.y - 13, running ? "TX-ON" : "TX-OFF", 12.f, hex (look::red), 1);
        look::txt (vg, box.size.x - 12, 14, string::f ("SEQ %d", r.edit + 1), 12.f, hex (look::red), 1);
        look::txt (vg, 12, 14, string::f ("SHAPES %d", (int) r.editShapes().size()), 12.f, hex (look::red), -1);

        // El fosforo.
        nvgBeginPath (vg);
        nvgCircle (vg, c.x, c.y, out);
        nvgFillPaint (vg, nvgRadialGradient (vg, c.x, c.y, 0, out, hex (0x16462a, flick), hex (0x020704)));
        nvgFill (vg);
        for (int i = 0; i < 16; ++i)
        {
            const bool main = i % 4 == 0;
            line (onCircle (c, 12.f, i / 16.0), onCircle (c, out - 5.f, i / 16.0), main ? 0.4f : 0.15f, main ? 1.2f : 0.7f);
            line (onCircle (c, out - 1.f, i / 16.0), onCircle (c, out - (main ? 9.f : 5.f), i / 16.0), 0.85f, main ? 1.6f : 1.f);
        }
        const auto& shapes = r.editShapes();
        const auto ring = rings (shapes);
        int num = 0;
        for (int k : ring) num = std::max (num, k + 1);
        auto dashed = [&] (float rad, float al) {
            const int n = std::max (16, (int) (rad * 0.5f));
            nvgBeginPath (vg);
            for (int k = 0; k < n; ++k)
            {
                const float a0 = (float) k / n * 2.f * M_PI, a1 = ((float) k + 0.55f) / n * 2.f * M_PI;
                nvgMoveTo (vg, c.x + rad * std::cos (a0), c.y + rad * std::sin (a0));
                nvgArc (vg, c.x, c.y, rad, a0, a1, NVG_CW);
            }
            nvgStrokeWidth (vg, 1.1f);
            nvgStrokeColor (vg, ph (al));
            nvgStroke (vg);
        };
        for (int k = 0; k < num; ++k)
            dashed (ringRadius (k, num), 0.4f);
        if (num == 0)
            for (float f : { 0.33f, 0.66f }) dashed (out * f, 0.4f);
        for (float inset : { 1.5f, 4.5f })
            for (int pass = 0; pass < 2; ++pass)
            {
                nvgBeginPath (vg);
                nvgCircle (vg, c.x, c.y, out - inset);
                nvgStrokeWidth (vg, pass ? (inset < 2.f ? 1.8f : 1.1f) : 5.f);
                nvgStrokeColor (vg, ph (pass ? 0.9f : 0.15f));
                nvgStroke (vg);
            }
        // El barrido y su estela.
        for (int i = 0; i < 40; ++i)
        {
            const auto a = onCircle (c, out, phase - (i + 1) * 0.006), b = onCircle (c, out, phase - i * 0.006);
            nvgBeginPath (vg);
            nvgMoveTo (vg, c.x, c.y);
            nvgLineTo (vg, a.x, a.y);
            nvgLineTo (vg, b.x, b.y);
            nvgClosePath (vg);
            nvgFillColor (vg, ph (0.3f * std::pow (1.f - (float) i / 40.f, 1.8f)));
            nvgFill (vg);
        }
        line (c, onCircle (c, out, phase), running ? 1.f : 0.35f, 1.8f);

        // Las figuras y sus puntos.
        nvgLineJoin (vg, NVG_MITER);
        for (int i = 0; i < (int) shapes.size(); ++i)
        {
            const auto& sh = shapes[(size_t) i];
            const float rad = ringRadius (ring[(size_t) i], num);
            const bool sel = m ? i == m->selected : i == 0;
            const auto ink = hex (look::track (sh.colour));
            double at[kRadarMaxCorners];
            const int n = radarCorners (sh, at);
            if (n >= 2)
                for (int pass = 0; pass < 3; ++pass)
                {
                    shapePath (vg, sh, c, rad);
                    nvgStrokeWidth (vg, pass == 0 ? 7.f : pass == 1 ? 3.5f : sel ? 2.f : 1.5f);
                    nvgStrokeColor (vg, look::alpha (ink, (pass == 0 ? 0.13f : pass == 1 ? 0.3f : 0.95f) * flick));
                    nvgStroke (vg);
                }
            for (int k = 0; k < n; ++k)
            {
                double since = phase - at[k];
                since -= std::floor (since);
                const float glow = running && playing == r.edit ? std::pow (1.f - (float) since, 6.f) : 0.f;
                const auto p = onCircle (c, rad, at[k]);
                const float bloom = 12.f + 12.f * glow, core = 3.6f + 1.6f * glow;
                auto disc = [&] (float radius) { nvgBeginPath (vg); nvgCircle (vg, p.x, p.y, radius); };
                disc (bloom);
                nvgFillPaint (vg, nvgRadialGradient (vg, p.x, p.y, 0, bloom, ph (0.25f + 0.55f * glow), ph (0.f)));
                nvgFill (vg);
                disc (core + 1.2f);
                nvgFillColor (vg, ink);
                nvgFill (vg);
                disc (core * (0.55f + 0.3f * glow));
                nvgFillColor (vg, hex (0xeaffef));
                nvgFill (vg);
                if (sel)
                {
                    disc (core + 4.f);
                    nvgStrokeColor (vg, ph (0.9f));
                    nvgStrokeWidth (vg, 1.f);
                    nvgStroke (vg);
                }
            }
        }
        // El centro: la secuencia que se ve.
        const math::Rect num1 (c.minus (math::Vec (11, 8)), math::Vec (22, 16));
        look::fill (vg, num1, hex (0x08170d));
        look::frame (vg, num1, ph (0.8f));
        look::txt (vg, c.x, c.y, std::to_string (r.edit + 1), 17.f, ph (1.f));
        if (m && playing >= 0 && playing != r.edit)
            look::txt (vg, c.x, c.y + 18.f, string::f ("PLAYING %d", playing + 1), 12.f, ph (1.f));
        if (shapes.empty())
            look::txt (vg, c.x, c.y - 24.f, "ADD A SHAPE", 15.f, ph (1.f));
        // Lineas de barrido, la franja que baja y el cristal.
        nvgSave (vg);
        nvgBeginPath (vg);
        for (float y = c.y - out; y < c.y + out; y += 2.5f)
        {
            const float half = std::sqrt (std::max (0.f, out * out - (y - c.y) * (y - c.y)));
            nvgRect (vg, c.x - half, y, 2.f * half, 0.8f);
        }
        nvgFillColor (vg, nvgRGBAf (0, 0, 0, 0.16f));
        nvgFill (vg);
        nvgBeginPath (vg);
        nvgCircle (vg, c.x, c.y, out);
        const float roll = c.y - out + (float) std::fmod (system::getTime() * 28.0, 2.0 * out + 40.0) - 20.f;
        nvgFillPaint (vg, nvgBoxGradient (vg, c.x - out * 2, roll - 4, out * 4, 8, 4, 26, ph (0.05f), ph (0.f)));
        nvgFill (vg);
        nvgBeginPath (vg);
        nvgCircle (vg, c.x, c.y, out);
        nvgFillPaint (vg, nvgRadialGradient (vg, c.x, c.y, out * 0.7f, out, nvgRGBAf (0, 0, 0, 0), nvgRGBAf (0, 0, 0, 0.45f)));
        nvgFill (vg);
        nvgRestore (vg);
    }
};

// ---------------------------------------------------------------------------------------------------------
// La consola: arriba, anadir figuras; en la lista, nota, SALIDAS, giro y fuerza
struct RadarConsole : SoundConsole
{
    Radar& radar() { return m ? static_cast<RadarModule*> (m)->radar : RadarModule::demo(); }
    int count() override { return (int) radar().editShapes().size(); }
    RadarShape& sound (int i) override { return radar().editShapes()[(size_t) i]; }
    void remove (int i) override { radar().editShapes().erase (radar().editShapes().begin() + i); }
    void openMenu (int i) override { openShapeMenu (static_cast<RadarModule*> (m), i); }
    const char* head (int c) override { return c == 0 ? "NOTE" : c == 1 ? "ANGLE" : "VEL"; }
    std::string value (int i, int c) override
    {
        const auto& s = sound (i);
        return c == 0 ? soundName (s) : c == 1 ? string::f ("%.4g°", std::round (s.rotation * 3600.f) / 10.f) : string::f ("%d%%", (int) std::round (s.velocity * 100.f));
    }
    float get (int i, int c) override { const auto& s = sound (i); return c == 0 ? (float) s.note : c == 1 ? s.rotation : s.velocity; }
    void set (int i, int c, float from, float pixels, bool fine) override
    {
        auto& s = sound (i);
        if (c == 0)
            return SoundConsole::set (i, c, from, pixels, fine);
        if (c == 2)
        {
            s.velocity = clamp (from + pixels * 0.01f, 0.02f, 1.f);
            return;
        }
        double v = from + pixels / 48.0 / 4.0;
        if (! fine)
            v = std::round (v * 48.0) / 48.0;
        s.rotation = (float) (v - std::floor (v));
    }
    math::Rect kindRect (int k) const { return math::Rect (k * 23.4f, 0, 22.4f, 20); }
    void clickTop (math::Vec p) override
    {
        for (int k = 0; k < (int) RadarKind::Count; ++k)
            if (kindRect (k).contains (p) && count() < kMaxShapes)
            {
                Edit ed (m, "add shape");
                auto& shapes = radar().editShapes();
                RadarShape s;
                s.kind = (RadarKind) k;
                Free free;
                for (const auto& o : shapes)
                    free.add (o.outs, o.colour);
                s.outs = free.outs();
                s.colour = free.colour();
                shapes.push_back (s);
                m->selected = (int) shapes.size() - 1;
                showLast();
                return;
            }
    }
    void drawTop (NVGcontext* vg) override
    {
        for (int k = 0; k < (int) RadarKind::Count; ++k)
        {
            const auto r = kindRect (k);
            look::fill (vg, r, hex (look::panel), 1.5f);
            look::frame (vg, r, hex (look::dim), 1.f, 1.5f);
            RadarShape s;
            s.kind = (RadarKind) k;
            kindIcon (vg, s, r.getCenter(), 6.5f, hex (look::band));
        }
    }
    void icon (NVGcontext* vg, int i, math::Vec c, NVGcolor ink) override { kindIcon (vg, sound (i), c, 6.f, ink); }
    static void kindIcon (NVGcontext* vg, const RadarShape& s, math::Vec c, float radius, NVGcolor ink)
    {
        if (s.kind == RadarKind::Point)
        {
            nvgBeginPath (vg);
            nvgCircle (vg, c.x, c.y, radius * 0.4f);
            nvgFillColor (vg, ink);
            nvgFill (vg);
            return;
        }
        auto up = s; // (el dibujo, sin su giro)
        up.rotation = 0.f;
        shapePath (vg, up, c, radius);
        nvgStrokeColor (vg, ink);
        nvgStrokeWidth (vg, 1.3f);
        nvgStroke (vg);
    }
};

static void openShapeMenu (RadarModule* m, int index)
{
    auto* menu = createMenu();
    auto shape = [=] () -> RadarShape* { auto& s = m->radar.editShapes(); return index < (int) s.size() ? &s[(size_t) index] : nullptr; };
    if (! shape())
        return;
    menu->addChild (createMenuLabel (string::f ("Shape %d", index + 1)));
    outsMenu (menu, m, [=] () -> unsigned* { return shape() ? &shape()->outs : nullptr; });
    menu->addChild (createSubmenuItem ("Shape", "", [=] (Menu* sub) {
        for (int k = 0; k < (int) RadarKind::Count; ++k)
            sub->addChild (createCheckMenuItem (kKindNames[k], "", [=] { return shape() && (int) shape()->kind == k; },
                                                [=] { if (shape()) { Edit ed (m, "shape"); shape()->kind = (RadarKind) k; } }));
    }));
    menu->addChild (createMenuItem ("Duplicate", "", [=] {
        if (! shape() || (int) m->radar.editShapes().size() >= kMaxShapes)
            return;
        Edit ed (m, "duplicate shape");
        const auto copy = *shape();
        m->radar.editShapes().push_back (copy);
        m->selected = (int) m->radar.editShapes().size() - 1;
    }));
    menu->addChild (createMenuItem ("Reset angle", "", [=] { if (shape()) { Edit ed (m, "angle"); shape()->rotation = 0.f; } }));
    menu->addChild (createMenuItem ("Delete", "", [=] { if (shape()) { Edit ed (m, "delete shape"); m->radar.editShapes().erase (m->radar.editShapes().begin() + index); } }));
}

struct RadarWidget : SeqPanel
{
    RadarWidget (RadarModule* module)
    {
        using M = RadarModule;
        setup (module, "Radar", "RADAR");
        labels->boxes.push_back (math::Rect (140, 285, 113, 45));
        outPanel (module, false);
        place (new RadarScreen, math::Rect (10, 26, 236, 236))->m = module;
        place (new RadarConsole, math::Rect (256, 26, 304, 236))->m = module;
        place (new SeqBar<M>, math::Rect (10, 266, 550, 17))->m = module;
        place (new ChainField<M>, math::Rect (190, 266, 255, 17))->m = module;
        knob<look::RunButton> (slot (0), 312, M::RUN, "RUN");
        // (solo manda uno: con reloj, PULSOS; sin el, LIBRE)
        knob (slot (1), 312, M::BEATS, "BEATS")->dimmed = [=] { return module && ! module->inputs[M::CLOCK_IN].isConnected(); };
        knob (slot (2), 312, M::SECONDS, "FREE")->dimmed = [=] { return module && module->inputs[M::CLOCK_IN].isConnected(); };
        knob (slot (3), 312, M::GATE, "LENGTH");
        const char* const names[] = { "V/OCT", "GATE", "VEL", "OUT" };
        label (182.5f, 290.5f, "ALL NOTES OUT", 10.5f, 0, look::amber);
        label (239.5f, 290.5f, "TURN", 10.5f);
        for (int i = 0; i < 4; ++i)
            {
            label (154 + i * 28.5f, 299.5f, names[i], 10.5f);
            out (154 + i * 28.5f, 316.f, POLY_VOCT + i, "");
        }
        ins ({ "CLOCK", "RESET", "RUN", "TRIG", "V/OCT", "TURN", "LENGTH", "SEQ" });
    }
};

Model* modelRadar = createModel<RadarModule, RadarWidget> ("Radar");
