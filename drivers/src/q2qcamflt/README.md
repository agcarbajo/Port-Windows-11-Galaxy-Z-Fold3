# q2qcamflt — Fold3 Camera Platform Upper Filter (`ACPI\QCOM1A32`)

KMDF upper filter attached to Qualcomm's Spectra 580 camera platform device (`qccamplatform8350.sys`) on the Galaxy Z Fold3 (`SM-F926B` / `q2q`).

## Role

- Wraps the private control callback table returned by `IOCTL 0x002326A7` (`GET_PRIVATE_CONTROL_FUNCTION_TABLE`).
- Manages reference-counted board-specific camera power rails (`s2mpb02` main/sub PMICs over bit-banged I2C), the `pca953x@22` GPIO expander (pin 21 for the inner under-display camera), and sensor reset GPIOs on `CAMP_I2C_INIT` / `CAMP_I2C_DEINIT`.
- Directly gates the SM8350 MMIO clocks for `cam_cc_csiphy4`/`csi4phytimer` (rear ultrawide) and `cam_cc_csiphy5`/`csi5phytimer` (cover front), which are absent from the reference PEP table.
- Emulates virtual I2C masters `4` (QUP SE11, rear telephoto `HI1337`) and `5` (QUP SE6, inner under-display `IMX374`, disabling burst coalescing for its 341-entry MCU SRAM initialization writes).
- Publishes `HKLM\SYSTEM\CurrentControlSet\Services\Q2qA660Pnp\Live\UdcMaskActive` (`1` / `0`) when the inner under-display camera opens or closes, coordinating the inner OLED self-mask in [`q2qa660`](../q2qa660).

See [`research/cameras.md`](../../../research/cameras.md) for the hardware map and current bring-up status.
