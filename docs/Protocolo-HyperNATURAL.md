# HyperNATURAL · Comunicación entre placas

Compila ambos firmwares desde la raíz del repositorio.

```sh
make all
```

Con el secuenciador parado, carga primero `HyperNaturalSG/build/kernel8.img`
desde el bootloader web y después el firmware de la Teensy. El sampler anterior espera
pares de bytes y puede interpretar las nuevas cabeceras como notas fuera de rango.
El bootloader conserva sus 9600 baudios. El sampler y Serial6 usan 115200, 8N1.

## Prueba desde el monitor USB de la Teensy

Ejecuta `make monitor` para que la Teensy salga de la espera de USB. Envía un comando por
línea con LF o CR. Usa una nota que aparezca en el catálogo. Por ejemplo, si está
asignada la 36, prueba la siguiente secuencia con una pausa entre golpes.

```text
list
note 36 100
gain 36 32
note 36 100
gain 36 0
note 36 100
gain 36 127
note 36 100
```

El primer golpe usa la ganancia inicial, el segundo suena más bajo, el tercero queda
en silencio y el cuarto usa la ganancia máxima. El cambio afecta a golpes posteriores.
La ganancia se pierde al reiniciar el sampler. Las notas directas de la consola usan
el número del catálogo. El secuenciador conserva su reasignación de 39 a 35.

## Teensy → Raspberry Pi

Cada comando ocupa cuatro bytes. Los tres últimos llevan el bit alto a cero.
El receptor descarta mensajes dañados y vuelve a empezar al encontrar una cabecera.
La definición común está en [HNProtocol.h](../shared/include/HNProtocol.h).

| Cabecera | Segundo byte | Tercer byte | Acción |
| --- | --- | --- | --- |
| F0 | Nota 0–127 | Velocidad 1–127 | Disparar el sample |
| F1 | Nota 0–127 | Ganancia 0–127 | Fijar ganancia lineal a valor / 127 |
| F2 | 0 | 0 | Solicitar el catálogo |

El cuarto byte vale `(cabecera + nota + valor) & 0x7F`. Por ejemplo, `note 36 100`
genera `F0 24 64 78` en hexadecimal. A 115200 baudios cada comando ocupa unos
347 µs en el cable. Las notas sin instrumento cargado se ignoran. Si la cola del
sampler se llena (63 comandos pendientes), se descartan los nuevos sin bloquear
la interrupción. No hay confirmación individual ni reenvío de golpes.

## Raspberry Pi → Teensy

El sampler anuncia los instrumentos cargados con nota asignada al iniciar el audio,
al recibir `list` y al aplicar cambios de ganancia. El catálogo comparte la UART
con los logs. Si la Teensy arrancó después, usa `list` para recuperarlo.

```text
@HN BEGIN
@HN 36 64 Test Kick
@HN END 1 1355
```

Cada fila contiene la nota, la ganancia y el nombre de la articulación. El final incluye
el número de filas y la suma de sus bytes módulo 65536, con el prefijo y sin CR/LF.
La Teensy conserva el último catálogo válido hasta recibir uno completo. Los nombres
pueden ocupar hasta 49 bytes. El [kit HNK1](../HyperNaturalSG/README.md) define
el mapeo. Las líneas `HNSG` y `NXAC` después del catálogo muestran las métricas
al arrancar y al recibir `list`. La Teensy las reenvía al monitor USB.

## Pruebas del protocolo

Ejecuta `make test` desde la raíz. La prueba usa el compilador C++ del ordenador
y cubre la codificación de comandos, errores de recepción, consola USB y catálogo.
