# MasterRythm 990

Caja de ritmos para el Trío Embajadores. La Teensy 4.1 secuencia los patrones MIDI
y la Raspberry Pi Zero 2 W reproduce los samples de HyperNATURAL.

## Compilar desde la raíz

Abre esta carpeta en VS Code. PlatformIO detecta [platformio.ini](platformio.ini)
y usa las fuentes de [ABRSecuencer](ABRSecuencer/src). Puedes seguir usando
los botones Build, Upload y Serial Monitor.

Para compilar en macOS o Linux necesitas GNU Make, un compilador C++ para las
pruebas, PlatformIO y el compilador de Arm para bare metal AArch64. En macOS,
las herramientas de línea de comandos de Xcode proporcionan Make y C++.
La versión del compilador probada para el sampler es Arm GNU Toolchain 13.2.Rel1.
Instala la distribución para tu ordenador que termina en `aarch64-none-elf`
y añade su directorio `bin` al PATH.

```sh
aarch64-none-elf-g++ --version
make all
make test
```

El Makefile busca `pio` en el PATH y después en `~/.platformio/penv/bin/pio`.
Puedes especificar otra ruta con `make teensy PIO=/ruta/a/pio`. PlatformIO
descarga las dependencias de la Teensy en la primera compilación. El código
de Circle y la configuración del sampler viajan con el repositorio.

| Comando | Resultado |
| --- | --- |
| `make` o `make all` | Compila ambos firmwares |
| `make teensy` | Genera `.pio/build/teensy41/firmware.hex` |
| `make upload` | Compila y carga la Teensy por USB |
| `make monitor` | Abre el monitor USB con eco y fin de línea LF |
| `make sampler` | Compila las dependencias y genera `HyperNaturalSG/build/kernel8.img` |
| `make circle` | Compila solo las siete bibliotecas que usa el sampler |
| `make test` | Prueba protocolo, NXAC, selección, voces y concurrencia sin bancos externos |
| `make -C HyperNaturalSG kits` | Prepara los kits locales a partir de los bancos instalados |
| `make -C HyperNaturalSG verify` | Compara los tres kits con el motor de referencia |
| `make -C HyperNaturalSG demo` | Mide el motor en el ordenador y genera dos demos WAV |
| `make clean` | Limpia las compilaciones de ambas placas, las bibliotecas de Circle y la prueba |

## Prueba en la protoboard

1. Prepara [un kit NXAC](HyperNaturalSG/README.md) y copia el elegido como
   `KIT.HNK` en la raíz de la memoria FAT32 conectada a la Raspberry.
2. Con el secuenciador parado, carga `HyperNaturalSG/build/kernel8.img` desde el
   bootloader web de la Raspberry.
3. Si la Teensy ya entiende `list`, conserva su firmware. Para instalarlo por
   primera vez cierra el monitor y ejecuta `make upload`.
4. Ejecuta `make monitor`. La Teensy espera a que se abra el puerto USB al arrancar.
5. Envía `list` y pulsa Enter. Si el catálogo incluye la nota 36, prueba `note 36 100`.

## Archivos del proyecto

- [ABRSecuencer](ABRSecuencer/) contiene el secuenciador, la interfaz y los controles.
- [HyperNaturalSG](HyperNaturalSG/README.md) contiene el sampler, sus reglas de compilación y Circle.
- [shared](shared/) contiene la definición común del protocolo y sus pruebas.
- [hardware](hardware/) contiene el esquema de Fritzing.
- [docs](docs/) reúne el [protocolo serial](docs/Protocolo-HyperNATURAL.md) y el mapeo MIDI provisional.
