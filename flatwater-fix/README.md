# Arreglo de Flatwater Vocal Leveler (sobrecarga en Logic)

Parche sobre https://github.com/MaymiPR/Flatwater (commit bea9183).

Problema: con Automation en Write, el temporizador del plugin reenviaba a Logic el valor del Rider 30 veces por
segundo aunque el plugin estuviera en bypass o parado, peleando con la automatización que Logic enviaba. El hilo de
audio de Logic se quedaba esperando en el listener de parámetros y salía "Sobrecarga del sistema", incluso con
búfer 1024.

Arreglo: solo se envía un Rider nuevo (calculado por processBlock desde el último envío), nunca se devuelve un
valor puesto por el host, y no se envían pasos de menos de 0,05 dB. El sonido no cambia.

Aplicar: `git apply flatwater-vocal-leveler-automation.patch` en la raíz de Flatwater.
