# HyperNATURAL Sound Generator

Sampler bare metal en Raspberry Pi Zero 2 W. Lee los WAV desde el almacenamiento
USB, los carga en RAM y recibe las notas y ganancias desde la Teensy por UART.
Para usar el DAC I2S, la opción de arranque de Circle es `sounddev=sndi2s`.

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
