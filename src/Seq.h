// Lo que comparten los modulos de notas (RADAR, ORBITA, REBOTES): las 8 salidas, deshacer, la lista con sus salidas,
// la nota o el acorde con su teclado, y las secuencias con su cadena.
#pragma once
#include "Look.h"
#include "Common.h"
using namespace waaah;
using look::hex;

// Las salidas: las mismas y en el mismo orden en los tres.
enum OutId { GATE_OUT = 0, TRIG_OUT = GATE_OUT + kOuts, VOCT_OUT = TRIG_OUT + kOuts, POLY_VOCT = VOCT_OUT + kOuts, POLY_GATE, POLY_VEL, TURN_OUT, kNumOuts };

inline std::string noteName (int n) { return std::string (kRadarKeyNames[((n % 12) + 12) % 12]) + std::to_string (n / 12 - 1); }
inline std::string soundName (const RadarShape& s)
{
    return s.chord ? radarChordName (s.key, s.scale, s.degree, s.inversion, s.tension, s.chordNotes) : noteName (s.note);
}

struct SeqModule : Module
{
    std::atomic<int> pulsesPerBeat { 1 }, polyVoices { 8 };
    std::atomic<bool> velocityGates { false };
    int selected = 0; // lo elegido en la lista
    virtual void publish() = 0;
    virtual int itemCount() = 0;
    virtual OutBank& bank() = 0;

    void configOuts (const char* turn)
    {
        for (int i = 0; i < kOuts; ++i)
        {
            configOutput (GATE_OUT + i, string::f ("Gate %d", i + 1));
            configOutput (TRIG_OUT + i, string::f ("Trigger %d", i + 1));
            configOutput (VOCT_OUT + i, string::f ("V/OCT %d (polyphonic with chords)", i + 1));
        }
        configOutput (POLY_VOCT, "All notes: polyphonic V/OCT");
        configOutput (POLY_GATE, "All notes: polyphonic gate");
        configOutput (POLY_VEL, "All notes: velocity (0-10 V)");
        configOutput (TURN_OUT, turn);
    }
    void writeOuts (float shift)
    {
        auto& b = bank();
        for (int i = 0; i < kOuts; ++i)
        {
            const auto& o = b.outs[(size_t) i];
            outputs[GATE_OUT + i].setVoltage (o.gateLeft > 0.0 && o.gap <= 0.0 ? (velocityGates ? 10.f * o.velocity : 10.f) : 0.f);
            outputs[TRIG_OUT + i].setVoltage (o.trigLeft > 0.0 ? 10.f : 0.f);
            outputs[VOCT_OUT + i].setChannels (o.channels);
            for (int c = 0; c < o.channels; ++c)
                outputs[VOCT_OUT + i].setVoltage (o.volts[c] + shift, c);
        }
        const int n = polyVoices;
        for (int id : { (int) POLY_VOCT, (int) POLY_GATE, (int) POLY_VEL })
            outputs[id].setChannels (n);
        for (int c = 0; c < n; ++c)
        {
            const auto& v = b.voices[(size_t) c];
            outputs[POLY_VOCT].setVoltage (v.volts + shift, c);
            outputs[POLY_GATE].setVoltage (v.left > 0.0 && v.gap <= 0.0 ? 10.f : 0.f, c);
            outputs[POLY_VEL].setVoltage (10.f * v.velocity, c);
        }
        outputs[TURN_OUT].setVoltage (b.turnPulse > 0.0 ? 10.f : 0.f);
    }
    void resetCommon()
    {
        pulsesPerBeat = 1;
        polyVoices = 8;
        velocityGates = false;
        selected = 0;
    }
    void commonToJson (json_t* root)
    {
        json_object_set_new (root, "pulsesPerBeat", json_integer (pulsesPerBeat));
        json_object_set_new (root, "polyVoices", json_integer (polyVoices));
        json_object_set_new (root, "velocityGates", json_boolean (velocityGates));
    }
    void commonFromJson (json_t* root)
    {
        if (json_t* v = json_object_get (root, "pulsesPerBeat"))
            pulsesPerBeat = clamp ((int) json_integer_value (v), 1, 96);
        if (json_t* v = json_object_get (root, "polyVoices"))
            polyVoices = clamp ((int) json_integer_value (v), 1, kMaxVoices);
        velocityGates = json_is_true (json_object_get (root, "velocityGates"));
        selected = clamp (selected, 0, std::max (0, itemCount() - 1));
    }
};

// Leer y escribir el estado.
inline int jsonInt (json_t* j, const char* k, int def, int lo, int hi) { json_t* v = json_object_get (j, k); return v ? (int) std::min ((double) hi, std::max ((double) lo, json_number_value (v))) : def; }
inline float jsonFloat (json_t* j, const char* k, float def, float lo, float hi)
{
    json_t* v = json_object_get (j, k);
    const float x = v ? (float) json_number_value (v) : def;
    return std::isfinite (x) ? clamp (x, lo, hi) : def;
}
inline void soundToJson (json_t* j, const RadarShape& s)
{
    auto i = [&] (const char* k, int v) { json_object_set_new (j, k, json_integer (v)); };
    i ("note", s.note); i ("colour", s.colour); i ("outs", (int) s.outs);
    json_object_set_new (j, "velocity", json_real (s.velocity));
    json_object_set_new (j, "chord", json_boolean (s.chord));
    i ("key", s.key); i ("scale", s.scale); i ("degree", s.degree); i ("inversion", s.inversion); i ("tension", s.tension); i ("notes", s.chordNotes);
}
inline void soundFromJson (json_t* j, RadarShape& s)
{
    s.note = jsonInt (j, "note", 60, 0, 127);
    s.colour = jsonInt (j, "colour", 0, 0, 7);
    s.outs = (unsigned) jsonInt (j, "outs", 1, 0, 255);
    s.velocity = jsonFloat (j, "velocity", 0.8f, 0.02f, 1.f);
    s.chord = json_is_true (json_object_get (j, "chord"));
    s.key = jsonInt (j, "key", 0, 0, 11);
    s.scale = jsonInt (j, "scale", 0, 0, kNumRadarScales - 1);
    s.degree = jsonInt (j, "degree", 0, 0, 6);
    s.inversion = jsonInt (j, "inversion", 0, 0, 4);
    s.tension = jsonInt (j, "tension", 0, 0, kRadarNumTensions - 1);
    s.chordNotes = jsonInt (j, "notes", 0, 0, kRadarMaxChord);
}
template <class D> void chainToJson (json_t* root, const D& d)
{
    json_object_set_new (root, "edit", json_integer (d.edit));
    json_object_set_new (root, "chain", json_string (d.chainText.c_str()));
    json_object_set_new (root, "order", json_integer ((int) d.order));
    json_object_set_new (root, "chainOn", json_boolean (d.chainOn));
}
template <class D> void chainFromJson (json_t* root, D& d)
{
    if (d.sequences.empty())
        d.sequences.emplace_back();
    d.edit = jsonInt (root, "edit", 0, 0, (int) d.sequences.size() - 1);
    if (const char* t = json_string_value (json_object_get (root, "chain")))
        d.chainText = t;
    d.chain = parseRadarChain (d.chainText);
    d.order = (RadarOrder) jsonInt (root, "order", 0, 0, 2);
    if (json_t* v = json_object_get (root, "chainOn"))
        d.chainOn = json_is_true (v);
}
constexpr int kMaxSequences = 64;

// Un cambio que se puede deshacer (Cmd + Z): como estaba el modulo antes y como queda.
struct Edit
{
    SeqModule* m;
    json_t* before;
    std::string name;
    Edit (SeqModule* module, std::string n) : m (module), before (APP->engine->moduleToJson (module)), name (n) {}
    ~Edit()
    {
        m->selected = clamp (m->selected, 0, std::max (0, m->itemCount() - 1));
        m->publish();
        auto* h = new history::ModuleChange;
        h->name = (m->model ? m->model->name + ": " : std::string()) + name;
        h->moduleId = m->id;
        h->oldModuleJ = before;
        h->newModuleJ = APP->engine->moduleToJson (m);
        APP->history->push (h);
    }
};
// Lo que coge algo nuevo: la primera salida y el primer color que no use nadie.
struct Free
{
    unsigned used = 0, colours = 0;
    int count = 0;
    void add (unsigned outs, int colour) { used |= outs; colours |= 1u << colour; ++count; }
    unsigned outs() const { for (int o = 0; o < kOuts; ++o) if (! (used & (1u << o))) return 1u << o; return 1u << (count % kOuts); }
    int colour() const { for (int o = 0; o < 8; ++o) if (! (colours & (1u << o))) return o; return count % 8; }
};

// ---------------------------------------------------------------------------------------------------------
// La lista: cada fila, su color, su primer valor, sus SALIDAS, dos valores mas y la X
struct ListConsole : OpaqueWidget
{
    static constexpr int kRows = 7;
    SeqModule* m = nullptr;
    int scroll = 0;
    int dragColumn = -1; // -1 nada, 0..2 un valor, 3 el teclado
    float acc = 0.f, start = 0.f;
    math::Vec pos;
    std::unique_ptr<Edit> edit;

    virtual int count() = 0;
    virtual int& colour (int i) = 0;
    virtual unsigned& outs (int i) = 0;
    virtual const char* head (int column) = 0;
    virtual std::string value (int i, int column) = 0;
    virtual float get (int i, int column) = 0;
    virtual void set (int i, int column, float from, float pixels, bool fine) = 0;
    virtual void remove (int i) = 0;
    virtual void openMenu (int i) = 0;
    virtual void icon (NVGcontext* vg, int i, math::Vec c, NVGcolor ink) = 0;
    virtual void drawTop (NVGcontext*) {}
    virtual void clickTop (math::Vec) {}
    virtual void drawLow (NVGcontext*) {}
    virtual bool clickLow (math::Vec) { return false; } // (true: se sigue arrastrando por el teclado)
    virtual void dragLow (math::Vec) {}

    int sel() const { return m ? m->selected : 0; }
    math::Rect rowRect (int row) const { return math::Rect (0, 37.f + row * 18.f, box.size.x, 17); }
    math::Rect iconRect (int row) const { return math::Rect (rowRect (row).pos, math::Vec (20, 17)); }
    math::Rect valueRect (int row, int c) const
    {
        return math::Rect (rowRect (row).pos.plus (math::Vec (c == 0 ? 22 : c == 1 ? 202 : 242, 0)), math::Vec (c == 0 ? 66 : 38, 17));
    }
    math::Rect outRect (int row, int o) const { return math::Rect (rowRect (row).pos.plus (math::Vec (91 + o * 13.5f, 1.5f)), math::Vec (12.5f, 14)); }
    math::Rect delRect (int row) const { return math::Rect (rowRect (row).pos.plus (math::Vec (284, 1)), math::Vec (18, 15)); }
    void showLast() { scroll = std::max (0, count() - kRows); }

    void onHoverScroll (const HoverScrollEvent& e) override
    {
        const int max = std::max (0, count() - kRows);
        if (max > 0 && e.pos.y > 20 && e.pos.y < 165)
        {
            scroll = clamp (scroll + (e.scrollDelta.y < 0 ? 1 : -1), 0, max);
            e.consume (this);
        }
    }
    void onButton (const ButtonEvent& e) override
    {
        if (! m || e.action != GLFW_PRESS)
            return;
        dragColumn = -1;
        const bool right = e.button == GLFW_MOUSE_BUTTON_RIGHT;
        if (! right && e.button != GLFW_MOUSE_BUTTON_LEFT)
            return;
        const auto p = e.pos;
        if (p.y < 21 || p.y > 165)
        {
            if (right)
                return;
            e.consume (this);
            if (p.y < 21)
                clickTop (p);
            else if (clickLow (p))
            {
                dragColumn = 3;
                pos = p;
            }
            return;
        }
        scroll = clamp (scroll, 0, std::max (0, count() - kRows));
        for (int row = 0; row < kRows && row + scroll < count(); ++row)
        {
            if (! rowRect (row).contains (p))
                continue;
            const int i = row + scroll;
            m->selected = i;
            e.consume (this);
            if (right)
                return openMenu (i);
            if (delRect (row).contains (p))
            {
                Edit ed (m, "delete");
                remove (i);
                return;
            }
            if (iconRect (row).contains (p)) { Edit ed (m, "color"); colour (i) = (colour (i) + 1) % 8; return; }
            for (int o = 0; o < kOuts; ++o)
                if (outRect (row, o).contains (p)) { Edit ed (m, "outputs"); outs (i) ^= 1u << o; return; }
            for (int c = 0; c < 3; ++c)
                if (valueRect (row, c).contains (p))
                {
                    dragColumn = c;
                    acc = 0.f;
                    start = get (i, c);
                }
            return;
        }
    }
    void onDragMove (const DragMoveEvent& e) override
    {
        if (! m || dragColumn < 0)
            return;
        const auto d = e.mouseDelta.div (getAbsoluteZoom());
        if (dragColumn == 3)
        {
            pos = pos.plus (d);
            dragLow (pos);
            return;
        }
        if (m->selected >= count())
            return;
        if (! edit)
            edit.reset (new Edit (m, string::lowercase (head (dragColumn))));
        const bool fine = (APP->window->getMods() & RACK_MOD_MASK) == RACK_MOD_CTRL;
        acc += (d.x - d.y) * (fine ? 0.1f : 1.f);
        set (m->selected, dragColumn, start, acc, fine);
        m->publish();
    }
    void onDragEnd (const DragEndEvent&) override { edit.reset(); dragColumn = -1; }

    void draw (const DrawArgs& args) override { look::fill (args.vg, math::Rect (0, 22, box.size.x, 142), hex (0x05100a), 2.f); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        drawTop (vg);
        const auto ink0 = hex (look::band);
        look::txt (vg, 23, 30, head (0), 12, ink0, -1);
        look::txt (vg, 145, 30, "OUTPUTS", 12, ink0);
        look::txt (vg, 221, 30, head (1), 12, ink0);
        look::txt (vg, 261, 30, head (2), 12, ink0);
        const int n = count(), first = clamp (scroll, 0, std::max (0, n - kRows));
        for (int row = 0; row < kRows && row + first < n; ++row)
        {
            const int i = row + first;
            const auto ink = hex (look::track (colour (i)));
            if (i == sel())
                look::fill (vg, rowRect (row), hex (look::band, 0.22f), 1.5f);
            icon (vg, i, iconRect (row).getCenter(), ink);
            look::txt (vg, valueRect (row, 0).pos.x + 2, valueRect (row, 0).getCenter().y, value (i, 0), 15, hex (look::text), -1);
            for (int o = 0; o < kOuts; ++o)
            {
                const auto r = outRect (row, o);
                const bool lit = (outs (i) & (1u << o)) != 0;
                look::fill (vg, r, lit ? ink : hex (look::panel), 1.f);
                look::txt (vg, r.getCenter().x, r.getCenter().y, std::to_string (o + 1), 13, lit ? hex (look::onBand) : hex (look::dim));
            }
            for (int c = 1; c < 3; ++c)
                look::txt (vg, valueRect (row, c).getCenter().x, valueRect (row, c).getCenter().y, value (i, c), 14, hex (look::text));
            look::txt (vg, delRect (row).getCenter().x, delRect (row).getCenter().y, "X", 15, hex (look::red));
        }
        if (n > kRows)
        {
            const float h = 126.f * kRows / n;
            look::fill (vg, math::Rect (box.size.x - 2, 37 + (126.f - h) * first / (n - kRows), 2, h), hex (look::band), 1.f);
        }
        drawLow (vg);
    }
};

// El teclado de abajo (29 blancas), con lo que se enciende.
struct Keys
{
    static constexpr int kWhite = 29;
    int octave = 2; // la primera (C2)
    math::Rect box { 14, 187, 276, 49 };
    static constexpr int white[7] = { 0, 2, 4, 5, 7, 9, 11 };
    math::Rect octRect (bool up) const { return math::Rect (up ? box.pos.x + box.size.x + 1 : 0, box.pos.y, 13, box.size.y); }
    bool clickOctave (math::Vec p)
    {
        for (bool up : { false, true })
            if (octRect (up).contains (p))
            {
                octave = clamp (octave + (up ? 1 : -1), -1, 5);
                return true;
            }
        return false;
    }
    int at (math::Vec p) const // la nota de la tecla (-1: ninguna)
    {
        static const int w7[] = { 0, 2, 4, 5, 7, 9, 11 };
        if (! box.contains (p))
            return -1;
        const float w = box.size.x / kWhite, x = p.x - box.pos.x;
        if (p.y < box.pos.y + box.size.y * 0.6f)
            for (int i = 0; i < kWhite - 1; ++i)
            {
                const int d = i % 7;
                if (d != 2 && d != 6 && std::abs (x - (i + 1) * w) < w * 0.32f)
                    return (octave + 1 + i / 7) * 12 + w7[d] + 1;
            }
        const int i = clamp ((int) (x / w), 0, kWhite - 1);
        return (octave + 1 + i / 7) * 12 + w7[i % 7];
    }
    template <typename F> void draw (NVGcontext* vg, NVGcolor ink, F lit) const
    {
        static const int w7[] = { 0, 2, 4, 5, 7, 9, 11 };
        const float w = box.size.x / kWhite;
        for (int i = 0; i < kWhite; ++i)
        {
            const int key = (octave + 1 + i / 7) * 12 + w7[i % 7];
            look::fill (vg, math::Rect (box.pos.x + i * w, box.pos.y, w - 0.8f, box.size.y), lit (key) ? ink : hex (0x9fc9ae), 1.f);
            if (i % 7 == 0)
                look::txt (vg, box.pos.x + (i + 0.5f) * w, box.pos.y + box.size.y - 6, std::to_string (octave + i / 7), 11, hex (look::onBand));
        }
        for (int i = 0; i < kWhite - 1; ++i)
        {
            const int d = i % 7;
            if (d == 2 || d == 6)
                continue;
            const int key = (octave + 1 + i / 7) * 12 + w7[d] + 1;
            look::fill (vg, math::Rect (box.pos.x + (i + 1) * w - w * 0.32f - 0.4f, box.pos.y, w * 0.64f, box.size.y * 0.6f), lit (key) ? ink : hex (0x071009), 0.8f);
        }
        look::button (vg, octRect (false), "<", false, 15);
        look::button (vg, octRect (true), ">", false, 15);
    }
};

// La lista de cosas con sonido propio: la NOTA o el ACORDE de la elegida, con su teclado.
struct SoundConsole : ListConsole
{
    Keys keys;
    virtual RadarShape& sound (int i) = 0;
    int& colour (int i) override { return sound (i).colour; }
    unsigned& outs (int i) override { return sound (i).outs; }
    const char* head (int c) override { return c == 0 ? "NOTE" : ""; }
    std::string value (int i, int) override { return soundName (sound (i)); }
    float get (int i, int) override { return (float) sound (i).note; }
    void set (int i, int, float from, float pixels, bool) override
    {
        auto& s = sound (i);
        s.note = clamp ((int) from + (int) (pixels / 4.f) * (s.chord ? 12 : 1), 0, 127);
    }
    RadarShape* chosen() { return m && m->selected < count() ? &sound (m->selected) : nullptr; }

    math::Rect chordRect (int i) const // NOTA/ACORDE, escala, grado, tension, inversion, notas
    {
        static const float x[] = { 0, 50, 116, 142, 188, 236, 266 };
        return math::Rect (x[i], 167, x[i + 1] - x[i] - 2, 16);
    }
    void pressKey (int key)
    {
        auto* s = chosen();
        if (! s || key < 0 || key > 127)
            return;
        if (s->chord) // la tecla es la raiz del grado I
        {
            s->key = key % 12;
            s->note = clamp (key - (s->key > 6 ? s->key - 12 : s->key), 0, 127);
        }
        else
            s->note = key;
        m->publish();
    }
    template <typename F> void choose (const char* title, std::vector<std::string> names, int current, F change)
    {
        auto* menu = createMenu();
        menu->addChild (createMenuLabel (title));
        for (int i = 0; i < (int) names.size(); ++i)
            menu->addChild (createCheckMenuItem (names[(size_t) i], "", [=] { return i == current; }, [=] {
                if (auto* s = chosen())
                {
                    Edit ed (m, "chord");
                    change (*s, i);
                }
            }));
    }
    void chordClick (int i)
    {
        auto* s = chosen();
        if (! s)
            return;
        if (i == 0)
        {
            Edit ed (m, "note / chord");
            s->chord = ! s->chord;
            if (s->chord)
            {
                const int k = s->note;
                s->key = k % 12;
                s->note = clamp (k - (s->key > 6 ? s->key - 12 : s->key), 0, 127);
            }
            else
            {
                int p[kRadarMaxChord];
                auto c = *s;
                c.chord = true;
                radarShapePitches (c, p);
                s->note = p[0];
            }
            return;
        }
        if (! s->chord)
            return;
        std::vector<std::string> n;
        switch (i)
        {
            case 1:
                for (const auto& k : kRadarScales) n.push_back (k.fullName);
                return choose ("Scale", n, s->scale, [] (RadarShape& x, int v) { x.scale = v; });
            case 2:
                for (auto* k : kRadarDegreeNames) n.push_back (k);
                return choose ("Degree", n, s->degree, [] (RadarShape& x, int v) { x.degree = v; });
            case 3:
                for (auto* k : kRadarTensionNames) n.push_back (k);
                return choose ("Tension", n, s->tension, [] (RadarShape& x, int v) { x.tension = v; });
            case 4:
                for (auto* k : kRadarInversionNames) n.push_back (k);
                return choose ("Inversion", n, s->inversion, [] (RadarShape& x, int v) { x.inversion = v; });
            case 5:
                return choose ("Number of notes", { "Full chord", "1", "2", "3", "4", "5", "6" }, s->chordNotes, [] (RadarShape& x, int v) { x.chordNotes = v; });
        }
    }
    bool clickLow (math::Vec p) override
    {
        for (int i = 0; i < 6; ++i)
            if (chordRect (i).contains (p))
            {
                chordClick (i);
                return false;
            }
        if (keys.clickOctave (p) || ! keys.box.contains (p) || ! chosen())
            return false;
        edit.reset (new Edit (m, "note"));
        pressKey (keys.at (p));
        return true;
    }
    void dragLow (math::Vec p) override { pressKey (keys.at (p)); }
    void drawLow (NVGcontext* vg) override
    {
        const RadarShape* s = sel() < count() ? &sound (sel()) : nullptr;
        look::button (vg, chordRect (0), s && s->chord ? "CHORD" : "NOTE", s != nullptr, 14);
        if (s && s->chord)
        {
            static const char* const inv[] = { "ROOT", "1ST INV", "2ND INV", "3RD INV", "4TH INV" };
            const std::string t[] = { kRadarScales[s->scale].shortName, kRadarDegreeNames[s->degree], kRadarTensionNames[s->tension], inv[s->inversion],
                                      s->chordNotes > 0 ? std::to_string (s->chordNotes) : std::string ("ALL") };
            for (int i = 0; i < 5; ++i)
                look::button (vg, chordRect (i + 1), t[i], false, i == 4 ? 12 : 13);
        }
        else
            look::txt (vg, 56, 175, s ? "PICK A NOTE ON THE KEYBOARD" : "SELECT ONE IN THE LIST", 14, hex (look::dim), -1);
        if (s)
            look::txt (vg, box.size.x - 2, 175, soundName (*s), 15, hex (look::track (s->colour)), 1);
        int pitches[kRadarMaxChord], n = s ? radarShapePitches (*s, pitches) : 0;
        keys.draw (vg, s ? hex (look::track (s->colour)) : hex (look::band), [&] (int key) { return std::find (pitches, pitches + n, key) != pitches + n; });
    }
};
// Lo que se repite en los menus: las salidas y la fuerza.
template <typename F> void outsMenu (Menu* menu, SeqModule* m, F outs) // outs(): unsigned* (o nullptr)
{
    menu->addChild (createSubmenuItem ("Outputs", "", [=] (Menu* sub) {
        for (int o = 0; o < kOuts; ++o)
            sub->addChild (createCheckMenuItem (string::f ("OUT %d", o + 1), "", [=] { return outs() && (*outs() & (1u << o)); },
                                                [=] { if (outs()) { Edit ed (m, "outputs"); *outs() ^= 1u << o; } }, false, true));
    }));
}

// ---------------------------------------------------------------------------------------------------------
// Las secuencias y la cadena. T: el modulo, con data() (sus secuencias), demo() y cloned (secuencia copiada)
template <class T> struct ChainField : LedDisplayTextField
{
    T* m = nullptr;
    bool syncing = false;
    ChainField()
    {
        fontPath = asset::plugin (pluginInstance, "res/VT323-Regular.ttf");
        color = hex (look::text);
        bgColor = hex (0x05100a);
        textOffset = math::Vec (0, -2);
        multiline = false;
        placeholder = "CHAIN: 1 1 2x4 3";
    }
    void step() override
    {
        const std::string& want = m ? m->data().chainText : T::demo().chainText;
        if (text != want && APP->event->selectedWidget != this)
        {
            syncing = true;
            setText (want);
            syncing = false;
        }
        LedDisplayTextField::step();
    }
    void onChange (const ChangeEvent&) override
    {
        if (! m || syncing)
            return;
        m->data().chainText = text;
        m->data().chain = parseRadarChain (text);
        m->publish();
    }
};
template <class T> struct SeqBar : OpaqueWidget
{
    T* m = nullptr;
    // 0 <  1 numero  2 >  3 +  4 COPIA  5 -   6 ->  7 <-  8 R  9 CADENA si/no
    math::Rect rect (int i) const
    {
        static const float x[] = { 28, 44, 78, 98, 116, 158, 440, 460, 480, 504 }, w[] = { 15, 33, 15, 17, 40, 17, 19, 19, 19, 46 };
        return math::Rect (x[i], 0, w[i], box.size.y);
    }
    void onButton (const ButtonEvent& e) override
    {
        if (! m || e.action != GLFW_PRESS || e.button != GLFW_MOUSE_BUTTON_LEFT)
            return;
        auto& r = m->data();
        const int n = (int) r.sequences.size();
        for (int i = 0; i < 10; ++i)
        {
            if (! rect (i).contains (e.pos))
                continue;
            e.consume (this);
            if (i == 1 || ((i == 3 || i == 4) && n >= kMaxSequences))
                return;
            Edit ed (m, i < 3 ? "change sequence" : i < 6 ? "sequences" : "chain");
            if (i == 0) r.edit = (r.edit + n - 1) % n;
            if (i == 2) r.edit = (r.edit + 1) % n;
            if (i == 3) { r.sequences.emplace_back(); r.edit = n; }
            if (i == 4)
            {
                auto copy = r.sequences[(size_t) r.edit];
                m->cloned (copy);
                r.sequences.push_back (copy);
                r.edit = n;
            }
            if (i == 5)
            {
                if (n > 1) r.sequences.erase (r.sequences.begin() + r.edit);
                else r.sequences[0] = {};
                r.edit = clamp (r.edit, 0, (int) r.sequences.size() - 1);
            }
            if (i >= 6 && i <= 8) r.order = (RadarOrder) (i - 6);
            if (i == 9) r.chainOn = ! r.chainOn;
            return;
        }
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        const auto& r = m ? m->data() : T::demo();
        auto* vg = args.vg;
        const float y = box.size.y / 2;
        look::txt (vg, 1, y, "SEQ", 14, hex (look::band), -1);
        look::button (vg, rect (0), "<", false);
        look::txt (vg, rect (1).getCenter().x, y, string::f ("%d/%d", r.edit + 1, (int) r.sequences.size()), 15, hex (look::text));
        look::button (vg, rect (2), ">", false);
        look::button (vg, rect (3), "+", false, 15);
        look::button (vg, rect (4), "COPY", false);
        look::button (vg, rect (5), "-", false, 15);
        const char* const names[] = { ">>", "<<", "R" };
        for (int i = 0; i < 3; ++i)
            look::button (vg, rect (6 + i), names[i], (int) r.order == i);
        look::button (vg, rect (9), "CHAIN", r.chainOn, 14);
    }
};

// Los numeros 1-8 de las salidas, que se encienden con cada golpe.
struct OutLights : TransparentWidget
{
    SeqModule* m = nullptr;
    float step = 33.f;
    unsigned seen[kOuts] {};
    float glow[kOuts] {};
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        for (int i = 0; i < kOuts; ++i)
        {
            if (m)
            {
                const unsigned h = m->bank().outs[(size_t) i].hits.load();
                if (h != seen[i]) { seen[i] = h; glow[i] = 1.f; }
                glow[i] = std::max (0.f, glow[i] - (float) APP->window->getLastFrameDuration() * 5.f);
            }
            look::fill (args.vg, math::Rect (i * step - 2.5f, 0, 25, 10), hex (look::amber, glow[i]), 2.f);
            look::txt (args.vg, i * step + 10, 5, "OUT " + std::to_string (i + 1), 11, glow[i] > 0.4f ? hex (look::onBand) : hex (look::amber));
        }
    }
};
// La parte de abajo de los paneles de notas. «all»: la novena columna, con todas las notas juntas.
struct SeqPanel : look::Panel
{
    static constexpr float kLeftX = 24.f, kLeftStep = 31.f;
    void outPanel (SeqModule* m, bool all)
    {
        const float x0 = all ? 302.f : 307.f, step = all ? 28.5f : 33.f;
        labels->boxes.push_back (math::Rect (256, 287, 304, 87));
        label (262, 311, "GATE", 13, -1);
        label (262, 336, "TRIG", 13, -1);
        label (262, 361, "V/OCT", 13, -1);
        auto* lights = place (new OutLights, math::Rect (x0 - 10, 288.5f, step * 8, 10));
        lights->m = m;
        lights->step = step;
        for (int i = 0; i < kOuts; ++i)
            for (int row = 0; row < 3; ++row)
                out (x0 + i * step, 311.f + row * 25.f, row * kOuts + i, "");
        if (all)
        {
            label (540, 293.5f, "ALL OUT", 10.5f, 0, look::amber);
            const int ids[] = { POLY_GATE, POLY_VEL, POLY_VOCT };
            const char* const names[] = { "GATE", "VEL", "NOTE" };
            for (int row = 0; row < 3; ++row)
            {
                label (531.5f, 311.f + row * 25.f, names[row], 9.5f, 1);
                out (545, 311.f + row * 25.f, ids[row], "");
            }
        }
    }
    void ins (std::initializer_list<const char*> names)
    {
        int i = 0;
        for (auto* n : names)
        {
            in (kLeftX + i * kLeftStep, 360, i, n);
            ++i;
        }
    }
    static float slot (int i) { return kLeftX + i * kLeftStep; }
    void appendContextMenu (Menu* menu) override
    {
        auto* m = getModule<SeqModule>();
        if (! m)
            return;
        menu->addChild (new MenuSeparator);
        menu->addChild (createSubmenuItem ("Clock: pulses per beat (quarter note)", std::to_string (m->pulsesPerBeat), [=] (Menu* sub) {
            for (int n : { 1, 2, 4, 8, 12, 24, 48 })
                sub->addChild (createCheckMenuItem (std::to_string (n), "", [=] { return m->pulsesPerBeat == n; }, [=] { m->pulsesPerBeat = n; }));
        }));
        menu->addChild (createSubmenuItem ("Polyphonic output voices", std::to_string (m->polyVoices), [=] (Menu* sub) {
            for (int n = 1; n <= kMaxVoices; ++n)
                sub->addChild (createCheckMenuItem (std::to_string (n), "", [=] { return m->polyVoices == n; }, [=] { m->polyVoices = n; }));
        }));
        menu->addChild (createBoolMenuItem ("GATE outputs carry velocity (0-10 V)", "", [=] { return m->velocityGates.load(); }, [=] (bool v) { m->velocityGates = v; }));
    }
};
// La duracion (con reloj, en pulsos; libre, en tiempo): la del RADAR y la de la ORBITA.
struct TurnQuantity : ParamQuantity
{
    bool beats() const { return maxValue > 1.5f; }
    std::string getDisplayValueString() override
    {
        if (beats())
            return string::f ("%g", kRadarTurnSteps[clamp ((int) std::round (getValue()), 0, 9)]);
        const double s = radarTurnSecondsAt (getValue());
        return s < 1.0 ? string::f ("%.3g ms", s * 1000.0) : string::f ("%.3g s", s);
    }
    void setDisplayValueString (std::string s) override
    {
        const float v = std::atof (s.c_str());
        if (beats())
        {
            int best = 0;
            for (int i = 0; i < 10; ++i)
                if (std::abs (kRadarTurnSteps[i] - v) < std::abs (kRadarTurnSteps[best] - v))
                    best = i;
            setValue (best);
            return;
        }
        const double seconds = s.find ("ms") != std::string::npos ? v / 1000.0 : v;
        if (seconds > 0.0)
            setValue (std::log (seconds / kRadarMinTurnSeconds) / std::log (kRadarMaxTurnSeconds / kRadarMinTurnSeconds));
    }
};
