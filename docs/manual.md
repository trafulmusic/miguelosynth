# Manual de Miguelo Synth

[English version](manual.en.md)

Miguelo Synth es un sintetizador analógico virtual polifónico: cuatro osciladores con unísono de hasta 8 voces cada
uno, dos filtros, siete efectos, un arpegiador con secuenciador… y una banana que escucha todo lo que se toca.

![Miguelo Synth](imagenes/miguelo-synth.png)

- [Empezar en un minuto](#empezar-en-un-minuto)
- [Cómo viaja el sonido](#cómo-viaja-el-sonido)
- [Usar los controles](#usar-los-controles)
- [Barra superior](#barra-superior)
- [Osciladores](#osciladores)
- [Filtros](#filtros)
- [Envolventes de amplitud](#envolventes-de-amplitud)
- [Modulación](#modulación)
- [Arpegiador y secuenciador](#arpegiador-y-secuenciador)
- [Efectos](#efectos)
- [Mezclador y teclado](#mezclador-y-teclado)
- [Presets y bancos](#presets-y-bancos)
- [MIDI](#midi)
- [Calidad y consumo](#calidad-y-consumo)
- [Miguelo](#miguelo)

## Empezar en un minuto

1. Instalar el plugin y hacer que el programa de música busque plugins nuevos. Miguelo Synth aparece entre los
   instrumentos. La versión independiente (*Standalone*) funciona sin ningún otro programa; el dispositivo de audio y el
   teclado MIDI se eligen en su menú *Options*. En Ableton Live para Mac, los Audio Units se encienden en las preferencias
   (*Use Audio Units*, en *File Folder* o en *Plug-Ins*); las versiones anteriores a la 10.1 no leen VST3.
2. Tocar unas notas, con un teclado MIDI o con el teclado de la ventana. Lo primero que suena es *Going Bananas*.
3. Hacer clic en el nombre del preset para abrir el explorador, o usar las flechas `<` y `>` para pasar de uno a otro.
4. ¿Hay presets de Sylenth1? Se arrastran los archivos `.fxp` o `.fxb` a la ventana. Los detalles están en la
   [guía de presets de Sylenth1](sylenth1.md). En Linux, la mayoría de los programas de música no pasa los archivos a la ventana
   de un plugin: ahí hay que usar *Import…* en el explorador, o soltarlos en la aplicación independiente.

## Cómo viaja el sonido

```
Osc A1 ┐                                    ┌ Mix A ┐
       ├─ Filtro A ── Envolvente A ─────────┤       │   Distortion → Phaser → Chorus → EQ
Osc A2 ┘    ▲                               │       ├─  → Reverb → Delay → Compressor → Main
Osc B1 ┐    │ Filter Ctrl (los dos)         │       │
       ├─ Filtro B ── Envolvente B ─────────┤       │
Osc B2 ┘                                    └ Mix B ┘
```

El sintetizador tiene dos partes iguales, **A** y **B**. Cada una tiene dos osciladores, un filtro y una envolvente de
amplitud. Los botones **A** y **B** de arriba eligen cuál se ve en la ventana; suenan siempre las dos. Cada filtro puede
recibir los osciladores de su parte, los de la otra, los de ambas o nada.

## Usar los controles

| Acción | Resultado |
| --- | --- |
| Arrastrar hacia arriba o abajo | Cambia el valor |
| `Shift` + arrastrar | Ajuste fino |
| `Alt` + arrastrar en círculo | Gira la perilla como una real |
| Rueda del ratón | Cambia el valor poco a poco; con `Shift`, más fino |
| Doble clic, o `Ctrl`/`Cmd` + clic | Vuelve al valor inicial |
| Clic derecho | Escribir un valor, volver al inicial, [modularlo](#modulación), *MIDI Learn*, olvidar el CC, [bloquearlo](#bloquear-controles) y las opciones del programa anfitrión |

Mientras se mueve un control, su nombre y su valor aparecen a los pies de Miguelo. Los botones **C** y **P** de osciladores,
filtros, envolventes, arpegiador y efectos copian sus ajustes y los pegan en otro del mismo tipo: por ejemplo, del oscilador A1
al B2.

En las versiones VST3 y CLAP, la automatización sigue la curva del programa de música con cualquier tamaño de bloque (*buffer*), y
un salto suena justo donde está dibujado, si el programa manda cada valor con su momento exacto. Algunos mandan uno solo por
bloque, y a las versiones AU y LV2 nunca llega más de uno: en esos casos, cuanto más pequeño el bloque, más fiel a la curva.

En Linux, un clic en el plugin le quita el teclado al programa de música: conviene hacer clic en él antes de usar sus atajos.

## Barra superior

- **A / B** — la parte que se edita. **Solo** deja sonar únicamente esa parte.
- **`<` `>`** y el nombre — preset anterior, siguiente, y el explorador. Mientras está abierto, las flechas recorren lo que
  muestra su lista. Un asterisco avisa que hay cambios sin guardar; un candado, que hay
  [controles bloqueados](#bloquear-controles).
- **Save** — guarda el sonido como preset propio.
- **A/B** — compara dos versiones del sonido: cada una recuerda sus cambios.
- **Undo / Redo** — deshace y rehace cualquier cambio, incluso cargar un preset.
- **MIDI Learn** — asigna un control del teclado MIDI a uno de la pantalla ([más abajo](#midi)).
- **Poly** — número máximo de notas a la vez, de 1 a 16. Al lado, las voces que suenan ahora y las que caben: notas × unísono.
- **Menu** — *Init*, *Randomise* (un sonido al azar, siempre tocable) y su versión salvaje, que mueve todo; *Revert*,
  controles bloqueados, carpeta de presets, calidad, tamaño de la ventana, CC de fábrica y *About*.

El tamaño de la ventana también se cambia arrastrando su esquina inferior derecha.

## Osciladores

Cada oscilador suena con hasta 8 voces a la vez, así que una nota puede tener 32.

| Control | Qué hace |
| --- | --- |
| Forma de onda | *Saw*, *Pulse* (50 %), *Half Pulse* (25 %), *Quarter Pulse* (12,5 %), *Triangle*, *Sine*, *Tri-Saw*, *Noise* (unos 10 dB más fuerte que las demás) y *Banana*, una onda propia. Se arrastra el dibujo, se usan sus flechas o la rueda |
| Voices | Voces del unísono, de 1 a 8. *Off* apaga el oscilador, que entonces no consume nada |
| Oct / Note / Fine | Afinación: ±4 octavas, ±12 semitonos, ±100 cents |
| Volume | Nivel hacia el filtro. Más nivel también empuja más la saturación del filtro |
| Detune | Cuánto se separan las voces en afinación |
| Stereo | Cuánto se reparten las voces entre izquierda y derecha |
| Pan | Posición de todo el oscilador |
| Phase | Punto de la onda en que empieza la nota, si *Retrig* está encendido |
| Width | Ancho de pulso, solo en las tres ondas *Pulse*. A cero es el de su nombre; al −100 % queda en una aguja, y al 100 % llega al doble (en *Pulse*, que ya es la mitad, es otra aguja). Movido por un LFO, un oscilador suena como varios |
| Retrig | Encendido, cada nota empieza en la misma fase: ataque siempre igual. Apagado, la fase corre libre, como en un analógico |
| Inv | Invierte la polaridad |

## Filtros

Dos filtros en escalera de cuatro polos, sin retardo en la realimentación y con saturación.

- **- / A / B / AB** — qué osciladores entran en este filtro.
- **Byp / LP / BP / HP** — sin filtro, paso bajo, paso banda, paso alto.
- **12 / 24** — pendiente en dB por octava. El paso alto de 24 es algo más suave que su nombre (18 dB), y los dos pasos altos dejan
  un rastro de graves.
- **Cutoff**, **Reso**, **Drive** — frecuencia de corte, resonancia y saturación. *Drive* también acerca lo suave a lo fuerte: un
  sonido suave gana hasta unos 14 dB.

**Filter Ctrl** mueve los dos filtros a la vez: su *Cutoff* y su *Reso* se suman a los de cada uno. Por eso es el lugar
ideal para el corte que se toca en vivo. Con las dos resonancias altas, la del filtro y esta, el filtro oscila solo. Además:

- **Keytrack** — cuánto sigue el corte a la nota. Al 100 % lo hace exactamente: un filtro que oscila se puede tocar (con
  *Warm Drive* queda casi medio semitono abajo, parejo en todo el teclado).
- **Warm Drive** — saturan las cuatro etapas de cada filtro, no solo la primera y la última: más redondo y más cálido.

## Envolventes de amplitud

Cada parte tiene la suya: **A**ttack, **D**ecay, **S**ustain y **R**elease, de 0 a 30 segundos. Los puntos del dibujo se
pueden arrastrar. Las curvas son exponenciales y actúan dos veces, sobre los osciladores y después del filtro: por eso un
*Sustain* del 70 % suena a la mitad de nivel. Con el ataque o la relajación a cero, el corte es inmediato y se oye un clic; es
intencionado, y muy útil en bajos y percusión.

**Link** las une: la de A vale para las dos partes, y un solo panel las mueve. La de B guarda sus valores para cuando se apague.

## Modulación

Todo lo que modula se suma al valor de la perilla de destino. Cada fuente tiene dos destinos, y su cantidad puede ser
negativa.

**Mod Env 1 y 2** — dos envolventes ADSR libres.

**LFO 1 y 2** — *Rate* (0,01 a 200 Hz o, con *Sync*, de 8/1 con puntillo a 1/256 de tresillo), *Gain* (intensidad),
*Offset* (desplaza la onda) y el modo:

- *Poly* — cada nota tiene su propio LFO, que empieza con ella.
- *Mono* — uno para todas las notas, que vuelve a empezar con cada nota nueva.
- *Free* — uno que no se reinicia nunca; con *Sync* sigue la posición de la canción.

Ondas: *Sine*, *Saw*, *Ramp*, *Triangle*, *Pulse*, *Half Pulse*, *Quarter Pulse*, *Tri-Saw*, *Lorenz* (caos suave),
*Random* (aleatoria suave) y *S&H* (aleatoria a escalones).

**Mod Matrix** — cuatro fuentes más, a elegir entre: *Velocity*, *Mod Wheel*, *Key Track*, *Aftertouch*, *Pitch Bend*,
*Expression*, las envolventes de amplitud, las de modulación, los LFO, la velocidad y el *Hold* del paso actual del
arpegiador, y *Note Random*, un valor al azar para cada nota.

**Destinos** — volumen, panorama, afinación, fase, desafinación y ancho de pulso de los osciladores; corte y resonancia de los
filtros; nivel de *Mix*; velocidad e intensidad de los LFO; cantidad de distorsión, frecuencia del phaser, y mezcla de delay y
reverb. Los de las partes se pueden elegir para A, para B o para ambas (*AB*). La lista que muestran los programas de música
con la versión AU no llega hasta el ancho de pulso: se elige en la ventana.

### Conectar arrastrando

El título de un LFO o de una envolvente se arrastra hasta el control que tiene que mover: sirven todos los que se iluminan,
también las pestañas de *Distort*, *Phaser*, *Reverb* y *Delay*. Con `Shift`, la conexión vale para las dos partes. Ocupa un
lugar libre de esa fuente o de la matriz, donde después se ajusta la cantidad, y nunca pisa una que ya está. *Undo* la deshace.

El clic derecho en un control hace lo mismo con todas las fuentes, también la velocidad o la rueda: *Modulate … with*. Debajo
está lo que ya lo mueve, para cambiarle la cantidad o quitarlo.

### Ver la modulación

El arco interior de una perilla muestra hasta dónde la lleva la modulación, y el punto, dónde está ahora. *Oct*, *Note* y *Fine*
comparten una línea, en el borde de *Fine*. Los dos osciladores de una parte se modulan juntos, y lo que se conecta a
*Filter Ctrl* se ve en los dos filtros. Un punto verde en la pestaña de un efecto avisa que algo lo modula.

### Cuánto mueve

Con una cantidad del 100 % y la fuente al máximo:

| Destino | Recorrido |
| --- | --- |
| *Cutoff* | 10 octavas: cada 10 % es una octava |
| *Pitch* | 10 octavas, muy fino al principio: 5 % son 0,3 semitonos; 10 %, 1,2; 32 %, una octava |
| *Volume*, *Mix*, *Reso* | El 100, el 70 y el 80 % de la perilla. *Volume* y *Mix* pueden pasar de su máximo |
| *Pan*, *Width* | De un lado al otro |
| *Phase* | Una vuelta entera de la onda |
| *Rate* / *Gain* de un LFO | 10 octavas / el doble de la perilla |

Las envolventes, la velocidad y la rueda van de 0 a 1. Los LFO oscilan a los dos lados del valor, y con *Gain* al 100 % llegan
a la mitad de esas cifras: un vibrato natural pide un 5 u 8 % de *Pitch*.

> *Volume* actúa antes del filtro y *Mix* después de él y de la envolvente. Para un trémolo limpio conviene *Mix*; para que
> la saturación respire, *Volume*.

## Arpegiador y secuenciador

Se enciende con la luz de *Arp*. Con *Sync*, sus pasos quedan clavados a la canción.

| Control | Qué hace |
| --- | --- |
| Mode | *Up*, *Down*, *Up/Down* (repite las notas de los extremos en su variante *2*), *Down/Up*, *Random*, *Ordered* (orden en que se tocaron), *Step Seq* (la nota tocada sigue la secuencia) y *Step Chord* (el acorde entero sigue la secuencia) |
| Time / Gate | Duración del paso y qué parte de él suena |
| Swing | Atrasa uno de cada dos pasos: al 67 % suenan como tresillos, y al 100 % llega medio paso tarde. Con *Sync*, los pares se cuentan desde el comienzo de la canción |
| Octave | Octavas que recorre, de 1 a 4 |
| Wrap | La secuencia vuelve a empezar cada tantos pasos |
| Velocity | De dónde sale la velocidad: *Key* (cada tecla), *Hold* (la última que se tocó), *Step* (la del paso) y sus mezclas |

Los 16 pasos tienen tres filas: **Velocity** (0 es un silencio), **Transp.** (transposición, en *Step Seq* y *Step Chord*) y
**Hold** (la nota se alarga hasta tocar la siguiente; con *Mono*, se une a ella).

## Efectos

Van siempre en este orden: *Distortion → Phaser → Chorus → EQ → Reverb → Delay → Compressor*. Cada uno se enciende con su luz
y, apagado, no consume nada.

- **Distortion** — *Overdrive*, *Foldback*, *Clip*, *Decimate* (baja la frecuencia de muestreo) y *Bitcrush* (baja la
  resolución). El dibujo muestra su curva. Actúa sobre todas las notas juntas, así que los acordes ensucian más.
- **Phaser** — *Center* y *Spread* sitúan las muescas, *L/R Offset* corre las del lado derecho, el LFO las mueve y *Feedback*
  agudiza los picos que quedan entre ellas. *Dry/Wet* es la profundidad: al máximo y sin *Feedback*, las muescas llegan al
  silencio.
- **Chorus** — también *flanger*, con retardos cortos y realimentación. *Dual* usa cuatro retardos en vez de dos. *Depth* crece
  muy despacio al principio: por debajo del 30 % casi no se oye. Con *Dry/Wet* al máximo no queda señal directa.
- **EQ** — graves y agudos, con 1 o 2 polos. A cero no cambia nada; al realzar, baja el conjunto para no disparar el volumen.
- **Reverb** — *Predelay*, *Size* (de una habitación a una cola de minutos), *Damp* (apaga los agudos de la cola), *Width* y
  *Dry/Wet*.
- **Delay** — tiempos distintos a cada lado, en notas o en milisegundos; *Low Cut* y *High Cut* filtran cada repetición, *Smear*
  las emborrona hasta parecer una reverb, y *Ping Pong* las hace saltar de lado con la separación de *Spread*.
- **Compressor** — *Threshold*, *Ratio* (a 100:1 es un limitador), *Attack* y *Release*. Compensa solo el volumen que quita;
  *Gain* lo corrige a gusto.

## Mezclador y teclado

- **Mix A / Mix B** — nivel de cada parte, después de su filtro y su envolvente. **Main** — volumen general. Es un *fader*: a la
  mitad baja 12 dB; al 70 %, su valor inicial, 6 dB.
- **Pitch / Mod** — ruedas de afinación y de modulación. *Bend* es el recorrido de la primera, en semitonos.
- **Porta** — tiempo del deslizamiento entre notas. *Normal* solo desliza las notas ligadas; *Slide*, todas.
- **Mono** — modo monofónico: las notas ligadas no reinician las envolventes, y al soltar una vuelve la anterior.
- **Tune** — afinación general.

## Presets y bancos

El explorador se abre con un clic en el nombre del preset. Arriba se elige el banco y se busca (por nombre, categoría, autor o
comentario); a la izquierda están las categorías. Las flechas del teclado cambian de preset mientras se escucha.

- **Favourites** — este banco reúne los presets con estrella. Un clic en la estrella que cada preset tiene a la izquierda,
  también los de fábrica, la enciende o la apaga; `F3` hace lo mismo con el que suena. En este banco, las teclas de borrar solo
  quitan la estrella. Cada uno conserva el número de su propio banco, y los cambios de programa MIDI siguen eligiendo en ese
  banco, no entre los favoritos.
- **Save as…** — nombre, categoría, autor, comentario y banco. Escribir un banco que no existe lo crea. **Revert** — vuelve a
  lo guardado.
- **Clic derecho** en un preset — ponerle o quitarle la estrella y copiarlo. Si es propio, también cambiarle el nombre (o con
  `F2`), borrarlo y pegar otro: en un banco de un solo archivo, delante de él o en su lugar; en los demás, como un preset nuevo.
- **Delete** — borra un preset propio o, si está elegido un banco propio que no sea *My presets*, también el banco entero. En
  *Favourites* puede quitar solo la estrella.
- **Copy / Paste** — un preset completo, también entre dos ventanas de Miguelo Synth o en un mensaje: viaja como texto.
- **Import…** — presets y bancos de Miguelo Synth, y los `.fxp` y `.fxb` de Sylenth1: archivos sueltos o una carpeta entera.
  También se pueden arrastrar a la ventana.
- **Export…** guarda el preset en un archivo y **Export list…**, toda la lista visible como un banco.
- **Random** — un sonido al azar, siempre tocable. **Init** — el punto de partida.

El número de cada preset es su lugar en el banco, y el que usan los cambios de programa MIDI. Los sonidos de fábrica que trae una
versión nueva van al final, después de los que ya estaban: así, las canciones siguen eligiendo los mismos.

### Bloquear controles

Con el clic derecho, *Lock* deja un control como está mientras se prueban otros sonidos: al cargar un preset, pegarlo o usar
*Init*, *Revert* o *Randomise*, conserva su valor. *Lock all of…* hace lo mismo con el módulo entero (*Voice* son *Poly*,
*Porta*, *Bend*, *Tune* y *Mono*). Sirve, por ejemplo, para llevar un arpegio de preset en preset, o para que *Randomise* cambie
todo menos los osciladores. Un tiempo se bloquea junto con su *Sync*, y una envolvente de volumen, junto con *Link*, porque de
ellos depende qué se oye.

Lo bloqueado lleva un candado y se puede seguir moviendo, también con el botón **P** de su módulo; esos cambios no encienden el
asterisco. El candado de la barra superior muestra la lista y lo libera, de a uno o todo junto. *Undo* y *A/B* no hacen caso:
devuelven exactamente lo que había. Los candados se guardan con la canción, no con el preset.

### La carpeta

Los presets propios son archivos corrientes, que se pueden copiar, ordenar en carpetas y compartir. Cada subcarpeta y cada
archivo `.miguelobank` es un banco.

| Sistema | Carpeta |
| --- | --- |
| Windows | `Documentos\Miguelo Synth\Presets` |
| macOS | `~/Library/Application Support/Miguelo Synth/Presets` |
| Linux | `~/.local/share/Miguelo Synth/Presets` |

Las estrellas están en el archivo `favourites.json`, al lado de esta carpeta: si se lleva solo *Presets* a otra computadora,
quedan atrás. Un preset conserva la suya al mover su archivo o cambiarle el nombre, mientras no haya otro propio que se llame
igual.

## MIDI

**MIDI Learn**: se pulsa el botón, se toca un control en la pantalla y se mueve uno del teclado MIDI (o al revés). La
asignación vale para todos los proyectos y se guarda para siempre, en `midi-map.json`, al lado de la carpeta de presets. Con el
clic derecho se aprende o se olvida un control suelto.

Funciones fijas: nota, velocidad, *aftertouch*, rueda de afinación, CC 1 (rueda de modulación), CC 11 (expresión), CC 64
(pedal de sostenido) y cambio de programa, que elige entre 128 presets del banco actual: los primeros o, si el que suena está más
allá, los de su tramo (del 129 al 256…). Con la versión VST3 es el programa de música el que decide si traduce esos mensajes. Su
propia lista de programas muestra también los del banco actual y cambia con él; con las versiones AU y LV2, que solo se leen una
vez, muestra siempre los de fábrica. Lo que se automatiza después de un cambio de programa vale para el sonido nuevo; lo que cae
justo en el mismo momento, todavía para el anterior. Mientras se toca, también lo que llega en las primeras centésimas de
segundo, hasta que el sonido nuevo termina de cargarse.

La asignación de fábrica:

| CC | Control | CC | Control |
| --- | --- | --- | --- |
| 5 | Portamento | 7, 8, 9 | Main, Mix A, Mix B |
| 10, 12–14 | Osc A1: Volume, Detune, Stereo, Pan | 15–19 | Osc A2: Volume, Phase, Detune, Stereo, Pan |
| 20–24 | Osc B1: como A2 | 25–29 | Osc B2: como A2 |
| 67, 68 | Drive de los filtros A y B | 69, 70 | Reso de los filtros A y B |
| 72, 73 | Cutoff de los filtros A y B | 74, 71, 75 | Filter Ctrl: Cutoff, Reso, Keytrack |
| 76–79 | Amp Env A: A, D, S, R | 80–83 | Amp Env B: A, D, S, R |
| 84–86 | LFO 1: Rate, Gain, Offset | 87–89 | LFO 2: Rate, Gain, Offset |
| 93, 94 | Distortion: Amount, Dry/Wet | 96, 97, 114–118, 95 | Phaser: Center, Spread, L/R Offset, Width, LFO Rate, LFO Gain, Feedback, Dry/Wet |
| 65, 66 | Chorus: Delay, Dry/Wet | 119 | EQ: Bass |
| 102–105, 91 | Reverb: Predelay, Damp, Size, Width, Dry/Wet | 106–113, 92 | Delay: L, R, Low Cut, High Cut, Smear, Spread, Feedback, Width, Dry/Wet |
| 124, 125, 127 | Compressor: Threshold, Attack, Release | | |

## Calidad y consumo

*Menu → Quality* elige el sobremuestreo de osciladores y filtros: *Eco* (1×), *Standard* (2×) o *Ultra* (4×). *Standard* basta
casi siempre; *Ultra* tiene sentido al exportar sonidos muy saturados, y por eso se enciende solo mientras el programa de
música exporta (*Ultra when exporting*, en el mismo menú). Algunos no avisan que están exportando: ahí hay que elegir *Ultra*
a mano. Las canciones hechas con la versión 1.0 lo traen apagado, para sonar como sonaban: se enciende en cada Miguelo Synth de
la canción.

Lo que más consume son las voces: 4 osciladores × 8 voces × 16 notas son 512. Lo apagado no gasta: osciladores en *Off*,
efectos sin luz, notas terminadas.

## Miguelo

Miguelo reacciona a lo que oye, no a botones sueltos: volumen, graves, brillo, velocidad de las notas, acordes, distorsión,
reverb, las dos ruedas (la de afinación lo dobla)… Algunas de sus caras:

![Las caras de Miguelo](imagenes/caras.png)

| Cara | Cuándo |
| --- | --- |
| Canta, y sus labios siguen el volumen y el brillo | Cualquier melodía |
| Cara de bajo | Mucho grave |
| Soprano | Notas muy agudas |
| Eufórico, con estrellas en los ojos | Acordes grandes |
| Furioso | Mucha distorsión, si el sonido no es muy oscuro |
| Mareado | Notas rapidísimas |
| Soñador | Pads largos con reverb |
| Con gafas de sol | Rueda de modulación, o un buen rato de groove |
| Sudando | Suenan casi todas las notas que permite *Poly* |
| Asustado | La salida satura: conviene bajar *Main* |
| Aburrido, bostezando, dormido | Nadie toca |

Se puede hacer clic en él. No conviene abusar.
