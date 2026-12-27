# DeBreath

Atenuador de respiraciones en formato Audio Unit para Logic Pro, hecho con JUCE.
Detecta las respiraciones de una voz cantada y las baja unos dB (por defecto 9) en lugar de borrarlas, para que la toma siga sonando natural.

## Cómo detecta
El motor (`Source/dsp/BreathEngine.h`, sin JUCE) analiza la voz en tramas de ~21 ms cada ~5 ms y mide:
- **Periodicidad**: si hay nota cantada (autocorrelación).
- **Planitud espectral**: si suena a aire.
- **Sibilancia**: energía por encima de 5 kHz, para no confundir una "s" con una respiración.
- **Nivel** frente a la voz cantada reciente y al ruido de fondo.

Periodicidad y planitud se suavizan sobre varias tramas, y una vez confirmada la respiración se usa un criterio más permisivo para seguir dentro de ella (histéresis), así no se parte en trozos.
Una respiración se confirma tras 40 ms de tramas candidatas, nunca justo detrás del final de una nota (consonantes finales) y nunca en los 80 ms anteriores al ataque de una nota (consonantes que abren la sílaba).
La atenuación entra y sale con fundidos de coseno (control Suavizado, 5–40 ms) que caben dentro de la respiración, así que no toca la voz de alrededor.
El audio se retrasa ~155 ms (lookahead) para poder ver el final de cada respiración y el siguiente ataque; Logic compensa ese retardo. No es apto para monitorizar en directo.

Internamente la señal se separa en dos componentes con una máscara m(t): voz = x·(1−m) y respiración = x·m.

## Estado: Fase 1
- Sensibilidad (0–100 %), Reducción (0–24 dB), Suavizado (5–40 ms), Solo respiraciones.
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

## Novedades de la 0.4

- **Respiraciones enteras.** La respiración se confirma con más margen (lookahead de ~165 ms, que Logic compensa; en la 0.4.0 eran 363 ms y Logic se sobrecargaba) y después se alarga hacia atrás sobre su comienzo suave y hacia delante hasta que el aire cae al ruido de fondo. La cola de una nota (sonido con tono que se apaga) no cuenta como aire. La protección antes del ataque baja de 80 a 40 ms.
- **Room tone.** Off, Auto (aprende solo el ruido de la sala en los huecos sin voz) o Aprendido (pulsa *Aprender*, reproduce un trozo con solo sala y vuelve a pulsar; se guarda con el proyecto). Durante la respiración se añade exactamente la potencia de sala que quita la atenuación, así que el fondo no se cae. El mando ajusta el relleno de −12 a +6 dB.
- **Presets.** Natural, Suave, Fuerte, Casi eliminar, Voz susurrada, Locución y Directo seco, en el menú de la cabecera y en el de ajustes de Logic.
