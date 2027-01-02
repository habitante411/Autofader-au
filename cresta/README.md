# Cresta

Audio Unit para Logic Pro que localiza los picos de una toma y baja cada uno lo que decidas, con una ganancia fija, como un fader. Sin compresión, filtros ni saturación.

1. Inserta Cresta, pulsa **Analizar toma** y reproduce la pista entera una vez.
2. Al parar aparecen los picos, con la reducción recomendada respecto al nivel medio de las notas fuertes.
3. Ajusta: arrastra una región arriba o abajo (dB), estira sus bordes, desactívala con doble clic o quítala con Suprimir. La **Marquesina** añade picos; con Opción, los quita.

Si se mueve la región o cambia la toma, Cresta lo detecta, no toca nada y pide analizar de nuevo. Latencia: 250 ms (para mezclar).

- `Source/dsp`: análisis y motor, sin JUCE. `Source/shared`: aspecto común con Matiz.
- Pruebas: `cmake -B build && cmake --build build && ctest --test-dir build`. Solo el motor: `-DCRESTA_ENGINE_ONLY=ON`.
