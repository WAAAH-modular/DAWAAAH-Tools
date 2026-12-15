// OSCILOSCOPIO: la pantalla de tubo de DAWAAAH! (fosforo, resplandor, X-Y) y su paneo, como modulo de VCV Rack.
#include "Look.h"
#include "ToolsCore.h"
#include <atomic>
using namespace gbastudio;
using look::hex;

struct ScopeModule : Module
{
    enum ParamId { TIME, GAIN, LEVEL, INTENSITY, BLOOM, PERSIST, PAN, ROTATE, ORBIT, XY, TRIGGER, GRID, BEAM, NUM_PARAMS };
    enum InputId { L_IN, R_IN, TRIG_IN, PAN_IN, ROTATE_IN, ORBIT_IN, NUM_INPUTS };
    enum OutputId { L_OUT, R_OUT, NUM_OUTPUTS };
    static constexpr int kSize = 1 << 18;
    std::vector<float> history[2];
    std::atomic<unsigned> writePos { 0 }, trigPos { 0 };
    std::atomic<float> sampleRate { 48000.f };
    dsp::SchmittTrigger trig;
    float rotCos = 1, rotSin = 0, orbCos = 1, orbSin = 0;
    ScopeModule()
    {
        for (auto& h : history)
            h.assign (kSize, 0.f);
        config (NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, 0);
        configParam (TIME, 0.f, 3.f, std::log10 (20.f), "Time across the screen", " ms", 10.f, 1.f);
        configParam (GAIN, -1.f, std::log10 (20.f), 0.f, "Gain", "x", 10.f);
        configParam (LEVEL, -1.f, 1.f, 0.f, "Trigger level");
        configParam (INTENSITY, 0.1f, 2.f, 1.f, "Beam intensity", " %", 0.f, 100.f);
        configParam (BLOOM, 0.f, 1.f, 0.2f, "Glow", " %", 0.f, 100.f);
        configParam (PERSIST, 0.f, 1.f, 0.35f, "Phosphor persistence", " %", 0.f, 100.f);
        configParam (PAN, -1.f, 1.f, 0.f, "Pan (balance)", " %", 0.f, 100.f);
        configParam (ROTATE, -180.f, 180.f, 0.f, "Rotate (turns the stereo field)", "°");
        configParam (ORBIT, -180.f, 180.f, 0.f, "Orbit (turns in depth)", "°");
        configSwitch (XY, 0.f, 1.f, 0.f, "Mode", { "Y-T (waveform)", "X-Y (left against right)" });
        configSwitch (TRIGGER, 0.f, 1.f, 1.f, "Trigger (steady waveform)", { "Off", "On" });
        configSwitch (GRID, 0.f, 1.f, 1.f, "Grid", { "Off", "On" });
        configSwitch (BEAM, 0.f, 7.f, 0.f, "Beam color", { "GREEN", "LIME", "AMBER", "ORANGE", "BLUE", "CYAN", "PINK", "WHITE" });
        for (int i = 0; i < NUM_PARAMS; ++i)
            paramQuantities[i]->randomizeEnabled = i >= PAN && i <= ORBIT;
        configInput (L_IN, "Left / X");
        configInput (R_IN, "Right / Y (same as left if unpatched)");
        configInput (TRIG_IN, "External trigger");
        configInput (PAN_IN, "Pan CV (±5 V = full range)");
        configInput (ROTATE_IN, "Rotate CV (±5 V = ±180°)");
        configInput (ORBIT_IN, "Orbit CV (±5 V = ±180°)");
        configOutput (L_OUT, "Left, panned");
        configOutput (R_OUT, "Right, panned");
        configBypass (L_IN, L_OUT);
        configBypass (R_IN, R_OUT);
    }
    void process (const ProcessArgs& args) override
    {
        if ((args.frame & 7) == 0)
        {
            sampleRate.store (args.sampleRate, std::memory_order_relaxed);
            const float rot = (params[ROTATE].getValue() + inputs[ROTATE_IN].getVoltage() * 36.f) * (float) M_PI / 180.f;
            const float orb = (params[ORBIT].getValue() + inputs[ORBIT_IN].getVoltage() * 36.f) * (float) M_PI / 180.f;
            rotCos = std::cos (rot); rotSin = std::sin (rot);
            orbCos = std::cos (orb); orbSin = std::sin (orb);
            if (params[ROTATE].getValue() == 0.f && ! inputs[ROTATE_IN].isConnected()) { rotCos = 1.f; rotSin = 0.f; }
            if (params[ORBIT].getValue() == 0.f && ! inputs[ORBIT_IN].isConnected()) { orbCos = 1.f; orbSin = 0.f; }
        }
        float l = inputs[L_IN].getVoltageSum() * 0.2f, r = inputs[R_IN].isConnected() ? inputs[R_IN].getVoltageSum() * 0.2f : l;
        if (! std::isfinite (l + r))
            l = r = 0.f;
        scopePan (clamp (params[PAN].getValue() + inputs[PAN_IN].getVoltage() * 0.2f, -1.f, 1.f), rotCos, rotSin, orbCos, orbSin, l, r);
        l = clamp (l, -4.f, 4.f); // (tope: 20 V)
        r = clamp (r, -4.f, 4.f);
        outputs[L_OUT].setVoltage (l * 5.f);
        outputs[R_OUT].setVoltage (r * 5.f);
        const unsigned w = writePos.load (std::memory_order_relaxed);
        history[0][w & (kSize - 1)] = l;
        history[1][w & (kSize - 1)] = r;
        writePos.store (w + 1, std::memory_order_release);
        if (trig.process (inputs[TRIG_IN].getVoltage(), 0.1f, 1.f))
            trigPos.store (w, std::memory_order_relaxed);
    }
};

// La pantalla: el haz se pinta en una imagen de luz que se va apagando (el fosforo) y se le suma su resplandor.
struct ScopeScreen : TransparentWidget
{
    static constexpr int W = 690, H = 300, F = 6, GW = W / F, GH = H / F; // (1,5 puntos por pixel del panel)
    ScopeModule* m = nullptr;
    std::vector<float> light, small, temp;
    std::vector<unsigned char> pixels;
    int image = -1;
    unsigned readPos = 0;
    float lastX = -1, lastY = -1;
    double lastTime = 0;
    ScopeScreen() : light (W * H, 0.f), small (GW * GH, 0.f), temp (GW * GH, 0.f), pixels (W * H * 4, 0) {}
    void onContextDestroy (const ContextDestroyEvent& e) override
    {
        if (image >= 0)
            nvgDeleteImage (e.vg, image);
        image = -1;
        Widget::onContextDestroy (e);
    }
    ~ScopeScreen() override
    {
        if (image >= 0 && APP->window && APP->window->vg)
            nvgDeleteImage (APP->window->vg, image);
    }
    void dot (float x, float y, float v)
    {
        const int x0 = (int) std::floor (x), y0 = (int) std::floor (y);
        const float fx = x - x0, fy = y - y0;
        auto add = [&] (int px, int py, float a) { if (px >= 0 && py >= 0 && px < W && py < H) { float& l = light[(size_t) (py * W + px)]; l = std::min (l + a, 1.6f); } };
        add (x0, y0, v * (1 - fx) * (1 - fy));
        add (x0 + 1, y0, v * fx * (1 - fy));
        add (x0, y0 + 1, v * (1 - fx) * fy);
        add (x0 + 1, y0 + 1, v * fx * fy);
    }
    void line (float x0, float y0, float x1, float y1, float v)
    {
        const float len = std::hypot (x1 - x0, y1 - y0);
        const int n = clamp ((int) std::ceil (len), 1, 2000);
        for (int i = 0; i < n; ++i)
        {
            const float t = (float) i / n, x = x0 + (x1 - x0) * t, y = y0 + (y1 - y0) * t;
            dot (x, y, v);
            dot (x, y + 1.f, v * 0.5f);
        }
    }
    float p (int id) const { return m ? m->params[id].getValue() : id == ScopeModule::XY ? 1.f : id == ScopeModule::GRID ? 1.f : id == ScopeModule::BLOOM ? 0.35f : 0.f; }
    bool xy() const { return p (ScopeModule::XY) > 0.5f; }

    void trace()
    {
        const float cx = W * 0.5f, cy = H * 0.5f;
        if (! m) // (en el buscador: una figura)
        {
            float px = 0, py = 0;
            for (int i = 0; i <= 900; ++i)
            {
                const float t = i / 900.f * 2.f * M_PI, x = cx + std::sin (3 * t) * H * 0.62f, y = cy - std::sin (2 * t + 0.5f) * H * 0.38f;
                if (i > 0)
                    line (px, py, x, y, 0.9f);
                px = x; py = y;
            }
            return;
        }
        const unsigned now = m->writePos.load (std::memory_order_acquire), mask = ScopeModule::kSize - 1;
        const float sr = m->sampleRate.load(), gain = std::pow (10.f, p (ScopeModule::GAIN)), bright = p (ScopeModule::INTENSITY);
        if (xy())
        {
            const unsigned fresh = std::min (now - readPos, (unsigned) (sr / 15.f));
            readPos = now;
            for (unsigned i = now - fresh; i != now; ++i)
            {
                const float x = cx + clamp (m->history[0][i & mask] * gain, -4.f, 4.f) * H * 0.5f, y = cy - clamp (m->history[1][i & mask] * gain, -4.f, 4.f) * H * 0.5f;
                if (lastX >= 0.f) // (el haz que va deprisa deja menos luz)
                {
                    const float d = std::hypot (x - lastX, y - lastY);
                    if (d < 0.5f) dot (x, y, 0.06f * bright);
                    else line (lastX, lastY, x, y, bright * clamp (4.f / (d + 2.f), 0.04f, 0.9f));
                }
                lastX = std::max (0.f, x); lastY = y;
            }
            return;
        }
        lastX = -1;
        readPos = now;
        const unsigned window = (unsigned) clamp ((int) (std::pow (10.f, p (ScopeModule::TIME)) * 0.001f * sr), 16, ScopeModule::kSize / 4);
        auto mono = [&] (unsigned i) { return 0.5f * (m->history[0][i & mask] + m->history[1][i & mask]); };
        unsigned start = now - window;
        if (m->inputs[ScopeModule::TRIG_IN].isConnected()) // desde el ultimo disparo (o el de antes, si aun no cabe)
        {
            const unsigned t = m->trigPos.load();
            if (t != shownTrig && now - t >= window)
                shownTrig = t;
            start = now - shownTrig < ScopeModule::kSize / 2 ? shownTrig : start;
        }
        else if (p (ScopeModule::TRIGGER) > 0.5f)
        {
            const float level = p (ScopeModule::LEVEL) / gain;
            for (unsigned i = 0; i < std::min (window * 2, (unsigned) ScopeModule::kSize / 2); ++i)
                if (mono (start - i - 1) < level && mono (start - i) >= level)
                {
                    start -= i;
                    break;
                }
        }
        auto yFor = [&] (float v) { return cy - clamp (v * gain, -1.1f, 1.1f) * H * 0.5f; };
        float py = 0;
        for (int x = 0; x < W; ++x) // (de cada columna, lo mas alto y lo mas bajo)
        {
            const unsigned a = start + (unsigned) ((double) x * window / W), b = std::max (a + 1, start + (unsigned) ((double) (x + 1) * window / W));
            float lo = 1e9f, hi = -1e9f;
            if (window < W) // (pocas muestras: la linea entre ellas)
            {
                const double at = (double) x * window / W;
                const float f = (float) (at - std::floor (at));
                lo = hi = mono (a) + (mono (a + 1) - mono (a)) * f;
            }
            else
                for (unsigned i = a; i < b; ++i) { const float v = mono (i); lo = std::min (lo, v); hi = std::max (hi, v); }
            const float y0 = yFor (hi), y1 = yFor (lo), y = (y0 + y1) * 0.5f, spread = std::max (y1 - y0, x > 0 ? std::abs (y - py) : 0.f);
            const float v = bright * 0.85f * clamp (6.f / (spread + 5.f) + 0.15f, 0.f, 1.f);
            if (x > 0)
                line (x - 1, py, x, y, v);
            if (y1 - y0 > 1.f)
                line (x, y0, x, y1, v);
            py = y;
        }
    }
    unsigned shownTrig = 0;

    void blur (int radius)
    {
        auto pass = [radius] (const std::vector<float>& in, std::vector<float>& out, int length, int lines, int step, int lineStep) {
            for (int l = 0; l < lines; ++l)
            {
                auto at = [&] (int i) { return in[(size_t) (l * lineStep + clamp (i, 0, length - 1) * step)]; };
                float sum = 0.f;
                for (int k = -radius; k <= radius; ++k)
                    sum += at (k);
                for (int i = 0; i < length; ++i)
                {
                    out[(size_t) (l * lineStep + i * step)] = sum / (2 * radius + 1);
                    sum += at (i + radius + 1) - at (i - radius);
                }
            }
        };
        pass (small, temp, GW, GH, 1, GW);
        pass (temp, small, GH, GW, GW, 1);
    }
    void render (NVGcontext* vg)
    {
        const double now = system::getTime();
        const float dt = clamp ((float) (now - lastTime), 0.001f, 0.25f);
        lastTime = now;
        const float persist = p (ScopeModule::PERSIST), keep = std::pow (0.5f, dt / (0.005f + persist * persist * 1.5f));
        for (auto& l : light)
            l = l < 0.002f ? 0.f : l * keep;
        trace();
        const float bloom = p (ScopeModule::BLOOM);
        std::fill (small.begin(), small.end(), 0.f);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                small[(size_t) (y / F * GW + x / F)] += light[(size_t) (y * W + x)];
        for (auto& s : small)
            s *= bloom * 3.f / (F * F);
        const int radius = 1 + (int) (bloom * 4.f);
        blur (radius);
        blur (radius);
        const unsigned c = kScopeBeams[clamp ((int) std::round (p (ScopeModule::BEAM)), 0, 7)];
        const float ink[3] = { (float) (c >> 16 & 255), (float) (c >> 8 & 255), (float) (c & 255) };
        for (int y = 0; y < H; ++y)
        {
            const float gy = clamp ((y + 0.5f) / F - 0.5f, 0.f, GH - 1.001f);
            const int y0 = (int) gy;
            const float fy = gy - y0;
            for (int x = 0; x < W; ++x)
            {
                const float gx = clamp ((x + 0.5f) / F - 0.5f, 0.f, GW - 1.001f);
                const int x0 = (int) gx;
                const float fx = gx - x0;
                const float* g = &small[(size_t) (y0 * GW + x0)];
                const float glow = (g[0] * (1 - fx) + g[1] * fx) * (1 - fy) + (g[GW] * (1 - fx) + g[GW + 1] * fx) * fy;
                const float l = light[(size_t) (y * W + x)], core = std::min (l, 1.f), white = core * core * 130.f;
                auto* px = &pixels[(size_t) ((y * W + x) * 4)];
                for (int k = 0; k < 3; ++k)
                    px[k] = (unsigned char) std::min (255.f, ink[k] * (core + glow) + white);
                px[3] = 255;
            }
        }
        if (image < 0)
            image = nvgCreateImageRGBA (vg, W, H, 0, pixels.data());
        else
            nvgUpdateImage (vg, image, pixels.data());
    }
    void draw (const DrawArgs& args) override { look::fill (args.vg, box.zeroPos(), hex (0x000000), 8.f); }
    void drawLayer (const DrawArgs& args, int layer) override
    {
        if (layer != 1)
            return;
        auto* vg = args.vg;
        render (vg);
        const float w = box.size.x, h = box.size.y;
        auto glass = [&] (NVGpaint paint) { nvgBeginPath (vg); nvgRoundedRect (vg, 0, 0, w, h, 8.f); nvgFillPaint (vg, paint); nvgFill (vg); };
        glass (nvgImagePattern (vg, 0, 0, w, h, 0, image, 1.f));
        const bool grid = p (ScopeModule::GRID) > 0.5f;
        if (grid)
        {
            glass (nvgRadialGradient (vg, w / 2, h / 2, 0, w * 0.6f, hex (0x3a8f86, 0.26f), hex (0x1d4c48, 0.16f)));
            nvgBeginPath (vg);
            for (int i = 1; i < 10; ++i) { nvgMoveTo (vg, w * i / 10, 0); nvgLineTo (vg, w * i / 10, h); }
            for (int i = 1; i < 8; ++i) { nvgMoveTo (vg, 0, h * i / 8); nvgLineTo (vg, w, h * i / 8); }
            nvgStrokeColor (vg, hex (0xb4ece4, 0.22f));
            nvgStrokeWidth (vg, 0.6f);
            nvgStroke (vg);
            nvgBeginPath (vg);
            nvgMoveTo (vg, w / 2, 0); nvgLineTo (vg, w / 2, h);
            nvgMoveTo (vg, 0, h / 2); nvgLineTo (vg, w, h / 2);
            for (int i = 1; i < 50; ++i) { nvgMoveTo (vg, w * i / 50, h / 2 - 2); nvgLineTo (vg, w * i / 50, h / 2 + 2); }
            for (int i = 1; i < 40; ++i) { nvgMoveTo (vg, w / 2 - 2, h * i / 40); nvgLineTo (vg, w / 2 + 2, h * i / 40); }
            nvgStrokeColor (vg, hex (0xb4ece4, 0.32f));
            nvgStroke (vg);
        }
        if (m && ! xy() && p (ScopeModule::TRIGGER) > 0.5f)
            look::fill (vg, math::Rect (0, h / 2 - p (ScopeModule::LEVEL) * h / 2 - 0.6f, 14, 1.2f), hex (0xff5040, 0.8f));
        glass (nvgRadialGradient (vg, w / 2, h / 2, w * 0.3f, w * 0.62f, nvgRGBAf (0, 0, 0, 0), nvgRGBAf (0, 0, 0, 0.5f)));
        glass (nvgLinearGradient (vg, 0, 0, w * 0.4f, h * 0.7f, nvgRGBAf (1, 1, 1, 0.06f), nvgRGBAf (1, 1, 1, 0.f)));
        const auto ink = hex (kScopeBeams[clamp ((int) std::round (p (ScopeModule::BEAM)), 0, 7)] & 0xffffff, 0.8f);
        const float ms = m ? std::pow (10.f, p (ScopeModule::TIME)) / 10.f : 2.f, gain = m ? std::pow (10.f, p (ScopeModule::GAIN)) : 1.f;
        look::txt (vg, 10, 11, xy() ? std::string ("X-Y   L = X   R = Y") : string::f ("%.3g MS/DIV", ms), 14, ink, -1);
        look::txt (vg, w - 10, 11, string::f ("%.3g V/DIV", 1.25f / gain), 14, ink, 1);
        look::frame (vg, box.zeroPos(), hex (0x2a302e), 1.5f, 8.f);
    }
};

struct ScopeWidget : look::Panel
{
    ScopeWidget (ScopeModule* module)
    {
        using M = ScopeModule;
        setup (module, "Oscilloscope", "OSCILLOSCOPE");
        place (new ScopeScreen, math::Rect (10, 27, 460, 200))->m = module;
        const char* const names[] = { "TIME", "GAIN", "LEVEL", "BEAM", "GLOW", "PERSIST", "PAN", "ROTATE", "ORBIT" };
        for (int i = 0; i < 9; ++i)
            knob (36.f + i * 51.f, 260, M::TIME + i, names[i], 12);
        param<look::Buttons> (math::Rect (14, 290, 86, 18), M::XY)->names = { "Y-T", "X-Y" };
        param<look::Buttons> (math::Rect (106, 290, 60, 18), M::TRIGGER)->names = { "TRIG" };
        param<look::Buttons> (math::Rect (172, 290, 74, 18), M::GRID)->names = { "GRID" };
        auto* beam = param<look::Choice> (math::Rect (252, 290, 70, 18), M::BEAM);
        beam->shown = "GREEN";
        in (342, 297, M::PAN_IN, "");
        in (393, 297, M::ROTATE_IN, "");
        in (444, 297, M::ORBIT_IN, "");
        in (36, 349, M::L_IN, "L / X", 13);
        in (87, 349, M::R_IN, "R / Y", 13);
        in (138, 349, M::TRIG_IN, "TRIG", 13);
        labels->boxes.push_back (math::Rect (367, 317, 103, 52));
        out (393, 349, M::L_OUT, "OUT L", 13);
        out (444, 349, M::R_OUT, "OUT R", 13);
    }
};
Model* modelScope = createModel<ScopeModule, ScopeWidget> ("Oscilloscope");
