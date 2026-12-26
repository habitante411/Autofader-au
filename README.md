# AutoFader

Auto-fader (control automático de ganancia transparente) en formato Audio Unit para Logic Pro, hecho con JUCE.
No comprime: mueve un único "fader" lento, como un ingeniero de mezcla, para mantener la voz en el nivel objetivo.

## Estado: v0.8
- Target, Range + / Range −, Speed (Fast/Slow), Vocal Sensitivity.
- Silencios: el plugin mide el ruido de fondo (mínimo de los últimos ~4 s) y solo considera voz lo que lo supera en 6 dB y el umbral Vocal. En silencios y ruido residual el fader se congela.
- Write/Read de automatización (parámetro **Rider Gain**).
- 9 presets de fábrica (menú de Logic y selector del plugin).
- Studio (anticipación de 250 ms para AUTO y 30 ms para el rider; Logic compensa la latencia) y Live (latencia 0).
- Control de picos (Off / Suave / Fuerte): baja rápido la ganancia en ataques y explosivas que superan el Target en más de 9 dB (Suave, hasta −6 dB) o 6 dB (Fuerte, hasta −12 dB).
- **Gain + LEARN**: ganancia fija que acerca la voz al Target, para que el rider (y la curva Rider Gain) trabaje alrededor de 0 dB. Pulsa LEARN, reproduce un trozo con voz (en Off o Write) y vuelve a pulsar: Gain = Target − nivel medio de la voz.
- **Detección** RMS / Mix / Picos: en Mix (por defecto) el rider nivela por RMS y los picos solo frenan la subida (no deja subir por encima de pico − 12 dB respecto al Target).
- **AUTO (Gain)**, activado por defecto: mide la voz una sola vez (sus primeros 2 s) y deja esa ganancia FIJA para toda la toma, como Vocal Rider: lo único que se mueve es el rider. En Studio el lookahead es de 250 ms, así que la ganancia está lista antes de la primera sílaba, también en un bounce. La medida se guarda con el proyecto; apagar y encender AUTO vuelve a medir. En silencio, si el rider estaba subido, vuelve despacio a 0 dB; nunca sube.
- Con "Cadena lateral: No", Logic manda una copia de la pista a la entrada de sidechain: el plugin la detecta y la ignora.
- **Sidechain + Music**: con la base musical en la cadena lateral, el Target sigue al nivel de la base respecto a su media de ~15 s (estribillo → la voz sube; estrofa íntima → baja), escalado por Music (0–100 %, máx. ±6 dB). En Logic: menú *Cadena lateral* de la cabecera del plugin → elige el bus de la base.
- **Presets propios**: en el desplegable, *Guardar ajustes actuales…* y *Borrar*. Se guardan en `~/Library/Application Support/AutoFader/Presets/`.

## Escribir la automatización en Logic (Write/Read)
1. En la pista de voz, pon el modo de automatización en **Latch** (o Touch) y muestra la curva de *AutoFader > Rider Gain*.
2. En el plugin elige **Write** y reproduce la canción: Logic graba los movimientos del fader.
3. Al terminar, pon la pista en **Read** y el plugin en **Read**: el fader sigue la curva grabada, que puedes editar a mano punto a punto.
4. En **Off** el plugin calcula el fader en tiempo real sin escribir nada.

## Instalar en tu Mac
1. Descarga `AutoFader-component.zip` desde la release **latest** (pestaña Releases del repositorio).
2. Descomprime y copia `AutoFader.component` en `~/Library/Audio/Plug-Ins/Components/`.
3. Como no está firmado, quita la cuarentena: `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/AutoFader.component`
4. Abre Logic Pro (o pulsa *Restablecer y volver a analizar* en el Gestor de plug-ins). Aparece en Audio Units > Manuel > AutoFader.

## Compilar localmente
```
cmake -B build -G Xcode
cmake --build build --config Release
```
Las pruebas del motor (`tests/RiderEngineTests.cpp`) no dependen de JUCE y corren en cualquier plataforma con `ctest`.
