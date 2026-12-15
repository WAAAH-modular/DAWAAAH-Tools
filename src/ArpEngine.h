// EL ARPEGIADOR sin Rack: los modos, el largo, el swing y las octavas de DAWAAAH! (SongPlayer.cpp, runArp), por voltajes.
#pragma once
#include "Common.h"

namespace waaah
{
struct ArpInputs
{
    bool clockConnected = false, clock = false, reset = false, hold = false;
    int pulsesPerBeat = 1;
    int channels = 0;                 // las notas que llegan (V/OCT y si estan pulsadas)
    float volts[16] {}, velocity[16] {};
    bool down[16] {};
    int mode = 0, octaves = 1;
    float rate = 0.75f, gate = 0.5f, swing = 0.0f; // (0..1, como en el estudio; gate, parte del paso)
};

struct ArpEngine
{
    static constexpr int kMax = 16;
    struct Note { float volts = 0, velocity = 0; int channel = -1; long long order = 0; };
    struct Voice { double left = 0.0, gap = 0.0; float volts = 0.0f, velocity = 0.0f; };
    std::array<Voice, kMax> voices;
    int outChannels = 1;
    double trigLeft = 0.0;
    BeatClock clock;
    // Para la pantalla: cuantas notas tiene y la ultima que sono (-1: ninguna; -2: todas).
    std::atomic<int> held { 0 }, last { -1 };
    std::atomic<unsigned> steps { 0 };

    void process (double dt, const ArpInputs& in)
    {
        trigLeft = std::max (0.0, trigLeft - dt);
        for (auto& v : voices)
        {
            if (v.gap > 0.0) v.gap -= dt;
            if (v.left > 0.0) v.left -= dt;
        }
        // El reloj, 8 muestras despues que las notas: si el mismo reloj mueve lo que toca las notas, ya han llegado.
        line = line << 1 | (unsigned) in.clock;
        resets = resets << 1 | (unsigned) in.reset;
        const bool tick = (line >> 8) & 1u, reset = (resets >> 8) & 1u;
        clock.process (dt, in.clockConnected, tick, reset, true, in.pulsesPerBeat);
        if (reset)
            step = parity = 0;
        const bool started = listen (in);
        if (count == 0)
            step = parity = 0;
        held.store (count, std::memory_order_relaxed);

        const double sw = arpSwingAt (in.swing);
        sinceStep += dt;
        if (in.clockConnected)
        {
            toNext = 0.0;
            const double stepBeats = arpStepBeats (arpStepIndexAt (in.rate)), pair = 2.0 * stepBeats, seconds = stepBeats * clock.beatSeconds (in.pulsesPerBeat);
            bool fired = false;
            if (clock.to > clock.from)
                for (double m = std::floor (clock.from / pair); m * pair < clock.to; m += 1.0)
                    for (int q = 0; q < 2; ++q)
                    {
                        const double at = m * pair + (q == 0 ? 0.0 : stepBeats * (1.0 + sw));
                        if (at < clock.from || at >= clock.to)
                            continue;
                        odd = q == 1;
                        emptyStep = count == 0;
                        sinceStep = 0.0;
                        fire (in, seconds * (odd ? 1.0 - sw : 1.0 + sw));
                        fired = true;
                    }
            if (started && ! fired && emptyStep && sinceStep <= 0.004) // (llega hasta 4 ms tarde a un paso vacio: suena ya)
            {
                emptyStep = false;
                fire (in, seconds * (odd ? 1.0 - sw : 1.0 + sw));
            }
        }
        else
        {
            if (started)
                toNext = 0.0, parity = 0;
            if (count > 0 && (toNext -= dt) <= 0.0)
            {
                const double interval = arpStepMsAt (in.rate) * 0.001 * ((parity & 1) ? 1.0 - sw : 1.0 + sw);
                ++parity;
                toNext = std::max (0.0, toNext + interval); // (arrastra lo que se paso: no se retrasa)
                fire (in, interval);
            }
        }
    }

private:
    std::array<Note, kMax> notes;
    std::array<bool, kMax> wasDown {};
    int count = 0, step = 0, parity = 0;
    long long serial = 0;
    unsigned line = 0, resets = 0, rng = 0x9E3779B9u;
    double toNext = 0.0, sinceStep = 1.0e9;
    bool odd = false, emptyStep = false;

    void remove (int k)
    {
        for (; k + 1 < count; ++k)
            notes[(size_t) k] = notes[(size_t) k + 1];
        --count;
    }
    // Lo que se pulsa y se suelta. Devuelve si acaba de entrar la primera nota.
    bool listen (const ArpInputs& in)
    {
        const bool wasEmpty = count == 0;
        int downBefore = 0;
        for (const bool d : wasDown)
            downBefore += d;
        for (int c = 0; c < kMax; ++c)
        {
            const bool d = c < in.channels && in.down[c];
            int at = -1;
            for (int k = 0; k < count && at < 0; ++k)
                if (notes[(size_t) k].channel == c)
                    at = k;
            if (d && ! wasDown[(size_t) c])
            {
                if (in.hold && downBefore == 0) // (HOLD: unas nuevas, despues de soltarlo todo, empiezan otro arpegio)
                {
                    count = 0;
                    at = -1;
                    step = 0;
                }
                downBefore = 1;
                if (at >= 0)
                    remove (at);
                if (count < kMax)
                    notes[(size_t) count++] = { in.volts[c], in.velocity[c], c, serial++ };
            }
            else if (d && at >= 0)
                notes[(size_t) at].volts = in.volts[c]; // (la nota cambia sin soltar)
            else if (! d && at >= 0 && ! in.hold)
                remove (at);
            wasDown[(size_t) c] = d;
        }
        return wasEmpty && count > 0;
    }
    void fire (const ArpInputs& in, double interval)
    {
        if (count <= 0)
            return;
        std::array<Note, kMax> base = notes;
        const bool played = in.mode == 5;
        std::sort (base.begin(), base.begin() + count, [played] (const Note& a, const Note& b) { return played || a.volts == b.volts ? a.order < b.order : a.volts < b.volts; });
        int n = 0; // (dos iguales, una)
        for (int k = 0; k < count; ++k)
        {
            bool there = false;
            for (int q = 0; q < n; ++q)
                there |= std::abs (base[(size_t) q].volts - base[(size_t) k].volts) < 0.001f;
            if (! there)
                base[(size_t) n++] = base[(size_t) k];
        }
        const int total = n * std::clamp (in.octaves, 1, 4);
        const double len = std::max (0.0005, interval * std::clamp ((double) in.gate, 0.01, 1.0));
        auto play = [&] (int j, int voice) {
            auto& v = voices[(size_t) voice];
            if (v.left > 0.0)
                v.gap = 0.001;
            v.left = len + std::max (0.0, v.gap);
            v.volts = base[(size_t) (j % n)].volts + (float) (j / n);
            v.velocity = base[(size_t) (j % n)].velocity;
        };
        int j = 0;
        if (in.mode == 6) // ACORDE: todas a la vez
        {
            outChannels = std::min (total, kMax);
            for (int k = 0; k < outChannels; ++k)
                play (k, k);
            for (int k = outChannels; k < kMax; ++k)
                voices[(size_t) k].left = 0.0;
            j = -2;
        }
        else
        {
            if (in.mode == 1)
                j = total - 1 - step % total;
            else if (in.mode == 2 || in.mode == 3)
            {
                const int period = total > 1 ? 2 * total - 2 : 1, i = step % period;
                j = i < total ? i : period - i;
                if (in.mode == 3)
                    j = total - 1 - j;
            }
            else if (in.mode == 4)
            {
                rng = rng * 1664525u + 1013904223u;
                j = (int) ((rng >> 8) % (unsigned) total);
            }
            else
                j = step % total;
            outChannels = 1;
            for (int k = 1; k < kMax; ++k)
                voices[(size_t) k].left = 0.0;
            play (j, 0);
        }
        trigLeft = 0.001;
        ++step;
        last.store (j, std::memory_order_relaxed);
        steps.fetch_add (1, std::memory_order_relaxed);
    }
};
} // namespace waaah
