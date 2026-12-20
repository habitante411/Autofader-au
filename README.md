# AutoFader

Auto-fader (control automático de ganancia transparente) en formato Audio Unit para Logic Pro, hecho con JUCE.
No comprime: mueve un único "fader" lento, como un ingeniero de mezcla, para mantener la voz en el nivel objetivo.

## Estado: Fase 1
- Target, Range + / Range −, Speed (Fast/Slow).
- Congelación del fader en silencio (umbral fijo de −50 dB; Vocal Sensitivity llega en la Fase 2).
- Pendiente: sidechain y Music Sensitivity, Write/Read de automatización, modos Live/Studio.

## Instalar en tu Mac
1. Abre la pestaña **Actions** del repositorio, entra en la última compilación correcta y descarga `AutoFader-AU`.
2. Descomprime y copia `AutoFader.component` en `~/Library/Audio/Plug-Ins/Components/`.
3. Como no está firmado, quita la cuarentena: `xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/AutoFader.component`
4. Abre Logic Pro (o pulsa *Restablecer y volver a analizar* en el Gestor de plug-ins). Aparece en Audio Units > Manuel > AutoFader.

## Compilar localmente
```
cmake -B build -G Xcode
cmake --build build --config Release
```
Las pruebas del motor (`tests/RiderEngineTests.cpp`) no dependen de JUCE y corren en cualquier plataforma con `ctest`.
