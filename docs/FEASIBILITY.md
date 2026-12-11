# Informe de viabilidad: sm64coopdx → Nintendo Switch (homebrew nativo)

Fecha de auditoría: 2026-12-11
Código auditado: `coop-deluxe/sm64coopdx` @ `8cd6e5977d9f920d51ca71f2c61801d019ed79c6` (2026-05-31)

## 1. Resumen ejecutivo

**El port es viable.** El motor es C/C++ portable sobre SDL2 + OpenGL, y el
toolchain oficial de devkitPro para Switch ya proporciona SDL2 2.28.5, Mesa
(OpenGL de escritorio sobre nouveau/EGL), zlib, curl y mbedTLS. No hace falta
ninguna capa de emulación: el juego se compila de forma nativa para AArch64 y se
empaqueta como `.nro`.

Hay tres bloqueos reales, y cada uno tiene solución:

| Bloqueo | Causa | Solución adoptada |
|---|---|---|
| Lua 5.3, CoopNet y libjuice vienen **precompilados** solo para Windows/Linux/macOS | binarios `.a` en `lib/` | Compilarlos desde su código fuente con devkitA64 (`lua/lua` v5.3.6, `coop-deluxe/coopnet`, `paullouisageneau/libjuice`) |
| Discord Game SDK y el actualizador son binarios propietarios de PC | `.so`/`.dll` cerrados | Desactivados (`DISCORD_SDK=0`, `UPDATER=0`). No hay alternativa en Switch; Discord no existe en la consola |
| **No hay multijugador local en una misma consola** | El motor asume un único jugador local (`gMarioStates[0]`); el resto llega por red | Ver §5: LAN/Internet funcionan tal cual; el cooperativo en una misma consola requiere ampliar el motor y queda como fase propia |

## 2. Arquitectura del proyecto

```
src/engine, src/game, src/audio   motor SM64 decompilado (C portable)
src/pc/gfx                         intérprete de display lists N64 → OpenGL/D3D11
  gfx_pc.c                           traduce F3DEX a triángulos
  gfx_opengl.c                       backend GL (GLSL 1.20 o GLES 1.00)
  gfx_sdl.c                          ventana + contexto GL con SDL2
src/pc/audio/audio_sdl.c           salida de audio SDL (cola PCM)
src/pc/controller/controller_sdl.c SDL_GameController (+ teclado/ratón)
src/pc/network                     red: NS_SOCKET (UDP directo) y NS_COOPNET (P2P vía libcoopnet/libjuice)
src/pc/lua                         API de mods Lua 5.3
src/pc/djui                        interfaz (menús, chat)
src/pc/fs                          sistema de archivos virtual (dirs + .zip)
src/pc/rom_assets.c, rom_checker.cpp  carga los assets EN TIEMPO DE EJECUCIÓN desde la ROM del usuario
dynos/                             DynOS (modelos/texturas personalizados, C++17)
```

Clave para la legalidad: **la compilación no necesita la ROM.** Los assets
gráficos y de audio se extraen en tiempo de ejecución de `baserom.<región>.z64`,
que aporta el usuario. Por tanto, el `.nro` resultante contiene lo mismo que las
versiones oficiales de sm64coopdx para PC: el código (decompilación + Co-Op DX) y
los assets propios del equipo de Co-Op DX (voces y texturas personalizadas). Los
assets originales del juego no se distribuyen: se extraen en tiempo de ejecución
de la ROM del usuario, y el instalador solo coloca esa ROM donde el juego la busca.

## 3. Inventario de compatibilidad

| Subsistema | Archivo(s) | Estado en Switch | Acción |
|---|---|---|---|
| Ventana/contexto GL | `gfx_sdl.c` | SDL2 de Switch crea contexto EGL (Mesa) | Reutilizar; sin GLEW, cargar funciones con `SDL_GL_GetProcAddress` o glad |
| Render | `gfx_opengl.c`, `gfx_pc.c` | Mesa nouveau soporta GL 4.x core/compat y GLES 2/3 | Reutilizar. Usar la ruta GL de escritorio (compat) o `USE_GLES` según lo que funcione en hardware |
| Resolución | `configfile.c` | 1280×720 portátil / 1920×1080 dock | Ventana fija a pantalla completa; adaptar al evento de cambio de modo (SDL `SDL_WINDOWEVENT_RESIZED`) |
| Audio | `audio_sdl.c` | SDL2 audio → `audren` | Reutilizar |
| Mandos | `controller_sdl.c` | SDL2 expone Joy-Con/Pro como GameController | Reutilizar; mapear A/B al estilo Nintendo y desactivar teclado/ratón |
| Hilos | `thread.c` | pthreads de newlib/libnx disponibles | `pthread_cancel` **no existe** → stub (no se usa en el juego) |
| Sockets | `network/socket/socket_linux.h` | BSD sockets de libnx (`socketInitializeDefault`) | Reutilizar; inicializar el servicio de sockets al arrancar |
| CoopNet/libjuice | binarios en `lib/` | `getifaddrs` no existe en libnx | Recompilar; reemplazar la enumeración de interfaces con `gethostid()`/`nifm` |
| Lua 5.3 | binario en `lib/` | — | Recompilar `liblua53.a` |
| HTTP (update checker) | `update_checker.c` | `switch-curl` disponible | Desactivar en Switch (actualizaciones las gestiona el instalador) |
| Crash handler | `crash_handler.c` | `execinfo`, `ucontext`, `dlfcn` no existen | Ruta mínima: registrar el error en un log en la SD |
| Ruta de usuario | `platform.c` | no hay `$HOME`; SD en `sdmc:/` | `sdmc:/switch/sm64coopdx/` como ruta de escritura |
| `std::filesystem` | `rom_checker.cpp` | soportado por libstdc++ de devkitA64 | Verificar al compilar |
| Discord | `src/pc/discord` | no existe | Desactivado |
| Mumble | `src/pc/mumble` | usa memoria compartida POSIX | Desactivar en Switch |
| Memoria | — | applet (álbum) ≈ 440 MB; modo título (lanzado desde un juego con R) ≈ 3 GB | Recomendar el modo título; avisar si se lanza en modo applet |

## 4. Rendimiento: objetivos

* **Objetivo inicial: 30 FPS estables** en dock y portátil (el juego base simula a 30 Hz).
* **60 FPS**: Co-Op DX ya interpola fotogramas a la frecuencia de refresco. En la
  Tegra X1 (Maxwell, 256 núcleos) el coste está en la CPU (Lua + simulación de 16
  jugadores + intérprete de display lists), no en la GPU. Se medirá en hardware:
  la meta es 60 FPS en portátil con pocos jugadores, y si no se alcanza, se
  ofrecerá 30 FPS como valor por defecto.
* Medidas previstas: `-O2 -mcpu=cortex-a57`, overclock opcional vía `apm`/`clkrst`
  (desactivado por defecto), y caché del shader cache de Mesa en la SD.

## 5. Multijugador: lo que es técnicamente posible

1. **Internet / LAN por Wi-Fi (NS_SOCKET, conexión directa UDP)**: se reutiliza
   tal cual. Varias Switch (o Switch + PC con la misma versión) en la misma red
   pueden jugar juntas. **Prioridad 1.**
2. **CoopNet (salas públicas/privadas)**: requiere recompilar libcoopnet +
   libjuice. **Prioridad 2.**
3. **Inalámbrico local sin router (LDN, como los juegos oficiales)**: libnx expone
   el servicio `ldn` (`ldnCreateNetwork`, `ldnScan`, `ldnConnect`,
   `ldnGetIpv4Address`). Cada consola de la red LDN recibe una dirección IPv4 que
   se puede usar con sockets estándar (así lo documenta `ldn.h`), de modo que el
   transporte UDP existente (NS_SOCKET) puede funcionar encima: el anfitrión crea
   la red LDN y los demás la buscan y se conectan, con la IP rellenada
   automáticamente. Es viable, pero depende de comportamientos que solo se pueden
   verificar en hardware (permisos del servicio `ldn:u` desde homebrew). **Fase 6,
   después de LAN.**
4. **Varios jugadores en la misma consola (cooperativo local con varios mandos)**:
   **no existe en el motor original.** El juego asume un jugador local y los demás
   son jugadores remotos. Implementarlo exige:
   - asignar mandos a varias ranuras locales (detección automática con SDL),
   - simular varios `MarioState` como locales a la vez,
   - registrar varios `NetworkPlayer` locales por conexión en el protocolo,
   - pantalla compartida (una cámara que siga al grupo) o dividida (varias cámaras
     y varias pasadas de render; muy costoso en la Tegra X1).
   Es un cambio profundo del motor y del protocolo de red. Se aborda como **fase
   propia (6b)**, después de que el port base funcione en hardware. No se
   promete hasta que esté implementado y probado.

## 6. Plan por fases y criterios de verificación

| # | Fase | Criterio verificable |
|---|---|---|
| 1 | Auditoría | Este documento |
| 2 | Viabilidad/arquitectura | Este documento + estructura del repo (overlay + parches sobre upstream fijado) |
| 3 | Entorno | `scripts/build.sh` compila con la imagen Docker `devkitpro/devkita64`; las dependencias (Lua, libjuice, coopnet) compilan para Switch |
| 4 | Motor | El enlace produce `sm64coopdx.elf` → `.nro` sin símbolos sin resolver |
| 5 | Controles/gráficos | En hardware: arranca, renderiza el menú, los Joy-Con/Pro responden, cambia dock↔portátil |
| 6 | Multijugador | 2 Switch (o Switch + PC) conectan por IP directa en LAN y juegan en el mismo nivel |
| 6b | Cooperativo local | ≥2 mandos controlan a ≥2 Marios en una consola |
| 7 | Optimización | 30 FPS estables con 4 jugadores en Bob-omb Battlefield (medido en pantalla) |
| 8 | Instalador | `.nro` que detecta la ROM, verifica su SHA-1, crea carpetas, actualiza sin borrar la config y desinstala |
| 9 | Pruebas | Checklist de hardware en `docs/TESTING.md` |
| 10 | Distribución | ZIP con la estructura de la SD lista para copiar |

**Limitación de este entorno de desarrollo:** aquí puedo compilar y enlazar para
Switch, pero no ejecutar en hardware (no hay consola ni emulador). Las fases
5, 6, 6b, 7 y 9 requieren pruebas del usuario en una Switch con CFW/homebrew. El
estado real de cada fase se mantiene en `docs/STATUS.md`, y no se marca nada
como probado sin una prueba en hardware.

## 7. Estructura del repositorio

```
upstream/                 submódulo git: coop-deluxe/sm64coopdx fijado en un commit
port/overlay/             archivos nuevos específicos de Switch (se copian sobre upstream)
port/patches/             parches mínimos a archivos existentes del upstream
deps/                     scripts para compilar Lua 5.3, libjuice y coopnet para Switch
installer/                código del instalador (.nro)
scripts/build.sh          compilación completa en Docker
docs/                     viabilidad, estado, instalación y solución de problemas
```

Mantener el upstream intacto y los cambios como parches permite actualizar a
nuevas versiones de Co-Op DX sin perder el trabajo del port.
