// LOS REBOTES sin Rack: las pelotas de DAWAAAH! (SongPlayer.cpp, runBounce), cada bote en su muestra.
#pragma once
#include "Common.h"

namespace waaah
{
struct BounceInputs
{
    bool clockConnected = false, clock = false, reset = false, trigConnected = false, trig = false, run = true;
    bool random = false; // al azar: otra direccion y otra gravedad a cada pelota
    int pulsesPerBeat = 1;
    double fallBeats = 0.5, fallSeconds = 0.3; // lo que tarda en caer desde arriba
    double cycleBeats = 4.0;                   // con reloj: vuelven a caer cada tanto
    double restitution = 0.73, gate = 0.08;
    int noteMode = 0;
    int polyVoices = 8;
};

struct BounceEngine : OutBank
{
    struct Ball { double h = 1, v = 0, x = 0.5, vx = 0, scale = 1; float fromX = -1, fromH = -1, fromVx = 0; bool falling = false; int noteIndex = -1; };
    struct View
    {
        std::array<std::atomic<float>, kBounceMaxBalls> x {}, h {};
        std::array<std::atomic<unsigned>, 64> hits {};
        std::atomic<int> count { 0 };
        // Lo que ha salido al azar, para que la lista lo ensene y se guarde.
        std::array<std::atomic<float>, kBounceMaxBalls> vx {}, gravity {};
        std::atomic<unsigned> serial { 0 }, rolls { 0 };
    } view;
    BeatClock clock;
    Handoff<BounceTool> tools;
    unsigned published = 0; // (solo la interfaz)
    void publish (const BounceTool& b)
    {
        auto* t = new BounceTool (b);
        t->serial = ++published;
        tools.publish (t);
    }
    std::array<Ball, kBounceMaxBalls> balls;
    std::array<BounceBall, kBounceMaxBalls> live; // como estan ahora: las publicadas y, encima, lo que salga al azar
    uint32_t seed = 0x9e3779b9u;
    // Los cambios al azar, a la copia de la interfaz (si no ha cambiado otra cosa entre medias). Devuelve cuantos van.
    unsigned copyRandom (BounceTool& t)
    {
        const unsigned rolls = view.rolls.load (std::memory_order_acquire);
        if (rolls != copied && view.serial.load (std::memory_order_acquire) == published)
        {
            copied = rolls;
            for (size_t k = 0; k < t.balls.size() && k < live.size(); ++k)
            {
                t.balls[k].vx = view.vx[k].load (std::memory_order_relaxed);
                t.balls[k].gravity = view.gravity[k].load (std::memory_order_relaxed);
            }
        }
        return rolls;
    }

    void process (double dt, const BounceInputs& in)
    {
        tickOuts (dt);
        const auto* was = tools.now;
        tools.take();
        const auto* tool = tools.now;
        clock.process (dt, in.clockConnected, in.clock, in.reset, in.run, in.pulsesPerBeat);
        if (tool == nullptr)
            return;
        // Quien manda en cuando caen: TRIG si esta enchufado; si no, el reloj; si no, solas, al dejar de botar.
        const bool alone = ! in.clockConnected && ! in.trigConnected;
        const int count = std::min ((int) tool->balls.size(), kBounceMaxBalls);
        if (tool != was)
        {
            numNotes = tool->notes (notes.data(), (int) notes.size());
            std::copy_n (tool->balls.begin(), count, live.begin());
            for (int k = 0; k < count; ++k) // (movida o nueva: empieza de nuevo)
            {
                auto& s = balls[(size_t) k];
                const auto& b = live[(size_t) k];
                if (k >= countWas || s.fromX != b.x || s.fromH != b.h || s.fromVx != b.vx)
                {
                    drop (s, b);
                    s.falling = alone;
                }
            }
            countWas = count;
        }
        if (in.random)
            roll (count, tool->serial);
        bool dropAll = in.trigConnected && in.trig;
        if (clock.changed || in.reset || alone != aloneWas)
        {
            aloneWas = alone;
            for (int k = 0; k < count; ++k)
            {
                drop (balls[(size_t) k], live[(size_t) k]);
                balls[(size_t) k].falling = alone;
            }
        }
        if (in.clockConnected && ! in.trigConnected && clock.to > clock.from)
        {
            const double cycle = std::max (0.25, in.cycleBeats);
            const double next = std::ceil (clock.from / cycle) * cycle;
            dropAll |= next < clock.to;
        }
        if (dropAll && in.run)
        {
            turnPulse = 0.001;
            for (int k = 0; k < count; ++k)
                drop (balls[(size_t) k], live[(size_t) k]);
        }
        if (in.run)
        {
            const double fall = std::max (0.001, in.clockConnected ? in.fallBeats * clock.beatSeconds (in.pulsesPerBeat) : in.fallSeconds);
            const double box = 2.0 / (fall * fall);
            for (int k = 0; k < count; ++k)
                move (balls[(size_t) k], live[(size_t) k], dt, box, in, alone);
        }
        if (++sinceShow >= 64)
        {
            sinceShow = 0;
            for (int k = 0; k < count; ++k)
            {
                view.x[(size_t) k].store ((float) balls[(size_t) k].x, std::memory_order_relaxed);
                view.h[(size_t) k].store ((float) balls[(size_t) k].h, std::memory_order_relaxed);
            }
            view.count.store (count, std::memory_order_release);
        }
    }

private:
    std::array<int, 64> notes {};
    int numNotes = 0, countWas = 0, sinceShow = 0;
    bool aloneWas = true;
    unsigned copied = 0; // (solo la interfaz)

    float uniform()
    {
        seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
        return (float) (seed >> 8) / 16777216.f;
    }
    // Cada pelota, hacia otro lado y con otra gravedad, sin volver a empezar: cambia en pleno vuelo.
    void roll (int count, unsigned serial)
    {
        for (int k = 0; k < count; ++k)
        {
            auto& b = live[(size_t) k];
            const float side = uniform() < 0.5f ? -1.f : 1.f;
            b.vx = side * (0.1f + 0.9f * uniform());
            b.gravity = uniform();
            auto& s = balls[(size_t) k];
            s.vx = s.fromVx = b.vx;
            view.vx[(size_t) k].store (b.vx, std::memory_order_relaxed);
            view.gravity[(size_t) k].store (b.gravity, std::memory_order_relaxed);
        }
        view.serial.store (serial, std::memory_order_release);
        view.rolls.fetch_add (1, std::memory_order_release);
    }

    static void drop (Ball& s, const BounceBall& b)
    {
        s.fromX = b.x; s.fromH = b.h; s.fromVx = b.vx;
        s.h = std::clamp ((double) b.h, 0.02, 1.0);
        s.v = 0.0;
        s.x = std::clamp ((double) b.x, 0.0, 1.0);
        s.vx = b.vx;
        s.scale = bounceGravityScale (b.gravity);
        s.falling = true;
        s.noteIndex = -1;
    }
    void move (Ball& s, const BounceBall& b, double dt, double box, const BounceInputs& in, bool alone)
    {
        if (! s.falling)
            return;
        const double scale = bounceGravityScale (b.gravity);
        if (scale != s.scale) // (otra gravedad en pleno bote: mas deprisa o mas despacio, pero sube hasta lo mismo)
        {
            s.v *= std::sqrt (scale / s.scale);
            s.scale = scale;
        }
        const double g = box * scale;
        double left = dt;
        for (int guard = 0; guard < 8 && left > 0.0; ++guard)
        {
            const double speed = std::sqrt (s.v * s.v + 2.0 * g * std::max (0.0, s.h)); // (con la que llegara al suelo)
            const double impact = (s.v + speed) / g, t = std::min (left, impact);
            s.x += s.vx * t;
            for (int w = 0; w < 4 && (s.x < 0.0 || s.x > 1.0); ++w) // (las paredes)
            {
                s.x = s.x < 0.0 ? -s.x : 2.0 - s.x;
                s.vx = -s.vx;
            }
            left -= t;
            if (impact > t)
            {
                s.h = std::max (0.0, s.h + s.v * t - 0.5 * g * t * t);
                s.v -= g * t;
                return;
            }
            s.h = 0.0;
            hit (s, b, speed / std::sqrt (2.0 * g), in);
            s.v = speed * in.restitution;
            if (s.v < std::sqrt (2.0 * g * 0.004)) // (ya no bota: quieta; suelta, vuelve a caer desde su sitio)
            {
                s.v = 0.0;
                s.falling = false;
                if (alone)
                    drop (s, b);
                return;
            }
        }
    }
    void hit (Ball& s, const BounceBall& b, double strength, const BounceInputs& in)
    {
        if (numNotes <= 0)
            return;
        const int under = std::clamp ((int) (s.x * numNotes), 0, numNotes - 1);
        int idx = under;
        if (in.noteMode == 1 && s.noteIndex >= 0)
            idx = (s.noteIndex + 1) % numNotes;
        else if (in.noteMode == 2 && s.noteIndex >= 0)
            idx = (s.noteIndex - 1 + numNotes) % numNotes;
        idx = std::clamp (idx, 0, numNotes - 1);
        s.noteIndex = idx;
        play (&notes[(size_t) idx], 1, (float) std::clamp (0.25 + 0.75 * strength, 0.1, 1.0), b.outs, std::max (0.001, in.gate), in.polyVoices);
        view.hits[(size_t) idx].fetch_add (1, std::memory_order_relaxed);
    }
};
} // namespace waaah
