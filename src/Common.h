// Lo que comparten los motores de los modulos de notas: las 8 salidas, el reloj y el paso de datos de la interfaz al audio.
#pragma once
#include "ToolsCore.h"
#include <array>
#include <atomic>

namespace waaah
{
using namespace gbastudio;
constexpr int kOuts = 8, kMaxVoices = 16;

// La interfaz deja lo nuevo; el audio lo coge y devuelve lo viejo, sin esperas ni pedir memoria.
template <typename T> struct Handoff
{
    std::atomic<T*> next { nullptr }, garbage { nullptr };
    T* now = nullptr;
    ~Handoff() { delete next.load(); delete garbage.load(); delete now; }
    void publish (T* t)
    {
        delete garbage.exchange (nullptr);
        delete next.exchange (t);
    }
    void take()
    {
        if (next.load (std::memory_order_relaxed) == nullptr || garbage.load (std::memory_order_acquire) != nullptr)
            return;
        if (auto* p = next.exchange (nullptr, std::memory_order_acq_rel))
        {
            garbage.store (now, std::memory_order_release);
            now = p;
        }
    }
};

// Las 8 salidas (GATE, TRIG y V/OCT) y la polifonica con todo.
struct OutBank
{
    struct Out
    {
        double gateLeft = 0.0, gap = 0.0, trigLeft = 0.0;
        int channels = 1;
        float volts[kMaxVoices] {};
        float velocity = 0.8f;
        long long stamp = -1;
        std::atomic<unsigned> hits { 0 }; // para que la pantalla encienda su luz
    };
    struct Voice { double left = 0.0, gap = 0.0; int pitch = -1; float volts = 0.0f, velocity = 0.0f; long long stamp = -1; };
    std::array<Out, kOuts> outs;
    std::array<Voice, kMaxVoices> voices;
    double turnPulse = 0.0;
    long long now = 0;

    void tickOuts (double dt)
    {
        ++now;
        for (auto& o : outs)
        {
            if (o.gap > 0.0) o.gap -= dt;
            if (o.gateLeft > 0.0) o.gateLeft -= dt;
            if (o.trigLeft > 0.0) o.trigLeft -= dt;
        }
        for (auto& v : voices)
        {
            if (v.gap > 0.0) v.gap -= dt;
            if (v.left > 0.0) v.left -= dt;
        }
        if (turnPulse > 0.0) turnPulse -= dt;
    }
    void play (const int* pitch, int count, float velocity, unsigned mask, double gateTime, int polyVoices)
    {
        for (int o = 0; o < kOuts; ++o)
        {
            if ((mask & (1u << o)) == 0)
                continue;
            auto& out = outs[(size_t) o];
            if (out.stamp != now)
            {
                if (out.gateLeft > 0.0) // aun sonaba: baja un milisegundo para que se note el golpe nuevo
                    out.gap = 0.001;
                out.channels = 0;
                out.velocity = 0.0f;
                out.stamp = now;
            }
            out.gateLeft = gateTime + (out.gap > 0.0 ? out.gap : 0.0);
            out.trigLeft = 0.001;
            out.velocity = std::max (out.velocity, velocity);
            for (int i = 0; i < count && out.channels < kMaxVoices; ++i) // (dos golpes a la vez: las notas de los dos)
                out.volts[out.channels++] = (float) (pitch[i] - 60) / 12.0f;
            out.hits.fetch_add (1, std::memory_order_relaxed);
        }
        for (int i = 0; i < count; ++i)
        {
            const int n = std::clamp (polyVoices, 1, kMaxVoices);
            int best = -1;
            for (int v = 0; v < n && best < 0; ++v) // la misma nota, su voz
                if (voices[(size_t) v].left > 0.0 && voices[(size_t) v].pitch == pitch[i])
                    best = v;
            for (int v = 0; v < n && best < 0; ++v) // o una libre
                if (voices[(size_t) v].left <= 0.0)
                    best = v;
            if (best < 0) // o la mas vieja
            {
                best = 0;
                for (int v = 1; v < n; ++v)
                    if (voices[(size_t) v].stamp < voices[(size_t) best].stamp)
                        best = v;
            }
            auto& v = voices[(size_t) best];
            if (v.left > 0.0 && v.stamp != now)
                v.gap = 0.001;
            v.left = gateTime + std::max (0.0, v.gap);
            v.pitch = pitch[i];
            v.volts = (float) (pitch[i] - 60) / 12.0f;
            v.velocity = velocity;
            v.stamp = now;
        }
    }
};

// El reloj: cuenta los pulsos y mide cuanto hay entre ellos, para saber por donde va entre uno y otro. Cada muestra
// avanza de «from» a «to» (en negras).
struct BeatClock
{
    std::atomic<double> period { 0.5 }; // segundos por pulso del reloj
    double from = 0.0, to = 0.0;
    bool changed = false; // (se acaba de enchufar o desenchufar)

    double beatSeconds (int pulsesPerBeat) const { return period.load (std::memory_order_relaxed) * std::max (1, pulsesPerBeat); }
    void process (double dt, bool connected, bool tick, bool reset, bool run, int pulsesPerBeat)
    {
        sinceClock += dt;
        bool go = false;
        if (tick)
        {
            if (sinceClock < 10.0 && sinceClock > 1.0e-4 && clocked)
                period.store (sinceClock, std::memory_order_relaxed);
            sinceClock = 0.0;
            clocked = go = true;
        }
        changed = connected != wasConnected;
        if (changed)
        {
            wasConnected = connected;
            pulses = -1;
        }
        if (reset)
        {
            pulses = -1; // (al siguiente pulso, arriba)
            if (! go && sinceClock < 0.002) // el pulso llego justo antes que el reinicio: cuenta como el primero
                go = true;
        }
        const double ppb = std::max (1, pulsesPerBeat);
        if (run && connected)
        {
            double before = position;
            if (go)
            {
                if (pulses < 0)
                    before = 0.0;
                ++pulses;
            }
            // Entre pulsos avanza a lo que duro el ultimo; si el siguiente tarda, espera justo antes de el.
            position = pulses < 0 ? 0.0 : (double) pulses + std::min (sinceClock / period.load (std::memory_order_relaxed), 0.9999999);
            if (! wasRunning)
                before = position;
            if (pulses < 0)
                from = to = 0.0;
            else
            {
                from = std::min (before, position) / ppb;
                to = position / ppb;
            }
        }
        else
            from = to = std::max (0.0, position) / ppb;
        wasRunning = run;
    }

private:
    long long pulses = -1;
    double sinceClock = 100.0, position = 0.0;
    bool clocked = false, wasConnected = false, wasRunning = true;
};
} // namespace waaah
