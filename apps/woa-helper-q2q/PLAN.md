# WOA Helper q2q: plan de arranque dual Android / Windows

**Estado (2026-12-18):** versión **0.8.0-q2q** (sección 9): el botón diario escribe la UEFI diaria `cam3` `4918dd5b` (`rr4` + `SSDT-Q2QCAMP` + `SSDT-Q2QCAM3`). Historia: 0.1.0 probada en los dos sentidos el 2026-11-24; 0.2.0 fijaba 0bf3453a; 0.3.0 fijaba tz1 43c95c66; 0.6.0 fijaba dsp1 865857e7; 0.7.1 fijaba rr4 3d34f21b.

**Estado original (2026-11-24): PREPARADO SOLO EN EL PC, sin probar.** No se ha instalado nada en el teléfono, no se ha usado ADB y no se ha escrito ninguna partición. Las comprobaciones son estáticas o del host: tests del back end con dispositivos simulados por archivos, self-test x64 de la herramienta Windows y verificación de la firma del APK. Ninguna acredita el comportamiento en el teléfono.

## 1. Investigación (resumen y fuentes)

### WOA Helper (app Android con root)

- **Repositorio:** https://github.com/n00b69/woa-helper. Revisado en el commit `0a74418244a261cf4a1a5ef802dd1e0eef535613`. Kotlin, Gradle y libsu.
- **Licencia:** «WOA Helper License 1.0». Permite copiar y modificar con dos condiciones: no vender nada derivado y dar crédito con un enlace al repositorio original. Está copiada literalmente en `LICENSE`.
- **Linaje:**
  - El original es de KuatoDev: https://github.com/KuatoDev/WoA-Helper, para el Poco X3 Pro, archivado el 20-04-2025.
  - Después lo mantuvieron Halal Beef, Marius586, Victoria Freeman, M2K y the sog (n00b69). Créditos completos en `NOTICE.md`.
- **Cómo elige boot:**
  - Lee `getprop ro.boot.slot_suffix`.
  - Busca con `find /dev/block | grep -i "/boot$slot$" | head -1` y después `realpath`.
  - Escribe con `dd if=<uefi> of=/dev/block/bootdevice/by-name/boot$slot bs=16M` (`MainActivity.kt`, funciones `getBoot()` y `flash()`).
  - No compara tamaño ni hash ni hace readback.
  - La UEFI es el primer `.img` que encuentra en `/sdcard/UEFI`.
- **Copia de seguridad:**
  - `dd bs=8M if=<boot> of=/sdcard/WOAHelper/Backups/boot.img`, y opcionalmente a `<Windows>/boot.img`, que en Windows es `C:\boot.img` (`BackupManager.kt`).
  - Antes del quickboot también copia por lectura `modemst1/2`, `fsc`, `fsg`, `persist`, `efs`…
- **Montaje de Windows:**
  - Busca la partición con `find /dev/block | grep -i -E "win|mindows|windows"`.
  - Monta en lectura y escritura con un binario propio, `mount.ntfs` (ntfs-3g) (`MountManager.kt`).
- **q2q ya aparece en `Device.kt`,** pero solo con un enlace a la guía de Aloha. El quickboot genérico funcionaría sin ninguna comprobación propia de este teléfono.

### Lado Windows: «Switch to Android» (StA)

- https://github.com/n00b69/sta (commit `0aac9592a43eae276003e76a6ba62934f3c26ba7`, «sta made by BIBARUB»). **No tiene archivo de licencia**, así que no se reutiliza su código.
- **Cómo localiza boot:** recorre `\\.\PhysicalDriveN` con `IOCTL_DISK_GET_DRIVE_LAYOUT_EX`. Busca por nombre `boot`, después `boot_a` y después `boot_b`, leyendo el bit de slot activo en los atributos GPT. Abre `\\.\HarddiskNPartitionM`.
- **Qué escribe:** `C:\boot.img` por defecto, o la ruta que se pase con `-p`.
- **Qué no hace:** no compara GUID, no calcula hash, no hace backup ni readback.
- **Después:** reinicia o apaga.
- `sdd.exe` con `sdd.conf` escribe cualquier archivo en cualquier partición (`_boot`, `_boot_a`, `sdaNN`). El propio archivo dice que no tiene comprobaciones de seguridad: https://raw.githubusercontent.com/n00b69/woa-helper/main/app/src/main/assets/sdd.conf

### Proyectos SD855 (SM8150)

| Dispositivo | Particionado (Windows/ESP) | Arranque dual | Fuente |
| --- | --- | --- | --- |
| Samsung Galaxy Fold 1 (winner, SM-F900F) | Parted en TWRP modificado sobre `/dev/block/sda`: borra userdata y crea `esp` (fat32, 9730MB–10.2GB) y `win` (ntfs, 10.2GB–300GB); después recrea userdata y hace Format Data. Desde el PC: gdisk `r,c,y,w`, diskpart, DISM, bcdboot y testsigning. | Magisk y WOA Helper (desactivando «backup when none is detected (Windows)», que según la guía no funciona en el Fold). La copia de boot y la carpeta `sta` se copian desde TWRP a la raíz de `win`. Windows → Android con `sta.exe`; Android → Windows con Quickboot. Sin notas sobre Knox ni vbmeta. | https://github.com/n00b69/woa-winner · [1-partition](https://raw.githubusercontent.com/n00b69/woa-winner/main/guide/1-partition.md) · [2-install](https://raw.githubusercontent.com/n00b69/woa-winner/main/guide/2-install.md) · [dualboot](https://raw.githubusercontent.com/n00b69/woa-winner/main/guide/dualboot.md) |
| OnePlus 7 Pro / 7T Pro (guacamole/hotdog, A/B) | Parted: userdata 7971MB–64GB, `esp` 64–64.3GB, `win` hasta el final. Antes: `fixgpt`, copia de fsg/fsc/modemst y `pull` de `boot_a`. | Dos métodos: (1) WOA Helper con StA, rehaciendo la copia de boot tras cada cambio de ROM; (2) **DBKP**, que parchea el kernel Android para incluir la UEFI y elige el sistema con el alert slider. Se escribe en `boot_a` y `boot_b` con fastboot. | https://github.com/n00b69/woa-op7 · [1-partition](https://raw.githubusercontent.com/n00b69/woa-op7/main/guide/1-partition.md) · [dualboot-selection2](https://raw.githubusercontent.com/n00b69/woa-op7/main/guide/dualboot-selection2.md) · [dbkp](https://raw.githubusercontent.com/n00b69/woa-op7/main/guide/dbkp.md) |
| Xiaomi Mi 9 (cepheus, sin A/B) | `sgdisk --resize-table 64`; userdata 2080MB–70GB, `esp` 70–70.3GB, `win` hasta el final. | WOA Helper clásico (copia en `/sdcard/Windows`, que es C:\) o DBKP con el botón del asistente. | https://github.com/n00b69/woa-cepheus · [1-partition](https://raw.githubusercontent.com/n00b69/woa-cepheus/main/guide/1-partition.md) · [dualboot](https://raw.githubusercontent.com/n00b69/woa-cepheus/main/guide/dualboot.md) |
| Xiaomi Mi 9T Pro / K20 Pro (raphael) | Como cepheus, con userdata hasta 64GB; `mkfs.ntfs -L WINRAPHAEL`. | WOA Helper con StA. | https://github.com/new-WoA-Raphael/woa-raphael · [1-partition](https://raw.githubusercontent.com/new-WoA-Raphael/woa-raphael/main/guide/1-partition.md) · [4-dualboot](https://raw.githubusercontent.com/new-WoA-Raphael/woa-raphael/main/guide/4-dualboot.md) |

- **DualBootKernelPatcher:** https://github.com/Project-Aloha/DualBootKernelPatcher (MIT).
  - Inyecta un shellcode en la cabecera del kernel Linux que salta a la UEFI según una condición del dispositivo. Documentación: https://aloha.firmware.icu/DualBoot/Introduction.html y https://aloha.firmware.icu/DualBoot/ShellCode.html
  - Solo hay shellcodes para SM8150 Hotdog, Cepheus y Nabu. **No existe para SM8350 ni para Samsung.**
- **Lista de guías de Aloha:** https://aloha.firmware.icu/InstallationGuides/GuidesCollection.html. Tiene 12 equipos SM8150; el único Samsung es winner y no aparece q2q.

### Particularidades de Samsung (evidencia del repositorio y de las guías)

- **Sin A/B:** `ro.boot.slot_suffix` está vacío (`docs/current-firmware.md`). Por tanto boot es `by-name/boot` sin sufijo.
- **Nodo de boot:** en este equipo es `/dev/block/sda19`, de 100663296 bytes. Fuentes:
  - `docs/gpu-agent-handoff-20261012.md` (`boot -> /dev/block/sda19`).
  - `scripts/q2q_tree_acpi_trial.py` (`readlink -f /dev/block/by-name/boot`).
  - `scripts/q2q_qcdx_pep_ring_trial.py` (dd acotado a `/dev/block/by-name/boot`).
  - La GPT validada en `docs/partition-plan.md` (entrada 19 `boot`, LBA 99824–124399).
- **Formato de boot:** cabecera Android v3 (`docs/uefi.md`). La UEFI Mu q2q también se empaqueta como imagen de boot v3. Las dos empiezan por `ANDROID!`, así que solo el hash las distingue.
- **AVB:**
  - vbmeta ya está sustituido por un AVB0 de 256 bytes (`docs/recovery.md`), y el bootloader informa `orange` / vbmeta `unlocked`.
  - El boot de stock firmado y uno parcheado por Magisk deberían arrancar con ese vbmeta, pero **no se ha probado One UI tras los cambios** (`docs/dualboot.md`, `docs/milestones.md`).
- **Knox:** ya está disparado por el bootloader desbloqueado y los binarios propios. Nada de esto lo cambia.
- **Odin:** las guías Samsung (winner) no usan Odin para cambiar de sistema. Con TWRP basta `dd` en boot.

## 2. Qué se adaptó (preparado)

| Componente | Ruta | Detalle |
| --- | --- | --- |
| Back end root | `android/assets/q2q_dualboot.sh` (SHA-256 `3488c7c22e574e74ce142ce6d471eb3c5b57c32f84577e4b222c9a47abb20394`) | Acciones `check`, `status`, `backup`, `quickboot`, `restore`, `mount-ro`, `umount`, `list-uefi` y `list-backups`. Detalle debajo de la tabla. |
| App | `android/` (Java sin AndroidX) | Comprueba `Build.MODEL == SM-F926B` y `Build.DEVICE == q2q` antes de mostrar acciones. Extrae el back end y **rechaza ejecutarlo si su SHA-256 no coincide con el fijado en la compilación**. Pide confirmación para cada escritura. Usa `su --mount-master` y, si no existe, `su`. |
| APK | `build/woa-helper-q2q-20261124T115604Z/woa-helper-q2q-0.1.0-q2q-testsigned.apk` (SHA-256 `d8767742c096a8323b9837a91cb3edb059ed80862d2ee1b59562b6037480a0bd`) | Compilado sin conexión con `build_apk.py` (aapt2, javac, d8, zipalign y apksigner de build-tools 36.0.0, android-36). Firma v3 con la clave de pruebas del proyecto `build/woa-helper-q2q-testkey/q2q-apk-test.p12`, certificado SHA-256 `cd3bd2cf…acf88`. minSdk 30, targetSdk 35. |
| Herramienta Windows | `windows/q2q_switch_to_android.c` (SHA-256 `a35112c1…8018`), `build/q2q-switch-to-android-20261124T115923Z/` | ARM64 `2fb713bb17f4e4e264a386181d9dd21dc40bd7faf58b3721fd0f9bdb62f1c91b` (no se ha ejecutado). x64 `185c9aed…78e5`, que solo admite `--self-test`: pasó, y el resto de operaciones se rechaza con el código 50. Detalle debajo de la tabla. |
| Test del back end | `tests/test_backend.sh` | 23 casos con dispositivos simulados por archivos. Pasa con mksh (la shell de Android) y con dash en WSL. No sustituye una prueba en el teléfono (toybox, SELinux, tmpfs). |

### Garantías del back end

- **Dispositivo:** exige `ro.product.model=SM-F926B`, `ro.product.device=q2q`, un bootloader que empiece por `F926B` y ningún sufijo de slot.
- **Boot:** se resuelve por nombre (`/dev/block/by-name/boot`) y debe coincidir con `/dev/block/sda19`, `PARTNAME=boot`, partición 19 y 100663296 bytes.
- **Única escritura:** `write_boot`, que solo escribe boot.
- **Imagen:**
  - Empieza por `ANDROID!`, ocupa como mucho el tamaño de la partición y es múltiplo de 4096.
  - Su SHA-256 coincide con el archivo `.sha256` que la acompaña.
  - Se copia a `/dev` (tmpfs) y se rellena con ceros hasta el tamaño exacto de boot.
- **Antes de escribir:** copia completa del boot actual en `/data/media/0/WOAHelperQ2Q/backups/` con su `.sha256`, comprobando que el hash del archivo coincide con el de la partición.
- **Escritura y comprobación:** `dd bs=4096 count=24576 conv=fsync`, `sync` y **un único hash completo** de la partición.
- **Reinicio:** solo si ese hash coincide (`svc power reboot`).
- **Windows:** se monta **solo en lectura** con el driver NTFS del kernel. El kernel de stock tiene `CONFIG_NTFS_FS=y` sin `CONFIG_NTFS_RW`, comprobado en el IKCONFIG de `firmware/extracted/boot.img`. Se monta en `/mnt/woaq2q/win` tras comprobar `by-name/win`, `/dev/block/sda38`, `PARTNAME=win` y 178244268032 bytes.
- **Lo que nunca abre:** misc, vbmeta, recovery, userdata en bruto, las particiones del módem ni la GPT. Tampoco incluye la copia de módem/EFS que hace el original.

### Garantías de la herramienta Windows

- **Equipo:** SMBIOS Samsung / Galaxy Z Fold3, y el Windows en ejecución con etiqueta WINQ2Q y una extensión exacta en el offset y tamaño de win.
- **Unicidad:**
  - Recorre todos los discos.
  - Exige **una sola** entrada cuyo nombre empiece por `boot` y una sola con el GUID de boot.
  - Esa entrada debe estar en el disco del Windows en ejecución.
- **Disco:** `BusTypeUfs` no extraíble, sectores de 4096, 255345033216 bytes y una GPT de 38 entradas con boot, esp y win exactos (nombre, GUID único, GUID de tipo, offset y tamaño).
- **Imagen:**
  - Es Android, no mayor que la partición y múltiplo de 4096.
  - Su SHA-256 es el de `--sha256`.
  - No es la UEFI EU3e.
- **Copia offline:** escribe `C:\q2q-dualboot\backups\boot-before-<UTC>.img` y su `.sha256` con `CREATE_NEW`, y relee el archivo para comprobarlo.
- **Escritura:**
  - Vuelve a validar el disco justo antes de escribir.
  - Escribe por bloques de 1 MiB dentro de los límites de boot y hace flush.
  - Calcula **un único hash completo** de la partición.
  - Reinicia normalmente, sin forzar, solo con `--reboot`.
- **Modo de solo lectura:** `--identify` para comprobar antes de escribir.

## 3. Uso previsto (cuando se autorice probarlo)

1. **Android → Windows:**
   - Copiar la UEFI de 100663296 bytes y su `.sha256` (por ejemplo, EU3e `build/q2q-release-uefi-20261123T135203Z/q2q-release-uefi-20261123T135203Z-boot-partition.img`, `e445d308…`) a `/sdcard/WOAHelperQ2Q/UEFI/`.
   - En la app: «Copia del boot Android» y después «Quickboot a Windows».
2. **Windows → Android** (en el Windows del teléfono, como administrador):
   - Ejecutar primero `q2q_switch_to_android-arm64.exe --identify`.
   - Después: `q2q_switch_to_android-arm64.exe --image C:\q2q-dualboot\android-boot.img --sha256 <hash> --reboot`.
3. **Volver a Android si algo falla:** desde TWRP con el flasher del proyecto, usando la copia de `backups/` o `firmware/extracted/boot.img` (stock `192c3d57…`).

## 4. Cómo encaja con el arranque dual del usuario — **PENDIENTE de que el usuario lo explique**

- **[PENDIENTE] Qué Android arranca:** One UI de stock con el boot `192c3d57` o un boot parcheado (Magisk, KernelSU…). Hace falta su imagen real y su hash. El repositorio **no contiene ningún boot de Magisk**; solo el de stock (`firmware/extracted/boot.img` = 192c3d57, igual que la copia original del teléfono según `docs/recovery.md`). La copia original `backups/boot-20260929T183316Z/boot.img` no está en este PC.
- **[PENDIENTE] Root en Android:** la app exige `su`. Sin root no puede hacer nada y no intenta ningún método alternativo.
- **[PENDIENTE] Cómo cambia hoy de sistema:** flasheo en TWRP, Odin u otro método. ¿Conserva TWRP en recovery?
- **[PENDIENTE] Dónde guardar el boot Android para el camino Windows → Android.** La app monta Windows solo en lectura y no escribe en la ESP, así que no puede dejar `C:\boot.img` como hace el original. Opciones:
  - (a) copiarlo desde el host o desde TWRP a `C:\q2q-dualboot\` (flujo offline del proyecto);
  - (b) autorizar a la app a escribir un archivo en la ESP (FAT, montaje RW del kernel), que cambiaría la regla «solo boot»;
  - (c) volver desde Windows a TWRP con el retorno existente y flashear Android allí.
- **[PENDIENTE] UEFI admitidas:** ¿solo EU3e (la fijada) o también otras con su `.sha256`? Hoy se admite cualquiera con `.sha256` y se avisa si no es EU3e.
- **[PENDIENTE] Layout de userdata:** el plan del repositorio usa sda36 de 56 GiB en F2FS, formateado en TWRP. Confirmar que One UI arranca y cifra esa partición. Si el usuario usa otro layout, solo cambian las constantes del back end; boot, win y esp quedan igual.

## 5. Lo que falta

1. Instalar el APK y probar, en este orden: `check`, `status`, `backup`, `mount-ro` y `umount`; después `quickboot` y `restore`. Requiere el teléfono en Android con root, algo que nunca se ha probado en este equipo con el TWRP y el vbmeta actuales.
2. Comprobar en el teléfono que toybox tiene `truncate`, `mktemp -d`, `head -c`, `tail -c +N`, `blockdev` y `sha256sum`; que `/dev` es tmpfs; y que SELinux permite al dominio de su hacer `dd` en sda19 y crear archivos en `/dev`.
3. Comprobar que el reinicio normal desde Android arranca la partición boot y no recovery. Si el BCB de `misc` estuviera armado por un retorno del autotesteo, arrancaría TWRP.
4. Lado Windows: ejecutar `--identify` en el teléfono para confirmar `BusTypeUfs`, la geometría y la GPT tal como las ve Windows. No se ha ejecutado nunca. Si el bus no es UFS, la herramienta se niega a escribir y habrá que revisar la comprobación con esa evidencia.
5. Decidir el transporte del boot Android a Windows (punto 4 de la sección anterior) y, si se quiere, un acceso directo en el escritorio.
6. Opcional: atajos rápidos o widget, y textos en otros idiomas, como el original.

## 6. Riesgos

- **Android nunca ha arrancado** en este equipo tras TWRP, el vbmeta AVB0 y el Format Data. El primer arranque de One UI puede fallar o reformatear datos; eso no depende de esta app.
- **El cambio de boot interfiere con la automatización del puerto.**
  - Los ensayos esperan boot19 = EU3e, y los retornos Windows → TWRP comprueban ese baseline antes de escribir (rechazan con otro contenido).
  - Usar la app o la herramienta cambia boot: coordinar con el agente que usa el teléfono.
- **Boot sin arrancable:** una escritura parcial dejaría boot sin un sistema arrancable. Las dos herramientas hacen copia antes, comprueban el hash y no reinician si falla. La recuperación sigue siendo TWRP (recovery intacto) con el flasher del proyecto.
- **Fuera de alcance:** el back end Android escribe archivos en `/sdcard` (copias y registro), pero nunca en una partición distinta de boot.
- **Herramienta Windows:**
  - Escribe en crudo en el mismo disco que el Windows en ejecución, igual que el servicio `Q2qRecoveryReturn` ya probado. Un error de identidad sería grave; por eso exige nombre, GUID, tipo, límites, unicidad, bus UFS y el disco del sistema en ejecución.
  - Las comprobaciones de `BusTypeUfs` y del tamaño de sector no se han verificado en ejecución.
- **Montaje de NTFS:** el driver de solo lectura del kernel 5.4 es el NTFS antiguo. Puede negarse a montar un volumen con hibernación o inicio rápido activos. Es seguro, porque nunca se monta en escritura, pero puede no funcionar.
- **Clave de firma:** la clave es de pruebas. No usarla para distribuir.

## 7. Versión 0.2.0 (2026-11-26): UEFI diaria 0bf3453a con datos y sensores

**Estado: preparada solo en el PC, sin instalar ni ejecutar en el teléfono.**

### Qué cambia

- **Motivo:** el paso Android → Windows escribía EU3e e445d308, con la que Windows no tiene datos móviles (sin PAS 15) ni sensores (sin SCSS/SEN2).
- **Back end** `android/assets/q2q_dualboot.sh` (SHA-256 `8797110900450a90962dbb4862a320feff9fa2b53048c1b831ce6fd86d177a1b`):
  - Nueva constante `DAILY_UEFI_SHA` = **0bf3453a** (`build/q2q-release-uefi-20261126T160754Z`, ffb541c6 + Q2QARPC/Q2QSCSN/Q2QSEN2). `EU3E_UEFI_SHA` se conserva como reserva.
  - Nueva acción `quickboot-pinned daily|eu3e [--reboot]`: exige **exactamente una** imagen en `/sdcard/WOAHelperQ2Q/UEFI/` cuyo `.sha256` sea el hash fijado y que mida 100663296 bytes. Después sigue el camino de `quickboot` sin cambios: hash del propio archivo, cabecera `ANDROID!`, staging en tmpfs, copia previa del boot con su hash, `dd` exacto con `conv=fsync` y **un único hash de readback**; solo reinicia si coincide.
  - `status` añade `BOOT_UEFI daily-data-sensors | eu3e-fallback | other`. `quickboot` indica qué UEFI se escribió.
  - El resto (identidad, resolución de boot por nombre/nodo/PARTNAME/tamaño, copias, montaje solo lectura) no cambia.
- **App** (Java): botones «Quickboot a Windows (diario: datos + sensores)», «Quickboot a Windows (reserva EU3e, sin datos ni sensores)» y «Quickboot con otra UEFI (avanzado)» (el selector anterior). versionCode 2, versionName 0.2.0-q2q.
- **APK** `build/woa-helper-q2q-20261126T183624Z/woa-helper-q2q-0.2.0-q2q-testsigned.apk`, SHA-256 **`d45a9aefbcfe4a7365be54b3f3386453d959934a26c59c6734ec0de8d0b68260`**. Misma clave de pruebas y mismo certificado que 0.1.0 (`cd3bd2cf…acf88`, firma v3), así que se instala encima con `adb install -r`.
- **Sidecar** para el teléfono: `build/woa-helper-q2q-20261126T183624Z/stage-uefi/daily-0bf3453a.img.sha256`.
- **Lado Windows:** sin cambios. La herramienta (2fb713bb) y el agente (`q2q\DualbootAgent`) solo escriben el boot de Android (Magisk 2e6b41fd); no escriben ninguna UEFI.
- **Comprobado en el PC:** `tests/test_backend.sh` con mksh (WSL): 32 casos, ALL PASS. Los 9 nuevos cubren `quickboot-pinned daily/eu3e`, el rechazo de una acción desconocida, de dos candidatas y de una imagen manipulada, las etiquetas de `status` y su código de salida. Esto no acredita el comportamiento en el teléfono.

### Instalación (cuando el teléfono esté en Android con depuración USB)

1. **Revalidar** con `adb devices -l` y `adb shell getprop` (SM-F926B / q2q / F926B…). Comprobar que `su` da uid 0.
2. **Instalar encima:** `adb install -r build/woa-helper-q2q-20261126T183624Z/woa-helper-q2q-0.2.0-q2q-testsigned.apk`.
3. **Subir la UEFI diaria** a los datos de la app:
   - `adb push build/q2q-release-uefi-20261126T160754Z/q2q-release-uefi-20261126T160754Z-boot-partition.img /sdcard/WOAHelperQ2Q/UEFI/daily-0bf3453a.img`
   - `adb push build/woa-helper-q2q-20261126T183624Z/stage-uefi/daily-0bf3453a.img.sha256 /sdcard/WOAHelperQ2Q/UEFI/`
   - Comprobar una vez `sha256sum /sdcard/WOAHelperQ2Q/UEFI/daily-0bf3453a.img` = 0bf3453a….
   - Dejar `eu3e-e445d308.img` y su `.sha256` como reserva.
4. **Comprobaciones de solo lectura:** abrir la app y pulsar «Comprobar dispositivo y estado», o ejecutar el back end con `su` desde tmpfs con hash comprobado, como el 2026-11-24. Se espera `DEVICE_OK`, `BOOT_OK`, `BOOT_CONTENT android`.

### Prueba

1. Con Android arrancado, pulsar «Quickboot a Windows (diario: datos + sensores)». La app pide una confirmación; también vale `quickboot-pinned daily --reboot` por `adb shell su`.
2. **Resultado esperado del back end:**
   - `BACKUP_OK …/android-boot-<UTC>.img 2e6b41fd…`
   - `READBACK_OK 0bf3453a…`
   - `UEFI daily 0bf3453a (mobile data + sensors)`
   - reinicio a Windows.
   - Si falla el readback, **no reiniciar** y restaurar la copia («Restaurar boot Android»).
3. **En Windows (observación del usuario):**
   - Sensores (rotación automática, brújula) a los ~30 s.
   - Datos móviles por la X60 a los ~2 min, **si** el marcador `ESP:\q2q\ipa-pil.once` estaba armado (lo rearma el servicio tras cada arranque bueno; Android no lo toca).
   - Si no hay datos: `build/q2q-dataup-persist-20261126/rearm-data-marker.ps1` como administrador y reiniciar.
4. **Vuelta:** «Switch to Android» del escritorio de Windows (Magisk 2e6b41fd, un readback).
5. **Evidencia:** en la siguiente visita a TWRP, leer `C:\Windows\Q2qDataUp\` y `C:\Windows\Q2qSensUp\` (logs del servicio) y `/sdcard/WOAHelperQ2Q/log.txt`.

### Rollback

- **Volver a 0.1.0:** `adb install -r -d build/woa-helper-q2q-20261124T115604Z/woa-helper-q2q-0.1.0-q2q-testsigned.apk`.
- **Boot:** cualquier copia de `/sdcard/WOAHelperQ2Q/backups/` con «Restaurar boot Android», o desde TWRP con el flasher del proyecto.

## 8. Versión 0.3.0 (2026-12-06): UEFI diaria tz1 43c95c66

- **Motivo:** el botón diario seguía escribiendo 0bf3453a (sin el voto de raíles del vídeo USB-C ni las zonas térmicas).
- **Back end** (SHA-256 `5fcb17b5…`): `DAILY_UEFI_SHA` = **43c95c66** (`build/q2q-release-uefi-20261206T134627Z`, l1v2 + SSDT Q2QTZ). Nada más cambia; `tests/test_backend.sh` ALL PASS (WSL).
- **APK** `build/woa-helper-q2q-20261206T145711Z/woa-helper-q2q-0.3.0-q2q-testsigned.apk` **f5f52505**, versionCode 3, misma clave de pruebas.
- **Instalado [A]:** `adb install -r` en Android; `/data/media/0/WOAHelperQ2Q/UEFI/daily-tz1-43c95c66.img` + `.sha256` (u0_a305:media_rw, 660, contexto como la anterior), un hash = 43c95c66. `list-uefi` del back end instalado: una sola imagen con el hash fijado. `daily-0bf3453a.img` y EU3e quedan como reserva (no coinciden con el pin diario).

## 9. Versión 0.8.0-q2q (2026-12-18): UEFI diaria cam3 4918dd5b

- **Motivo:** alinear el botón diario de Android con la UEFI `cam3` (`4918dd5b`, `rr4` + `SSDT-Q2QCAMP` + `SSDT-Q2QCAM3`) para conservar el menú Vol+ `Reboot to recovery (TWRP)`, la restauración automática de marcadores `\q2q\*.once` (IPA y SPSS/huella) y las tablas ACPI de cámaras al alternar entre Android y Windows.
- **Back end:** `DAILY_UEFI_SHA` = **`4918dd5bbac6c831e73b6b9d481500b996dc77acdd10e013cf92057e0cb28a10`** (`build/q2q-release-uefi-cam3-20261217T042409Z`). `EU3E_UEFI_SHA` (`e445d308`) se conserva como reserva.
- **App:** `versionCode="9"`, `versionName="0.8.0-q2q"`, misma clave de pruebas (`adb install -r`).
- **Imagen en Android:** `/data/media/0/WOAHelperQ2Q/UEFI/daily-cam3-4918dd5b.img` + `.sha256`; las copias `daily-*` antiguas se archivan en `UEFI/archive/` para mantener una sola candidata diaria.
