# Presets de Sylenth1 en Miguelo Synth

[English version](sylenth1.en.md)

Miguelo Synth lee los presets (`.fxp`) y los bancos (`.fxb`) de LennarDigital Sylenth1 y los convierte en presets propios.

## Importar

1. Arrastrar a la ventana los archivos o la carpeta que los contiene, o usar *Import…* en el explorador de presets. En
   Linux, la mayoría de los programas de música no pasa los archivos a la ventana de un plugin: ahí solo sirve *Import…*.
2. Un `.fxb` se convierte en un banco con el mismo nombre; un `.fxp`, en un preset propio. De una carpeta se importa todo,
   también lo de sus subcarpetas: los `.fxp` de cada una forman un banco.
3. Quedan guardados en la [carpeta de presets](manual.md#presets-y-bancos) y ya no dependen del archivo original. Volver a
   importar lo mismo no crea copias.

La categoría se deduce del nombre (`BS` → *Bass*, `LD` → *Lead*, `PL` → *Pluck*…). Las plazas vacías de los bancos se saltan.

**De dónde sacar los archivos.** Desde Sylenth1, en su menú: guardar el preset o el banco. Los bancos que se compran o se
descargan suelen venir ya como `.fxb` o `.fxp`. Se leen los formatos de las versiones 2 y 3. Si un archivo es de una versión más
nueva que solo agrega valores al final de cada preset, se importa lo demás y el comentario del preset lo avisa. Si cambió algo
más, la ventana dice que no conoce esa versión.

## Qué se traduce

Casi todo lo que contiene el archivo: los cuatro osciladores, los dos filtros y el control común, las envolventes, los dos LFO,
la matriz de modulación, el arpegiador con sus 16 pasos, los siete efectos, el mezclador, la polifonía, el portamento, el
recorrido de la rueda de afinación y la posición de la rueda de modulación.

El archivo tiene un solo interruptor *Sync* para LFO, arpegiador, phaser y delay. Aquí cada uno tiene el suyo: al importar,
todos toman el valor del preset, salvo un LFO en modo *Free*, que queda sin sincronizar.

Tres fórmulas para leer los archivos, la del corte y las de los dos filtros del delay, son las de
[AudioVSTToolbox](https://github.com/perivar/AudioVSTToolbox), de Per Ivar Nerseth.

## Después de importar

Un preset importado es un punto de partida: conviene escucharlo y retocarlo si hace falta.

## Conviene saber

- **El destino *DistAmnt*** queda en *None* al importar. Para modular la distorsión se elige *Distort Amount*.
- **Main Volume** es un *fader*: a la mitad baja 12 dB. Al importar se convierte la posición y se bajan 10 dB, para que los
  presets fuertes no saturen la salida.
- **LFO.** Su velocidad modulada llega hasta 700 Hz.
- **Polyphony** va de 1 a 16 notas; un preset con 0 suena aquí con 1.
- **Valores libres y sincronizados** se recuerdan por separado al encender y apagar *Sync*.

## Derechos

Miguelo Synth no contiene código, presets ni gráficos de Sylenth1, y no tiene relación con LennarDigital. Se pueden importar los
presets que uno posee, para usarlos; sus autores conservan los derechos. Un banco comercial convertido no se puede repartir ni
vender, igual que el original.
