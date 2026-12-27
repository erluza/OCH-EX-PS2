<p align="center">
  <img src="data/images/gui/title_ps2.png" width="560" alt="OCH-EX PS2">
</p>

# OCH-EX PS2

**OCH-EX** es un proyecto para **PlayStation 2** que toma la base de
OldGenCraft y la sincroniza con el estándar visual y de experiencia de
[**OptiCraft Heritage**](https://github.com/erluza/OptiCraftHeritage).

El objetivo de OCH-EX es claro: llevar la base OldGenCraft hacia OptiCraft
Heritage en PS2, pantalla por pantalla, opción por opción y detalle por
detalle, para que el juego se vea y se sienta como Heritage dentro de la
consola de Sony.

> Repositorio: <https://github.com/erluza/OCH-EX-PS2>

---

## Inspirado en OptiCraft Heritage

[**OptiCraft Heritage**](https://github.com/erluza/OptiCraftHeritage) es la
referencia absoluta de este proyecto y el motivo por el que OCH-EX existe.

OptiCraft Heritage logró algo enorme: demostrar que Minecraft clásico puede
vivir en PlayStation 2 con una **interfaz Legacy Console** cuidada al detalle,
un rendimiento pensado para el hardware real de la consola, controles nativos
de PlayStation, opciones profundas de mundo y presentación, panorama propio,
tipografía y botones coherentes, y una dirección de arte que respeta la
identidad de la consola. Su trabajo en **UI, escalado, iconografía de botones,
panorama, opciones de host, Gamma/Legacy Look, Paper Doll y experiencia de
menús** es la guía que OCH-EX sigue día a día.

Todo el mérito de abrir ese camino, definir ese estándar y marcar la meta
visual y funcional es de **OptiCraft Heritage** y de su creador,
[**erluza**](https://github.com/erluza). OCH-EX se apoya en ese trabajo como
inspiración y referencia constante: cada pantalla, métrica y detalle de
interfaz de este port se contrasta contra Heritage para intentar alcanzar un
resultado lo más **1:1 posible**.

- **Proyecto de referencia:** <https://github.com/erluza/OptiCraftHeritage>
- **Objetivo visual:** interfaz, menús, HUD e inventario al estilo OptiCraft Heritage.
- **Objetivo técnico:** llevar la base OldGenCraft a ese mismo estándar en PlayStation 2.

---

## Sincronización: OldGenCraft → OptiCraft Heritage

OCH-EX no busca inventar una interfaz nueva: busca **sincronizar la base
OldGenCraft con OptiCraft Heritage** en PS2.

La idea es que OldGenCraft aporte su base de juego y su estructura, mientras
OCH-EX adapta progresivamente la presentación y el comportamiento a Heritage:

- Menús principales y de pausa con métricas, botones y tipografía Heritage.
- Pantallas de inventario, creativo y contenedores con paneles, rejillas,
  cursores e iconos heredados de Heritage.
- Hints de control con iconos de botones de Heritage, diferenciando
  correctamente **L1/R1** de **L2/R2**.
- HUD con barra rápida, hints y superposiciones de FPS/coordenadas al estilo
  Heritage.
- Opciones de PS2 alineadas con Heritage: Gamma/Legacy Look, escaneo
  progresivo, panorama de Heritage, Paper Doll y Host Options.
- Ajustes de rendimiento y experiencia orientados a la consola.

El proyecto **OCH-EX** es el puente para que esa sincronización ocurra de forma
ordenada en PlayStation 2, manteniendo siempre a OptiCraft Heritage como norte.

---

## Estado actual

- **Plataforma principal:** PlayStation 2 (PS2SDK / EE / GS / VU1).
- **Widescreen** activado por defecto, con escalado de UI a pantalla completa y
  modo 4:3 uniforme.
- **Escaneo progresivo** activado por defecto.
- **Gamma (Legacy Look)**: opción `Gamma` activada por defecto con la curva de
  OptiCraft Heritage (`pow(c, 1/1.7)`) aplicada a iluminación, cielo, niebla y
  entidades.
- **Límite de FPS:** con `60 FPS` desactivado, el juego se limita a **35 FPS**;
  al activarlo se desbloquea el límite de presentación.
- **Interfaz Heritage 1:1:** menú principal, pausa, inventario, inventario
  creativo, HUD, hints y botones.
- **Logotipo OCH-EX** por defecto, con opción `Original Logo` para alternar al
  logotipo clásico de PlayStation 2.
- **Etiqueta de versión:** `OCH-EX PS2 0.1`.
- **Panorama de OptiCraft Heritage** importado con blur, scroll lento, variante
  nocturna y degradado sutil.
- **Host Options:** `Show FPS`, `Show Coordinates`, `Set Day`,
  `Game Mode: Creative/Survival`, `Keep Inventory`, `Kill Entities`,
  `Fire Spreads`, `TNT Explodes` y `Done`, con FPS/coordenadas sincronizados
  con los ajustes globales.
- **Paper Doll** importado de Heritage, desactivado por defecto.
- **Overlay de FPS/coordenadas** con cajas semitransparentes y formato Heritage.

---

## Compilación (PS2)

Requisitos:

- [PS2SDK](https://github.com/ps2dev/ps2dev) con toolchain de Emotion Engine.
- `dvp-as` para los microprogramas VU1 incluidos en `src/render/ps2/`.

Compilación:

```sh
export PATH=$HOME/ps2dev/ee/bin:$HOME/ps2dev/bin:$HOME/ps2dev/dvp/bin:$PATH
make -f Makefile.ps2 -j4
```

El ELF resultante se genera en:

```text
build/ps2/mcps2.elf
```

Los datos del juego (`data/`) deben acompañar al ELF en la estructura de
carpetas esperada por el runtime de PS2.

---

## Créditos y agradecimientos

- **Inspiración, referencia y estándar del proyecto:**
  [OptiCraft Heritage](https://github.com/erluza/OptiCraftHeritage), creado por
  **erluza**. Gracias por demostrar lo que PlayStation 2 puede hacer con
  Minecraft clásico y por marcar el camino que OCH-EX sigue.
- **Base original:** OldGenCraft, creado por **Pencea-Flavius**.
- **Proyecto OCH-EX PS2:** adaptación y sincronización hacia OptiCraft Heritage
  para PlayStation 2.

Minecraft es propiedad de Mojang / Microsoft. Este es un proyecto educativo y
sin fines comerciales, no afiliado ni respaldado por Mojang o Microsoft.
Consultá `LICENSE` y `THIRD_PARTY_LICENSES.md` para más detalles.
