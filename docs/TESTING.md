# Lista de pruebas en hardware

Anota en cada prueba: modelo de Switch, firmware, versión de Atmosphère, modo
(portátil/dock) y adjunta `/switch/sm64coopdx/user/log.txt` si algo falla.
Abre siempre el homebrew menu **manteniendo R al abrir un juego** (modo título),
no desde el álbum.

## Instalador
- [ ] Arranca y muestra el menú con la fuente del sistema.
- [ ] Detecta una ROM US `.z64` en la raíz de la SD; también `.v64`/`.n64`.
- [ ] Rechaza una ROM europea/japonesa con un mensaje claro.
- [ ] Instalar: la barra avanza, termina en "Instalación completada".
- [ ] Tras instalar existe `/switch/sm64coopdx/user/baserom.us.z64`.
- [ ] Reinstalar/actualizar conserva `sm64config.txt` y `sm64_save_file.bin`.
- [ ] Desinstalar (conservar datos) deja `user/`; desinstalar todo borra la carpeta.
- [ ] HOME queda bloqueado durante una tarea y vuelve a funcionar después.
- [ ] Salir con + y con *Exit* vuelve al Homebrew Menu sin error (en la 0.2.4 se cerraba con error).

## Icono del menú HOME (0.2.5)
- [ ] Con `/switch/prod.keys` de Lockpick_RCM, la pantalla muestra *Keys: ... (checked)* en verde.
- [ ] Con un `prod.keys` de otra consola (o un `header_key` cambiado) muestra *not this console's keys*.
- [ ] *Add the icon to the HOME menu* termina con *Success* y el icono "SM64 Co-op DX" aparece en el menú HOME con su imagen.
- [ ] Al abrir el icono, el juego arranca; `log.txt` dice `memory: ... (application mode)`.
- [ ] Al salir del juego se vuelve al menú HOME.
- [ ] Con el juego renombrado, el icono abre el instalador.
- [ ] *Reinstall the icon* funciona con el icono ya instalado.
- [ ] *Remove the icon* lo quita del menú HOME; *Uninstall* del juego también lo quita.
- [ ] *Only save it as an .nsp file* crea `sm64coopdx-home.nsp` (449 KB) y se instala con otro instalador.

## Juego: arranque y vídeo
- [ ] Llega al menú principal sin errores.
- [ ] Sin ROM: muestra el mensaje de la SD y sale con HOME.
- [ ] Portátil: imagen a pantalla completa, sin franjas raras.
- [ ] Dock: pasa a 1080p al conectar y vuelve al desconectar sin pantalla negra.
- [ ] Texto del menú legible (DJUI) en ambos modos.
- [ ] Antialiasing: en *Options → Display → Anti-aliasing* aparecen Off, 2x y 4x. Elige 4x,
      reinicia el juego: arranca, los bordes del escenario se ven suavizados y `log.txt`
      tiene `anti-aliasing: ... using 4x`. Repite con 2x (imagen completa, no comprimida)
      y con el dock conectado y desconectado. Vuelve a Off.
- [ ] Prueba de ventana/EGL: `bash port/tests/gfx/build.sh`, abre `egltest.nro` desde el
      Homebrew Menu y envía `sdmc:/egltest.txt` (y `egltest_*.ppm`); la última línea debe
      ser `RESULT PASS`.

## Informe de fallos
- [ ] `bash port/tests/crash/build.sh`. Copia `crashtest.nro` a `/switch/` y crea un
      archivo vacío `sdmc:/crashtest_real.txt`. Al abrirlo, el programa falla a propósito
      y el sistema lo cierra. `sdmc:/crashtest.txt` debe tener **dos** bloques
      `=== CRASH ===`: el simulado y el real (PC en `level3`, FAR `0x0`). Traducción:
      `python3 scripts/symbolize.py crashtest.txt build/crash-test/crashtest.elf`.
      Borra después `crashtest_real.txt`.
- [ ] Rutas NULL: `bash port/tests/libc/build.sh`, abre `libctest.nro`: `sdmc:/libctest.txt`
      termina en `RESULT: PASS`. (`libctest_nowrap.nro` es la versión sin corrección:
      debe cerrarse con el error del sistema, como la 0.2.1 al unirse a una sala con mods.)

## Audio
- [ ] Música y efectos sin cortes en el menú y en Bob-omb Battlefield.
- [ ] Voces personalizadas (Luigi/Toad/Wario) suenan.
- [ ] Audio de los mods (0.2.4): aloja con el mod **Arena** (sin otros mods que añadan
      niveles). En los mapas Spire, Rainbow y City suena su música propia (hasta la 0.2.3
      allí no había música). Al pausar baja de volumen (lo hace Arena: `arena-sound.lua`);
      los ajustes *Options → Sound* (Master, Music) la afectan. `log.txt` tiene
      `mod audio: ... reader thread on core 1` y ninguna línea
      `mod audio: mixed X of Y frames`.
- [ ] Prueba sin ROM: `bash port/tests/audio/build.sh`, copia `build/audio-test/sd/modaudiotest/`
      a la raíz de la SD y abre `modaudiotest.nro`: `sdmc:/modaudiotest.txt` termina en
      `RESULT: PASS`, y en la consola las líneas `mixes short of decoded audio` deberían
      marcar 0. Mientras corre se oyen los tonos de prueba (440, 660 y 880 Hz) y trozos de
      la música de Arena.

## Controles
- [ ] Mando Pro: movimiento, salto, cámara, pausa.
- [ ] Joy-Con en par (sujetos al mando o acoplados).
- [ ] Cambiar de mando: el que pulsa un botón toma el control.
- [ ] R3 abre el chat; el teclado del sistema aparece y el texto se envía.
- [ ] Los campos de texto del menú (nombre, IP) abren el teclado.

## Multijugador
Antes de probar el juego, las pruebas de red sin ROM (los `.nro` de `build/net-test`,
ver README) dicen si la red de la consola se comporta como en el emulador:
- [ ] `nettest.nro` con `python3 port/tests/net/peer.py <IP de la Switch>` en un PC de la
      misma red (copia `nettest_peer.txt` con `<IP del PC> <nombre del PC>` a la raíz de
      la SD): `sdmc:/nettest.txt` termina en `RESULT: PASS`.
- [ ] `coopnettest.nro` con `bash port/tests/net/coopnet_peer.sh` en el PC
      (`coopnettest_server.txt` en la SD con la IP del PC): `RESULT: PASS`.
- [ ] Igual como anfitrión: `coopnettest_server.txt` = `<IP del PC> 34197 host` y en el PC
      `bash port/tests/net/coopnet_peer.sh 230 join`. La Switch crea la sala, sale como lo
      hace el juego y vuelve a alojar: `RESULT: PASS`.

En el juego:
- [ ] Alojar partida (Direct, puerto 7777) en la Switch; un PC se une por IP.
- [ ] Unirse desde la Switch a un anfitrión en PC.
- [ ] Dos Switch en la misma red.
- [ ] CoopNet: alojar y unirse por lobby.
- [ ] Unirse (CoopNet o Direct) a una sala con un mod que **no** tengas descargado
      (p. ej. "Speedrun Timer Reworked"): se descarga, entras en la partida sin que se
      cierre y al volver a entrar el mod sale de la caché (no se descarga otra vez).
      `log.txt` tendrá una línea `stat() got a NULL path` por archivo del mod (es el caso
      corregido); envía el log si aparecen otras funciones.
- [ ] 4 jugadores en el mismo nivel: anota FPS y si hay tirones.

## Rendimiento (anota FPS medidos)
| Escena | Jugadores | Portátil | Dock |
|---|---|---|---|
| Castillo exterior | 1 | | |
| Bob-omb Battlefield | 1 | | |
| Bob-omb Battlefield | 4 | | |

## Suspensión y sistema
- [ ] Suspender la consola y volver: el juego continúa.
- [ ] HOME y volver: el audio se reanuda.
- [ ] Salir desde el menú del juego vuelve al homebrew menu.
