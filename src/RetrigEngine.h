// El AUDIO RTRG de OidoPads y WaaahSynth, muestra a muestra y con el reloj de Rack. Sin Rack: se prueba solo.
// Al pulsar, el loop empieza en la rejilla de su duracion. La primera vuelta es el directo (que se va grabando); luego
// se repite ese trozo tal cual. Al soltar, vuelve al audio de ahora sin descuadrarse.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace waaah
{
constexpr int kRolls = 19;
inline const char* rollName (int i)
{
    static const char* const n[kRolls] = { "1/1", "1/2D", "1/2", "1/2T", "1/4D", "1/4", "1/4T", "1/8D", "1/8", "1/8T", "1/16D", "1/16", "1/16T", "1/32D", "1/32", "1/32T", "1/64D", "1/64", "1/64T" };
    return n[std::clamp (i, 0, kRolls - 1)];
}
inline double rollBeats (int i)
{
    static const double b[kRolls] = { 4.0, 3.0, 2.0, 4.0 / 3.0, 1.5, 1.0, 2.0 / 3.0, 0.75, 0.5, 1.0 / 3.0, 0.375, 0.25, 1.0 / 6.0, 0.1875, 0.125, 1.0 / 12.0, 0.09375, 0.0625, 1.0 / 24.0 };
    return b[std::clamp (i, 0, kRolls - 1)];
}
constexpr int kDefaultRoll = 11; // 1/16

struct RetrigInputs
{
    bool held = false, fresh = false;  // pulsado; volver a grabar desde aqui
    int roll = kDefaultRoll;
    float mix = 1.0f;
    double beat = 0.0, beatSeconds = 0.5; // por donde va el compas (negras) y lo que dura una
    bool running = false;                 // hay reloj y avanza
};

struct RetrigEngine
{
    static constexpr int kView = 110;
    // Para la pantalla: la onda del loop (o del directo), por donde va y cuantas veces lo ha repetido.
    std::array<std::atomic<float>, kView> view {};
    std::atomic<float> viewAt { 0.0f };
    std::atomic<int> state { 0 }, laps { 0 }; // 0 directo, 1 primera vuelta, 2 repite
    bool lapStart = false; // (en esta muestra empieza una repeticion)

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        size = (int) (sr * 16.0); // (loops de hasta 8 s)
        for (auto& t : tape)
            for (auto& c : t)
                c.assign ((size_t) size, 0.0f);
        reset();
    }
    void reset()
    {
        for (auto& t : tape)
            for (auto& c : t)
                std::fill (c.begin(), c.end(), 0.0f);
        write = { 0, 0 };
        known = { 0, 0 };
        rec = 0;
        active = ready = false;
        mixNow = 0.0f;
        declick = last = {};
        state = laps = 0;
        for (auto& v : view)
            v = 0.0f;
    }
    void process (float& l, float& r, const RetrigInputs& in)
    {
        lapStart = false;
        const double perSample = 1.0 / (std::max (1.0e-3, in.beatSeconds) * sr), beats = rollBeats (in.roll);
        const int wanted = std::clamp ((int) std::lround (beats / perSample), 64, size / 2);
        bool jump = false;

        if (in.fresh && active) // NUEVO: se suelta lo que se repetia y se graba otra vez
        {
            jump = ready;
            active = ready = false;
        }
        if (in.held && ! active)
        {
            jump |= ready; // (se vuelve a pulsar cuando aun se fundia el de antes)
            int since = 0;
            baseBeat = -1.0;
            if (in.running)
            {
                const double grid = std::floor (in.beat / beats + 1.0e-9) * beats;
                since = std::clamp ((int) std::lround ((in.beat - grid) / perSample), 0, wanted - 1);
                // Un pelin antes de la linea (el gate llega antes que el reloj): es esa linea, no la anterior.
                if (wanted - since < std::min ((int) (0.002 * sr), wanted / 8))
                    since = 0;
                since = std::min (since, known[(size_t) rec]);
                baseBeat = in.beat - since * perSample;
            }
            active = true;
            ready = false;
            mixNow = 0.0f;
            len = wanted;
            appliedRoll = in.roll;
            start = wrap (write[(size_t) rec] - since);
            pos = since;
            laps.store (0, std::memory_order_relaxed);
        }
        else if (! in.held && active)
            active = false; // (sigue sonando mientras se funde con el directo)

        // LOOP (o el tempo) cambia mientras se mantiene. Una muestra arriba o abajo del reloj no cuenta.
        if (ready && active && (in.roll != appliedRoll || std::abs (wanted - applied) > applied / 50 + 2))
        {
            const int baseEnd = baseStart + recorded;
            if (wanted <= recorded) // mas corto: un trozo de lo grabado, desde su principio
            {
                start = wrap (baseStart);
                len = wanted;
                pos %= len;
            }
            else
            {
                int back = wanted;
                double startBeat = 0.0;
                const bool grid = baseBeat >= 0.0 && in.running;
                if (grid) // mas largo: el ultimo tramo entero de la rejilla nueva que cabe en lo que sonaba
                {
                    const double endBeat = baseBeat + recorded * perSample;
                    startBeat = (std::floor (endBeat / beats + 1.0e-9) - 1.0) * beats;
                    back = std::max (wanted, (int) std::lround ((endBeat - startBeat) / perSample));
                }
                if (back <= available)
                {
                    start = wrap (baseEnd - back);
                    len = wanted;
                    if (grid)
                    {
                        const double into = std::fmod (in.beat - startBeat, beats);
                        pos = std::clamp ((int) std::lround ((into < 0.0 ? into + beats : into) / perSample), 0, len - 1);
                    }
                    else
                        pos = (pos + wanted - recorded % wanted) % wanted;
                }
                else // no hay tanto grabado: se graba de nuevo, desde aqui
                {
                    ready = active = false;
                    mixNow = 0.0f;
                }
            }
            applied = wanted;
            appliedRoll = in.roll;
            lap = len;
            jump = true;
        }

        if (ready && pos >= lap) // otra vuelta
        {
            pos = 0;
            newLap (in, beats);
        }
        if (active && ! ready && pos >= len) // fin de la primera vuelta: a repetir. Lo que entra, a la otra cinta
        {
            ready = true;
            recorded = applied = len;
            baseStart = start;
            available = known[(size_t) rec];
            rec = 1 - rec;
            known[(size_t) rec] = 0;
            pos = 0;
            newLap (in, beats);
        }
        // El directo se graba siempre (en la cinta que no se repite).
        {
            auto& t = tape[(size_t) rec];
            int& w = write[(size_t) rec];
            t[0][(size_t) w] = l;
            t[1][(size_t) w] = r;
            w = wrap (w + 1);
            known[(size_t) rec] = std::min (known[(size_t) rec] + 1, size);
        }

        const float ramp = 1.0f / (float) (0.004 * sr), target = active && ready ? in.mix : 0.0f;
        mixNow = mixNow < target ? std::min (target, mixNow + ramp) : std::max (target, mixNow - ramp);
        float seen = std::max (std::abs (l), std::abs (r));
        int at = pos, of = len;
        if (ready)
        {
            const int fade = std::max (1, std::min ((int) (0.003 * sr), len / 4));
            const float edge = std::clamp (std::min ((float) pos / (float) fade, (float) (std::min (len, lap) - 1 - pos) / (float) fade), 0.0f, 1.0f);
            const auto& t = tape[(size_t) (1 - rec)];
            const size_t read = (size_t) wrap (start + pos);
            const float hl = t[0][read] * edge, hr = t[1][read] * edge;
            seen = std::max (std::abs (t[0][read]), std::abs (t[1][read]));
            l = l * (1.0f - mixNow) + hl * mixNow;
            r = r * (1.0f - mixNow) + hr * mixNow;
            ++pos;
            if (! active && mixNow <= 0.0f)
                ready = false;
        }
        else if (active)
            ++pos;
        else // (en directo: lo que pasa, para la pantalla)
        {
            of = wanted;
            idle = in.running ? (int) (std::fmod (std::max (0.0, in.beat), beats) / perSample) : idle + 1;
            if (idle >= of)
                idle = 0;
            at = idle;
        }
        if (jump)
            declick = { last[0] - l, last[1] - r };
        const float k = std::exp (-1.0f / (float) (0.002 * sr));
        l += declick[0];
        r += declick[1];
        for (auto& d : declick)
            d = std::abs (d) < 1.0e-6f ? 0.0f : d * k;
        last = { l, r };

        const int bin = std::clamp ((int) ((long long) at * kView / std::max (1, of)), 0, kView - 1);
        if (bin != lastBin)
        {
            lastBin = bin;
            peak = 0.0f;
        }
        peak = std::max (peak, seen);
        view[(size_t) bin].store (peak, std::memory_order_relaxed);
        viewAt.store ((float) at / (float) std::max (1, of), std::memory_order_relaxed);
        state.store (! active ? 0 : ready ? 2 : 1, std::memory_order_relaxed);
    }

private:
    int wrap (int i) const { return ((i % size) + size) % size; }
    // Empieza una repeticion. Si el reloj se ha ido unas muestras, esta vuelta dura eso de mas o de menos: no se descuadra.
    void newLap (const RetrigInputs& in, double beats)
    {
        lap = len;
        if (in.running && baseBeat >= 0.0)
        {
            const double off = in.beat / beats - std::round (in.beat / beats); // (cuanto se ha pasado de la linea)
            if (std::abs (off) < 0.02)
                lap = std::max (32, len - (int) std::lround (off * len));
        }
        lapStart = active;
        if (active)
            laps.fetch_add (1, std::memory_order_relaxed);
    }
    double sr = 48000.0;
    int size = 1;
    std::array<std::array<std::vector<float>, 2>, 2> tape; // dos cintas: en una se graba y la otra se repite
    std::array<int, 2> write {}, known {};
    int rec = 0;
    bool active = false, ready = false;
    float mixNow = 0.0f;
    int start = 0, len = 64, pos = 0, lap = 64, baseStart = 0, recorded = 0, applied = 0, appliedRoll = kDefaultRoll, available = 0;
    double baseBeat = -1.0;
    std::array<float, 2> declick {}, last {};
    int idle = 0, lastBin = -1;
    float peak = 0.0f;
};
} // namespace waaah
