# Prueba de rendimiento con multitudes — VorteX 2077 en la Odin 3

Instrucciones para la sesión de Claude Code de la Odin 3 (ArmadaOS). El objetivo es averiguar por qué los FPS bajan a
28-30 cuando hay mucha gente en pantalla, frente a los ~50 de las zonas tranquilas, y medir si ayudan dos cambios:

- **Densidad de multitudes del juego** (ajuste de Cyberpunk, sin código).
- **`big_cores`**: experimento nuevo que ata GameThread y los hilos redDispatcher a los núcleos grandes de la CPU.

La sesión prepara, lanza y analiza. **Adrian juega**: la sesión no puede mover la cámara ni cambiar ajustes del juego.
Cuando haga falta algo de Adrian, pídeselo y espera.

## Reglas

- Trabaja en la rama `exp-big-cores`. **No hagas push a `main`**: cada push a `main` publica una release pública y
  avisa de la actualización a todos los usuarios. Si quieres guardar resultados en el repo, haz push solo a
  `exp-big-cores`.
- Compila y lanza el binario de `build/`, no la AppImage instalada, para no tocar la versión que usa Adrian.
- Antes de cada pasada, deja la consola en las mismas condiciones (ver "Condiciones fijas").

## 1. Preparar

```
cd ~/VorteX-2077            # o donde esté el clon; si no hay, git clone https://github.com/RedVorteX-TV/VorteX-2077
git fetch origin exp-big-cores
git checkout exp-big-cores
git pull
cmake -S linux -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
ninja -C build
./build/vortex-2077 --version
```

Los paquetes necesarios están en `linux/NOTES-ODIN.md` ("Compilar en la Odin"). Si la compilación falla, para aquí y
enseña el error a Adrian.

Opciones nuevas de esta rama (también en `config.ini` como `big_cores = true/false`):

- `--big-cores` / `--no-big-cores`
- `--perf-diagnostics`: añade al log el perfil de GPU, la carga de cada hilo de CPU y las llamadas a Vulkan.

Los logs se guardan en `~/.local/share/vortex-2077/logs/cyport-AAAAMMDD-HHMMSS.log`, o en `data_dir/logs` si
`config.ini` cambia `data_dir`. Apunta qué log corresponde a cada pasada justo al terminarla.

## 2. Condiciones fijas (pídeselas a Adrian antes de empezar)

- Mismo guardado y **mismo sitio con mucha gente** (p. ej. el mercado de Kabuki, Jig-Jig Street o la plaza de
  Corpo Plaza). Que Adrian elija uno donde suela caer a ~30.
- Mismos ajustes gráficos del juego en todas las pasadas, salvo la densidad de multitudes en la pasada D.
- Sin límite de FPS y sin generación de fotogramas (LSFG apagado): `fps_limit = 0`, `frame_gen = 0`.
- El mismo perfil de rendimiento o ventilador en ArmadaOS en todas las pasadas, y lo mismo con el cargador: siempre
  enchufada o siempre sin enchufar.
- Que la consola no esté caliente al empezar cada pasada (un par de minutos de reposo entre pasadas).
- En el sitio: esperar 30 s quieto a que carguen los NPC y después **2 minutos** haciendo siempre el mismo recorrido
  corto o quedándose quieto mirando a la multitud (lo mismo en todas las pasadas).

## 3. Pasadas

Lanza cada una, avisa a Adrian, espera a que te diga que ha terminado los 2 minutos y que ha salido del juego, y
apunta el log.

| Pasada | Comando | Qué mide |
|---|---|---|
| A | `./build/vortex-2077 --perf-diagnostics --no-big-cores` | Referencia |
| B | `./build/vortex-2077 --perf-diagnostics --big-cores` | Hilos del juego en los núcleos grandes |
| C | Igual que A, con el archivo `cyport_split_indexed_draws` con el texto `off` | Coste del arreglo de Mesa 17166 |
| D | Igual que A, con Densidad de multitudes en **Baja** en el menú del juego | Efecto de la densidad |

- **C:** el archivo va en la carpeta que contiene la del juego, junto a ella (si el juego está en
  `~/Games/Cyberpunk2077`, el archivo es `~/Games/cyport_split_indexed_draws`). **Bórralo al terminar C**: la versión
  publicada lo deja activado a propósito.
- **D:** Adrian cambia la densidad antes de ir al sitio y **la devuelve a su valor al terminar**, si no quiere
  dejarla en Baja.
- Si da tiempo, repite A y B una segunda vez para ver cuánto varía el resultado entre pasadas iguales.

## 4. Qué sacar de cada log

Usa solo las líneas del tramo de los 2 minutos en la zona con gente. Descarta menús, pantallas de carga y los
primeros 30 s.

- **`Frame pacing`**: fps medios, ms por fotograma, `draws/frame` y `GPU busy %` con sus ms de GPU por fotograma.
  Es la línea principal.
- **`Present frame #... fps=`**: cada 120 fotogramas. Sirve para sacar el mínimo y la media del tramo.
- **`CPU threads`**: núcleos usados por el proceso y los hilos más cargados (% de un núcleo). Fíjate en GameThread,
  redDispatcher* y los hilos del runtime (cyp-*).
- **`GPU profile per frame`**: ms de GPU por fotograma.
- **`Vulkan CPU time in driver`** y **`Vulkan calls`**: cuánto tiempo de CPU se va en el driver.
- **`CPU layout`** y **`Thread policy`**: en B confirma que `big_cores` está activo y **qué núcleos considera
  grandes**. En el Snapdragon 8 Elite puede que solo cuente los 2 núcleos prime. Si es así, apúntalo: ocho hilos o
  más en 2 núcleos puede ir peor.
- **`Indexed draw split`**: en A, B y D cuántos draws se cortan y cuántas barreras hay por segundo. En C debe decir
  OFF.

## 5. Cómo interpretarlo

- **Limitado por CPU:** GPU busy bastante por debajo del 100 % y GameThread (o un hilo cyp-*) cerca del 100 % de un
  núcleo. La densidad de multitudes y `big_cores` son las palancas que pueden ayudar.
- **Limitado por GPU:** GPU busy cerca del 100 % y ms de GPU parecidos a los ms por fotograma. `big_cores` no
  ayudará. Ayudan menos resolución interna, el escalado o los ajustes gráficos.
- **Coste de traducción:** si los `draws/frame` suben mucho con la gente y crece el tiempo de CPU en Vulkan o en los
  hilos cyp-*, el cuello es la traducción de Metal a Vulkan. Anótalo, porque eso es trabajo para upstream o para
  nosotros más adelante.
- **Pasada C frente a A:** la diferencia de FPS es lo que cuesta el arreglo de Mesa. Si es mínima (1-2 FPS o menos),
  se queda activado sin dudas.

## 6. Resultado

Escribe `linux/tests/crowd-perf-results.md` con:

1. Una tabla por pasada: fps medios, fps mínimos del tramo, ms/fotograma, GPU busy %, ms de GPU, draws/frame, carga
   de GameThread y del hilo más cargado, y nombre del log.
2. El contenido de la línea `CPU layout` (qué núcleos son "grandes").
3. Conclusión en pocas líneas: ¿CPU o GPU? ¿Ayuda `big_cores`? ¿Cuánto cuesta el arreglo de Mesa? ¿Cuánto gana la
   densidad Baja?
4. Recomendación: qué dejar por defecto en la próxima release (por ejemplo `big_cores` activado o no).

Enséñale el resumen a Adrian y haz commit y push del archivo **solo a la rama `exp-big-cores`**. Si `big_cores`
ayuda, el cambio se lleva a `main` más tarde en una sesión aparte, cuando Adrian lo decida.
