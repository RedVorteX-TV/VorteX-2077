<p align="center"><img src="linux/packaging/vortex-2077.png" width="128" alt="VorteX 2077"></p>

<h1 align="center">VorteX 2077</h1>

<p align="center"><b>Cyberpunk 2077 (versión macOS) nativo en Linux ARM64 — ArmadaOS en la AYN Odin 3</b><br>
<i>Cyberpunk 2077 (macOS build) running natively on Linux ARM64 — ArmadaOS on the AYN Odin 3</i></p>

<p align="center">
<a href="../../releases/latest">Descargar / Download</a> ·
<a href="#español">Español</a> ·
<a href="#english">English</a> ·
<a href="#créditos--credits">Créditos / Credits</a>
</p>

> Proyecto no oficial, sin relación con CD PROJEKT RED. No incluye ningún archivo del juego: necesitas tu propia copia
> de Cyberpunk 2077 para macOS comprada en GOG. *Unofficial project, not affiliated with CD PROJEKT RED. No game files
> are included: you need your own copy of the macOS version of Cyberpunk 2077 from GOG.*

---

## Español

### Qué es

VorteX 2077 es un fork de [CyPort-Android](https://github.com/K1rAQu/CyPort-Android), de **K1rAQu**, llevado a
**Linux ARM64 (ArmadaOS)**. Ejecuta la versión de **macOS para Apple Silicon** de Cyberpunk 2077 directamente en el
procesador ARM de la consola, **sin emular la CPU**: el ejecutable de Mac ya es ARM64.

El trabajo de fondo es el runtime de CyPort-Android: carga el ejecutable de macOS y le da lo que espera encontrar
(llamadas al sistema de Darwin, Objective-C, los frameworks de Apple que usa el juego y una traducción de Metal a
Vulkan). VorteX 2077 reutiliza ese runtime **tal cual** y sustituye la parte de Android:

| CyPort-Android | VorteX 2077 (ArmadaOS) |
|---|---|
| App Android (Kotlin + JNI) | Programa Linux con SDL2 (`linux/frontend`) |
| Superficie de Android (`ANativeWindow`) | Ventana SDL2 sobre Wayland / X11 / gamescope |
| AAudio | AAudio sobre SDL2 (PipeWire / PulseAudio) |
| Driver de Qualcomm o Turnip cargado a mano | Vulkan del sistema (Mesa Turnip) |
| bionic + libc++ del NDK | glibc + libc++ de LLVM (estática) |

Se mantiene **al día automáticamente**: cada día una tarea de GitHub trae los cambios de CyPort-Android, compila,
pasa las pruebas del runtime y, si todo va bien, publica una release nueva.

### Estado

**Funciona en la AYN Odin 3 con ArmadaOS** (4 de diciembre de 2026): el juego arranca y se juega con imagen, sonido y
mando. Sigue siendo un proyecto joven, igual que CyPort-Android, así que puede haber fallos en partes del juego que
aún no se han probado.

### Requisitos

- **ArmadaOS** (u otra distro Linux ARM64) con **glibc 2.38 o superior** y Vulkan (Mesa Turnip).
- **Cyberpunk 2077 para macOS, versión 2.5, de GOG.** Phantom Liberty y los parches de idioma son opcionales.
- Unos **82 GB** para el juego (con Phantom Liberty y el castellano) y, para prepararlo, un PC con Windows o Linux.

### Instalación

**1. Descarga el juego de GOG (versión Mac).** En gog.com → tu biblioteca → Cyberpunk 2077, cambia el sistema a
**Mac** y descarga los instaladores sin conexión en una misma carpeta:
- el juego: `cyberpunk_2077_..._macOS_....pkg` y **todos** los `GameData_*`;
- opcional: `dlc_cyberpunk_2077__phantom_liberty_..._macOS_....pkg`;
- opcional: los parches de idioma (`..._spanish_language_patch_..._macOS_....pkg`, etc.).

**2. Extrae el juego.**
- **Windows:** descarga `VorteX2077-Extractor.zip` de las [releases](../../releases/latest), descomprímelo y haz doble
  clic en `EXTRAER-CYBERPUNK.bat`. Te pregunta dónde está la descarga y dónde quieres el juego, comprueba que la
  descarga esté completa y que haya espacio, y si no tienes Python usa una copia portátil (no instala nada).
- **Linux** (también en la propia consola):
  `python3 gog_mac_extract.py install "<carpeta de la descarga>" "<destino>/Cyberpunk2077"`

Sale una carpeta `Cyberpunk2077` con `Cyberpunk2077.app`, `archive`, `engine` y `r6` dentro.

**3. Pásalo a la consola.** Copia la carpeta `Cyberpunk2077` (memoria interna o microSD; ext4 funciona) y
`VorteX2077-aarch64.AppImage`. Dale permisos de ejecución: `chmod +x VorteX2077-aarch64.AppImage`.

**4. Primer arranque.** Abre la AppImage. Busca el juego sola en tu carpeta personal, en `~/Games` y en las tarjetas
microSD y discos USB; si no lo encuentra, te pide la carpeta con una ventana (elige la que contiene
`Cyberpunk2077.app`; **no uses `/tmp`**). La ruta se guarda en `~/.config/vortex-2077/config.ini` para las siguientes
veces. La primera partida compila muchos shaders y tarda bastante; luego se usa la caché.

**5. Modo juego de Steam:** añade la AppImage como juego que no es de Steam.

**Actualizaciones:** al abrirse, la AppImage mira si hay una versión nueva en GitHub. Si la hay, te pregunta; si dices
que sí, se descarga, se comprueba y se pone en el lugar de la actual con el mismo nombre, y se vuelve a abrir ya
actualizada. No tienes que hacer nada más (ni renombrar ni volver a crear el acceso de Steam). Se puede desactivar con
`check_updates = false`.

**Idioma:** en el juego, *Ajustes → Idioma*, elige texto y voces en Español (España).

### Controles

- Mando de la consola (el juego lo ve como un mando de Apple con perfil extendido), teclado y ratón. La pantalla
  táctil funciona como ratón en los menús.
- **Select + Start durante 1,5 s:** salir guardando la caché de shaders.

### Ajustes

Todo está en `~/.config/vortex-2077/config.ini` (se crea comentado la primera vez):

| Clave | Qué hace |
|---|---|
| `game_dir` | Carpeta que contiene `Cyberpunk2077.app` |
| `resolution` | Resolución que ve el juego (`auto` o p. ej. `1280x720`; se escala a la pantalla) |
| `upscaler` | Escalado final: `bilinear`, `fsr` o `sgsr` |
| `fps_limit` | Límite de FPS (`0` = sin límite) |
| `ram_mb` | Memoria que el juego cree que hay; bájala si el sistema cierra el juego |
| `shader_warmup` | Compila los shaders conocidos antes de jugar (menos tirones) |
| `lsfg_dll`, `frame_gen` | Generación de fotogramas LSFG con **tu propio** `Lossless.dll` de Lossless Scaling |
| `tu_debug` | Opciones avanzadas de Mesa Turnip |
| `check_updates` | Buscar versiones nuevas al abrir (`true` / `false`) |

Línea de comandos: `--game`, `--resolution`, `--upscaler`, `--fps-limit`, `--frame-gen`, `--lsfg-dll`, `--ram-mb`,
`--windowed`, `--compile-shaders`, `--debug-log`, `--no-update-check`, `--version`. Logs en `~/.local/share/vortex-2077/logs/`.

### Contador de FPS para grabar (plugin de Decky)

`VorteX-FPS.zip` (en las releases) es un plugin de Decky que cambia el overlay de rendimiento de Steam por un contador
de FPS grande, con tamaño, posición y fondo ajustables, para que se lea bien en las grabaciones. Sirve para cualquier
juego. Instálalo en Decky → Ajustes → Desarrollador → *Instalar plugin desde ZIP*, actívalo en su panel y pon el
overlay de rendimiento de Steam en el nivel 1 o superior.

### Compilar

Desde Ubuntu 24.04 ARM64 (o en cruzado desde x86-64, ver `linux/cmake/aarch64-linux-gnu-clang.cmake`):

```
sudo apt install clang lld cmake ninja-build libc++-18-dev libc++abi-18-dev libunwind-18-dev libsdl2-dev libvulkan-dev squashfs-tools
cmake -S linux -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
linux/tests/run_tests_qemu.sh            # pruebas del runtime (nativas en ARM64)
RUNTIME=runtime-aarch64 linux/packaging/make_appimage.sh
```

Detalles técnicos y lo que conviene vigilar en la consola: [`linux/NOTES-ODIN.md`](linux/NOTES-ODIN.md).

---

## English

**VorteX 2077** is a fork of [CyPort-Android](https://github.com/K1rAQu/CyPort-Android) by **K1rAQu**, ported to
**Linux ARM64 (ArmadaOS on the AYN Odin 3)**. It runs the **macOS Apple-silicon build** of Cyberpunk 2077 natively on
ARM64, without CPU emulation. CyPort-Android's runtime (Mach-O loader, Darwin/Objective-C/Apple frameworks, Metal →
Vulkan) is used as is; the Android launcher, window, audio and driver loading are replaced by an SDL2 frontend, an SDL2
Vulkan surface (Wayland/X11/gamescope), AAudio on SDL2 and the system's Mesa Turnip. A daily GitHub workflow merges
CyPort-Android, builds, runs the runtime tests and publishes a release.

**Status:** runs and plays on the AYN Odin 3 with ArmadaOS (picture, sound, gamepad); still a young project.
**Needs:** Linux ARM64 with glibc ≥ 2.38 and Vulkan; Cyberpunk 2077 **macOS v2.5 from GOG** (your own copy).

1. Download the macOS offline installers from GOG (game `.pkg` + all `GameData_*`, optionally Phantom Liberty and
   language patches) into one folder.
2. Extract: on Windows run `EXTRAER-CYBERPUNK.bat` from `VorteX2077-Extractor.zip`; on Linux
   `python3 gog_mac_extract.py install <download dir> <dest>/Cyberpunk2077`.
3. Copy the `Cyberpunk2077` folder and `VorteX2077-aarch64.AppImage` to the device, `chmod +x` the AppImage and run
   it. It finds the game in your home folder, `~/Games`, SD cards or USB drives, or asks for the folder with a dialog
   and remembers it.

Controls: device gamepad, keyboard, mouse; hold Select + Start for 1.5 s to quit. The AppImage checks GitHub for a
newer release at start and, if you accept, replaces itself in place and restarts (`check_updates = false` to turn it
off).

---

## Créditos / Credits

- **[K1rAQu](https://github.com/K1rAQu)** — autor de **[CyPort-Android](https://github.com/K1rAQu/CyPort-Android)**
  (MIT), el runtime sobre el que se construye todo: cargador Mach-O, capa Darwin, runtime de Objective-C, frameworks
  de Apple, traducción de Metal a Vulkan y los arreglos para el juego. *Author of CyPort-Android, the runtime this
  project is built on.*
- **[Thijs Mussig — CyPort](https://github.com/Thijs2004/CyPort)** (MIT) — el proyecto original para iOS que
  CyPort-Android usa como referencia técnica.
- **[RedVorteX-TV](https://github.com/RedVorteX-TV)** — port a ArmadaOS, pruebas en la AYN Odin 3 y mantenimiento.
  *ArmadaOS port, on-device testing and maintenance.*
- **Claude (Anthropic)** — colaborador: capa de plataforma Linux (ventana SDL2, superficie Vulkan, AAudio sobre SDL2),
  adaptación a glibc, programa de arranque, empaquetado AppImage, herramientas de extracción de GOG y la actualización
  automática. *Collaborator: Linux platform layer, glibc port, frontend, packaging, GOG extraction tools and the
  automatic update workflow.*
- **Componentes de terceros / Third-party components** (detalle y licencias en
  [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)): motor de generación de fotogramas LSFG portado de
  [Bannerlator](https://github.com/The412Banner/bannerlator) (GPL-3.0; créditos a Winlator, lsfg-vk, WinNative y Eden),
  traductor DXBC → SPIR-V de DXVK (zlib), cabeceras SPIR-V de Khronos, AMD FidelityFX FSR 1 (MIT), Qualcomm Snapdragon
  GSR 1 y 2 (BSD-3-Clause), LLVM libc++ / libc++abi / libunwind (Apache-2.0 con excepción LLVM), SDL2 (zlib) y Mesa
  Turnip (MIT, del sistema).
- Los shaders de Lossless Scaling **no se incluyen**: se leen de tu propio `Lossless.dll`.

## Licencia / License

MIT, como CyPort-Android: ver [`LICENSE`](LICENSE). El motor LSFG (`runtime/third_party/lsfg`) es GPL-3.0 y se compila
como una biblioteca aparte. *MIT like CyPort-Android; the LSFG engine is GPL-3.0 and built as a separate library.*

Cyberpunk 2077 es una marca de CD PROJEKT S.A. Este proyecto no está afiliado, respaldado ni patrocinado por
CD PROJEKT RED ni por GOG. *Cyberpunk 2077 is a trademark of CD PROJEKT S.A. This project is not affiliated with,
endorsed or sponsored by CD PROJEKT RED or GOG.*
