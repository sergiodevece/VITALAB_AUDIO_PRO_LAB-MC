# LAB-MC MULTICOLOUR · Modelos de modulación

Versión 0.1.0 · VITALAB Audio Pro

Cada ranura tiene sus propios osciladores, filtros y memoria de audio. Los controles de cada familia se conservan al cambiar la asignación. El sonido que quedaba en la memoria se descarta al cambiar de familia o terminar de desactivar la ranura. El proyecto conserva los ajustes. Las muestras que estaban circulando por los retardos y la posición interna de los osciladores vuelven a su estado inicial al preparar el motor.

## Mezcla y reloj

**Mix** interpola linealmente entre entrada y salida de la ranura. **Global Mix** hace lo mismo entre la entrada del rack y el resultado del enrutamiento. En paralelo, la rama vacía devuelve su entrada. El centro del balance suma el 50 % de cada rama. Los procesos de anchura, realimentación y ganancia pueden elevar los picos. Conviene dejar margen al encadenar efectos y vigilar la salida.

**Host Sync** elige la procedencia del tempo. Si el host no proporciona BPM válidos, se utiliza el tempo manual. El selector **Sync** de cada módulo determina si se usa la división rítmica. Una negra a 120 BPM dura 500 ms. En Chorus, Flanger, Phaser, Tremolo, Ring Shifter y Auto Pan esa división indica el periodo del modulador. En Mod Delay fija el tiempo de eco. El rotor usa velocidades independientes en Hz.

Los cambios de velocidad conservan el avance continuo de fase. El motor sincroniza la velocidad al tempo, sin anclar la fase a la posición del compás del DAW. **Phase** desplaza el ciclo de modulación. Los bordes de la onda cuadrada y la caída del diente de sierra se redondean para reducir discontinuidades.

**Linear** y **Cubic** cambian la interpolación de las lecturas fraccionarias de Chorus, Flanger, Mod Delay y Rotor Cabinet. La cúbica toma cuatro muestras cuando hay espacio y usa interpolación lineal junto al extremo de escritura. Este ajuste no aplica sobremuestreo. El desplazamiento de frecuencia, la saturación y las modulaciones muy rápidas pueden producir aliasing.

## Ocho familias

### 01 · Chorus

Entre una y ocho voces leen un retardo estéreo con velocidades ligeramente distintas. La primera sigue el reloj seleccionado y las demás usan factores entre 0,718 y 1,233. **Spread** separa fases entre voces y canales. **Width** escala la componente lateral de la señal procesada. La excursión máxima es el menor valor entre 7,5 ms y el 80 % del retardo base.

**HPF** y **LPF** filtran la suma normalizada de las voces antes de devolver parte de ella al retardo. **Drive** añade saturación suave después de esa derivación, para que su ganancia no alimente el bucle. **Vintage** añade una pequeña deriva lenta, reduce el corte superior y aumenta la saturación.

### 02 · Flanger

Una línea corta barre un retardo alrededor de la base ajustada. **Depth** regula el recorrido y **Width** desplaza el modulador derecho hasta medio ciclo. El signo de **Feedback** modifica la señal regenerada. **Polarity** invierte la señal retardada que se combina con la entrada. Para oír claramente los dientes del filtro en peine, conviene empezar cerca del 50 % de mezcla.

### 03 · Phaser

De dos a doce etapas de paso total de primer orden, agrupadas por parejas, desplazan la fase alrededor de **Centre**. La modulación recorre hasta 2,8 octavas por lado, con límites de 15 Hz y el 44 % de la frecuencia de muestreo. Cada etapa usa una estructura de celosía que conserva la energía entre la salida y el estado. Se mantienen activas las doce etapas para fundir las tomas al cambiar de orden.

**Width** separa las fases de modulación de los dos canales. **Feedback** devuelve la última salida procesada con signo y ganancia ajustables. Las muescas se forman por interferencia con la entrada. Al 100 % de mezcla, con realimentación cero y modulación detenida, queda un filtro de paso total.

### 04 · Tremolo

El modulador controla la amplitud entre la unidad y el mínimo fijado por **Depth**. **Symmetry** desplaza el punto medio del ciclo y regula el ciclo de trabajo de la onda cuadrada. **Linked** aplica el mismo ciclo a ambos canales, **Offset** separa los canales 90° y **Alternating** los separa 180°.

### 05 · Ring Shifter

**Ring** multiplica cada canal por una portadora sinusoidal y genera las dos bandas laterales. **Shift Up** y **Shift Down** combinan componentes en cuadratura con seno y coseno para favorecer una sola banda. El desplazamiento es aditivo en Hz, por lo que altera las relaciones armónicas.

La cuadratura se aproxima con dos ramas de seis filtros de paso total de segundo orden y una muestra adicional en la rama Q. La precisión disminuye cerca de continua y de Nyquist. El rechazo de la banda opuesta es finito. También existe rotación de fase dependiente de la frecuencia y pueden aparecer productos plegados fuera de banda.

**Frequency** fija la portadora de referencia. La desviación máxima del modulador es **Depth** por la suma de esa frecuencia y 100 Hz, con la profundidad expresada como fracción. **Offset** suma su valor en Hz a la portadora derecha. La portadora puede atravesar cero e invertir su sentido. Se limita al 45 % de la frecuencia de muestreo en cada dirección.

### 06 · Mod Delay

En modo libre, **Time** va de 5 ms a 2 s. En sincronía, el tiempo base se calcula con el tempo y la división, con un máximo de 4 s. **Spread** positivo adelanta el eco izquierdo y negativo adelanta el derecho, hasta acortar a la mitad el tiempo de ese canal. La modulación añade una excursión de hasta 20 ms o el 70 % del tiempo del canal si es menor.

Los cambios lentos de tiempo deslizan la lectura. Los cambios rápidos usan dos posiciones de lectura con fundidos de 20 ms. **HPF** y **LPF** filtran tanto la primera repetición como las sucesivas. El feedback llega a ±95 %. Con tiempos largos y realimentación alta las colas pueden durar varios minutos. La duración que exporta el DAW depende también de su configuración.

### 07 · Rotor Cabinet

Modelo de dos bandas con cruce de primer orden a 800 Hz. Dos tomas variables del retardo estéreo recrean cambios de tiempo de llegada y de nivel. La bocina sigue la velocidad **Slow** o **Fast**. El tambor gira en sentido opuesto al 83 % de esa velocidad. Durante una transición, la bocina cubre aproximadamente el 95 % del cambio en el tiempo indicado por **Ramp**. El tambor tarda alrededor de una vez y media ese tiempo.

**Horn** regula la proporción entre graves y agudos. **Width** separa los puntos de escucha y escala la componente lateral, **Tone** inclina el balance espectral y **Level** ajusta el nivel procesado. La aproximación evoca la rotación mediante modulación de amplitud, retardo e inercia. Quedan fuera las resonancias físicas del mueble, las reflexiones de la sala y los modelos de micrófono o amplificador concretos.

### 08 · Auto Pan

**Width** regula la componente lateral antes de mover el panorama. **Balance** atenúa el canal que retrocede. **Equal Power** usa seno y coseno con compensación de centro, de modo que un extremo puede subir unos 3 dB. **Crossfeed** transfiere al canal opuesto la parte atenuada y conserva la suma mono. Esta última ley puede elevar un canal hasta 6 dB con una entrada centrada y correlacionada. El movimiento se aprecia en estéreo.
