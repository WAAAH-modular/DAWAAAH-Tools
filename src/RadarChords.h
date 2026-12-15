#pragma once
// Acordes del RADAR: los mismos que el WAAAH! PADS (tonalidad, escala, grado, tensión, inversión y cuántas notas),
// apilando terceras de la escala desde el grado. Sin pedir memoria (lo usa el hilo de audio); el nombre («Dm7/F»),
// solo la interfaz.

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace gbastudio
{
struct RadarScale
{
    const char* shortName;
    const char* fullName;
    const char* family;
    int count;
    float steps[7]; // semitonos (x.5 = cuarto de tono: aquí, MIDI, se redondea)
};
inline constexpr RadarScale kRadarScales[] = {
    { "MAJOR", "MAJOR (IONIAN)", "MODES", 7, { 0.0f, 2.0f, 4.0f, 5.0f, 7.0f, 9.0f, 11.0f } },
    { "MINOR", "MINOR (AEOLIAN)", "MODES", 7, { 0.0f, 2.0f, 3.0f, 5.0f, 7.0f, 8.0f, 10.0f } },
    { "DORIAN", "DORIAN", "MODES", 7, { 0.0f, 2.0f, 3.0f, 5.0f, 7.0f, 9.0f, 10.0f } },
    { "PHRYGIAN", "PHRYGIAN", "MODES", 7, { 0.0f, 1.0f, 3.0f, 5.0f, 7.0f, 8.0f, 10.0f } },
    { "LYDIAN", "LYDIAN", "MODES", 7, { 0.0f, 2.0f, 4.0f, 6.0f, 7.0f, 9.0f, 11.0f } },
    { "MIXOLYD", "MIXOLYDIAN", "MODES", 7, { 0.0f, 2.0f, 4.0f, 5.0f, 7.0f, 9.0f, 10.0f } },
    { "LOCRIAN", "LOCRIAN", "MODES", 7, { 0.0f, 1.0f, 3.0f, 5.0f, 6.0f, 8.0f, 10.0f } },
    { "HARM MIN", "HARMONIC MINOR", "WESTERN", 7, { 0.0f, 2.0f, 3.0f, 5.0f, 7.0f, 8.0f, 11.0f } },
    { "MEL MIN", "MELODIC MINOR", "WESTERN", 7, { 0.0f, 2.0f, 3.0f, 5.0f, 7.0f, 9.0f, 11.0f } },
    { "PENTA MAJ", "PENTATONIC MAJOR", "WESTERN", 5, { 0.0f, 2.0f, 4.0f, 7.0f, 9.0f, 0.0f, 0.0f } },
    { "PENTA MIN", "PENTATONIC MINOR", "WESTERN", 5, { 0.0f, 3.0f, 5.0f, 7.0f, 10.0f, 0.0f, 0.0f } },
    { "BLUES", "BLUES", "WESTERN", 6, { 0.0f, 3.0f, 5.0f, 6.0f, 7.0f, 10.0f, 0.0f } },
    { "WHOLE TON", "WHOLE TONE", "WESTERN", 6, { 0.0f, 2.0f, 4.0f, 6.0f, 8.0f, 10.0f, 0.0f } },
    { "HIRAJOSHI", "HIRAJOSHI", "JAPANESE", 5, { 0.0f, 2.0f, 3.0f, 7.0f, 8.0f, 0.0f, 0.0f } },
    { "JP IN", "IN (MIYAKO-BUSHI)", "JAPANESE", 5, { 0.0f, 1.0f, 5.0f, 7.0f, 8.0f, 0.0f, 0.0f } },
    { "JP YO", "YO", "JAPANESE", 5, { 0.0f, 2.0f, 5.0f, 7.0f, 9.0f, 0.0f, 0.0f } },
    { "IWATO", "IWATO", "JAPANESE", 5, { 0.0f, 1.0f, 5.0f, 6.0f, 10.0f, 0.0f, 0.0f } },
    { "KUMOI", "KUMOI", "JAPANESE", 5, { 0.0f, 2.0f, 3.0f, 7.0f, 9.0f, 0.0f, 0.0f } },
    { "INSEN", "INSEN", "JAPANESE", 5, { 0.0f, 1.0f, 5.0f, 7.0f, 10.0f, 0.0f, 0.0f } },
    { "BHAIRAV", "RAGA BHAIRAV", "INDIAN", 7, { 0.0f, 1.0f, 4.0f, 5.0f, 7.0f, 8.0f, 11.0f } },
    { "TODI", "RAGA TODI", "INDIAN", 7, { 0.0f, 1.0f, 3.0f, 6.0f, 7.0f, 8.0f, 11.0f } },
    { "MARWA", "RAGA MARWA", "INDIAN", 7, { 0.0f, 1.0f, 4.0f, 6.0f, 7.0f, 9.0f, 11.0f } },
    { "PURVI", "RAGA PURVI", "INDIAN", 7, { 0.0f, 1.0f, 4.0f, 6.0f, 7.0f, 8.0f, 11.0f } },
    { "HAMSADHW", "RAGA HAMSADHWANI", "INDIAN", 5, { 0.0f, 2.0f, 4.0f, 7.0f, 11.0f, 0.0f, 0.0f } },
    { "HIJAZ", "MAQAM HIJAZ", "ARABIC", 7, { 0.0f, 1.0f, 4.0f, 5.0f, 7.0f, 8.0f, 10.0f } },
    { "DOUBLE HM", "DOUBLE HARMONIC", "ARABIC", 7, { 0.0f, 1.0f, 4.0f, 5.0f, 7.0f, 8.0f, 11.0f } },
    { "NIKRIZ", "MAQAM NIKRIZ", "ARABIC", 7, { 0.0f, 2.0f, 3.0f, 6.0f, 7.0f, 9.0f, 10.0f } },
    { "MAJ LOCR", "MAJOR LOCRIAN (ARABIC)", "ARABIC", 7, { 0.0f, 2.0f, 4.0f, 5.0f, 6.0f, 8.0f, 10.0f } },
    { "RAST", "MAQAM RAST (1/4)", "ARABIC", 7, { 0.0f, 2.0f, 3.5f, 5.0f, 7.0f, 9.0f, 10.5f } },
    { "BAYATI", "MAQAM BAYATI (1/4)", "ARABIC", 7, { 0.0f, 1.5f, 3.0f, 5.0f, 7.0f, 8.0f, 10.0f } },
    { "SABA", "MAQAM SABA (1/4)", "ARABIC", 7, { 0.0f, 1.5f, 3.0f, 4.0f, 7.0f, 8.0f, 10.0f } },
    { "SIKAH", "MAQAM SIKAH (1/4)", "ARABIC", 7, { 0.0f, 1.5f, 3.5f, 5.5f, 7.0f, 8.5f, 10.5f } },
    { "PERSIAN", "PERSIAN", "OTHER", 7, { 0.0f, 1.0f, 4.0f, 5.0f, 6.0f, 8.0f, 11.0f } },
    { "HUNG MIN", "HUNGARIAN MINOR", "OTHER", 7, { 0.0f, 2.0f, 3.0f, 6.0f, 7.0f, 8.0f, 11.0f } },
    { "GYPSY", "GYPSY", "OTHER", 7, { 0.0f, 2.0f, 3.0f, 6.0f, 7.0f, 8.0f, 10.0f } },
    { "EGYPTIAN", "EGYPTIAN", "OTHER", 5, { 0.0f, 2.0f, 5.0f, 7.0f, 10.0f, 0.0f, 0.0f } },
};
inline constexpr int kNumRadarScales = (int) (sizeof (kRadarScales) / sizeof (kRadarScales[0]));
inline constexpr const char* kRadarKeyNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
inline constexpr const char* kRadarDegreeNames[] = { "I", "II", "III", "IV", "V", "VI", "VII" };
inline constexpr const char* kRadarTensionNames[] = { "TRIAD", "7", "MAJ7", "DOM7", "9", "ADD9", "6", "SUS2", "SUS4", "7SUS4", "11" };
inline constexpr int kRadarNumTensions = 11;
inline constexpr const char* kRadarInversionNames[] = { "ROOT POSITION", "1ST INV", "2ND INV", "3RD INV", "4TH INV" };
inline constexpr int kRadarMaxChord = 6;

// Las notas del acorde, en semitonos desde la «nota de referencia» (como el tono del paso en el PADS): la raíz cae
// en la octava de la referencia (sin alejarse más de media octava hacia arriba). Devuelve cuántas (y la raíz en root).
inline int radarChordTones (int key, int scale, int degree, int inversion, int tension, int notes, float* out, float* rootOut = nullptr)
{
    const auto& sc = kRadarScales[std::clamp (scale, 0, kNumRadarScales - 1)];
    const int count = sc.count;
    degree = std::clamp (degree, 0, 6) % count;
    auto scaleTone = [&] (int i) {
        const int index = degree + i;
        return sc.steps[index % count] + 12.0f * (float) (index / count) - sc.steps[degree];
    };
    std::array<float, 8> tones {};
    int n = 0;
    auto set = [&] (std::initializer_list<float> list) { n = 0; for (const float f : list) tones[(size_t) n++] = f; };
    switch (std::clamp (tension, 0, kRadarNumTensions - 1))
    {
        case 1:  set ({ 0, scaleTone (2), scaleTone (4), scaleTone (6) }); break;                // 7 de la escala
        case 2:  set ({ 0, scaleTone (2), scaleTone (4), 11 }); break;                           // Maj7
        case 3:  set ({ 0, scaleTone (2), scaleTone (4), 10 }); break;                           // Dom7
        case 4:  set ({ 0, scaleTone (2), scaleTone (4), scaleTone (6), scaleTone (8) }); break; // 9
        case 5:  set ({ 0, scaleTone (2), scaleTone (4), scaleTone (8) }); break;                // add9
        case 6:  set ({ 0, scaleTone (2), scaleTone (4), scaleTone (5) }); break;                // 6
        case 7:  set ({ 0, scaleTone (1), scaleTone (4) }); break;                               // sus2
        case 8:  set ({ 0, scaleTone (3), scaleTone (4) }); break;                               // sus4
        case 9:  set ({ 0, scaleTone (3), scaleTone (4), scaleTone (6) }); break;                // 7sus4
        case 10: set ({ 0, scaleTone (2), scaleTone (4), scaleTone (6), scaleTone (8), scaleTone (10) }); break; // 11
        default: set ({ 0, scaleTone (2), scaleTone (4) }); break;                               // tríada
    }
    if (notes > 0) // cuántas notas: con más, se siguen apilando terceras; con menos, las primeras
    {
        notes = std::min (notes, (int) tones.size());
        while (n < notes)
        {
            tones[(size_t) n] = scaleTone (2 * n);
            ++n;
        }
        n = notes;
    }
    std::sort (tones.begin(), tones.begin() + n);
    const int inv = std::clamp (inversion, 0, n - 1); // la nota «inv» pasa a ser el bajo; las de debajo suben
    if (inv > 0)
    {
        const float bass = tones[(size_t) inv];
        for (int i = 0; i < inv; ++i)
            while (tones[(size_t) i] <= bass)
                tones[(size_t) i] += 12.0f;
    }
    std::sort (tones.begin(), tones.begin() + n);
    const float root = std::fmod ((float) (((key % 12) + 12) % 12) + sc.steps[degree], 12.0f);
    const float base = root > 6.0f ? root - 12.0f : root;
    n = std::min (n, kRadarMaxChord);
    for (int i = 0; i < n; ++i)
        out[i] = base + tones[(size_t) i];
    if (rootOut != nullptr)
        *rootOut = root;
    return n;
}

// Su nombre («Dm7/F»; sin nombre clásico, raíz + intervalos). Solo para la interfaz.
inline std::string radarChordName (int key, int scale, int degree, int inversion, int tension, int notes)
{
    float t[kRadarMaxChord];
    float root = 0.0f;
    const int n = radarChordTones (key, scale, degree, inversion, tension, notes, t, &root);
    if (n <= 0)
        return {};
    struct Template { std::vector<int> pcs; const char* suffix; };
    static const std::vector<Template> templates {
        { { 0, 4, 7 }, "" },          { { 0, 3, 7 }, "m" },          { { 0, 3, 6 }, "dim" },        { { 0, 4, 8 }, "aug" },
        { { 0, 5, 7 }, "sus4" },      { { 0, 2, 7 }, "sus2" },
        { { 0, 4, 7, 11 }, "maj7" },  { { 0, 4, 7, 10 }, "7" },      { { 0, 3, 7, 10 }, "m7" },     { { 0, 3, 6, 10 }, "m7b5" },
        { { 0, 3, 6, 9 }, "dim7" },   { { 0, 3, 7, 11 }, "mMaj7" },  { { 0, 4, 8, 11 }, "maj7#5" }, { { 0, 4, 7, 9 }, "6" },
        { { 0, 3, 7, 9 }, "m6" },     { { 0, 5, 7, 10 }, "7sus4" },  { { 0, 2, 4, 7 }, "add9" },    { { 0, 2, 3, 7 }, "madd9" },
        { { 0, 2, 4, 7, 11 }, "maj9" }, { { 0, 2, 4, 7, 10 }, "9" }, { { 0, 2, 3, 7, 10 }, "m9" },  { { 0, 1, 3, 6, 10 }, "m7b5(b9)" },
        { { 0, 2, 3, 7, 11 }, "mMaj9" }, { { 0, 1, 4, 7, 10 }, "7(b9)" }, { { 0, 1, 3, 7, 10 }, "m7(b9)" },
        { { 0, 2, 4, 5, 7, 11 }, "maj7(11)" }, { { 0, 2, 3, 5, 7, 10 }, "m7(11)" }, { { 0, 2, 4, 5, 7, 10 }, "7(11)" },
        { { 0, 1, 3, 5, 7, 10 }, "m7(b9,11)" }, { { 0, 2, 4, 6, 7, 11 }, "maj7(#11)" },
        { { 0, 4, 11 }, "maj7(no5)" }, { { 0, 4, 10 }, "7(no5)" }, { { 0, 3, 10 }, "m7(no5)" },
        { { 0, 2, 4, 11 }, "maj9(no5)" }, { { 0, 2, 4, 10 }, "9(no5)" }, { { 0, 2, 3, 10 }, "m9(no5)" },
    };
    const int rootInt = (int) std::lround (root) % 12;
    std::vector<int> pcs;
    for (int i = 0; i < n; ++i)
    {
        const int pc = ((((int) std::lround (t[i]) - rootInt) % 12) + 12) % 12; // relativas a la raíz construida
        if (std::find (pcs.begin(), pcs.end(), pc) == pcs.end())
            pcs.push_back (pc);
    }
    std::sort (pcs.begin(), pcs.end());
    const int bassPc = ((((int) std::lround (t[0])) % 12) + 12) % 12;
    std::string name;
    for (size_t candidate = 0; candidate < pcs.size() && name.empty(); ++candidate)
    {
        std::vector<int> rel;
        for (const int pc : pcs)
            rel.push_back ((pc - pcs[candidate] + 12) % 12);
        std::sort (rel.begin(), rel.end());
        for (const auto& tp : templates)
            if (tp.pcs == rel)
            {
                const int chordRoot = (rootInt + pcs[candidate]) % 12;
                name = std::string (kRadarKeyNames[chordRoot]) + tp.suffix;
                if (bassPc != chordRoot)
                    name += std::string ("/") + kRadarKeyNames[bassPc];
                break;
            }
    }
    if (name.empty())
    {
        static const char* const intervalNames[] = { "1", "b2", "2", "b3", "3", "4", "b5", "5", "#5", "6", "b7", "7" };
        name = kRadarKeyNames[rootInt];
        if (pcs.size() > 1)
        {
            name += "(";
            for (size_t i = 1; i < pcs.size(); ++i)
                name += std::string (i > 1 ? "," : "") + intervalNames[pcs[i]];
            name += ")";
        }
        if (bassPc != rootInt)
            name += std::string ("/") + kRadarKeyNames[bassPc];
    }
    return name;
}
} // namespace gbastudio
