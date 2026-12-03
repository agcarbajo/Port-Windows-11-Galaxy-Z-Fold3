# Estado del proyecto

[Inicio](../../README.md) | [English](../English/status.md) | **Español**

- Dispositivo: **Samsung Galaxy Z Fold3 — SM-F926B / q2q**
- Última actualización: **2026-12-03**
- Releases: todavía ninguna

✅ Funciona · ⚠️ Parcial · ❌ No funciona · ❔ Sin probar

## Pantallas

| Función | Estado | Notas |
| --- | :---: | --- |
| Pantalla interior | ✅ | 120 Hz, 60/120 Hz seleccionable, brillo |
| Pantalla exterior | ✅ | 120 Hz, 60/120 Hz seleccionable, brillo; EDID propio (tamaño físico), escala 100–125 % |
| Extender / una sola pantalla | ✅ | Solo interior, solo exterior o las dos, desde Configuración |
| Detección de plegado | ✅ | Windows cambia entre la pantalla interior y la exterior al plegar y desplegar |
| Pantalla externa (USB-C) | ✅ | DisplayPort alt mode nativo (asignación D, 2 carriles) como tercera pantalla, 1080p; extender y duplicar; desenchufar y volver a enchufar funciona |
| Pantalla externa con el móvil cerrado | ⚠️ | La externa se queda con el modo de la interior y no se puede cambiar ni apagar |

## GPU (Adreno 660)

Driver WDDM propio con la pila de usuario de Mesa. Direct3D 11 nativo (nivel 10_1), Direct3D 9–12
con DXVK / vkd3d-proton, Vulkan (turnip) y OpenGL 4.6 (zink), para procesos ARM64, x64 emulados y
x86 de 32 bits. DWM, las transparencias y la composición de los navegadores van por la GPU.
Detalles y la herramienta por juego: [GPU driver and games](../English/gpu-en.md).

## Táctil

| Función | Estado | Notas |
| --- | :---: | --- |
| Pantalla interior | ✅ | STM FTS por SPI, driver ARM64 propio |
| Pantalla exterior | ✅ | |

## Sensores

| Función | Estado | Notas |
| --- | :---: | --- |
| Acelerómetro / giroscopio | ✅ | Rotación automática de la pantalla interior |
| Magnetómetro / brújula | ⚠️ | Da lecturas; sin calibrar |
| Luz ambiente | ⚠️ | El brillo automático de la interior funciona; el sensor de la exterior aún no se lee |
| Proximidad | ✅ | |
| Ángulo de bisagra | ❌ | El concentrador de sensores no lo publica |
| Barómetro | ❌ | |
| Huella | ❌ | |

## Conectividad

| Función | Estado | Notas |
| --- | :---: | --- |
| Wi-Fi | ✅ | |
| Bluetooth | ✅ | |
| Datos móviles | ✅ | 5G / LTE |
| GPS | ❌ | El driver carga pero no obtiene posición |
| USB | ✅ | Modo host con hubs USB-C: teclado, ratón, almacenamiento |

## Energía

| Función | Estado | Notas |
| --- | :---: | --- |
| Batería | ✅ | Driver propio para el medidor MAX77705; las dos baterías se ven como una |
| Carga | ❌ | No carga con un hub USB-C alimentado; con pantalla externa la batería baja deprisa |
| Suspensión | ❔ | Hibernación desactivada |

## Otro hardware

| Función | Estado | Notas |
| --- | :---: | --- |
| Botones de encendido y volumen | ✅ | |
| Almacenamiento (UFS) | ✅ | |
| Audio | ❔ | |
| Cámaras | ❔ | |
| S Pen | ❔ | |

## Problemas conocidos

- Si se pliega el móvil con una pantalla externa conectada, esa pantalla se queda con el modo de la interior.
- No carga; con pantalla externa y hub la batería dura bastante menos de una hora.
- Tras mucho tiempo en TWRP, el controlador USB-C a veces no negocia con el hub hasta arrancar Android una vez.
- El Explorador de archivos y su menú contextual a veces se dibujan mal.
- Los drivers están firmados con un certificado de desarrollo: hay que mantener la firma de prueba activada.
