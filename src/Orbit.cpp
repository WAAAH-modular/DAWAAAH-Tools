// ORBITA: el secuenciador de gravedad de DAWAAAH! como modulo de VCV Rack.
#include "Seq.h"
#include "OrbitEngine.h"
#include <deque>
#include <map>

// Las escalas y acordes de LANZAR, los del estudio.
struct ChordType { const char* name; int count; int steps[6]; };
static const ChordType kChordTypes[] = {
    { "MAJ", 3, { 0, 4, 7 } }, { "MIN", 3, { 0, 3, 7 } }, { "7", 4, { 0, 4, 7, 10 } }, { "MAJ7", 4, { 0, 4, 7, 11 } },
    { "MIN7", 4, { 0, 3, 7, 10 } }, { "MIN7B5", 4, { 0, 3, 6, 10 } }, { "DIM7", 4, { 0, 3, 6, 9 } }, { "AUG", 3, { 0, 4, 8 } },
    { "SUS2", 3, { 0, 2, 7 } }, { "SUS4", 3, { 0, 5, 7 } }, { "6", 4, { 0, 4, 7, 9 } }, { "MIN6", 4, { 0, 3, 7, 9 } },
    { "ADD9", 4, { 0, 4, 7, 14 } }, { "9", 5, { 0, 4, 7, 10, 14 } }, { "MAJ9", 5, { 0, 4, 7, 11, 14 } }, { "MIN9", 5, { 0, 3, 7, 10, 14 } },
};
static constexpr int kNumChordTypes = (int) (sizeof (kChordTypes) / sizeof (kChordTypes[0]));
static const char* scaleTypeName (int t, bool full = false)
{
    if (t < kNumChordTypes)
        return kChordTypes[t].name;
    const auto& s = kRadarScales[std::min (kNumRadarScales - 1, t - kNumChordTypes)];
    return full ? s.fullName : s.shortName;
}
static std::vector<int> scaleSteps (int t)
{
    std::vector<int> out;
    if (t < kNumChordTypes)
        out.assign (kChordTypes[t].steps, kChordTypes[t].steps + kChordTypes[t].count);
    else
    {
        const auto& s = kRadarScales[std::min (kNumRadarScales - 1, t - kNumChordTypes)];
        for (int i = 0; i < s.count; ++i)
            out.push_back ((int) std::lround (s.steps[i]));
    }
    return out;
}

struct OrbitModule : SeqModule
{
    enum ParamId { RUN, BEATS, SECONDS, SPEED, SUN, BOUNCE, GATE, NUM_PARAMS };
    enum InputId { CLOCK_IN, RESET_IN, RUN_IN, VOCT_IN, SPEED_IN, SUN_IN, GATE_IN, SEQ_IN, NUM_INPUTS };
    OrbitSystem orbit;
    OrbitEngine engine;
    int scaleRoot = 0, scaleType = 1, scaleCount = 6; // lo de LANZAR (menor)
    dsp::SchmittTrigger clockTrig, resetTrig, runTrig;

    void publish() override { engine.publish (orbit); }
    int itemCount() override { return (int) orbit.editBalls().size(); }
    OutBank& bank() override { return engine; }
    OrbitSystem& data() { return orbit; }
    static OrbitSystem& demo();
    void cloned (OrbitSequence& s) { for (auto& b : s.balls) b.id = orbit.nextId++; } // (los ids no se repiten)

    OrbitModule()
    {
        config (NUM_PARAMS, NUM_INPUTS, kNumOuts, 0);
        configSwitch (RUN, 0.f, 1.f, 1.f, "Orbit", { "Stopped", "Running" });
        configParam<TurnQuantity> (BEATS, 0.f, 9.f, 4.f, "Chain step length, clocked", " beats")->snapEnabled = true;
        configParam<TurnQuantity> (SECONDS, 0.f, 1.f, 0.7373f, "Chain step length, free running");
        configParam (SPEED, std::log2 (0.1f), 2.f, 0.f, "Overall speed", "x", 2.f);
        configParam (SUN, 0.f, 4.f, 1.f, "Sun gravity", "x");
        configParam (BOUNCE, 0.f, 1.f, 0.9f, "Collision bounciness", " %", 0.f, 100.f);
        configParam (GATE, std::log2 (0.01f), 1.f, std::log2 (0.12f), "Gate length", " ms", 2.f, 1000.f);
        for (int i = 0; i < NUM_PARAMS; ++i)
            paramQuantities[i]->randomizeEnabled = false;
        configInput (CLOCK_IN, "Clock (when patched, the chain follows the tempo)");
        configInput (RESET_IN, "Reset (every ball back to its launch point)");
        configInput (RUN_IN, "Run / stop (each trigger toggles)");
        configInput (VOCT_IN, "V/OCT (transposes all notes)");
        configInput (SPEED_IN, "Speed CV (1 V = double)");
        configInput (SUN_IN, "Sun CV (10 V = x4)");
        configInput (GATE_IN, "Length CV (1 V = double)");
        configInput (SEQ_IN, "Sequence (0 V = 1, 1 V = 2...)");
        configOuts ("Trigger at the start of each chain step");
        start();
    }
    void start()
    {
        orbit = demo();
        publish();
    }
    void onReset (const ResetEvent& e) override
    {
        Module::onReset (e);
        resetCommon();
        scaleRoot = 0;
        scaleType = 1;
        scaleCount = 6;
        start();
    }
    void process (const ProcessArgs& args) override
    {
        OrbitInputs in;
        if (runTrig.process (inputs[RUN_IN].getVoltage(), 0.1f, 1.f))
            params[RUN].setValue (params[RUN].getValue() > 0.5f ? 0.f : 1.f);
        in.run = params[RUN].getValue() > 0.5f;
        in.clockConnected = inputs[CLOCK_IN].isConnected();
        in.clock = clockTrig.process (inputs[CLOCK_IN].getVoltage(), 0.1f, 1.f);
        in.reset = resetTrig.process (inputs[RESET_IN].getVoltage(), 0.1f, 1.f);
        in.pulsesPerBeat = pulsesPerBeat;
        in.polyVoices = polyVoices;
        in.beats = kRadarTurnSteps[clamp ((int) std::round (params[BEATS].getValue()), 0, 9)];
        if ((args.frame & 15) == 0) // (los que piden cuentas, cada 16 muestras)
        {
            seconds = radarTurnSecondsAt (params[SECONDS].getValue());
            speed = clamp (std::exp2 (params[SPEED].getValue() + inputs[SPEED_IN].getVoltage()), 0.02f, 8.f);
            gate = clamp (std::exp2 (params[GATE].getValue() + inputs[GATE_IN].getVoltage()), 0.002f, 4.f);
        }
        in.seconds = seconds;
        in.speed = speed;
        in.gate = gate;
        in.sun = clamp (params[SUN].getValue() + inputs[SUN_IN].getVoltage() * 0.4f, 0.f, 4.f);
        in.bounce = params[BOUNCE].getValue();
        if (inputs[SEQ_IN].isConnected())
            in.sequence = std::max (0, (int) std::floor (inputs[SEQ_IN].getVoltage() + 0.05f));
        engine.process (args.sampleTime, in);
        writeOuts (inputs[VOCT_IN].getVoltage());
    }
    double seconds = 2.0;
    float speed = 1.f, gate = 0.12f;

    // Una bolita nueva: sin velocidad, la de una orbita redonda.
    void addBall (math::Vec at, const math::Vec* velocity)
    {
        auto& balls = orbit.editBalls();
        if ((int) balls.size() >= kOrbitMaxBalls)
            return;
        Edit ed (this, "launch ball");
        OrbitBall b;
        b.id = orbit.nextId++;
        const float r = clamp (at.norm(), kOrbitSunRadius + orbitBallRadius (b.mass) + 0.01f, 1.f - orbitBallRadius (b.mass) - 0.01f), a = std::atan2 (at.y, at.x);
        b.x = r * std::cos (a);
        b.y = r * std::sin (a);
        const float v = std::sqrt (0.5f * std::max (0.05f, params[SUN].getValue()) / r);
        b.vx = velocity ? velocity->x : -std::sin (a) * v;
        b.vy = velocity ? velocity->y : std::cos (a) * v;
        Free free;
        for (const auto& o : balls)
            free.add (o.sound.outs, o.sound.colour);
        b.sound.outs = free.outs();
        b.sound.colour = free.colour();
        const auto steps = scaleSteps (scaleType); // (la siguiente nota de la escala elegida arriba)
        const int k = (int) balls.size(), n = (int) steps.size();
        b.sound.note = clamp (60 + scaleRoot + steps[(size_t) (k % n)] + 12 * (k / n), 0, 127);
        balls.push_back (b);
        selected = (int) balls.size() - 1;
    }
    // LANZAR: unas cuantas bolitas al azar, cada una con una nota de la escala.
    void launch()
    {
        Edit ed (this, "launch scale");
        const auto steps = scaleSteps (scaleType);
        auto& balls = orbit.editBalls();
        balls.clear();
        const float sun = 0.5f * params[SUN].getValue();
        for (int k = 0; k < scaleCount; ++k)
        {
            OrbitBall b;
            b.id = orbit.nextId++;
            b.mass = 0.3f * std::pow (4.f / 0.3f, random::uniform());
            b.speed = 0.6f + random::uniform();
            const float rad = orbitBallRadius (b.mass);
            for (int tries = 0; tries < 40; ++tries)
            {
                const float r = 0.3f + 0.55f * random::uniform(), a = random::uniform() * 2.f * M_PI;
                b.x = r * std::cos (a);
                b.y = r * std::sin (a);
                if (std::none_of (balls.begin(), balls.end(), [&] (const OrbitBall& o) { return std::hypot (o.x - b.x, o.y - b.y) < rad + orbitBallRadius (o.mass) + 0.03f; }))
                    break;
            }
            const float r = std::hypot (b.x, b.y), a = std::atan2 (b.y, b.x), around = random::uniform() < 0.3f ? -1.f : 1.f;
            const float v = sun > 0.01f ? std::sqrt (sun / r) * (0.75f + 0.4f * random::uniform()) * around : 0.4f + 0.6f * random::uniform();
            const float dir = sun > 0.01f ? a + (float) M_PI_2 : random::uniform() * 2.f * M_PI;
            b.vx = std::cos (dir) * v;
            b.vy = std::sin (dir) * v;
            const int n = (int) steps.size();
            b.sound.note = clamp (60 + scaleRoot + steps[(size_t) (k % n)] + 12 * (k / n), 0, 127);
            b.sound.colour = k % 8;
            b.sound.outs = 1u << (k % kOuts);
            balls.push_back (b);
        }
    }

    json_t* dataToJson() override
    {
        json_t* root = json_object();
        json_t* seqs = json_array();
        for (const auto& q : orbit.sequences)
        {
            json_t* list = json_array();
            for (const auto& b : q.balls)
            {
                json_t* j = json_object();
                auto f = [&] (const char* k, float v) { json_object_set_new (j, k, json_real (v)); };
                json_object_set_new (j, "id", json_integer (b.id));
                f ("x", b.x); f ("y", b.y); f ("vx", b.vx); f ("vy", b.vy); f ("mass", b.mass); f ("speed", b.speed);
                json_object_set_new (j, "silent", json_boolean (b.silent));
                soundToJson (j, b.sound);
                json_array_append_new (list, j);
            }
            json_array_append_new (seqs, list);
        }
        json_object_set_new (root, "sequences", seqs);
        json_object_set_new (root, "scaleRoot", json_integer (scaleRoot));
        json_object_set_new (root, "scaleType", json_integer (scaleType));
        json_object_set_new (root, "scaleCount", json_integer (scaleCount));
        chainToJson (root, orbit);
        commonToJson (root);
        return root;
    }
    void dataFromJson (json_t* root) override
    {
        OrbitSystem o;
        o.sequences.clear();
        std::map<int, bool> ids;
        size_t a, b;
        json_t *list, *j;
        json_array_foreach (json_object_get (root, "sequences"), a, list)
        {
            if ((int) o.sequences.size() >= kMaxSequences)
                break;
            OrbitSequence q;
            json_array_foreach (list, b, j)
            {
                if ((int) q.balls.size() >= kOrbitMaxBalls)
                    break;
                OrbitBall n;
                n.id = jsonInt (j, "id", o.nextId, 1, 1 << 30);
                while (ids.count (n.id))
                    ++n.id;
                ids[n.id] = true;
                o.nextId = std::max (o.nextId, n.id + 1);
                n.x = jsonFloat (j, "x", 0.5f, -1.f, 1.f);
                n.y = jsonFloat (j, "y", 0.f, -1.f, 1.f);
                n.vx = jsonFloat (j, "vx", 0.f, -8.f, 8.f);
                n.vy = jsonFloat (j, "vy", 1.f, -8.f, 8.f);
                n.mass = jsonFloat (j, "mass", 1.f, 0.1f, 10.f);
                n.speed = jsonFloat (j, "speed", 1.f, 0.1f, 4.f);
                n.silent = json_is_true (json_object_get (j, "silent"));
                soundFromJson (j, n.sound);
                q.balls.push_back (n);
            }
            o.sequences.push_back (q);
        }
        chainFromJson (root, o);
        scaleRoot = jsonInt (root, "scaleRoot", 0, 0, 11);
        scaleType = jsonInt (root, "scaleType", 1, 0, kNumChordTypes + kNumRadarScales - 1);
        scaleCount = jsonInt (root, "scaleCount", 6, 1, kOrbitMaxBalls);
        orbit = o;
        commonFromJson (root);
        publish();
    }
};

// Como empieza: tres bolitas que se cruzan (asi ya suena).
OrbitSystem& OrbitModule::demo()
{
    static OrbitSystem o = [] {
        OrbitSystem d;
        auto add = [&] (float x, float y, float vx, float vy, float mass, int note) {
            OrbitBall b;
            b.id = d.nextId++;
            b.x = x; b.y = y; b.vx = vx; b.vy = vy; b.mass = mass;
            b.sound.note = note;
            b.sound.colour = b.id - 1;
            b.sound.outs = 1u << (b.id - 1);
            d.editBalls().push_back (b);
        };
        add (0.55f, 0.f, 0.f, 0.95f, 1.f, 60);
        add (-0.35f, 0.45f, 0.7f, 0.5f, 2.5f, 63);
        add (0.1f, -0.75f, 0.75f, 0.f, 0.5f, 67);
        return d;
    }();
    return o;
}

static void openBallMenu (OrbitModule* m, int index);

// ---------------------------------------------------------------------------------------------------------
// La pantalla: el sol, las bolitas con su estela y el tirachinas
struct OrbitScreen : OpaqueWidget
{
    OrbitModule* m = nullptr;
    struct Trail { std::deque<math::Vec> points; unsigned hits = 0; float flash = 0.f; bool fresh = true; };
    std::map<int, Trail> trails;
    bool sling = false;
    math::Vec from, to;

    OrbitSystem& orbit() const { return m ? m->orbit : OrbitModule::demo(); }
    math::Vec centre() const { return box.size.div (2); }
    float outer() const { return box.size.x * 0.5f - 9.f; }
    math::Vec screen (float x, float y) const { return centre().plus (math::Vec (x, y).mult (outer())); }
    bool live() const { return m && m->engine.playing.load() == m->orbit.edit; }

    int ballAt (math::Vec p)
    {
        const auto& balls = orbit().editBalls();
        int best = -1;
        float dist = 1.0e9f;
        for (int i = 0; i < (int) balls.size(); ++i)
        {
            const auto& b = balls[(size_t) i];
            math::Vec at = screen (b.x, b.y);
            if (live())
                for (int k = 0; k < m->engine.view.count.load(); ++k)
                    if (m->engine.view.id[(size_t) k].load() == b.id)
                        at = screen (m->engine.view.x[(size_t) k].load(), m->engine.view.y[(size_t) k].load());
            const float d = at.minus (p).norm();
            if (d < orbitBallRadius (b.mass) * outer() + 5.f && d < dist) { dist = d; best = i; }
        }
        return best;
    }
    void onButton (const ButtonEvent& e) override
    {
        sling = sling && e.action != GLFW_PRESS;
        if (! m || e.action != GLFW_PRESS || e.pos.minus (centre()).norm() > outer())
            return; // (fuera del circulo: se arrastra el modulo)
        const int b = ballAt (e.pos);
        if (b >= 0)
            m->selected = b;
        if (e.button == GLFW_MOUSE_BUTTON_RIGHT)
        {
            if (b < 0)
                return;
            openBallMenu (m, b);
        }
        else if (e.button == GLFW_MOUSE_BUTTON_LEFT && b < 0)
        {
            sling = true;
            from = to = e.pos;
        }
        e.consume (this);
    }
    void onDragMove (const DragMoveEvent& e) override
    {
        if (sling)
            to = to.plus (e.mouseDelta.div (getAbsoluteZoom()));
    }
    void onDragEnd (const DragEndEvent&) override
    {
        if (! sling || ! m)
            return;
        sling = false;
        // Sale de donde se pulso, hacia el lado contrario del tiron (mas tiron, mas rapida). Sin tiron: en circulo.
        const auto pull = from.minus (to);
        const auto v = pull.div (outer()).mult (3.f);
        m->addBall (from.minus (centre()).div (outer()), pull.norm() > 4.f ? &v : nullptr);
    }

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
        nvgFillColor (vg, hex (0x020805));
        nvgFill (vg);
    }
    static void ball (NVGcontext* vg, math::Vec p, float r, NVGcolor ink, bool silent)
    {
        nvgBeginPath (vg);
        nvgCircle (vg, p.x, p.y, r);
        if (silent)
        {
            nvgStrokeColor (vg, ink);
            nvgStrokeWidth (vg, 1.4f);
            nvgStroke (vg);
            return;
        }
        nvgFillPaint (vg, nvgRadialGradient (vg, p.x - r * 0.35f, p.y - r * 0.35f, 0, r * 1.5f, nvgLerpRGBA (ink, hex (0xffffff, ink.a), 0.6f), ink));
        nvgFill (vg);
    }
    static void disc (NVGcontext* vg, math::Vec p, float r, NVGpaint paint)
    {
        nvgBeginPath (vg);
        nvgCircle (vg, p.x, p.y, r);
        nvgFillPaint (vg, paint);
        nvgFill (vg);
    }
    static void ring (NVGcontext* vg, math::Vec p, float r, NVGcolor c, float w)
    {
        nvgBeginPath (vg);
        nvgCircle (vg, p.x, p.y, r);
        nvgStrokeColor (vg, c);
        nvgStrokeWidth (vg, w);
        nvgStroke (vg);
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        const auto& o = orbit();
        const auto c = centre();
        const float out = outer(), flick = 0.95f + 0.05f * random::uniform(), dt = (float) APP->window->getLastFrameDuration();
        const int playing = m ? m->engine.playing.load() : o.edit;
        const bool running = ! m || m->params[OrbitModule::RUN].getValue() > 0.5f;
        look::txt (vg, 12, 14, string::f ("BALLS %d", (int) o.editBalls().size()), 12.f, hex (look::red), -1);
        look::txt (vg, box.size.x - 12, 14, string::f ("SEQ %d", o.edit + 1), 12.f, hex (look::red), 1);
        look::txt (vg, 12, box.size.y - 13, ! m || m->inputs[OrbitModule::CLOCK_IN].isConnected() ? "SYNC" : "FREE", 12.f, hex (look::red), -1);
        look::txt (vg, box.size.x - 12, box.size.y - 13, running ? "TX-ON" : "TX-OFF", 12.f, hex (look::red), 1);

        disc (vg, c, out, nvgRadialGradient (vg, c.x, c.y, 0, out, hex (0x174a2f, flick), hex (0x020805)));
        for (const float k : { 0.25f, 0.5f, 0.75f })
            ring (vg, c, out * k, hex (look::dim, 0.35f), 1.f);
        ring (vg, c, out - 1.f, hex (look::phosphor, 0.16f), 5.f);
        ring (vg, c, out - 1.f, hex (look::phosphor, 0.75f), 1.5f);
        // El sol: mas grande su resplandor cuanto mas fuerte tira.
        const float sun = m ? clamp (m->params[OrbitModule::SUN].getValue() + m->inputs[OrbitModule::SUN_IN].getVoltage() * 0.4f, 0.f, 4.f) : 1.f;
        const float sunR = kOrbitSunRadius * out, glow = sunR * (2.f + 1.2f * sun);
        disc (vg, c, glow, nvgRadialGradient (vg, c.x, c.y, sunR * 0.5f, glow, hex (look::amber, 0.5f * flick), hex (look::amber, 0.f)));
        disc (vg, c, sunR, nvgRadialGradient (vg, c.x, c.y, 0, sunR, hex (0xffe2ae, flick), hex (look::amber, flick)));
        look::txt (vg, c.x, c.y, playing >= 0 ? std::to_string (playing + 1) : "-", 16.f, hex (look::bg));

        const auto& seen = o.editBalls();
        const int selectedId = m && m->selected < (int) seen.size() ? seen[(size_t) m->selected].id : -1;
        if (! live())
            for (const auto& b : seen) // no suena: apagadas (en el buscador, no), donde se lanzaron y hacia donde
            {
                const auto p = screen (b.x, b.y);
                const auto ink = hex (look::track (b.sound.colour), m ? 0.45f : 1.f);
                nvgBeginPath (vg);
                if (m)
                {
                    nvgMoveTo (vg, p.x, p.y);
                    nvgLineTo (vg, p.x + b.vx * out * 0.15f, p.y + b.vy * out * 0.15f);
                }
                else // (la estela de mentira del buscador)
                {
                    const float r = std::hypot (b.x, b.y) * out, a = std::atan2 (b.y, b.x);
                    nvgArc (vg, c.x, c.y, r, a, a - 1.1f, NVG_CCW);
                }
                nvgStrokeColor (vg, look::alpha (ink, 0.6f));
                nvgStrokeWidth (vg, 1.4f);
                nvgStroke (vg);
                ball (vg, p, orbitBallRadius (b.mass) * out, ink, b.silent);
                if (b.id == selectedId)
                    ring (vg, p, orbitBallRadius (b.mass) * out + 3.f, hex (look::text, 0.8f), 1.f);
            }
        if (m)
        {
            for (auto& t : trails)
                t.second.fresh = false;
            const auto& view = m->engine.view;
            for (int i = 0, n = view.count.load (std::memory_order_acquire); i < n; ++i)
            {
                const int id = view.id[(size_t) i].load();
                const auto* b = o.ballById (id);
                if (b == nullptr)
                    continue;
                const bool known = trails.count (id) > 0;
                auto& t = trails[id];
                t.fresh = true;
                const math::Vec at (view.x[(size_t) i].load(), view.y[(size_t) i].load());
                const unsigned hits = view.hits[(size_t) i].load();
                if (known && hits != t.hits)
                    t.flash = 1.f;
                t.hits = hits;
                if (! t.points.empty() && t.points.front().minus (at).norm() > 0.4f) // (salto: ha vuelto a empezar)
                    t.points.clear();
                t.points.push_front (at);
                if (t.points.size() > 36)
                    t.points.pop_back();
                const auto ink = hex (look::track (b->sound.colour));
                for (size_t k = 1; k < t.points.size(); ++k)
                {
                    const float fade = 1.f - (float) k / t.points.size();
                    const auto p = screen (t.points[k - 1].x, t.points[k - 1].y), q = screen (t.points[k].x, t.points[k].y);
                    nvgBeginPath (vg);
                    nvgMoveTo (vg, p.x, p.y);
                    nvgLineTo (vg, q.x, q.y);
                    nvgStrokeColor (vg, look::alpha (ink, 0.55f * fade * fade * flick));
                    nvgStrokeWidth (vg, 0.8f + 1.6f * fade);
                    nvgStroke (vg);
                }
                const auto p = screen (at.x, at.y);
                const float rad = orbitBallRadius (b->mass) * out;
                if (t.flash > 0.f)
                {
                    const float halo = rad * (1.6f + 2.2f * (1.f - t.flash));
                    disc (vg, p, halo, nvgRadialGradient (vg, p.x, p.y, 0, halo, look::alpha (ink, 0.6f * t.flash), look::alpha (ink, 0.f)));
                    ring (vg, p, halo, look::alpha (ink, 0.6f * t.flash), 1.5f);
                }
                ball (vg, p, rad, nvgLerpRGBA (ink, hex (0xffffff), 0.6f * t.flash), b->silent);
                if (id == selectedId)
                    ring (vg, p, rad + 3.f, hex (look::text), 1.f);
                t.flash = std::max (0.f, t.flash - dt / 0.35f);
            }
            for (auto it = trails.begin(); it != trails.end();)
                it = it->second.fresh ? std::next (it) : trails.erase (it);
        }
        if (sling) // el tirachinas: la goma y hacia donde saldra
        {
            const auto shot = from.plus (from.minus (to));
            nvgBeginPath (vg);
            nvgMoveTo (vg, from.x, from.y);
            nvgLineTo (vg, to.x, to.y);
            nvgStrokeColor (vg, hex (look::text, 0.5f));
            nvgStrokeWidth (vg, 1.f);
            nvgStroke (vg);
            nvgBeginPath (vg);
            nvgMoveTo (vg, from.x, from.y);
            nvgLineTo (vg, shot.x, shot.y);
            nvgStrokeColor (vg, hex (look::text));
            nvgStrokeWidth (vg, 1.8f);
            nvgStroke (vg);
            ring (vg, from, orbitBallRadius (1.f) * out, hex (look::text), 1.3f);
            ring (vg, shot, 2.5f, hex (look::text), 1.5f);
        }
        else if (seen.empty())
            look::txt (vg, c.x, c.y + out * 0.55f, "DRAG AND RELEASE TO LAUNCH", 13, hex (look::phosphor));
        nvgBeginPath (vg);
        for (float y = c.y - out; y < c.y + out; y += 2.5f)
        {
            const float half = std::sqrt (std::max (0.f, out * out - (y - c.y) * (y - c.y)));
            nvgRect (vg, c.x - half, y, 2.f * half, 0.8f);
        }
        nvgFillColor (vg, nvgRGBAf (0, 0, 0, 0.16f));
        nvgFill (vg);
        disc (vg, c, out, nvgRadialGradient (vg, c.x, c.y, out * 0.7f, out, nvgRGBAf (0, 0, 0, 0), nvgRGBAf (0, 0, 0, 0.45f)));
    }
};

// ---------------------------------------------------------------------------------------------------------
// La consola: arriba, LANZAR una escala; en la lista, nota, SALIDAS, peso y velocidad
struct OrbitConsole : SoundConsole
{
    OrbitModule* mod() { return static_cast<OrbitModule*> (m); }
    OrbitSystem& orbit() { return m ? mod()->orbit : OrbitModule::demo(); }
    int count() override { return (int) orbit().editBalls().size(); }
    OrbitBall& ball (int i) { return orbit().editBalls()[(size_t) i]; }
    RadarShape& sound (int i) override { return ball (i).sound; }
    void remove (int i) override { orbit().editBalls().erase (orbit().editBalls().begin() + i); }
    void openMenu (int i) override { openBallMenu (mod(), i); }
    const char* head (int c) override { return c == 0 ? "NOTE" : c == 1 ? "MASS" : "SPEED"; }
    std::string value (int i, int c) override
    {
        const auto& b = ball (i);
        return c == 0 ? (b.silent ? "(" + soundName (b.sound) + ")" : soundName (b.sound)) : string::f ("x%.2g", c == 1 ? b.mass : b.speed);
    }
    float get (int i, int c) override { return c == 0 ? (float) ball (i).sound.note : c == 1 ? ball (i).mass : ball (i).speed; }
    void set (int i, int c, float from, float pixels, bool fine) override
    {
        if (c == 0) SoundConsole::set (i, c, from, pixels, fine);
        if (c == 1) ball (i).mass = clamp (from * std::exp2 (pixels / 40.f), 0.1f, 10.f);
        if (c == 2) ball (i).speed = clamp (from * std::exp2 (pixels / 60.f), 0.1f, 4.f);
    }
    void icon (NVGcontext* vg, int i, math::Vec c, NVGcolor ink) override { OrbitScreen::ball (vg, c, clamp (orbitBallRadius (ball (i).mass) * 90.f, 2.5f, 6.5f), ink, ball (i).silent); }
    // 0 tono, 1 escala, 2 <, 3 cuantas, 4 >, 5 LANZAR, 6 VACIAR
    math::Rect topRect (int i) const
    {
        static const float x[] = { 0, 30, 116, 133, 155, 178, 248 }, w[] = { 28, 84, 15, 22, 15, 68, 56 };
        return math::Rect (x[i], 0, w[i], 20);
    }
    void clickTop (math::Vec p) override
    {
        auto* o = mod();
        for (int i = 0; i < 7; ++i)
        {
            if (! topRect (i).contains (p))
                continue;
            if (i == 2) o->scaleCount = std::max (1, o->scaleCount - 1);
            if (i == 4) o->scaleCount = std::min (kOrbitMaxBalls, o->scaleCount + 1);
            if (i == 5) o->launch();
            if (i == 6) { Edit ed (m, "clear"); orbit().editBalls().clear(); }
            if (i > 1)
                return;
            auto* menu = createMenu();
            menu->addChild (createMenuLabel (i == 0 ? "Key" : "Scale or chord"));
            for (int k = 0; k < (i == 0 ? 12 : kNumChordTypes + kNumRadarScales); ++k)
                menu->addChild (createCheckMenuItem (i == 0 ? kRadarKeyNames[k] : scaleTypeName (k, true), "", [=] { return (i == 0 ? o->scaleRoot : o->scaleType) == k; },
                                                     [=] { (i == 0 ? o->scaleRoot : o->scaleType) = k; }));
            return;
        }
    }
    void drawTop (NVGcontext* vg) override
    {
        const int root = m ? mod()->scaleRoot : 0, type = m ? mod()->scaleType : 1, n = m ? mod()->scaleCount : 6;
        look::button (vg, topRect (0), kRadarKeyNames[root], false, 14);
        look::button (vg, topRect (1), scaleTypeName (type), false, 14);
        look::button (vg, topRect (2), "<", false, 14);
        look::txt (vg, topRect (3).getCenter().x, 10, std::to_string (n), 15, hex (look::text));
        look::button (vg, topRect (4), ">", false, 14);
        look::button (vg, topRect (5), "LAUNCH", true, 15);
        look::button (vg, topRect (6), "CLEAR", false, 14);
    }
};

static void openBallMenu (OrbitModule* m, int index)
{
    auto ball = [=] () -> OrbitBall* { auto& b = m->orbit.editBalls(); return index < (int) b.size() ? &b[(size_t) index] : nullptr; };
    if (! ball())
        return;
    auto* menu = createMenu();
    menu->addChild (createMenuLabel (string::f ("Ball %d", index + 1)));
    outsMenu (menu, m, [=] () -> unsigned* { return ball() ? &ball()->sound.outs : nullptr; });
    menu->addChild (createCheckMenuItem ("Silent (only pushes)", "", [=] { return ball() && ball()->silent; }, [=] { if (ball()) { Edit ed (m, "silent"); ball()->silent = ! ball()->silent; } }));
    menu->addChild (createSubmenuItem ("Velocity", "", [=] (Menu* sub) {
        for (int v : { 100, 80, 60, 40, 20 })
            sub->addChild (createCheckMenuItem (string::f ("%d %%", v), "", [=] { return ball() && std::abs (ball()->sound.velocity * 100.f - v) < 1.f; },
                                                [=] { if (ball()) { Edit ed (m, "velocity"); ball()->sound.velocity = v / 100.f; } }));
    }));
    menu->addChild (createMenuItem ("Delete", "", [=] { if (ball()) { Edit ed (m, "delete ball"); m->orbit.editBalls().erase (m->orbit.editBalls().begin() + index); } }));
}

struct OrbitWidget : SeqPanel
{
    OrbitWidget (OrbitModule* module)
    {
        using M = OrbitModule;
        setup (module, "Orbit", "ORBIT");
        outPanel (module, true);
        place (new OrbitScreen, math::Rect (10, 26, 236, 236))->m = module;
        place (new OrbitConsole, math::Rect (256, 26, 304, 236))->m = module;
        place (new SeqBar<M>, math::Rect (10, 266, 550, 17))->m = module;
        place (new ChainField<M>, math::Rect (190, 266, 255, 17))->m = module;
        knob<look::RunButton> (slot (0), 312, M::RUN, "RUN");
        knob (slot (1), 312, M::BEATS, "BEATS")->dimmed = [=] { return module && ! module->inputs[M::CLOCK_IN].isConnected(); };
        knob (slot (2), 312, M::SECONDS, "FREE")->dimmed = [=] { return module && module->inputs[M::CLOCK_IN].isConnected(); };
        knob (slot (3), 312, M::SPEED, "SPEED");
        knob (slot (4), 312, M::SUN, "SUN");
        knob (slot (5), 312, M::BOUNCE, "BOUNCE");
        knob (slot (6), 312, M::GATE, "LENGTH");
        label (slot (7), 289.5f, "STEP");
        label (slot (7), 297.5f, "OUT");
        out (slot (7), 314.5f, TURN_OUT, "");
        ins ({ "CLOCK", "RESET", "RUN", "V/OCT", "SPEED", "SUN", "LENGTH", "SEQ" });
    }
};

Model* modelOrbit = createModel<OrbitModule, OrbitWidget> ("Orbit");
