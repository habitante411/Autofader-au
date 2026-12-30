# Matiz

EQ dinámico y espectral (AU para Logic Pro). JUCE 8; el motor no tiene dependencias. Diseño y código propios.

- **24 bandas**, 10 formas, pendiente continua de 6 a 96 dB/oct y corte «Muro». Estéreo, I, D, M o S por banda.
- **Latencia cero**: polos por respuesta al impulso y numerador ajustado al módulo analógico, sin el estrechamiento en agudos de la bilineal.
- **Fase natural** (768 muestras a 48 kHz) y **lineal** (1536 a 8704): FIR renovado cada 512 muestras a partir de la respuesta analógica. La dinámica funciona en los tres modos.
- **Dinámica por banda**: ataque y recuperación en ms reales, umbral fijo o relativo, por encima o por debajo, reacción a ataques o a cuerpo, detector libre y cadena lateral.
- **Espectral por banda**: solo se mueve lo que sobresale. Sin latencia en modo Latencia cero.
- **Hacer hueco**: compara la pista con la de la cadena lateral, calcula dónde la tapa y propone bandas dinámicas. No aplica nada sin confirmar. Reconoce cuando Logic manda una copia de la propia pista.
- Dibujar curva, igualar a referencia (archivo, cadena lateral u otra pista), agarrar picos, ver y editar otras instancias, A/B, deshacer, autoganancia fija, escala y carácter x4.

No incluye formatos inmersivos (más de 2 canales) ni MIDI Learn propio (Logic ya asigna controladores a cualquier parámetro).

`Source/dsp/Filters.h` diseña los filtros, `Engine.h` es el motor, `Assist.h` las ayudas. Solo motor y sus pruebas, sin JUCE:

    cmake -B build -DMATIZ_ENGINE_ONLY=ON && cmake --build build && ctest --test-dir build -j4

La CI (`.github/workflows/matiz.yml`) compila en macOS, pasa las pruebas y `auval -strict`, y publica la release `matiz-latest`.

## 1.1

- **Adaptar**: escucha unos 8 segundos de la pista y propone una EQ para ese sonido (corte de lo que hay por debajo, bandas fijas para lo que sobra siempre, dinámicas para lo que salta a ratos). No cambia nada hasta Aplicar. `Source/dsp/Adapt.h`.
- 48 presets de fábrica por grupos (los 14 de la 1.0 conservan su número). Al elegir uno, los umbrales relativos de sus bandas dinámicas se ajustan a lo que ha sonado en la pista.

## 1.5

- **Hacer hueco sin cadena lateral**: en Destaca se puede elegir directamente otra pista del proyecto que lleve un Matiz. La escucha va un bloque de audio por detrás, no añade latencia y se guarda con el proyecto (por nombre de pista). Las bandas que pone Hacer hueco reaccionan a esa misma pista.
- Si esta pista suena y por la cadena lateral no llega nada, la tarjeta lo dice en vez de repetir las instrucciones.

## 1.6

- **Complementar**: dos señales con el mismo peso se reparten los medios graves y los medios agudos. Se elige quién destaca en cada zona y si suave, medio o fuerte. Campanas anchas, como mucho +2,4 y −3,6 dB. La otra mitad la pone el Matiz de la otra pista: a la vez si se ven, o preparada para aplicarla allí. `Source/dsp/Pair.h`.
