# Estado del proyecto

[Inicio](../../README.md) | [English](../English/status.md) | **Español**

- Dispositivo: **Samsung Galaxy Z Fold3 — SM-F926B / q2q**
- Última actualización: **2026-12-04**
- Releases: todavía ninguna

✅ Funciona · ⚠️ Parcial · ❌ No funciona · ❔ Sin probar

## Pantallas

| Función | Estado | Notas |
| --- | :---: | --- |
| Pantalla interior | ✅ | 120 Hz, 60/120 Hz seleccionable, brillo |
| Pantalla exterior | ✅ | 120 Hz, 60/120 Hz seleccionable, brillo; EDID propio (tamaño físico), escala 100–125 %; plegado funcionan el control de brillo y el bloqueo de rotación de Windows |
| Extender / una sola pantalla | ✅ | Solo interior, solo exterior o las dos, desde Configuración |
| Detección de plegado | ✅ | Windows cambia entre la pantalla interior y la exterior al plegar y desplegar (a la exterior en unos 0,3 s) |
| Pantalla externa (USB-C) | ✅ | DisplayPort alt mode nativo (asignación D, 2 carriles) como tercera pantalla, 1080p; extender y duplicar; desenchufar y volver a enchufar funciona |
| Pantalla externa con el móvil cerrado | ✅ | Siguen encendidas la exterior y la externa; con la funda cerrada sobre la exterior, solo la externa |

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
| Luz ambiente | ✅ | Brillo automático con el sensor de cada lado: abierto, la interior con el suyo (Windows); cerrado, la exterior con el suyo (q2qfold). Necesita el qcSensors parcheado (`drivers/tools/make_qcsensors_q2q.py`) |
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
| Carga | ⚠️ | Carga con el cable del PC y con un hub USB-C alimentado |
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

- Tras mucho tiempo en TWRP, el controlador USB-C a veces no negocia con el hub hasta arrancar Android una vez.
- Los drivers están firmados con un certificado de desarrollo: hay que mantener la firma de prueba activada.
- Con varias apps pesadas abiertas (Chrome, Discord, Steam, Claude) la pantalla puede congelarse 2-10 s y
  parpadear: DWM se queda sin memoria GPU y se reinicia. La memoria GPU de DWM crece con cada minimizar,
  restaurar o maximizar de una ventana basada en Chromium y solo se libera al reiniciar DWM; en estudio.
