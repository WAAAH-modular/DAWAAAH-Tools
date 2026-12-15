#pragma once
// Copiado de DAWAAAH! (Source/dsp/Song.h, seccion RADAR). Unico cambio: RadarShape::outs (salidas de Rack).
#include "RadarChords.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace gbastudio
{
// RADAR: secuenciador circular dentro de una pista. Un radar gira (al tempo o libre) y encima se ponen formas
// geométricas; cada esquina es un golpe: cuando el radar pasa por ella, suena su nota (o su pad).
// (Al final, el de 16 lados: con la vuelta del cuadrado en negras, da semicorcheas. Los nuevos, siempre al final:
// las sesiones guardan el número.)
enum class RadarKind { Point, Line, Triangle, Square, Rectangle, Pentagon, Hexagon, Heptagon, Octagon, Nonagon, Decagon, Dodecagon, Hexadecagon, Count };
struct RadarShape
{
    RadarKind kind = RadarKind::Square;
    float rotation = 0.0f; // giro (vueltas, 0..1): toda la forma gira con sus esquinas
    int note = 60;         // lo que suena en cada esquina (nota, o el pad: en el PADS, 36 + pad, del 36 al 99)
    int padGroup = -1;     // WAAAH! PADS: el grupo de ese pad (0-7; -1: como un teclado)
    float velocity = 0.8f;
    int colour = 0;        // su color en el radar (de los de las pistas): cada una nueva, otro
    // Acorde (como en el WAAAH! PADS): en vez de una nota, las del acorde. «note» es entonces la referencia (el
    // tono del paso del PADS): la raíz del grado I cae en ella.
    bool chord = false;
    int key = 0, scale = 0, degree = 0, inversion = 0, tension = 0, chordNotes = 0;
    unsigned outs = 1u;    // RACK: a que salidas va (bit 0 = OUT 1 ... bit 7 = OUT 8; puede ir a varias)
};
// Lo que suena en cada esquina de una figura: su nota, o las de su acorde. Devuelve cuántas (sin pedir memoria).
inline int radarShapePitches (const RadarShape& s, int* out)
{
    if (! s.chord || s.padGroup >= 0) // (un pad del PADS es un solo golpe, aunque le quede un acorde guardado)
    {
        out[0] = std::clamp (s.note, 0, 127);
        return 1;
    }
    float tones[kRadarMaxChord];
    const int n = radarChordTones (s.key, s.scale, s.degree, s.inversion, s.tension, s.chordNotes, tones);
    for (int i = 0; i < n; ++i)
        out[i] = std::clamp (s.note + (int) std::lround (tones[i]), 0, 127);
    return n;
}
// Una secuencia: un círculo con sus formas (el radar puede tener muchas, numeradas desde 1, y encadenarlas).
struct RadarSequence
{
    std::vector<RadarShape> shapes;
    int colour = 0; // su color (de los de las pistas): cada una nueva, otro
};
// Un trozo de la cadena: la secuencia (desde 1), cuántas vueltas seguidas («2x33»: la 2, 33 veces) y dónde está
// escrito (para iluminarlo en la barra mientras suena).
struct RadarChainItem
{
    int sequence = 1, times = 1;
    int from = 0, to = 0; // caracteres en el texto
};
// Lo escrito en la cadena («3 33 2x8 31 18», separados por espacios, comas o guiones): los trozos, en orden.
inline std::vector<RadarChainItem> parseRadarChain (const std::string& text)
{
    std::vector<RadarChainItem> list;
    const int n = (int) text.size();
    int i = 0;
    auto digit = [&] (int k) { return k < n && text[(size_t) k] >= '0' && text[(size_t) k] <= '9'; };
    auto number = [&] (int& k) {
        int v = 0;
        while (digit (k))
            v = std::min (v * 10 + (text[(size_t) k++] - '0'), 9999);
        return v;
    };
    while (i < n && list.size() < 512)
    {
        if (! digit (i))
        {
            ++i;
            continue;
        }
        RadarChainItem item;
        item.from = i;
        item.sequence = number (i);
        int k = i;
        while (k < n && text[(size_t) k] == ' ') // «2 x 33» también
            ++k;
        if (k < n && (text[(size_t) k] == 'x' || text[(size_t) k] == 'X' || text[(size_t) k] == '*'))
        {
            ++k;
            while (k < n && text[(size_t) k] == ' ')
                ++k;
            if (digit (k))
            {
                item.times = std::clamp (number (k), 1, 999);
                i = k;
            }
            else
                i = k; // «2x» sin número: una vez
        }
        item.to = i;
        if (item.sequence > 0)
            list.push_back (item);
    }
    return list;
}
// Orden de la cadena: de izquierda a derecha, al revés o al azar.
enum class RadarOrder { Forward, Backward, Random };

struct Radar
{
    bool on = false;          // girando y sonando (aunque el play esté parado)
    bool sync = true;         // al tempo del proyecto (una vuelta = turnBeats) o libre (turnSeconds)
    double turnBeats = 4.0;   // pulsos por vuelta (4 = un compás de 4/4)
    double turnSeconds = 2.0; // segundos por vuelta (libre)
    float gate = 0.06f;       // largo de cada golpe (fracción de la vuelta)
    std::vector<RadarSequence> sequences = { RadarSequence {} };
    int edit = 0;             // la que se ve en la ventana (y la que suena si no hay cadena)
    // La cadena (lo escrito abajo de la ventana: «3 33 2x8 31 18»): una vuelta de cada (o las que diga «x»), en el
    // orden elegido, y vuelta a empezar. Vacía: suena la que se ve. (Números desde 1; los que no existen, esas
    // vueltas en silencio.)
    std::vector<RadarChainItem> chain;
    std::string chainText;
    RadarOrder order = RadarOrder::Forward;
    bool chainOn = true; // la cadena puesta (el botón de la cadena); quitada, suena la que se ve
    std::vector<RadarShape>& editShapes() { return sequences[(size_t) std::clamp (edit, 0, (int) sequences.size() - 1)].shapes; }
    const std::vector<RadarShape>& editShapes() const { return sequences[(size_t) std::clamp (edit, 0, (int) sequences.size() - 1)].shapes; }
    bool hasShapes() const
    {
        for (const auto& s : sequences)
            if (! s.shapes.empty())
                return true;
        return false;
    }
    int chainItemAt (long long turn) const;
    // La secuencia de la vuelta «turn» (-1: ninguna).
    int sequenceAt (long long turn) const
    {
        const int item = chainItemAt (turn);
        if (item < 0)
            return std::clamp (edit, 0, (int) sequences.size() - 1);
        const int s = chain[(size_t) item].sequence - 1;
        return s >= 0 && s < (int) sequences.size() ? s : -1;
    }
};
// El trozo de la cadena que toca en la vuelta «turn» (-1: cadena vacía o quitada). Al azar, el mismo para la misma
// vuelta (el audio y la pantalla lo calculan igual), contando las repeticiones (un «2x8» sale más a menudo). Lo usan
// el RADAR y la ÓRBITA.
inline int chainItemAt (const std::vector<RadarChainItem>& chain, RadarOrder order, bool chainOn, long long turn)
{
    if (! chainOn)
        return -1;
    long long total = 0;
    for (const auto& c : chain)
        total += c.times;
    if (total <= 0)
        return -1;
    long long k = ((turn % total) + total) % total;
    if (order == RadarOrder::Backward)
        k = total - 1 - k;
    else if (order == RadarOrder::Random)
    {
        std::uint64_t x = (std::uint64_t) turn * 0x9E3779B97F4A7C15ull + 0x632BE59BD9B4E019ull; // (mezcla de bits)
        x ^= x >> 31;
        x *= 0xBF58476D1CE4E5B9ull;
        x ^= x >> 29;
        k = (long long) (x % (std::uint64_t) total);
    }
    for (int i = 0; i < (int) chain.size(); ++i)
    {
        if (k < chain[(size_t) i].times)
            return i;
        k -= chain[(size_t) i].times;
    }
    return (int) chain.size() - 1;
}
inline int Radar::chainItemAt (long long turn) const { return gbastudio::chainItemAt (chain, order, chainOn, turn); }
// Las esquinas de una forma (dónde caen en la vuelta, 0..1, desde arriba en el sentido del reloj), con su giro.
// Escribe hasta kRadarMaxCorners en «out» y devuelve cuántas (sin pedir memoria: lo usa el hilo de audio).
inline constexpr int kRadarMaxCorners = 16;
inline int radarCorners (const RadarShape& s, double* out)
{
    int n = 0;
    switch (s.kind)
    {
        case RadarKind::Point: out[n++] = 0.0; break;
        case RadarKind::Line: out[n++] = 0.0; out[n++] = 0.5; break;
        case RadarKind::Rectangle:
        {
            // Apaisado (2 x 1): las esquinas a ±63,4° de arriba.
            const double a = std::atan2 (2.0, 1.0) / (2.0 * 3.14159265358979323846);
            out[n++] = a; out[n++] = 0.5 - a; out[n++] = 0.5 + a; out[n++] = 1.0 - a;
            break;
        }
        default:
        {
            static constexpr int sides[] = { 1, 2, 3, 4, 4, 5, 6, 7, 8, 9, 10, 12, 16 };
            const int k = (int) s.kind;
            const int count = k >= 0 && k < (int) RadarKind::Count ? sides[k] : 1;
            for (int i = 0; i < count; ++i)
                out[n++] = (double) i / count;
            break;
        }
    }
    for (int i = 0; i < n; ++i)
        out[i] = out[i] + (double) s.rotation - std::floor (out[i] + (double) s.rotation);
    return n;
}

// La automatización del radar (0..1): la vuelta, al tempo a saltos (de 1/2 a 32 pulsos) y libre de 1 ms a 30 s
// (escala de octavas: tan corta, los golpes se juntan en un sonido); el largo, de 1 % a 50 % de la vuelta.
inline constexpr double kRadarMinTurnSeconds = 0.001, kRadarMaxTurnSeconds = 30.0;
inline constexpr double kRadarTurnSteps[] = { 0.5, 1, 2, 3, 4, 6, 8, 12, 16, 32 };
inline double radarTurnBeatsAt (float v) { return kRadarTurnSteps[std::clamp ((int) std::lround (v * 9.0f), 0, 9)]; }
inline double radarTurnSecondsAt (float v)
{
    return kRadarMinTurnSeconds * std::pow (kRadarMaxTurnSeconds / kRadarMinTurnSeconds, (double) std::clamp (v, 0.0f, 1.0f));
}
inline float radarGateAt (float v) { return 0.01f + 0.49f * std::clamp (v, 0.0f, 1.0f); }
inline float radarTurnValue (const Radar& r)
{
    if (! r.sync)
        return (float) std::clamp (std::log (std::max (kRadarMinTurnSeconds, r.turnSeconds) / kRadarMinTurnSeconds)
                                       / std::log (kRadarMaxTurnSeconds / kRadarMinTurnSeconds), 0.0, 1.0);
    int best = 0;
    for (int i = 0; i < 10; ++i)
        if (std::abs (kRadarTurnSteps[i] - r.turnBeats) < std::abs (kRadarTurnSteps[best] - r.turnBeats))
            best = i;
    return (float) best / 9.0f;
}
inline float radarGateValue (const Radar& r) { return std::clamp ((r.gate - 0.01f) / 0.49f, 0.0f, 1.0f); }

// ÓRBITA: secuenciador de gravedad. Un sol en el centro atrae a las bolitas que se lanzan; cada bolita tiene su
// gravedad (su masa: las que más tienen atraen más a las demás). Al sol no se llega (rebotan en un borde a su
} // namespace gbastudio
