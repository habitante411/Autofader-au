#include "Texts.h"

namespace go
{
Story explain (Problem p, const Fix& f, float amount, bool pending, bool voice, bool omni, float share, const char* why)
{
    static const char* const measured[] = {
        "Hay {1} dB de más alrededor de {2}. Ahí está el cuerpo del sonido, y en exceso lo vuelve espeso.",
        "Algunas notas graves saltan en {2}, {1} dB por encima de lo normal.",
        "Hay un bulto de {1} dB en {2}, la zona que suena a cartón o a habitación pequeña.",
        "Hay un bulto de {1} dB en {2}, la zona donde una voz suena a nariz.",
        "Las consonantes quedan {1} dB por debajo de lo normal frente a los graves.",
        "Hay {1} dB de más alrededor de {2}, justo donde el oído es más sensible.",
        "Las eses se concentran en {2} y destacan durante el {3} % del tiempo.",
        "Faltan {1} dB por encima de 9 kHz, donde están el aliento y el brillo.",
        "Faltan {1} dB alrededor de {2}, que es lo que da cuerpo." };
    static const char* const cause[] = {
        "Suele pasar al cantar muy cerca: casi todos los micros refuerzan los graves a corta distancia.",
        "Suele venir de la habitación, que refuerza unas notas más que otras, o de cantar muy cerca del micro.",
        "Suele venir de una habitación pequeña o de paredes desnudas cerca del micro.",
        "Depende de la voz y de la posición: pasa más con el micro apuntando a la nariz.",
        "Los graves tapan las consonantes, o el micro no apunta a la boca.",
        "Suele venir de cantar fuerte y de frente, o de un micro que ya realza esa zona.",
        "El aire de las eses va directo a la cápsula del micro.",
        "Pasa con muchos micros dinámicos y de cinta, al cantar de lado o con un antipop grueso.",
        "Suele pasar al cantar lejos del micro o con el corte de graves demasiado alto." };
    static const char* const tip[] = {
        "Sepárate a 20 o 25 cm, o activa el corte de graves del micro si lo tiene.",
        "Aléjate de esquinas y paredes, y prueba otro punto de la habitación.",
        "Cuelga mantas o ropa detrás de ti, y canta algo más cerca del micro.",
        "Sube o baja el micro unos centímetros para que apunte a la boca.",
        "Apunta el micro a la boca y vocaliza un poco más.",
        "Gira el micro unos 20 grados, o sepárate un poco en las partes fuertes.",
        "Canta un poco de lado, para que el aire no le dé de lleno.",
        "Apunta el micro a la boca y usa un antipop fino.",
        "Acércate a 10 o 15 cm del micro." };
    using L = Fix::Level; Story s; const bool found = f.level == L::slight || f.level == L::clear;
    s.badge = pending || f.level == L::general ? tr ("Sin medir todavía") : f.level == L::clear ? tr ("Se nota claramente") : f.level == L::slight ? tr ("Se nota un poco") : f.level == L::empty ? juce::String() : tr ("Dentro de lo normal");
    s.measured = pending ? tr ("Dale al play. Cuando oiga unos 8 segundos lo ajusto a tu toma. De momento he puesto algo suave.")
               : f.level == L::general ? tr ("Es un ajuste general y suave, aún sin adaptar a tu toma. Pulsa «Escuchar otra vez» y dale al play.")
               : f.level == L::empty ? tr ("Por encima de 9 kHz casi no hay sonido grabado, así que no hay aire que levantar. Subo un poco más abajo, pero no esperes milagros.")
               : ! found ? tr ("Aquí no mido nada raro: está dentro de lo normal. He puesto un ajuste muy suave por si te gusta. Si no notas mejora, apágalo.")
               : tr (measured[p], number (f.db, f.db < 10 ? 1 : 0), hertz (f.hz), juce::String (juce::jmax (1, juce::roundToInt (f.percent))));
    if (found && ! pending && voice && (p == heavy || p == unclear || p == harsh || p == noAir || p == thin)) s.measured << " " << tr ("Comparado con una voz hablada media.");
    // Sin haber medido el problema no se explica una causa que no consta
    if (found || f.level == L::empty)
    {
        const bool low = p == heavy || p == boomy;
        if (voice) { s.cause = p == heavy && omni ? tr ("Un micro omnidireccional no refuerza los graves de cerca, así que seguramente venga de la sala o de la propia voz.") : tr (cause[p]); s.tip = p == heavy && omni ? tr (tip[boomy]) : tr (tip[p]); }
        else { s.cause = low ? tr ("Suele pasar con el micro muy cerca, o apuntando a la boca de la guitarra.") : tr ("En un instrumento depende mucho de adónde apunta el micro: unos centímetros cambian más que cualquier EQ."); if (low) s.tip = tr ("Apunta a la unión del mástil con la caja, a unos 20 o 30 cm."); }
    }
    const float a = amount * 0.01f; const auto& b = f.bands[0]; const auto db = number (std::abs (b.dyn == Dyn::dynamic ? b.range : b.gain) * a * share, 1);
    if (a < 0.005f) s.action = tr ("Ahora mismo está apagado.");
    else switch (p)
    {
        case heavy: s.action = tr ("Bajo {1} dB ahí, de forma ancha y suave.", db); break;
        case boomy: s.action = tr ("Bajo hasta {1} dB, solo cuando esas notas saltan, y quito lo que queda por debajo de {2}.", db, hertz (15 * std::pow (f.bands[1].freq / 15, juce::jmin (1.0f, a)))); break;
        case boxy: case nasal: s.action = tr ("Bajo {1} dB solo en esa zona.", db); break;
        case unclear: s.action = tr ("Subo {1} dB en 3 kHz y aligero un poco los graves.", db); break;
        case harsh: case esses: s.action = tr ("Bajo hasta {1} dB, solo en los momentos en que molesta.", db); break;
        case noAir: s.action = tr ("Subo {1} dB por encima de {2}.", db, hertz (b.freq)); break;
        case thin: s.action = tr ("Subo {1} dB ahí.", db); break;
        case kProblems: break;
    }
    if (a >= 0.005f && why != nullptr) s.action << " " << tr (why);
    return s;
}
} // namespace go
