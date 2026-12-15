// El aspecto de DAWAAAH! (su paleta y su letra VT323) para los modulos de Rack.
#pragma once
#include "plugin.hpp"

namespace look
{
inline NVGcolor hex (unsigned c, float a = 1.0f) { return nvgRGBAf (((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f, a); }
constexpr unsigned bg = 0x0b1f14, panel = 0x0f3320, band = 0x1fc777, dim = 0x1a6b44, text = 0xcfefd9, onBand = 0x0a2416, red = 0xff4a3d, amber = 0xffb547, phosphor = 0x8dffa8;
inline unsigned track (int i)
{
    static const unsigned p[] = { 0x6cf2a0, 0x5fd7e8, 0xffb547, 0xb58cff, 0xff7aa8, 0xe8f26c, 0xff8a4c, 0x6c9cff };
    return p[((i % 8) + 8) % 8];
}
inline NVGcolor alpha (NVGcolor c, float a) { c.a *= a; return c; }
// just: -1 izquierda, 0 centro, 1 derecha; «y» es el centro de la linea.
inline void txt (NVGcontext* vg, float x, float y, const std::string& s, float size, NVGcolor c, int just = 0)
{
    auto font = APP->window->loadFont (asset::plugin (pluginInstance, "res/VT323-Regular.ttf"));
    if (! font || font->handle < 0)
        return;
    nvgFontFaceId (vg, font->handle);
    nvgFontSize (vg, size);
    nvgTextLetterSpacing (vg, 0.f);
    nvgFillColor (vg, c);
    nvgTextAlign (vg, (just < 0 ? NVG_ALIGN_LEFT : just == 0 ? NVG_ALIGN_CENTER : NVG_ALIGN_RIGHT) | NVG_ALIGN_MIDDLE);
    nvgText (vg, x, y, s.c_str(), nullptr);
}
inline void fill (NVGcontext* vg, math::Rect r, NVGcolor c, float round = 0.f)
{
    nvgBeginPath (vg);
    nvgRoundedRect (vg, r.pos.x, r.pos.y, r.size.x, r.size.y, round);
    nvgFillColor (vg, c);
    nvgFill (vg);
}
inline void frame (NVGcontext* vg, math::Rect r, NVGcolor c, float w = 1.f, float round = 0.f)
{
    nvgBeginPath (vg);
    nvgRoundedRect (vg, r.pos.x + w / 2, r.pos.y + w / 2, r.size.x - w, r.size.y - w, round);
    nvgStrokeColor (vg, c);
    nvgStrokeWidth (vg, w);
    nvgStroke (vg);
}
// Un boton con texto, como los del estudio: encendido, banda verde; apagado, hueco.
inline void button (NVGcontext* vg, math::Rect r, const std::string& s, bool on, float size = 13.f, unsigned colour = band)
{
    fill (vg, r, on ? hex (colour) : hex (panel), 1.5f);
    frame (vg, r, hex (on ? colour : dim), 1.f, 1.5f);
    txt (vg, r.getCenter().x, r.getCenter().y, s, size, on ? hex (onBand) : hex (text));
}

struct Port : app::PortWidget
{
    Port() { box.size = math::Vec (24, 24); }
    void draw (const DrawArgs& args) override
    {
        const auto c = box.size.div (2);
        auto disc = [&] (float r, NVGcolor col) { nvgBeginPath (args.vg); nvgCircle (args.vg, c.x, c.y, r); nvgFillColor (args.vg, col); nvgFill (args.vg); };
        disc (11.5f, hex (0x050d08));
        disc (10.8f, hex (type == engine::Port::OUTPUT ? amber : band));
        disc (9.0f, hex (0x16211b));
        disc (7.6f, hex (0x58655d));
        disc (6.2f, hex (0x1c2620));
        disc (4.6f, hex (0x000000));
        PortWidget::draw (args);
    }
};
struct Knob : app::Knob
{
    Knob() { box.size = math::Vec (25, 25); minAngle = -0.78f * M_PI; maxAngle = 0.78f * M_PI; }
    std::function<bool()> dimmed;
    void draw (const DrawArgs& args) override
    {
        auto* pq = getParamQuantity();
        const float v = pq ? pq->getScaledValue() : 0.45f, a = math::rescale (v, 0.f, 1.f, minAngle, maxAngle);
        const bool off = dimmed && dimmed();
        const auto c = box.size.div (2);
        auto arc = [&] (float to, NVGcolor col) {
            nvgBeginPath (args.vg);
            nvgArc (args.vg, c.x, c.y, 11.2f, minAngle - M_PI_2, to - M_PI_2, NVG_CW);
            nvgStrokeColor (args.vg, col);
            nvgStrokeWidth (args.vg, 2.f);
            nvgStroke (args.vg);
        };
        arc (maxAngle, hex (dim, off ? 0.5f : 1.f));
        if (a > minAngle + 0.01f)
            arc (a, hex (band, off ? 0.35f : 1.f));
        nvgBeginPath (args.vg);
        nvgCircle (args.vg, c.x, c.y, 8.4f);
        nvgFillPaint (args.vg, nvgLinearGradient (args.vg, 0, c.y - 8, 0, c.y + 8, hex (0x2d4a3a), hex (0x0a1710)));
        nvgFill (args.vg);
        nvgBeginPath (args.vg);
        nvgMoveTo (args.vg, c.x + 2.5f * std::sin (a), c.y - 2.5f * std::cos (a));
        nvgLineTo (args.vg, c.x + 7.5f * std::sin (a), c.y - 7.5f * std::cos (a));
        nvgStrokeColor (args.vg, hex (text, off ? 0.4f : 1.f));
        nvgStrokeWidth (args.vg, 2.f);
        nvgLineCap (args.vg, NVG_ROUND);
        nvgStroke (args.vg);
        nvgLineCap (args.vg, NVG_BUTT);
    }
};

// Cambiar un mando desde un boton propio, con su deshacer.
inline void setParam (app::ParamWidget* w, float v)
{
    auto* pq = w->getParamQuantity();
    if (! pq)
        return;
    const float old = pq->getValue();
    pq->setValue (v);
    const float now = pq->getValue();
    if (now == old)
        return;
    auto* h = new history::ParamChange;
    h->name = "change " + pq->getLabel();
    h->moduleId = w->module->id;
    h->paramId = w->paramId;
    h->oldValue = old;
    h->newValue = now;
    APP->history->push (h);
}
// Una fila (o rejilla) de botones: se elige uno. Con un solo nombre, es un si / no.
struct Buttons : app::ParamWidget
{
    std::vector<std::string> names;
    int columns = 0;
    float size = 13.f;
    unsigned colour = band;
    int cols() const { return columns > 0 ? columns : std::max (1, (int) names.size()); }
    math::Rect cell (int i) const
    {
        const int c = cols(), rows = ((int) names.size() + c - 1) / c;
        const float w = (box.size.x + 2.f) / c, h = (box.size.y + 2.f) / std::max (1, rows);
        return math::Rect (i % c * w, i / c * h, w - 2.f, h - 2.f);
    }
    void onButton (const ButtonEvent& e) override
    {
        if (e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT && module)
            for (int i = 0; i < (int) names.size(); ++i)
                if (cell (i).contains (e.pos))
                {
                    setParam (this, names.size() == 1 ? (getParamQuantity()->getValue() > 0.5f ? 0.f : 1.f) : (float) i);
                    e.consume (this);
                    return;
                }
        ParamWidget::onButton (e);
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* pq = getParamQuantity();
        const int v = pq ? (int) std::round (pq->getValue()) : 0;
        for (int i = 0; i < (int) names.size(); ++i)
            button (args.vg, cell (i), names[(size_t) i], names.size() == 1 ? v > 0 : v == i, size, colour);
    }
};
// Un boton que abre la lista de lo que se puede elegir (los nombres, los del mando).
struct Choice : app::ParamWidget
{
    std::string before; // (lo que va delante del nombre)
    std::string shown;  // (lo que se ve en el buscador de modulos)
    float size = 13.f;
    std::string text()
    {
        auto* pq = getParamQuantity();
        return before + (pq ? pq->getDisplayValueString() : shown);
    }
    void onButton (const ButtonEvent& e) override
    {
        auto* sq = dynamic_cast<engine::SwitchQuantity*> (getParamQuantity());
        if (sq && e.action == GLFW_PRESS && e.button == GLFW_MOUSE_BUTTON_LEFT)
        {
            auto* menu = createMenu();
            menu->addChild (createMenuLabel (sq->getLabel()));
            for (int i = 0; i < (int) sq->labels.size(); ++i)
                menu->addChild (createCheckMenuItem (sq->labels[(size_t) i], "", [=] { return (int) std::round (sq->getValue()) == i; }, [=] { setParam (this, i); }));
            e.consume (this);
            return;
        }
        ParamWidget::onButton (e);
    }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer == 1)
            button (args.vg, box.zeroPos(), text(), false, size);
    }
};
struct RunButton : app::Switch
{
    RunButton() { box.size = math::Vec (25, 25); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* pq = getParamQuantity();
        const bool on = ! pq || pq->getValue() > 0.5f;
        fill (args.vg, box.zeroPos().shrink (math::Vec (2, 2)), hex (on ? band : panel), 3.f);
        frame (args.vg, box.zeroPos().shrink (math::Vec (2, 2)), hex (on ? band : dim), 1.f, 3.f);
        nvgBeginPath (args.vg);
        if (on)
        {
            nvgMoveTo (args.vg, 9.5f, 7.5f); nvgLineTo (args.vg, 17.5f, 12.5f); nvgLineTo (args.vg, 9.5f, 17.5f);
            nvgClosePath (args.vg);
        }
        else
            nvgRect (args.vg, 8.5f, 8.5f, 8, 8);
        nvgFillColor (args.vg, hex (on ? onBand : band));
        nvgFill (args.vg);
    }
};
// El panel: la banda del titulo, las cajas de las salidas y los rotulos (la letra no puede ir en el SVG).
struct Labels : widget::TransparentWidget
{
    struct Text { float x, y; std::string s; float size; int just; unsigned colour; };
    std::string title;
    std::vector<Text> texts;
    std::vector<math::Rect> boxes;
    void draw (const DrawArgs& args) override
    {
        fill (args.vg, math::Rect (0, 0, box.size.x, 21), hex (band));
        txt (args.vg, 10, 10.5f, title, 21, hex (onBand), -1);
        if (box.size.x > 170)
            txt (args.vg, box.size.x - 10, 10.5f, "WAAAH!", 19, hex (onBand), 1);
        for (const auto& r : boxes)
        {
            fill (args.vg, r, hex (panel), 3.f);
            frame (args.vg, r, hex (amber, 0.6f), 1.f, 3.f);
        }
        for (const auto& t : texts)
            txt (args.vg, t.x, t.y, t.s, t.size, hex (t.colour), t.just);
    }
};
// La base de todos los paneles: colocar mandos y conexiones con su rotulo encima.
struct Panel : app::ModuleWidget
{
    Labels* labels = nullptr;
    void setup (engine::Module* m, const std::string& svg, const std::string& title)
    {
        setModule (m);
        setPanel (createPanel (asset::plugin (pluginInstance, "res/" + svg + ".svg")));
        labels = new Labels;
        labels->title = title;
        labels->box = box.zeroPos();
        addChild (labels);
    }
    void label (float x, float y, const std::string& s, float size = 11.5f, int just = 0, unsigned colour = text) { labels->texts.push_back ({ x, y, s, size, just, colour }); }
    template <class K = Knob> K* knob (float x, float y, int id, const std::string& s, float size = 11.5f)
    {
        label (x, y - 18.f, s, size);
        auto* k = createParamCentered<K> (math::Vec (x, y), module, id);
        addParam (k);
        return k;
    }
    void in (float x, float y, int id, const std::string& s, float size = 11.5f)
    {
        if (! s.empty()) label (x, y - 19.f, s, size);
        addInput (createInputCentered<Port> (math::Vec (x, y), module, id));
    }
    void out (float x, float y, int id, const std::string& s, float size = 11.5f)
    {
        if (! s.empty()) label (x, y - 19.f, s, size);
        addOutput (createOutputCentered<Port> (math::Vec (x, y), module, id));
    }
    template <class W> W* param (math::Rect r, int id)
    {
        auto* w = createParam<W> (r.pos, module, id);
        w->box.size = r.size;
        addParam (w);
        return w;
    }
    template <class W> W* place (W* w, math::Rect r)
    {
        w->box = r;
        addChild (w);
        return w;
    }
};
} // namespace look
