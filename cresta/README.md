# Cresta

Audio Unit para Logic Pro que localiza los picos de una toma y baja cada uno lo que decidas, con una ganancia fija, como un fader. Sin compresión, filtros ni saturación.

1. Inserta Cresta la primera de la cadena y arrastra a su ventana el audio de la toma (en Logic, ⇧⌘R lo muestra en el Finder). O pulsa **Analizar toma** y deja que la escuche.
2. Aparecen los picos, con la reducción recomendada respecto al nivel medio de las notas fuertes.
3. Ajusta: arrastra una región arriba o abajo (dB), estira sus bordes, desactívala con doble clic o quítala con Suprimir. La **Marquesina** añade picos; con Opción, los quita.

Al reproducir unos segundos, Cresta reconoce el trozo que suena y se coloca en la línea de tiempo; también si se mueve la región. Si el audio no coincide, no toca nada y pide analizar de nuevo. Latencia: 250 ms (para mezclar).

- `Source/dsp`: análisis y motor, sin JUCE. `Source/shared`: aspecto común con Matiz.
- Pruebas: `cmake -B build && cmake --build build && ctest --test-dir build`. Solo el motor: `-DCRESTA_ENGINE_ONLY=ON`.
