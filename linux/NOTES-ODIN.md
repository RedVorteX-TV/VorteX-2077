# VorteX 2077 — notas técnicas para seguir el port en la Odin (Claude de ArmadaOS)

Repo `RedVorteX-TV/VorteX-2077`, fork de K1rAQu/CyPort-Android (base 0.1.266). Objetivo: mantener el runtime de upstream casi
intacto para traer sus versiones nuevas con pocos conflictos. `.github/workflows/build.yml` lo hace cada día: fusiona
CyPort-Android, compila en un runner ARM64, pasa las pruebas, empaqueta y publica una release. Si la fusión choca o algo
falla, se para sin publicar. `README.md` se conserva siempre (driver de fusión `ours` en `.gitattributes`).

## Cambios en `runtime/` (pequeños, todos con `#if`)

| Archivo | Cambio | Por qué |
|---|---|---|
| `darwin/darwin_crt.cpp` | `ErrnoSync`: una sola especialización con `noexcept(NE)` deducido | glibc declara las funciones `noexcept` en C++ y con dos especializaciones clang las ve ambiguas |
| `darwin/darwin_crt.cpp` | `darwin_getaddrinfo` / `darwin_freeaddrinfo` con `__GLIBC__` | glibc ordena `ai_addr`/`ai_canonname` al revés que BSD y usa otros valores de `AI_*`/`EAI_*` (bionic usa los de BSD) |
| `darwin/darwin_threads.cpp` | `pthread_attr` compacto con `__GLIBC__` | el `pthread_attr_t` de glibc (64 B) no cabe en los 56 B opacos del de Darwin |
| `darwin/darwin_threads.cpp` | `pthread_cond_clockwait` en vez de `pthread_cond_timedwait_monotonic_np` | esta última solo existe en bionic |
| `audio/audio_shim.cpp` | `#ifdef __ANDROID__` → `#if defined(__ANDROID__) \|\| defined(CYP_LINUX)` | usa AAudio; en Linux lo da `linux/platform/aaudio_sdl.cpp` |
| `graphics/vulkan/vk_context.{hpp,cpp}` | ramas `CYP_LINUX` para extensiones de instancia y la superficie | la superficie sale de SDL (`linux/platform/linux_surface.cpp`) |
| `graphics/vulkan/vk_dispatch.cpp` | `dlopen("libvulkan.so.1")` en Linux | sin paquete -dev no existe `libvulkan.so` |

`darwin/libcxx_bridge.cpp` **no se toca**: CMake genera una copia en `build/gen/` cambiando `St6__ndk1` → `St3__1`,
`std::__ndk1::` → `std::__1::` y `9mbstate_t` → `11__mbstate_t` (el mbstate_t de glibc es un typedef de `__mbstate_t`).
Por eso hay que enlazar **libc++ + libc++abi + libunwind de LLVM** (estáticas): el puente usa el ABI `std::__1` y el registro
de unwind de Mach-O usa `__unw_add_dynamic_fde`, que es de LLVM libunwind. Nada de libstdc++ ni libgcc_s.

`vk_driver_loader.cpp` y `vk_driver_hook.cpp` (drivers personalizados de Android) no se compilan: en Linux se elige driver
con `VK_ICD_FILENAMES` / `VK_DRIVER_FILES`.

## Comprobado aquí (x86-64 + qemu-aarch64)

- Compila y enlaza todo (`vortex-2077` + `libcyp_lsfg.so`).
- `linux/tests/run_tests_qemu.sh`: pasan las pruebas de upstream del cargador Mach-O (TLS, unwind, dylibs), de la capa
  Darwin y de ObjC + libc++ + frameworks con glibc.
- Con Xvfb + lavapipe: crea la ventana SDL (X11), la superficie, el dispositivo, la swapchain, inicializa la capa Metal
  y llega a cargar el Mach-O (falla solo porque no había juego).

## Prueba con el ejecutable real (4 dic 2026, qemu + lavapipe, sin los .archive)

Con `Cyberpunk2077.app` real (GOG 2.5, extraído con `gog_mac_extract.py install`), sus 4 dylibs y los .ini/.json:
carga los 5 Mach-O (chained fixups, 256 descriptores TLS, unwind), pasan los inicializadores estáticos, entra en
`main`, `applicationDidFinishLaunching:`, registra el mando, crea los hilos del motor, lee la configuración y escanea
`archive/Mac/content`. Se para con un `brk` del propio juego porque la carpeta de archivos estaba vacía (esperado).
Los imports sin resolver (37 de libSystem, 34 de libc++ —sobre todo `std::filesystem`—, 3 de Security) son los mismos
que en Android: el runtime no los implementa en ninguna plataforma; ninguno se pierde por glibc.

Ojo: el runtime trata `/tmp/...` como el `/tmp` de macOS y lo redirige a la carpeta de datos. **No pongas el juego en
/tmp.**

## CyPort 0.1.271+: sin escalador propio

Upstream quitó el escalador de presentación (FSR 1 / SGSR 1 / bilinear): el juego renderiza al tamaño de la superficie.
En el modo juego, `resolution` crea una ventana sin bordes de ese tamaño y gamescope la escala (filtro de Steam). En el
escritorio se usa siempre la pantalla completa a su tamaño (un cambio de modo deja la ventana y la superficie Vulkan
con tamaños distintos). Las claves viejas `upscaler`, `fsr_sharpness`, `sgsr_sharpness` se aceptan y se ignoran.

## Riesgos a vigilar en la Odin

1. **Direcciones GPU > 1 TiB.** El traductor de shaders protege punteros por encima de `kWildAddrLimit`
   (`graphics/metal/air_lower.hpp`, 0x100_0000_0000). Si el log dice `Buffer '...' is above the shader pointer guard limit`,
   el driver da direcciones de dispositivo altas (Turnip sobre msm con VM_BIND puede hacerlo): subir el límite.
2. **Turnip A8xx (Adreno 830).** Upstream solo ha probado Adreno 825 (8s Gen 4) con el driver de Qualcomm y con
   `Mesa_Turnip_v27.0.0-20261123-A8xx`. El Mesa de ArmadaOS puede ir por detrás. El runner pone `TU_DEBUG=sysmem` por
   defecto en Turnip (ver `cp2077_runner.cpp`, "sysmem").
3. **Tamaño de onda.** El traductor asume subgrupos de 64; si el log dice `Subgroups: the translator needs size 64`,
   habrá artefactos.
4. **Locale.** El frontend fuerza `LC_ALL=C.UTF-8` para que `strtod`/`sscanf` del juego no lean comas decimales.
5. **gpu_turbo / ADPF** son de Android (KGSL, APerformanceHint): en Linux quedan apagados.
6. **Memoria.** Con 12 GB o menos, si el sistema mata el juego, bajar `ram_mb` en el config (el juego dimensiona sus
   pools con `hw.memsize`).

## Compilar en la Odin (nativo)

Paquetes (Fedora): `clang lld cmake ninja-build libcxx-devel libcxx-static libcxxabi-static llvm-libunwind-devel
llvm-libunwind-static SDL2-devel vulkan-headers squashfs-tools` (en una distrobox si el sistema es inmutable).

```
cmake -S linux -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
./build/vortex-2077 --game /ruta/al/juego --debug-log
```

## Pendiente / ideas

- Panel de ajustes en el juego (en Android es Kotlin): de momento todo va por `config.ini` y la línea de comandos.
- HUD de FPS (`mtl::get_perf_stats`).
- Launcher sencillo (resolución, escalado, LSFG) como el de VorteX Inferno.

## 0.1.277+: breadcrumbs forzados en la Adreno 830

Upstream activa en cada partida los "breadcrumbs" forenses de GPU en la Adreno 830 (caza de un DEVICE_LOST en la
Odin 3): marcador `VK_AMD_buffer_marker` tras cada draw, timestamps de GPU y buffers Private mapeados en memoria de
CPU. En Android con el driver de Qualcomm el marcador por draw no existe, pero Turnip sí lo tiene, así que en
ArmadaOS el coste era completo y bajaba mucho los FPS. VorteX 2077 lo desactiva bajo `CYP_LINUX`
(`metal_runtime_core_bindless.inl`); se puede activar con `gpu_breadcrumbs = true`. El modo de un solo uso tras un
DEVICE_LOST (`cyport_breadcrumbs_next_run`) sigue igual.

## 0.1.298+: corte de draws indexados en la Adreno 830

Upstream corta los draws indexados grandes en trozos de 6144 índices con una barrera entre ellos cuando detecta
Adreno 830 + Turnip (apaño del cuelgue de Mesa issue 17166). En la Odin 3 eso costaría FPS y el juego no se colgaba,
así que VorteX 2077 lo deja apagado por defecto bajo `CYP_LINUX` (`metal_runtime_core_state.inl`,
`init_indexed_draw_split`). Si algún día aparece un DEVICE_LOST, el archivo `cyport_split_indexed_draws` junto a la
carpeta del juego lo activa (vacío = con barrera, `nowait` = sin barrera, un número = tamaño del trozo).
