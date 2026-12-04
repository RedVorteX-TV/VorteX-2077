# CyberpunkArmada

Port para **Linux ARM64 (ArmadaOS en la AYN Odin 3)** de [CyPort-Android](https://github.com/K1rAQu/CyPort-Android), de K1rAQu: ejecuta la versión de **macOS (Apple Silicon) de Cyberpunk 2077** de forma nativa en ARM64, sin emular la CPU.

*English summary below.*

## Qué es

CyPort-Android carga el ejecutable ARM64 de macOS del juego y le da lo que necesita: llamadas al sistema de Darwin, runtime de Objective-C, los frameworks de Apple que usa el juego y una traducción de Metal a Vulkan. Este port reutiliza ese runtime **sin cambios de fondo** y sustituye solo la parte de Android:

| Android (original) | ArmadaOS (este port) |
|---|---|
| Launcher en Kotlin + JNI | Frontend en C++ con SDL2 (`linux/frontend`) |
| `ANativeWindow` + `VK_KHR_android_surface` | Ventana SDL2 + superficie Wayland/X11 (`linux/platform/linux_surface.cpp`) |
| AAudio | AAudio sobre SDL2 audio/PipeWire (`linux/platform/aaudio_sdl.cpp`) |
| Driver Vulkan de Qualcomm o Turnip cargado a mano | El Vulkan del sistema (Mesa Turnip) |
| bionic + libc++ del NDK | glibc + libc++ de LLVM (enlazada estática) |

## Requisitos

- ArmadaOS (u otra distro Linux ARM64) con **glibc 2.38 o superior** y Vulkan (Mesa Turnip).
- **Cyberpunk 2077 para macOS, versión 2.5 (GOG)**, con Phantom Liberty si se quiere. Hay que aportar la carpeta del juego instalada, la que contiene `Cyberpunk2077.app`.

## Uso

1. Copia `CyberpunkArmada-aarch64.AppImage` a la Odin y dale permisos: `chmod +x CyberpunkArmada-aarch64.AppImage`.
2. Pon el juego en `~/Games/Cyberpunk2077` (la carpeta que contiene `Cyberpunk2077.app`), o en otra ruta y cámbiala en la configuración.
3. Ejecuta la AppImage. La primera vez crea `~/.config/cyberpunk-armada/config.ini`, donde se ajusta todo (carpeta del juego, resolución, escalado, límite de FPS, LSFG…).
4. Para el modo juego de Steam: añade la AppImage como juego que no es de Steam.

El primer arranque compila muchos shaders y tarda bastante; los siguientes usan la caché (`~/.local/share/cyberpunk-armada/shader_cache`). Los logs quedan en `~/.local/share/cyberpunk-armada/logs/`.

**Controles:** mando de la Odin (se ve como un mando de Apple con perfil extendido), teclado y ratón. **Select + Start durante 1,5 s** cierra el juego guardando la caché de shaders.

### Opciones de línea de comandos

```
--game DIR          carpeta que contiene Cyberpunk2077.app
--resolution WxH    resolución que ve el juego (p. ej. 1280x720; se escala a la pantalla)
--upscaler MODO     bilinear | fsr | sgsr
--fps-limit N       0 = sin límite
--frame-gen N       0 | 2 | 3 (LSFG; necesita --lsfg-dll)
--lsfg-dll FICHERO  tu propio Lossless.dll de Lossless Scaling
--ram-mb N          memoria que el juego cree que tiene la máquina
--compile-shaders   compila los pipelines grabados y sale
--windowed          en ventana
--debug-log         log detallado
```

## Compilar

Compilación cruzada desde Ubuntu 24.04 x86-64 (paquetes arm64 por multiarch: `libc6-dev`, `libc++-18-dev`, `libc++abi-18-dev`, `libunwind-18-dev`, `libsdl2-2.0-0`, `libvulkan-dev`; más `clang`, `lld-18`, `cmake`, `ninja-build`, `squashfs-tools`):

```
cmake -S linux -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=$PWD/linux/cmake/aarch64-linux-gnu-clang.cmake
ninja -C build
RUNTIME=/ruta/runtime-aarch64 linux/packaging/make_appimage.sh
```

En la propia Odin (nativo) basta con quitar el `CMAKE_TOOLCHAIN_FILE` (clang, lld, libc++ estática, SDL2 y cabeceras de Vulkan). Las pruebas del runtime original (cargador Mach-O, capa Darwin, Objective-C) se lanzan con `linux/tests/run_tests_qemu.sh`; en la Odin corren de forma nativa.

## Estado

Experimental. El runtime de CyPort solo se ha probado en Android con un Snapdragon 8s Gen 4. Este port compila, pasa las pruebas del runtime con glibc y llega a crear la ventana, Vulkan, la swapchain y la capa Metal. **Todavía no se ha probado con el juego en la Odin.**

## Licencias

El código de CyPort-Android es MIT (© K1rAQu); el motor LSFG incluido es GPL-3.0. Consulta `LICENSE` y `THIRD_PARTY_NOTICES.md`. Proyecto no oficial, sin relación con CD PROJEKT RED. No incluye archivos del juego.

---

## English summary

Linux ARM64 (ArmadaOS / AYN Odin 3) port of CyPort-Android: runs the macOS Apple-silicon build of Cyberpunk 2077 (v2.5, GOG) natively. The CyPort runtime is reused as is; the Android launcher, window, audio and driver loading are replaced by an SDL2 frontend, an SDL2 Vulkan surface (Wayland/X11), AAudio on SDL2 audio and the system's Mesa Turnip. Needs glibc ≥ 2.38. Settings live in `~/.config/cyberpunk-armada/config.ini`. Experimental and not yet tested with the game on the device.
