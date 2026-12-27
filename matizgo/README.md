# Matiz Go

EQ para quien graba voz y guitarra en casa (AU para Logic Pro). Se parte de lo que se nota («suena pesada», «le falta aire»), no de una frecuencia: Matiz Go lo busca en la toma, dice cuánto y dónde, explica por qué suele pasar, lo corrige y da un consejo para la próxima grabación. Es un plugin aparte de Matiz (`aufx MtGo Mnul`); los dos conviven.

- **Nueve problemas**, cada uno con su cantidad (automatizable). 100 % es lo recomendado. Con Instrumento se ocultan los tres que solo tienen sentido en una voz.
- **«No lo sé, escúchala tú»**: enciende como mucho tres cosas, solo las que se miden con claridad.
- **Antes / Después a la misma sonoridad** (BS.1770) y «Solo lo que cambia». Es solo para escuchar: no entra en el bounce ni se guarda.
- **Siete zonas con nombre** (Graves a Aire): volumen, encendido, Solo y Mute. También se suben o bajan arrastrando en el espectro. Se suman a las correcciones. Solo y Mute son para escuchar: no se guardan ni entran en un bounce offline.
- **El micro elegido** (tipo y patrón) ajusta hasta un 30 % algunas correcciones y sus consejos, y la explicación dice por qué. Es criterio, no una medida. Sin micro elegido no cambia nada.
- Si no mide nada raro, lo dice. Sin latencia.

`Source/dsp/Diagnose.h` es el diagnóstico: compara la voz con el espectro medio del habla (Byrne y otros, 1994) y un instrumento con su propia caída. El motor y lo común (idiomas, tamaño, micros) se usan desde `../matiz/Source`, sin copiarlos.

    cmake -B build && cmake --build build && ctest --test-dir build

La letra de la ventana es [Inter](https://rsms.me/inter/), con licencia SIL Open Font License 1.1 (`Assets/fonts/LICENSE.txt`).
