# Terso

Supresor dinámico de resonancias (AU para Logic Pro) para voz, instrumentos, buses y mezcla. JUCE 8, sin dependencias en el motor.

- **Envolvente por armónicos**: sigue el tono y mide de armónico en armónico, para no confundir un armónico normal con una resonancia.
- **Prominencia por los dos lados**: solo recorta lo que sobresale de sus vecinas a izquierda y derecha; el borde de una meseta no cuenta.
- **Primer parcial protegido**: la fundamental de una nota o de un acorde no se toma por resonancia.
- **Filtro FIR de fase mínima** renovado en cada bloque, sin latencia propia. Modo Estudio: 1408 muestras a 48 kHz (29 ms) de anticipación. Modo Directo: 0.
- El resultado no depende del buffer: tiempo real y bounce dan el mismo audio.

`Source/dsp/TersoEngine.h` es el motor. `tests/` tiene las pruebas del motor y del plugin; `tools/terso_cli.cpp` procesa audio float32 en bruto.

Solo el motor, sin descargar JUCE:

    cmake -B build -DTERSO_ENGINE_ONLY=ON && cmake --build build && ctest --test-dir build

La CI (`.github/workflows/terso.yml`) compila en macOS, pasa las pruebas y `auval -strict`, y publica la release `terso-latest`.
