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

## Juego: arranque y vídeo
- [ ] Llega al menú principal sin errores.
- [ ] Sin ROM: muestra el mensaje de la SD y sale con HOME.
- [ ] Portátil: imagen a pantalla completa, sin franjas raras.
- [ ] Dock: pasa a 1080p al conectar y vuelve al desconectar sin pantalla negra.
- [ ] Texto del menú legible (DJUI) en ambos modos.

## Audio
- [ ] Música y efectos sin cortes en el menú y en Bob-omb Battlefield.
- [ ] Voces personalizadas (Luigi/Toad/Wario) suenan.

## Controles
- [ ] Mando Pro: movimiento, salto, cámara, pausa.
- [ ] Joy-Con en par (sujetos al mando o acoplados).
- [ ] Cambiar de mando: el que pulsa un botón toma el control.
- [ ] R3 abre el chat; el teclado del sistema aparece y el texto se envía.
- [ ] Los campos de texto del menú (nombre, IP) abren el teclado.

## Multijugador
- [ ] Alojar partida (Direct, puerto 7777) en la Switch; un PC se une por IP.
- [ ] Unirse desde la Switch a un anfitrión en PC.
- [ ] Dos Switch en la misma red.
- [ ] CoopNet: alojar y unirse por lobby.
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
