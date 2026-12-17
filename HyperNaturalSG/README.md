# HyperNATURAL Sound Generator

Sampler bare metal para la Raspberry Pi Zero 2 W. El firmware espera un archivo
`KIT.HNK` con las pistas NXAC originales en la raíz del USB. Las antiguas carpetas
WAV dejaron de ser la entrada. La Teensy mantiene el protocolo de cuatro bytes.

## Primera prueba

1. Copia **uno** de los tres archivos de `build/` en la raíz de un USB FAT32 y
   nombra la copia `KIT.HNK`. Empieza por `PEARL.HNK` para probar el audio.
   Después prueba `GOSPEL20.HNK` y por último el kit con ambiente `KIT.HNK`.
   El FatFs incluido tiene exFAT desactivado.
2. Conecta el USB a la Pi antes del arranque. Usa `sounddev=sndi2s` con el DAC
   de la protoboard, o `sounddev=sndpwm` para PWM. Esas son las dos salidas
   habilitadas. Carga `build/kernel8.img` con el bootloader habitual.
3. Abre `make monitor` desde la raíz. Espera el catálogo. Durante la carga y el
   ensayo de arranque se ignoran los disparos. El log indica el tamaño del kit,
   la RAM libre y el avance de lectura cada 64 MiB. Si no cabe, el arranque se
   detiene antes de reservar el banco. Quedan 12 MiB de margen mínimo.
4. Envía `list`, luego varias veces `note 36 100`. En Gospel prueba
   `note 38 93`, `note 46 110` seguido de `note 42 105` y `note 51 120`.
   Ejecuta un patrón denso y vuelve a enviar `list`. Conserva las líneas
   `HNSG` y `NXAC` de antes y después para evaluar la prueba.

| Archivo | Notas | Variantes | Pistas NXAC | Kit en MiB | PCM16 físico en MiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| [PEARL.HNK](kits/pearl.json) | 1 | 47 | 141 | 9.00 | 32.16 |
| [KIT.HNK](kits/gospel.json) | 13 | 724 | 2,071 | 377.59 | 968.28 |
| [GOSPEL20.HNK](kits/gospel20.json) | 20 | 1,091 | 1,570 | 289.39 | 716.25 |

El banco completo ADAP1069 mide 1,602.08 MiB. Las dos selecciones representan
decisiones de instrumentación propias. Ambas conservan todas las capas y variantes
de sus articulaciones. La de 13 usa CL, OH y RM cuando existen. La de 20 omite
RM, limita los cinco toms a CL y añade platillos. Algunos toms cambian de nota.
Los pesos de mezcla y el grupo de cierre del hi-hat están en los JSON.
El cálculo PCM16 cuenta cada pista física una vez antes de cualquier empalme.

## Preparación y verificación local

Desde la raíz del repositorio, con Python 3.9+, C y C++14, la instalación local
de Sound Data y el proyecto de análisis disponibles, ejecuta lo siguiente.

```sh
make sampler
make test
make -C HyperNaturalSG kits
make -C HyperNaturalSG verify
make -C HyperNaturalSG demo
```

El compilador busca el análisis en
`~/Documents/ChatGPT/Domotica en casa/Analisis_Pearl_Masterworks`.
Permite cambiarlo con `HN_ANALYSIS` o `--analysis`. Importa `samples/stacks.py`,
`samples/xpak.py` y `app/motor.py`. Para elegir otro directorio de bancos usa
`--source` en `tools/kit.py` y `tests/reference.py`. El firmware y `make test`
se compilan de manera independiente de esas dependencias. Los kits y demos son
artefactos locales ignorados por Git. El comando `kits` regenera los tres.

```sh
cd HyperNaturalSG
python3 -B tools/kit.py kits/gospel.json
python3 -B tools/kit.py kits/gospel.json build/KIT.HNK --budget 380
make build/probe
./build/probe build/KIT.HNK build/Gospel.wav
```

Sin destino se imprime el costo incremental por nota. El límite de preparación
por defecto es 380 MiB. Se pueden combinar bancos con el campo `bank` por nota.
Cada fila elige una tabla mediante `piece` y `art`. Para una nota se admiten
`gain` (0–127), `curve` ([mínimo, máximo, forma]), `p` (0–1), `choke` (0 desactiva),
`mix` ([CL, OH, RM], cero omite la pista) y `dual_close` (centrar el par CL).
El kit admite `seed` (0 por defecto), `workers` (1 o 3) y `benchmark` (booleano).
La Teensy conserva la reasignación 39 a 35 en patrones. La consola usa la nota literal.

La prueba `verify` compara por nota cada velocidad ascendente, 128 repeticiones
de 93 y cada velocidad descendente. Comprueba la capa, el slot y la ganancia
float32. Después compara cada frame decodificado de cada perspectiva, con sus
empalmes, contra `nxac.c` en modo `render` y `Bank.segments`. En el Mac coincidieron
382, 4,966 y 7,640 selecciones y 69, 167 y 185 empalmes de pista respectivamente,
en el orden de la tabla. Los dos kits Gospel se solapan. La comparación termina
antes de la mezcla. La identidad frente al audio interno de AD2 sigue abierta.

Las demos `build/Gospel.wav` y `build/Gospel20.wav` usan los mismos 71 eventos
y el mismo motor C++ que el firmware. La prueba del ordenador usa hilos del sistema
operativo. El rendimiento de la placa se mide por separado.

## Cómo interpretar las mediciones de la Pi

El arranque compara uno y tres núcleos de audio con 1, 4, 8, 12, 16, 24, 32, 48
y 64 golpes simultáneos. Por cada nivel genera 1,024 bloques de 64 frames,
repone las voces terminadas e ignora los grupos de cierre y el mute para sostener
la carga. El ensayo usa las muestras del kit en RAM, sin DAC. Después restablece
el selector y arranca el audio. La frecuencia de la CPU permanece intacta.

Cada fila `NXAC` muestra núcleos, golpes solicitados, mínimo de voces activas,
media de pistas, tiempo medio, percentil 99 y máximo en microsegundos, y bloques
que excedieron **1,451 µs**. Ese tiempo corresponde a 64 frames a 44,100 Hz.
Incluye disparos, decodificación, sincronización y mezcla. La latencia desde
la tecla hasta el DAC requiere una medición física independiente.

Las líneas `HNSG` incluyen contadores acumulados desde el arranque real del audio.
Usa el cambio entre dos lecturas para aislar el patrón.

| Campo | Interpretación |
| --- | --- |
| `hits`, `peak_voices`, `peak_tracks` | Disparos aceptados y máximos simultáneos |
| `blocks`, `max_us`, `late` | Bloques producidos, peor tiempo y excesos de presupuesto |
| `empty`, `short` | Silencios por cola vacía y escrituras parciales de Circle |
| `drops`, `stolen` | Comandos descartados por cola llena y voces reasignadas |
| `clips` | Valores individuales L/R que superaron el rango de salida |

Busca primero que `empty`, `short` y `drops` se mantengan en cero durante la
reproducción. Un pico aislado de `late` puede quedar absorbido por la cola.
Evalúa también los golpes perdidos por reasignación y el nivel de salida.

## Arquitectura

- [HNK1](src/Kit.cpp) empaqueta cabecera little-endian, CRC32, escalas float32,
  archivos NXAC originales con longitud, rutas de nota, capas y variantes.
  Cada pista referencia ataque, corte, donante y entrada. Todas las posiciones
  de audio están en frames. Se valida cada rango antes de registrar la UART.
- [NXAC](src/Nxac.cpp) lee B2 y B3, ambas disposiciones de tabla, mono y dos
  componentes, modos 0 a 9 y M±S. Solo decodifica subbloques de 64 frames
  independientes. Mantiene uno por voz y perspectiva para continuar un empalme
  no alineado. El USB queda desmontado antes del primer golpe.
- [Sampler](src/Sampler.cpp) selecciona una toma por golpe mediante las tablas
  V2 precalculadas, umbrales enteros y alternancia seudoaleatoria con memoria
  por capa. Cada fila mantiene su propio estado. Si se duplican articulaciones
  en dos notas, la alternancia de ambas es independiente. Las perspectivas
  comparten tiempo de inicio y terminan de forma independiente. Los cierres
  y la reasignación de la voz más antigua usan una rampa de 64 frames.
- [RenderTeam](src/RenderTeam.h) reparte las 64 voces posibles entre carriles
  con acumuladores independientes. El núcleo 1 coordina y suma el resultado.
  Los núcleos 2 y 3 esperan eventos cuando están libres. El núcleo 0 atiende
  UART y DMA con dos colas de un productor y un consumidor. La IRQ de audio
  escribe PCM16 ya preparado, sin esperar a los demás núcleos.

Quedan fuera el procesamiento de presets de AD2, la afinación, la selección
continua por pedal y la reproducción de los mapas completos de fábrica. La
mezcla inicial centra los pares cercanos de bombo y tarola y suma OH/RM en
estéreo. Los grupos de cierre, los pesos y la política de voces son propios.

## Compilación

Ejecuta `make sampler` desde la raíz o `make` desde esta carpeta. El Makefile
compila las bibliotecas necesarias y ejecuta [firmware.mk](firmware.mk) desde
`build/`. La imagen para el bootloader web es `build/kernel8.img`.
Para reconstruir solo esta parte ejecuta `make -C HyperNaturalSG clean` y
`make sampler` desde la raíz.

La compilación nativa usa el compilador `aarch64-none-elf-g++` del PATH y
comparte [HNProtocol.h](../shared/include/HNProtocol.h) con la Teensy.
Consulta los [requisitos de instalación](../README.MD#compilar-desde-la-raíz).

## Circle incluido en el repositorio

La copia en [third_party/circle](third_party/circle/) procede de
[Circle aa17b99a](https://github.com/rsta2/circle/tree/aa17b99a527274571842663d70d546f7ec30b4b8)
(`Step49-1-gaa17b99a`). Conserva su [licencia](third_party/circle/LICENSE),
los ejemplos y los tres cambios locales de MasterRythm.

| Archivo | Ajuste |
| --- | --- |
| [Rules.mk](third_party/circle/Rules.mk) | `AARCH=64`, `RASPPI=3`, `PREFIX64=aarch64-none-elf-` |
| [sysconfig.h](third_party/circle/include/circle/sysconfig.h) | `ARM_ALLOW_MULTI_CORE` habilitado |
| [42-soundinput/kernel.cpp](third_party/circle/sample/42-soundinput/kernel.cpp) | UART a 9600 baudios para ese ejemplo |

Las bibliotecas se generan en los directorios de Circle y Git ignora los
resultados. Al cambiar de compilador o arquitectura conviene limpiar antes de
recompilar. Los complementos opcionales LVGL y hostap figuraban como submódulos
sin descargar en la copia original. El sampler se compila con el contenido incluido.

Para ver Circle en el explorador de VS Code, desactiva su entrada en
`files.exclude` dentro de [.vscode/settings.json](../.vscode/settings.json).
