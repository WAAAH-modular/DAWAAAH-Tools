#include "AudioTools.h"

#include <algorithm>
#include <cmath>

namespace gbastudio
{
namespace
{
constexpr double kTwoPi = 6.283185307179586;
float noteToHz (float note) { return 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f); }
} // namespace

const std::vector<AutotuneScale>& autotuneScales()
{
    static const std::vector<AutotuneScale> list {
        { "CHROMATIC", 0x0FFF },     { "MAJOR", 0x0AB5 },          { "MINOR", 0x05AD },        { "HARMONIC MINOR", 0x09AD },
        { "DORIAN", 0x06AD },        { "PHRYGIAN", 0x05AB },         { "LYDIAN", 0x0AD5 },        { "MIXOLYDIAN", 0x06B5 },
        { "MAJOR PENTA", 0x0295 },   { "MINOR PENTA", 0x04A9 },    { "BLUES", 0x04E9 },
    };
    return list;
}

//==============================================================================
// La altura: YIN a 12 kHz (de 70 Hz a 1 kHz), cada ~5 ms.

void PitchTracker::prepare (double sampleRate)
{
    rate = sampleRate;
    reset();
}

void PitchTracker::reset()
{
    ring.fill (0.0f);
    pos = sinceHop = decimCount = 0;
    decimSum = 0.0f;
    hz = 0.0f;
}

float PitchTracker::push (const float* in, int n)
{
    for (int i = 0; i < n; ++i)
    {
        decimSum += in[i];
        if (++decimCount < kDecim)
            continue;
        ring[(size_t) pos] = decimSum / (float) kDecim;
        pos = (pos + 1) % kWindow;
        decimSum = 0.0f;
        decimCount = 0;
        if (++sinceHop >= kHop)
        {
            sinceHop = 0;
            analyse();
        }
    }
    return hz;
}

void PitchTracker::analyse()
{
    const double r = rate / kDecim;
    const int tauMin = std::max (2, (int) (r / 1000.0)), tauMax = std::min (kWindow / 2 - 1, (int) (r / 70.0));
    const int length = kWindow - tauMax;
    std::array<float, kWindow> x {};
    float energy = 0.0f;
    for (int i = 0; i < kWindow; ++i)
    {
        x[(size_t) i] = ring[(size_t) ((pos + i) % kWindow)];
        energy += x[(size_t) i] * x[(size_t) i];
    }
    if (energy / kWindow < 1.0e-6f) // (silencio: nada que seguir)
    {
        hz = 0.0f;
        return;
    }
    // La diferencia de la señal consigo misma retrasada; normalizada por la media de lo de antes (YIN).
    diff[0] = 1.0f;
    float running = 0.0f;
    int best = -1;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        float d = 0.0f;
        for (int j = 0; j < length; ++j)
        {
            const float v = x[(size_t) j] - x[(size_t) (j + tau)];
            d += v * v;
        }
        running += d;
        diff[(size_t) tau] = running > 0.0f ? d * (float) tau / running : 1.0f;
    }
    for (int tau = tauMin; tau < tauMax; ++tau)
        if (diff[(size_t) tau] < 0.15f)
        {
            while (tau + 1 < tauMax && diff[(size_t) tau + 1] < diff[(size_t) tau])
                ++tau;
            best = tau;
            break;
        }
    if (best < 0)
    {
        hz = 0.0f;
        return;
    }
    // Entre muestras: la parábola por los tres puntos.
    double t = best;
    const float a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
    if (const float den = a - 2.0f * b + c; std::abs (den) > 1.0e-9f)
        t += 0.5 * (a - c) / den;
    hz = (float) (r / t);
}

//==============================================================================
// AUTOTUNE (PSOLA)

void AutotuneDsp::prepare (double sampleRate, int maxBlock)
{
    rate = sampleRate;
    // El retraso: lo que tarda en estar entero un trozo del periodo más largo (70 Hz), dos veces, y un poco más.
    const int maxPeriod = (int) std::ceil (sampleRate / 70.0);
    latency = 2 * maxPeriod + 128;
    mono.assign ((size_t) std::max (256, maxBlock), 0.0f); // (se trabaja de 64 en 64: nunca más pequeño que eso)
    for (auto* set : { &inRing, &outRing })
        for (auto& b : *set)
            b.assign ((size_t) kRing, 0.0f);
    window.resize (4096);
    for (size_t i = 0; i < window.size(); ++i)
        window[i] = 0.5f - 0.5f * (float) std::cos (kTwoPi * (double) i / (double) window.size());
    tracker.prepare (sampleRate);
    reset();
}

void AutotuneDsp::reset()
{
    for (auto* set : { &inRing, &outRing })
        for (auto& b : *set)
            std::fill (b.begin(), b.end(), 0.0f);
    tracker.reset();
    shift = 0.0f;
    target = -1;
    now = 0;
    lastMark = 0;
    period = (float) (rate * 0.005);
    nextSynth = (double) period;
}

void AutotuneDsp::addGrain (long long from, double at, int half, float gain)
{
    // El trozo de la entrada alrededor de «from» (±half), con su ventana, sumado a la salida alrededor de «at».
    const long long base = (long long) std::floor (at);
    const float frac = (float) (at - (double) base);
    const double step = (double) window.size() / (2.0 * half);
    for (int j = -half; j < half; ++j)
    {
        const float w = window[(size_t) std::min ((double) window.size() - 1, (j + half + frac) * step)] * gain;
        const auto src = (size_t) ((from + j) & (kRing - 1));
        const auto dst = (size_t) ((base + j) & (kRing - 1));
        for (int c = 0; c < 2; ++c)
            outRing[(size_t) c][dst] += inRing[(size_t) c][src] * w;
    }
}

void AutotuneDsp::process (float* l, float* r, int n, const AutotuneTool& tool, float amount, float speed, int root)
{
    constexpr int kSub = 64; // (de 64 en 64 muestras: la altura y los trozos)
    const double unvoiced = rate * 0.005;
    for (int at = 0; at < n; at += kSub)
    {
        const int m = std::min (kSub, n - at);
        for (int i = 0; i < m; ++i)
            mono[(size_t) i] = 0.5f * (l[at + i] + r[at + i]);
        const float hz = tracker.push (mono.data(), m);
        float want = 0.0f;
        if (hz > 0.0f)
        {
            const float note = 69.0f + 12.0f * std::log2 (hz / 440.0f);
            AutotuneTool t = tool;
            t.root = root;
            // La permitida más cercana; la de antes se queda mientras no quede claramente más cerca otra (sin temblar
            // entre dos).
            int best = -1;
            float bestDistance = 1.0e9f;
            for (int k = (int) std::floor (note) - 6; k <= (int) std::ceil (note) + 6; ++k)
                if (t.allows (k))
                    if (const float d = std::abs ((float) k - note); d < bestDistance)
                    {
                        bestDistance = d;
                        best = k;
                    }
            if (best >= 0)
            {
                if (target >= 0 && t.allows (target) && std::abs ((float) target - note) < bestDistance + 0.1f && std::abs ((float) target - note) < 0.6f)
                    best = target;
                target = best;
                want = ((float) best - note) * std::clamp (amount, 0.0f, 1.0f);
            }
        }
        // Hacia lo que toca: al momento con velocidad 0; con 1, ~400 ms. Sin nota clara, vuelve despacio a nada.
        const double seconds = (double) m / rate;
        const double tau = hz > 0.0f ? std::max (1.0e-4, (double) std::clamp (speed, 0.0f, 1.0f) * 0.4) : 0.08;
        shift += (want - shift) * (float) (1.0 - std::exp (-seconds / tau));
        // El periodo de ahora (sin nota clara, uno corto y fijo: con proporción 1 sale tal cual).
        const float goalPeriod = hz > 0.0f ? (float) (rate / hz) : (float) unvoiced;
        period += (goalPeriod - period) * 0.5f;
        const int half = std::clamp ((int) std::lround (period), 16, latency / 2 - 32);
        const double ratio = std::pow (2.0, (double) shift / 12.0);

        // Entra lo nuevo.
        for (int i = 0; i < m; ++i)
        {
            const auto k = (size_t) ((now + i) & (kRing - 1));
            inRing[0][k] = l[at + i];
            inRing[1][k] = r[at + i];
        }
        now += m;
        // Las marcas de análisis, cada periodo, mientras haya entrada para un trozo entero alrededor.
        while (lastMark + 2 * half <= now - half)
            lastMark += half;
        // Los trozos: cada periodo / proporción; cada uno sale de la marca de análisis más cercana (así el tiempo no se
        // mueve: se repite o se salta algún periodo). Más juntos, suman más: se compensa.
        const float gain = ratio > 1.0 ? (float) (1.0 / ratio) : 1.0f;
        while (nextSynth + half <= (double) now)
        {
            long long mark = lastMark;
            while (mark - half > (long long) nextSynth)
                mark -= half;
            if ((long long) nextSynth - mark > half / 2)
                mark += half;
            mark = std::min (mark, now - half);
            addGrain (mark, nextSynth, half, gain);
            nextSynth += (double) half / ratio;
        }
        // Sale lo de hace «latency» muestras (ya con todos sus trozos).
        for (int i = 0; i < m; ++i)
        {
            const auto k = (size_t) ((now - m + i - latency) & (kRing - 1));
            l[at + i] = outRing[0][k];
            r[at + i] = outRing[1][k];
            outRing[0][k] = outRing[1][k] = 0.0f;
        }
    }
}

//==============================================================================
// COMB

void CombDsp::prepare (double sampleRate)
{
    rate = sampleRate;
    for (auto& b : line)
        b.assign ((size_t) (sampleRate / 20.0) + 4, 0.0f);
    reset();
}

void CombDsp::reset()
{
    for (auto& b : line)
        std::fill (b.begin(), b.end(), 0.0f);
    pos = 0;
    low.fill (0.0f);
    delay = 0.0f;
}

void CombDsp::process (float* l, float* r, int n, float tune, float feedback, float damp, float mix)
{
    const int size = (int) line[0].size();
    if (size < 8)
        return;
    const float note = tune; // RACK: la nota MIDI tal cual (con decimales: V/OCT)
    const float wantDelay = std::clamp ((float) rate / noteToHz (note), 2.0f, (float) size - 3.0f);
    if (delay <= 0.0f)
        delay = wantDelay;
    const float g = (std::clamp (feedback, 0.0f, 1.0f) - 0.5f) * 1.96f;
    // El filtro del bucle (un polo): 0 deja pasar todo, 1 se come los agudos.
    const float a = 1.0f - std::clamp (damp, 0.0f, 1.0f) * 0.95f;
    const float wet = std::clamp (mix, 0.0f, 1.0f), dry = 1.0f - wet;
    const float norm = 1.0f - 0.7f * std::abs (g); // (que al resonar no suba tanto)
    float* io[2] = { l, r };
    for (int i = 0; i < n; ++i)
    {
        delay += (wantDelay - delay) * 0.002f;
        float readAt = (float) pos - delay;
        if (readAt < 0.0f)
            readAt += (float) size;
        const int i0 = (int) readAt;
        const float frac = readAt - (float) i0;
        const int i1 = (i0 + 1) % size;
        for (int c = 0; c < 2; ++c)
        {
            auto& b = line[(size_t) c];
            const float back = b[(size_t) i0] + (b[(size_t) i1] - b[(size_t) i0]) * frac;
            low[(size_t) c] += (back - low[(size_t) c]) * a;
            const float x = io[c][i];
            const float y = x + g * low[(size_t) c];
            b[(size_t) pos] = std::clamp (y, -4.0f, 4.0f);
            io[c][i] = dry * x + wet * y * norm;
        }
        pos = (pos + 1) % size;
    }
}

//==============================================================================
// VOCODER

void VocoderDsp::Biquad::bandpass (double rate, double hz, double q)
{
    hz = std::clamp (hz, 20.0, rate * 0.45);
    const double w = kTwoPi * hz / rate, alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
    b0 = (float) (alpha / a0);
    b1 = 0.0f;
    b2 = (float) (-alpha / a0);
    a1 = (float) (-2.0 * std::cos (w) / a0);
    a2 = (float) ((1.0 - alpha) / a0);
}

void VocoderDsp::Svf::set (double rate, double hz, double q)
{
    hz = std::clamp (hz, 10.0, rate * 0.49);
    g = (float) std::tan (3.141592653589793 * hz / rate);
    k = (float) (1.0 / std::max (0.5, q));
    a1 = 1.0f / (1.0f + g * (g + k));
    a2 = g * a1;
    a3 = g * a2;
}

void VocoderDsp::Svf::run (float x, float& low, float& band, float& high)
{
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    low = v2;
    band = v1;
    high = x - k * v1 - v2;
}

void VocoderDsp::prepare (double sampleRate, int)
{
    rate = sampleRate;
    bandsMade = 0;
    formantMade = { -1.0f, -1.0f };
    reset();
}

void VocoderDsp::reset()
{
    for (auto* set : { &mod1, &mod2, &car1[0], &car1[1], &car2[0], &car2[1], &nz1, &nz2 })
        for (auto& f : *set)
            f.z1 = f.z2 = 0.0f;
    env.fill (0.0f);
    carEnv.fill (0.0f);
    noiseEnv.fill (0.0f);
    bandShow.fill (0.0f);
    burstNowLevel = 0.0f;
    vowelPow = plainPow = 0.0f;
    vowelMatch = 1.0f;
    smOut = -1.0f; // (la primera vez, los mandos se ponen tal cual)
    for (auto& v : voices)
        v = Voice();
    monoStack.clear();
    monoStack.reserve (128);
    pendingBend.fill (0.0f);
    hpState = hpPrev = unvoiced = fastEnv = slowEnv = burst = 0.0f;
    gateEnv = gateGain = 0.0f;
    for (auto& f : vowelFilter)
        f = Svf();
    for (auto* set : { &highPass, &lowPass })
        for (auto& f : *set)
            f = Svf();
    lfoPhase.fill (0.0);
    lfoOut.fill (0.0f);
    envOut = 0.0f;
}

void VocoderDsp::design (int bands)
{
    // De 60 Hz a 15 kHz, en escala logarítmica; cada banda, dos filtros seguidos (cae rápido fuera de ella).
    const double lo = 60.0, hi = 15000.0;
    const double octaves = std::log2 (hi / lo), q = (double) bands / octaves * 1.45;
    for (int b = 0; b < bands; ++b)
    {
        const double hz = lo * std::pow (hi / lo, (b + 0.5) / bands);
        bandHz[(size_t) b] = (float) hz;
        mod1[(size_t) b].bandpass (rate, hz, q);
        mod2[(size_t) b].bandpass (rate, hz, q);
        nz1[(size_t) b].bandpass (rate, hz, q);
        nz2[(size_t) b].bandpass (rate, hz, q);
    }
    bandsMade = bands;
    formantMade = { -1000.0f, -1000.0f };
}

void VocoderDsp::designCarrier (int which, float formantSemis)
{
    // Las bandas del portador de un oscilador, movidas con su FORMANTE (la voz más grave o más aguda sin cambiar de nota).
    const double shift = std::pow (2.0, (double) formantSemis / 12.0);
    const double octaves = std::log2 (15000.0 / 60.0), q = (double) bandsMade / octaves * 1.45;
    for (int b = 0; b < bandsMade; ++b)
    {
        car1[(size_t) which][(size_t) b].bandpass (rate, bandHz[(size_t) b] * shift, q);
        car2[(size_t) which][(size_t) b].bandpass (rate, bandHz[(size_t) b] * shift, q);
    }
    formantMade[(size_t) which] = formantSemis;
}

void VocoderDsp::noteOn (int pitch, float velocity, const VocoderTool& tool)
{
    velocity = std::clamp (velocity, 0.05f, 1.0f);
    for (int i = 0; i < kVocLfos; ++i) // (los LFOs que vuelven a empezar con cada nota)
        if (tool.lfo[(size_t) i].retrig && ! tool.lfo[(size_t) i].sync)
            lfoPhase[(size_t) i] = 0.0;
    if (tool.mono)
    {
        // MONO: suena la última pulsada. Si ya sonaba otra, se desliza hasta ella (GLIDE) sin volver a atacar.
        monoStack.erase (std::remove (monoStack.begin(), monoStack.end(), pitch), monoStack.end());
        if (monoStack.size() < 128)
            monoStack.push_back (pitch);
        auto& v = voices[0];
        const bool legato = v.held;
        v.pitch = pitch;
        v.bendSemis = pendingBend[(size_t) std::clamp (pitch, 0, 127)];
        if (! legato)
        {
            v.pitchNow = (float) pitch;
            v.velocity = velocity;
        }
        v.held = true;
        for (int k = 1; k < kVoices; ++k)
            voices[(size_t) k].held = false;
        return;
    }
    // POLI: la misma nota si ya estaba; si no, una libre; si no hay, la más vieja.
    int use = -1;
    for (int k = 0; k < kVoices; ++k)
        if (voices[(size_t) k].pitch == pitch && (voices[(size_t) k].held || voices[(size_t) k].level > 1.0e-4f))
            use = k;
    for (int k = 0; k < kVoices && use < 0; ++k)
        if (! voices[(size_t) k].held && voices[(size_t) k].level < 1.0e-4f)
            use = k;
    for (int k = 0; k < kVoices && use < 0; ++k) // (todas sonando: la que está soltándose más floja)
        if (! voices[(size_t) k].held && (use < 0 || voices[(size_t) k].level < voices[(size_t) use].level))
            use = k;
    if (use < 0)
    {
        use = 0;
        for (int k = 1; k < kVoices; ++k)
            if (bornAt[(size_t) k] < bornAt[(size_t) use])
                use = k;
    }
    auto& v = voices[(size_t) use];
    v.pitch = pitch;
    v.pitchNow = (float) pitch;
    v.bendSemis = pendingBend[(size_t) std::clamp (pitch, 0, 127)];
    v.velocity = velocity;
    v.held = true;
    bornAt[(size_t) use] = ++voiceAge;
}

void VocoderDsp::bendNote (int pitch, float semis)
{
    // La curva de PITCH de una nota (y de las ligadas con ella: suenan como una sola que se desliza).
    pendingBend[(size_t) std::clamp (pitch, 0, 127)] = semis;
    for (auto& v : voices)
        if (v.pitch == pitch)
            v.bendSemis = semis;
}

void VocoderDsp::noteOff (int pitch, const VocoderTool& tool)
{
    pendingBend[(size_t) std::clamp (pitch, 0, 127)] = 0.0f;
    if (tool.mono)
    {
        monoStack.erase (std::remove (monoStack.begin(), monoStack.end(), pitch), monoStack.end());
        auto& v = voices[0];
        if (monoStack.empty())
            v.held = false;
        else
            v.pitch = monoStack.back(); // (vuelve a la que sigue pulsada, deslizándose)
        return;
    }
    for (auto& v : voices)
        if (v.pitch == pitch)
            v.held = false;
}

namespace
{
inline float blep (float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}
} // namespace

float VocoderDsp::oscSample (Osc& os, int type, float dt, float shape)
{
    // Una muestra de la onda de este tipo; «shape» (la X de ARMÓNICOS) es su forma. Avanza su fase.
    auto saw = [] (float p, float d) { return 2.0f * p - 1.0f - blep (p, d); };
    auto pulse = [&] (float p, float d, float width) {
        float p2 = p + (1.0f - width);
        if (p2 >= 1.0f) p2 -= 1.0f;
        return saw (p, d) - saw (p2, d);
    };
    const float p = os.phase;
    float s = 0.0f;
    switch (type)
    {
        case 1: // SUPER SAW: siete sierras, abiertas según la forma
        {
            static const float detune[7] = { -1.0f, -0.62f, -0.3f, 0.0f, 0.3f, 0.62f, 1.0f };
            const float spread = 0.002f + shape * 0.03f;
            for (int k = 0; k < 7; ++k)
            {
                auto& ph = k == 3 ? os.phase : os.spread[(size_t) k];
                const float d = dt * (1.0f + detune[k] * spread);
                s += saw (ph, d) * (k == 3 ? 0.5f : 0.3f);
                if (k != 3)
                {
                    ph += d;
                    if (ph >= 1.0f) ph -= 1.0f;
                }
            }
            s *= 0.45f;
            break;
        }
        case 2: s = pulse (p, dt, 0.5f - shape * 0.1f); break;            // SQUARE (un poco asimétrica con la forma)
        case 3: s = pulse (p, dt, 0.45f - shape * 0.4f); break;           // PULSO: de ancho a muy estrecho
        case 4: s = std::sin (6.2831853f * p + shape * 3.0f * std::sin (6.2831853f * p)); break; // SINE (con la forma, más armónicos)
        case 5:                                                           // TRIANGULO (doblándose con la forma)
        {
            const float tri = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
            s = std::sin (tri * (1.5707963f + shape * 6.0f));
            break;
        }
        case 6: // ROBOTIC: un zumbido de pulsos muy estrechos y escalonados (el vocoder de robot)
        {
            const float width = 0.03f + (1.0f - shape) * 0.17f;
            s = pulse (p, dt, width) * 1.6f;
            s = std::round (s * 4.0f) / 4.0f;
            break;
        }
        case 7: // COMB: una sierra por un peine afinado a su nota (huecos entre armónicos, según la forma)
        {
            const float x = saw (p, dt);
            const int period = std::clamp ((int) (1.0f / std::max (1.0e-4f, dt)), 2, 1023);
            const int delay = std::clamp ((int) ((float) period / (2.0f + shape * 6.0f)), 1, 1023);
            const float back = os.comb[(size_t) ((os.combPos - delay + 1024) % 1024)];
            const float y = x + 0.85f * back;
            os.comb[(size_t) os.combPos] = std::clamp (y, -4.0f, 4.0f);
            os.combPos = (os.combPos + 1) % 1024;
            s = y * 0.4f;
            break;
        }
        case 8: // RUIDO: con color (la forma: de oscuro a brillante)
        {
            noiseSeed = noiseSeed * 1664525u + 1013904223u;
            const float w = ((float) (noiseSeed >> 8) / 16777216.0f - 0.5f) * 2.0f;
            const float k = 0.02f + shape * 0.98f;
            os.colour += (w - os.colour) * k;
            s = os.colour * 0.6f / std::sqrt (k / (2.0f - k)); // (más oscuro, más flojo: se compensa)
            break;
        }
        default: s = saw (p, dt); break; // SAW
    }
    os.phase += dt;
    if (os.phase >= 1.0f)
        os.phase -= 1.0f;
    return s;
}

void VocoderDsp::process (float* l, float* r, int n, const VocoderTool& tool, const float* params, double bpm, double beat, bool playing,
                          const Note* notes, int numNotes)
{
    const int bands = tool.bands <= 16 ? 16 : tool.bands >= 32 ? 32 : 24;
    if (bands != bandsMade)
        design (bands);
    constexpr int kSub = 32; // (de 32 en 32 muestras: LFOs, modulaciones y filtros)
    const float sr = (float) rate;
    const float hpA = std::exp (-(float) kTwoPi * 5000.0f / sr);
    int next = 0;
    for (int at = 0; at < n; at += kSub)
    {
        const int m = std::min (kSub, n - at);
        // Las notas de este trozo.
        for (; next < numNotes && notes[next].offset < at + m; ++next)
        {
            if (notes[next].bend)
                bendNote (notes[next].pitch, notes[next].velocity);
            else if (notes[next].velocity > 0.0f)
                noteOn (notes[next].pitch, notes[next].velocity, tool);
            else
                noteOff (notes[next].pitch, tool);
        }
        // LFOs: al tempo (atados a la canción mientras suena) o libres.
        const double seconds = (double) m / rate;
        for (int i = 0; i < kVocLfos; ++i)
        {
            const auto& L = tool.lfo[(size_t) i];
            const float rateParam = params[kVoLfo1Rate + i];
            auto& ph = lfoPhase[(size_t) i];
            const double before = ph;
            if (L.sync && playing && bpm > 0.0)
                ph = std::fmod (std::max (0.0, beat + (double) at / rate * bpm / 60.0) / vocmap::lfoBeats (rateParam), 1.0);
            else if (L.sync)
                ph = std::fmod (ph + seconds * (bpm > 0.0 ? bpm : 120.0) / 60.0 / vocmap::lfoBeats (rateParam), 1.0);
            else
                ph = std::fmod (ph + seconds * vocmap::lfoHz (rateParam), 1.0);
            if (ph < before) // (vuelta nueva: un valor nuevo para S&H y aleatorio)
            {
                lfoPrevHold[(size_t) i] = lfoHold[(size_t) i];
                lfoHold[(size_t) i] = random01() * 2.0f - 1.0f;
            }
            const float x = (float) ph;
            float v = 0.0f;
            switch (L.shape)
            {
                case 0: v = std::sin ((float) kTwoPi * x); break;
                case 1: v = x < 0.5f ? 4.0f * x - 1.0f : 3.0f - 4.0f * x; break;
                case 2: v = 2.0f * x - 1.0f; break;
                case 3: v = 1.0f - 2.0f * x; break;
                case 4: v = x < 0.5f ? 1.0f : -1.0f; break;
                case 5: v = lfoHold[(size_t) i]; break;
                default: v = lfoPrevHold[(size_t) i] + (lfoHold[(size_t) i] - lfoPrevHold[(size_t) i]) * (0.5f - 0.5f * std::cos (3.14159265f * x)); break;
            }
            lfoOut[(size_t) i] = v;
        }
        // Los mandos de este trozo: su valor más lo que le mandan los LFOs y ENV.
        for (int p = 0; p < kNumVocParams; ++p)
            now[(size_t) p] = params[p];
        for (const auto& md : tool.mods)
            if (md.param >= 0 && md.param < kNumVocParams)
            {
                const float src = md.source < kVocLfos ? lfoOut[(size_t) md.source] * 0.5f : md.source == kVocSourceEnv ? envOut : tool.cv[(size_t) (md.source - 5)]; // RACK: CV 1-4
                now[(size_t) md.param] += md.amount * src;
            }
        for (auto& v : now)
            v = std::clamp (v, 0.0f, 1.0f);
        for (int o = 0; o < 2; ++o)
        {
            const float f = vocmap::formant (now[(size_t) (o == 0 ? kVoO1Formant : kVoO2Formant)]);
            if (std::abs (f - formantMade[(size_t) o]) > 0.05f)
                designCarrier (o, f);
        }
        // Cada banda sigue la energía de la voz con su ATAQUE y su CAÍDA, pero nunca más deprisa que su propia onda (una
        // banda grave que siguiera la onda en vez del volumen ensuciaría el sonido: distorsión). El portador, igual.
        const float attackS = vocmap::attackMs (now[kVoAttack]) * 0.001f, fallS = vocmap::releaseMs (now[kVoRelease]) * 0.001f;
        float atkB[kMaxBands], fallB[kMaxBands], carB[kMaxBands];
        for (int b = 0; b < bands; ++b)
        {
            const float hz = bandHz[(size_t) b];
            atkB[b] = 1.0f - std::exp (-1.0f / (std::max (attackS, 1.0f / hz) * sr));
            fallB[b] = 1.0f - std::exp (-1.0f / (std::max (fallS, 2.0f / hz) * sr));
            carB[b] = 1.0f - std::exp (-1.0f / (std::max (0.005f, 2.0f / hz) * sr));
        }
        float zoneGain[6];
        for (int z = 0; z < 6; ++z)
            zoneGain[z] = std::pow (10.0f, vocmap::zoneDb (now[(size_t) (kVoSub + z)]) / 20.0f);
        static const float zoneEdge[5] = { 80.0f, 250.0f, 1000.0f, 4000.0f, 8000.0f };
        float bandZone[kMaxBands];
        for (int b = 0; b < bands; ++b)
        {
            int zone = 0;
            while (zone < 5 && bandHz[(size_t) b] > zoneEdge[zone])
                ++zone;
            bandZone[b] = zoneGain[zone];
        }
        // Los osciladores de cada nota: su tono, su brillo y su filtro.
        float inc[kVoices][2];
        for (int vi = 0; vi < kVoices; ++vi)
            for (int o = 0; o < 2; ++o)
            {
                auto& v = voices[(size_t) vi];
                if (o == 0) // (MONO: se desliza hacia su nota; POLI: está en ella)
                {
                    const float ms = tool.mono ? vocmap::glideMs (now[kVoGlide]) : 0.0f;
                    v.pitchNow = ms <= 0.0f ? (float) v.pitch
                                            : v.pitchNow + ((float) v.pitch - v.pitchNow) * (1.0f - std::exp (-(float) m / (ms * 0.001f * sr)));
                }
                const int base = o == 0 ? kVoO1Level : kVoO2Level;
                const float note = v.pitchNow + v.bendSemis + vocmap::semis (now[(size_t) (base + 1)]) + vocmap::cents (now[(size_t) (base + 2)]) / 100.0f;
                inc[vi][o] = v.pitch >= 0 ? std::min (0.45f, 440.0f * std::pow (2.0f, (note - 69.0f) / 12.0f) / sr) : 0.0f;
                v.osc[(size_t) o].filter.set (rate, vocmap::cutHz (now[(size_t) (base + 6)]), 0.5 + 12.0 * std::pow (now[(size_t) (base + 7)], 2.0f));
            }
        const float brightA[2] = { 1.0f - std::exp (-(float) kTwoPi * vocmap::brightHz (now[kVoO1Bright]) / sr),
                                   1.0f - std::exp (-(float) kTwoPi * vocmap::brightHz (now[kVoO2Bright]) / sr) };
        const float levelGoal[2] = { now[kVoO1Level] * now[kVoO1Level], now[kVoO2Level] * now[kVoO2Level] };
        const float wave[2] = { now[kVoO1Wave], now[kVoO2Wave] };
        // Las vocales: resonancias en los formantes que siguen a lo que entra.
        for (int k = 0; k < 3; ++k)
            vowelFilter[(size_t) k].set (rate, vowelHz[(size_t) k], k == 0 ? 6.0 : k == 1 ? 9.0 : 11.0);
        // La salida.
        for (int c = 0; c < 2; ++c)
        {
            highPass[(size_t) c].set (rate, vocmap::highPassHz (now[kVoHighPass]), 0.707);
            lowPass[(size_t) c].set (rate, vocmap::lowPassHz (now[kVoLowPass]), 0.707);
        }
        const float balance = now[kVoBalance];
        const float synthGoal = std::cos (balance * 1.5707964f), voiceGoal = std::sin (balance * 1.5707964f);
        const float outGoal = std::pow (10.0f, vocmap::gainDb (now[kVoGain]) / 20.0f);
        const float panLGoal = std::cos (now[kVoPan] * 1.5707964f) * 1.41421356f, panRGoal = std::sin (now[kVoPan] * 1.5707964f) * 1.41421356f;
        const float sib = now[kVoSibilance], cons = now[kVoConsonants], vowelsGoal = now[kVoVowels], breath = now[kVoBreath];
        if (smOut < 0.0f) // (la primera vez: tal cual)
        {
            smOut = outGoal; smSynth = synthGoal; smVoice = voiceGoal; smPanL = panLGoal; smPanR = panRGoal; smVowels = vowelsGoal;
            smLevel = { levelGoal[0], levelGoal[1] };
        }
        const float smK = 1.0f - std::exp (-1.0f / (0.004f * sr));     // (las rampas de los mandos: ~4 ms)
        const float burstK = 1.0f - std::exp (-1.0f / (0.001f * sr));  // (el soplo entra en ~1 ms)
        const float matchK = 1.0f - std::exp (-1.0f / (0.15f * sr));   // (VOCALES: su nivel, medido despacio)
        const float envA = 1.0f - std::exp (-1.0f / ((0.5f * std::pow (100.0f, tool.envAttack)) * 0.001f * sr));
        const float envR = 1.0f - std::exp (-1.0f / ((10.0f * std::pow (100.0f, tool.envRelease)) * 0.001f * sr));
        const float envSens = 0.5f * std::pow (16.0f, tool.envGain);
        float bandPeak[kMaxBands] = {};

        for (int i = at; i < at + m; ++i)
        {
            smOut += (outGoal - smOut) * smK;
            smSynth += (synthGoal - smSynth) * smK;
            smVoice += (voiceGoal - smVoice) * smK;
            smPanL += (panLGoal - smPanL) * smK;
            smPanR += (panRGoal - smPanR) * smK;
            smVowels += (vowelsGoal - smVowels) * smK;
            smLevel[0] += (levelGoal[0] - smLevel[0]) * smK;
            smLevel[1] += (levelGoal[1] - smLevel[1]) * smK;
            const float x = 0.5f * (l[i] + r[i]);
            // ENV: su propia amplitud.
            {
                const float a = std::min (1.0f, std::abs (x) * envSens);
                envOut += (a - envOut) * (a > envOut ? envA : envR);
            }
            // Los golpes (consonantes): lo rápido se dispara sobre lo lento.
            {
                const float a = std::abs (x);
                fastEnv += (a - fastEnv) * (a > fastEnv ? 0.05f : 0.003f);
                slowEnv += (a - slowEnv) * (a > slowEnv ? 0.001f : 0.0002f);
                if (fastEnv > 2.2f * slowEnv && fastEnv > 0.02f)
                    burst = 1.0f;
                burst *= 0.9992f; // (~25 ms)
                burstNowLevel += (burst - burstNowLevel) * (burst > burstNowLevel ? burstK : 1.0f);
            }
            // Lo agudo de la voz (para las eses que pasan tal cual).
            hpState = hpA * (hpState + x - hpPrev);
            hpPrev = x;
            // El portador: las notas, con sus dos osciladores. «voiceAmp»: lo fuerte que suenan ahora las notas (su
            // velocidad, su ataque y su caída), que se pone después de igualar el nivel.
            float osc[2] = { 0.0f, 0.0f };
            float voiceAmp = 0.0f;
            for (int vi = 0; vi < kVoices; ++vi)
            {
                auto& v = voices[(size_t) vi];
                const float goal = v.held ? v.velocity : 0.0f;
                v.level += (goal - v.level) * (v.held ? 0.006f : 0.0006f);
                if (v.level < 1.0e-5f && ! v.held)
                    continue;
                voiceAmp = std::max (voiceAmp, v.level);
                for (int o = 0; o < 2; ++o)
                {
                    if (smLevel[(size_t) o] <= 1.0e-5f)
                        continue;
                    auto& os = v.osc[(size_t) o];
                    float s = oscSample (os, tool.oscType[(size_t) o], inc[vi][o], wave[o]);
                    os.bright += (s - os.bright) * brightA[o];
                    float lo, bp, hi;
                    os.filter.run (os.bright, lo, bp, hi);
                    osc[o] += lo * v.level * smLevel[(size_t) o];
                }
            }
            const float oscAmount = std::min (1.0f, smLevel[0] + smLevel[1]);
            noiseSeed = noiseSeed * 1664525u + 1013904223u;
            const float noise = ((float) (noiseSeed >> 8) / 16777216.0f - 0.5f);
            const float noiseAmount = std::min (1.0f, sib * unvoiced * 0.8f + breath * 0.3f + cons * burstNowLevel * 0.9f);
            const float c0 = osc[0], c1 = osc[1];
            // Las bandas: la forma de la voz sobre el portador (cada zona con su nivel) y sobre el ruido.
            float vocoded = 0.0f, noisy = 0.0f, sumE = 0.0f, sumCE = 0.0f, sumNE = 0.0f, total = 0.0f, hf = 0.0f;
            float f1 = 0.0f, w1 = 0.0f, f2 = 0.0f, w2 = 0.0f, f3 = 0.0f, w3 = 0.0f;
            const bool withNoise = noiseAmount > 1.0e-4f;
            for (int b = 0; b < bands; ++b)
            {
                const float mv = mod2[(size_t) b].run (mod1[(size_t) b].run (x));
                const float p = mv * mv;
                auto& e = env[(size_t) b];
                e += (p - e) * (p > e ? atkB[b] : fallB[b]);
                const float amp = std::sqrt (e) * 1.41421356f; // (su amplitud, como la de un seno)
                bandPeak[b] = std::max (bandPeak[b], amp);
                float cs = car2[0][(size_t) b].run (car1[0][(size_t) b].run (c0));
                if (smLevel[1] > 1.0e-5f)
                    cs += car2[1][(size_t) b].run (car1[1][(size_t) b].run (c1));
                auto& ce = carEnv[(size_t) b];
                ce += (cs * cs - ce) * carB[b];
                const float shape = amp * bandZone[b];
                vocoded += cs * shape;
                sumE += e;
                sumCE += ce * e;
                if (withNoise)
                {
                    const float ns = nz2[(size_t) b].run (nz1[(size_t) b].run (noise));
                    auto& ne = noiseEnv[(size_t) b];
                    ne += (ns * ns - ne) * carB[b];
                    noisy += ns * shape;
                    sumNE += ne * e;
                }
                total += amp;
                const float hz = bandHz[(size_t) b];
                if (hz > 4500.0f) hf += amp;
                const float lh = std::log2 (hz);
                if (hz > 250.0f && hz < 1000.0f) { f1 += lh * amp; w1 += amp; }
                if (hz > 900.0f && hz < 2800.0f) { f2 += lh * amp; w2 += amp; }
                if (hz > 2200.0f && hz < 3800.0f) { f3 += lh * amp; w3 += amp; }
            }
            // (kLevelRef: medido con una batería y un acorde a velocidad 0,8: sale tan fuerte como entra.)
            constexpr float kLevelRef = 1.45f;
            // El nivel: lo que sale, con la misma energía que lo que entra (las bandas de la voz pesan lo que pesan); el
            // color del portador se queda. Después, lo fuerte que suenan las notas.
            const float tonal = vocoded * std::sqrt (sumE / (sumCE + 1.0e-18f)) * kLevelRef * voiceAmp * oscAmount;
            const float breathy = withNoise ? noisy * std::sqrt (sumE / (sumNE + 1.0e-18f)) * kLevelRef * noiseAmount : 0.0f;
            // Sin tono (eses, efes): lo agudo manda.
            const float ratio = total > 1.0e-6f ? hf / total : 0.0f;
            unvoiced += (std::clamp ((ratio - 0.15f) / 0.35f, 0.0f, 1.0f) - unvoiced) * 0.002f;
            // Vocales: los formantes de lo que entra, despacio (sin saltar).
            if (w1 > 1.0e-5f) vowelHz[0] += (std::exp2 (f1 / w1) - vowelHz[0]) * 0.0015f;
            if (w2 > 1.0e-5f) vowelHz[1] += (std::exp2 (f2 / w2) - vowelHz[1]) * 0.0015f;
            if (w3 > 1.0e-5f) vowelHz[2] += (std::exp2 (f3 / w3) - vowelHz[2]) * 0.0015f;
            float synth = tonal;
            if (smVowels > 0.001f)
            {
                // El portador por las resonancias de las vocales, con el volumen de la voz; y al mismo nivel que sin
                // ellas (subir VOCALES cambia el color, no el volumen).
                float lo, bp, hi, sum = 0.0f;
                const float weights[3] = { 1.0f, 0.7f, 0.4f };
                for (int k = 0; k < 3; ++k)
                {
                    vowelFilter[(size_t) k].run (c0 + c1, lo, bp, hi);
                    sum += bp * weights[k];
                }
                const float vowelSig = sum * std::sqrt (sumE);
                plainPow += (tonal * tonal - plainPow) * matchK;
                vowelPow += (vowelSig * vowelSig - vowelPow) * matchK;
                const float goal = vowelPow > 1.0e-14f ? std::clamp (std::sqrt (plainPow / vowelPow), 0.0f, 30.0f) : vowelMatch;
                vowelMatch += (goal - vowelMatch) * smK;
                const float vw = smVowels * 1.5707964f;
                synth = tonal * std::cos (vw) + vowelSig * vowelMatch * std::sin (vw);
            }
            synth += breathy;
            // La puerta: si lo que entra cae por debajo de -66 dB, el sinte se va a silencio de verdad (en ~10 ms); vuelve
            // en cuanto suena (en ~1 ms).
            {
                const float a2 = std::abs (x);
                gateEnv += (a2 - gateEnv) * (a2 > gateEnv ? 0.02f : 0.002f);
                const float goal = gateEnv > 0.0005f ? 1.0f : 0.0f;
                gateGain += (goal - gateGain) * (goal > gateGain ? 0.02f : 0.002f);
                synth *= gateGain;
            }
            synth += hpState * sib * unvoiced * 0.8f; // (las eses de la voz, tal cual)
            const float mixed = synth * smSynth + x * smVoice;
            for (int c = 0; c < 2; ++c)
            {
                float lo, bp, hi;
                highPass[(size_t) c].run (mixed, lo, bp, hi);
                float lo2, bp2, hi2;
                lowPass[(size_t) c].run (hi, lo2, bp2, hi2);
                float y = lo2 * smOut * (c == 0 ? smPanL : smPanR);
                // Protección: por encima de -1 dB se curva suave hasta 0 dB (nunca un recorte duro).
                constexpr float knee = 0.89f;
                if (const float ay = std::abs (y); ay > knee)
                    y = std::copysign (knee + (1.0f - knee) * std::tanh ((ay - knee) / (1.0f - knee)), y);
                (c == 0 ? l : r)[i] = y;
            }
        }
        for (int b = 0; b < bands; ++b)
            bandShow[(size_t) b] = std::min (1.0f, bandPeak[b] * 6.0f);
    }
    for (; next < numNotes; ++next) // (las del final del bloque)
    {
        if (notes[next].bend)
            bendNote (notes[next].pitch, notes[next].velocity);
        else if (notes[next].velocity > 0.0f)
            noteOn (notes[next].pitch, notes[next].velocity, tool);
        else
            noteOff (notes[next].pitch, tool);
    }
}

//==============================================================================
// LIMPIAR CLICKS

int repairClicks (float* const* ch, int numChannels, long long numSamples, double rate, float sensitivity)
{
    if (numChannels <= 0 || numSamples < 64)
        return 0;
    // Lo que se aparta de seguir la línea (predicción de las dos de antes), sumando los canales.
    std::vector<float> e ((size_t) numSamples, 0.0f);
    for (long long i = 2; i < numSamples; ++i)
        for (int c = 0; c < numChannels; ++c)
            e[(size_t) i] = std::max (e[(size_t) i], std::abs (ch[c][i] - (2.0f * ch[c][i - 1] - ch[c][i - 2])));
    // Lo normal alrededor: la media de eso en ~10 ms (sin contarse a sí mismo).
    const int win = std::max (64, (int) (rate * 0.01));
    std::vector<double> sum ((size_t) numSamples + 1, 0.0);
    for (long long i = 0; i < numSamples; ++i)
        sum[(size_t) i + 1] = sum[(size_t) i] + e[(size_t) i];
    const float k = 30.0f - 22.0f * std::clamp (sensitivity, 0.0f, 1.0f); // (sensibilidad 0: 30 veces lo normal; 1: 8 veces)
    const int pad = std::max (3, (int) (rate * 0.0002));    // (un poco de margen a cada lado)
    const int maxGap = std::max (8, (int) (rate * 0.002));   // (un click dura poco: hasta 2 ms)
    int count = 0;
    long long i = 2;
    while (i < numSamples - 2)
    {
        const long long a0 = std::max (0LL, i - win), a1 = std::min (numSamples, i + win);
        const double around = (sum[(size_t) a1] - sum[(size_t) a0] - e[(size_t) i]) / (double) std::max (1LL, a1 - a0 - 1);
        if (e[(size_t) i] <= k * around + 1.0e-4)
        {
            ++i;
            continue;
        }
        // Un click: hasta donde siga saliéndose (y un margen), sin pasar de 2 ms.
        long long end = i;
        while (end + 1 < numSamples - 2 && end - i < maxGap && e[(size_t) end + 1] > k * 0.5 * around + 1.0e-4)
            ++end;
        const long long from = std::max (2LL, i - pad), to = std::min (numSamples - 3, end + pad);
        if (to - from > maxGap + 2 * pad)
        {
            i = end + 1; // (demasiado largo para ser un click: se deja)
            continue;
        }
        // Rehacer: una curva (Hermite) desde la muestra de antes del hueco hasta la de después, con sus pendientes.
        for (int c = 0; c < numChannels; ++c)
        {
            float* x = ch[c];
            const float p0 = x[from - 1], p1 = x[to + 1];
            const float m0 = x[from - 1] - x[from - 2], m1 = x[to + 2] - x[to + 1];
            const double span = (double) (to + 1 - (from - 1));
            for (long long j = from; j <= to; ++j)
            {
                const float t = (float) ((double) (j - (from - 1)) / span), t2 = t * t, t3 = t2 * t;
                x[j] = (2 * t3 - 3 * t2 + 1) * p0 + (t3 - 2 * t2 + t) * m0 * (float) span + (-2 * t3 + 3 * t2) * p1 + (t3 - t2) * m1 * (float) span;
            }
            for (long long j = from; j <= to + 2 && j < numSamples; ++j)
                if (j >= 2)
                    e[(size_t) j] = 0.0f;
        }
        ++count;
        i = to + 1;
    }
    return count;
}
} // namespace gbastudio

// (de Song.cpp)
namespace gbastudio
{
const std::array<VocParamInfo, kNumVocParams>& vocParamInfo()
{
    static const std::array<VocParamInfo, kNumVocParams> list { {
        { "o1level", "Osc 1 level", 0.85f },   { "o1pitch", "Osc 1 pitch", 0.5f },     { "o1fine", "Osc 1 fine tune", 0.5f },
        { "o1formant", "Osc 1 formant", 0.5f }, { "o1wave", "Osc 1 shape", 0.0f },    { "o1bright", "Osc 1 brightness", 0.85f },
        { "o1cut", "Osc 1 cutoff", 1.0f },      { "o1res", "Osc 1 resonance", 0.0f },
        { "o2level", "Osc 2 level", 0.0f },    { "o2pitch", "Osc 2 pitch", 0.25f },    { "o2fine", "Osc 2 fine tune", 0.53f },
        { "o2formant", "Osc 2 formant", 0.5f }, { "o2wave", "Osc 2 shape", 0.5f },    { "o2bright", "Osc 2 brightness", 0.6f },
        { "o2cut", "Osc 2 cutoff", 0.8f },      { "o2res", "Osc 2 resonance", 0.1f },
        { "balance", "Synth / voice balance", 0.0f },     { "sibilance", "Sibilance", 0.5f },   { "consonants", "Consonants", 0.4f },
        { "vowels", "Vowels", 0.0f },         { "attack", "Attack", 0.25f },         { "release", "Release", 0.3f },
        { "breath", "Breath", 0.05f },
        { "sub", "Sub level", 0.5f },          { "low", "Low level", 0.5f },             { "mid", "Mid level", 0.5f },
        { "himid", "High-mid level", 0.5f },    { "high", "High level", 0.5f },            { "air", "Air level", 0.5f },
        { "highpass", "High-pass", 0.1f },     { "lowpass", "Low-pass", 1.0f },      { "pan", "Pan", 0.5f },
        { "gain", "Gain", 0.5f },
        { "lfo1rate", "LFO 1 rate", 0.4f }, { "lfo2rate", "LFO 2 rate", 0.4f }, { "lfo3rate", "LFO 3 rate", 0.4f },
        { "lfo4rate", "LFO 4 rate", 0.4f },
        { "glide", "Glide", 0.2f },
    } };
    return list;
}
} // namespace gbastudio
