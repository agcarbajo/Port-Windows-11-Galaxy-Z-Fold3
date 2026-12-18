/*
 * WOA Helper q2q - minimal dual-boot helper for the Samsung Galaxy Z Fold3 (SM-F926B, q2q).
 *
 * Adapted from WOA Helper (https://github.com/n00b69/woa-helper) by KuatoDev, Halal Beef,
 * Bibarub, Marius586, Victoria Freeman, M2K (remtrik), the sog (n00b69) and contributors,
 * under the WOA Helper License 1.0 (see LICENSE and NOTICE.md). Only the quickboot,
 * boot backup/restore and Windows mount features are kept; all disk work is done by the
 * pinned root back end assets/q2q_dualboot.sh, which only ever writes the `boot` partition.
 */
package com.woa.helper.q2q;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Typeface;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.util.ArrayList;
import java.util.List;

public class MainActivity extends Activity {
    static final String MODEL = "SM-F926B";
    static final String DEVICE = "q2q";

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final List<Button> actions = new ArrayList<>();
    private TextView log;
    private RootShell shell;
    private volatile boolean busy;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("WOA Helper q2q " + BuildInfo.VERSION);
        title.setTextSize(20);
        root.addView(title);

        TextView note = new TextView(this);
        note.setText("Galaxy Z Fold3 (SM-F926B). Solo escribe la particion boot. "
                + "Basado en WOA Helper (github.com/n00b69/woa-helper).");
        root.addView(note);

        if (!MODEL.equals(Build.MODEL) || !DEVICE.equals(Build.DEVICE)) {
            TextView refuse = new TextView(this);
            refuse.setText("\nDispositivo no soportado: " + Build.MODEL + " / " + Build.DEVICE
                    + ".\nEsta app solo funciona en " + MODEL + " / " + DEVICE + ". No se ha hecho nada.");
            root.addView(refuse);
            setContentView(root);
            return;
        }

        addAction(root, "Comprobar dispositivo y estado", v -> run("status"));
        addAction(root, "Copia del boot Android", v -> confirm(
                "Copiar el boot actual (Android) a /sdcard/WOAHelperQ2Q/backups?", () -> run("backup")));
        addAction(root, "Quickboot a Windows (diario: datos + sensores)", v -> confirm(
                "Se hara copia del boot actual, se escribira la UEFI diaria cam3 4918dd5b (GPU, tactil, Wi-Fi/BT, USB/HDMI, datos, sensores, audio/mic, eSIM, huella, entrada 'Reboot to recovery', camaras Stage 3b/4) "
                        + "en boot (con verificacion del hash) y se reiniciara a Windows.",
                () -> run("quickboot-pinned", "daily", "--reboot")));
        addAction(root, "Quickboot a Windows (reserva EU3e, sin datos ni sensores)", v -> confirm(
                "Reserva: la UEFI EU3e e445d308 arranca Windows pero SIN datos moviles ni sensores. "
                        + "Se hara copia del boot actual, se escribira en boot (con verificacion del hash) "
                        + "y se reiniciara a Windows.",
                () -> run("quickboot-pinned", "eu3e", "--reboot")));
        addAction(root, "Quickboot con otra UEFI (avanzado)", v -> pick("list-uefi", "Elegir UEFI (/sdcard/WOAHelperQ2Q/UEFI)",
                name -> confirm("Se hara copia del boot actual, se escribira " + name
                        + " en boot (con verificacion del hash) y se reiniciara a Windows. "
                        + "Si no es una UEFI fijada, es bajo tu responsabilidad.",
                        () -> run("quickboot", name, "--reboot"))));
        addAction(root, "Restaurar boot Android", v -> pick("list-backups", "Elegir copia Android",
                name -> confirm("Se hara copia del boot actual y se escribira " + name
                        + " en boot (con verificacion del hash). No se reinicia.", () -> run("restore", name))));
        addAction(root, "Montar Windows (solo lectura)", v -> run("mount-ro"));
        addAction(root, "Desmontar Windows", v -> run("umount"));

        log = new TextView(this);
        log.setTypeface(Typeface.MONOSPACE);
        log.setTextIsSelectable(true);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(log);
        root.addView(scroll, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f));
        setContentView(root);

        try {
            shell = RootShell.create(this);
            run("check");
        } catch (Exception e) {
            append("Back end rechazado: " + e.getMessage());
            setEnabled(false);
        }
    }

    private interface Picked {
        void on(String name);
    }

    private void addAction(LinearLayout root, String text, View.OnClickListener l) {
        Button b = new Button(this);
        b.setText(text);
        b.setAllCaps(false);
        b.setOnClickListener(l);
        actions.add(b);
        root.addView(b);
    }

    private void setEnabled(boolean enabled) {
        for (Button b : actions) b.setEnabled(enabled);
    }

    private void append(String s) {
        log.append(s.endsWith("\n") ? s : s + "\n");
    }

    private void confirm(String message, Runnable yes) {
        new AlertDialog.Builder(this).setTitle("Confirmar").setMessage(message)
                .setPositiveButton("Si", (d, w) -> yes.run())
                .setNegativeButton("No", null).show();
    }

    private void pick(String listAction, String title, Picked picked) {
        if (busy || shell == null) return;
        busy = true;
        setEnabled(false);
        new Thread(() -> {
            RootShell.Result r = shell.run(listAction);
            List<String> names = new ArrayList<>();
            List<String> labels = new ArrayList<>();
            for (String line : r.output.split("\n")) {
                String[] f = line.trim().split(" +");
                if (f.length == 4 && f[0].equals("ITEM")) {
                    names.add(f[1]);
                    labels.add(f[1] + "\n  sha256 " + f[2].substring(0, 16) + "...  " + f[3] + " B");
                }
            }
            ui.post(() -> {
                busy = false;
                setEnabled(true);
                if (r.code != 0) {
                    append(r.output);
                    return;
                }
                if (names.isEmpty()) {
                    append("No hay imagenes .img con su .sha256 en esa carpeta.");
                    return;
                }
                new AlertDialog.Builder(this).setTitle(title)
                        .setItems(labels.toArray(new String[0]), (d, which) -> picked.on(names.get(which)))
                        .setNegativeButton("Cancelar", null).show();
            });
        }).start();
    }

    private void run(String action, String... args) {
        if (busy || shell == null) return;
        busy = true;
        setEnabled(false);
        append("$ " + action + (args.length > 0 ? " " + String.join(" ", args) : ""));
        new Thread(() -> {
            RootShell.Result r = shell.run(action, args);
            ui.post(() -> {
                append(r.output);
                append("[codigo " + r.code + "]");
                busy = false;
                setEnabled(true);
            });
        }).start();
    }
}
