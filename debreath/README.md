# DeBreath

Atenuador de respiraciones en formato Audio Unit para Logic Pro, hecho con JUCE.
Detecta las respiraciones de una voz cantada y las baja unos dB (por defecto 9) en lugar de borrarlas, para que la toma siga sonando natural.

## Cómo detecta
El motor (`Source/dsp/BreathEngine.h`, sin JUCE) analiza la voz en tramas de ~21 ms cada ~5 ms y mide:
- **Periodicidad**: si hay nota cantada (autocorrelación).
- **Planitud espectral**: si suena a aire.
- **Sibilancia**: energía por encima de 5 kHz, para no confundir una "s" con una respiración.
- **Nivel** frente a la voz cantada reciente y al ruido de fondo.

Una respiración se confirma tras 40 ms seguidos de tramas candidatas, y nunca justo detrás del final de una nota (protección de consonantes finales).
El audio se retrasa ~66 ms (lookahead) para que la atenuación empiece antes de la respiración; Logic compensa ese retardo. No es apto para monitorizar en directo.

Internamente la señal se separa en dos componentes con una máscara m(t): voz = x·(1−m) y respiración = x·m.

## Estado: Fase 1
- Sensibilidad (0–100 %), Reducción (0–24 dB), Release (10–200 ms), Solo respiraciones.
- Pendiente: protección de consonantes más fina (Fase 2), room tone (Fase 3), interfaz de la maqueta (Fase 4), ajuste con tomas reales (Fase 5), firma (Fase 6).

## Instalar en tu Mac
1. Pestaña **Actions** del repositorio, flujo *Build DeBreath AU*, última compilación correcta: descarga `DeBreath-AU`.
2. Copia `DeBreath.component` en `~/Library/Audio/Plug-Ins/Components/`.
3. Quita la cuarentena: `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/DeBreath.component`
4. Abre Logic Pro. Aparece en Audio Units > Manuel > DeBreath.

## Probar el motor con tus tomas, sin Logic
```
cmake -S . -B build -DDEBREATH_ENGINE_ONLY=ON
cmake --build build
./build/debreath-cli voz.wav voz-procesada.wav --sens 50 --red 9 --log respiraciones.csv
./build/debreath-cli voz.wav solo-respiraciones.wav --listen
```
`respiraciones.csv` lista el inicio y el fin de cada respiración detectada, en segundos.
