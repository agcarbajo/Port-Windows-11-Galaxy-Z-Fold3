/*
 * WOA Helper q2q - root runner for the q2q dual-boot back end.
 * Derived from the ShellManager idea of WOA Helper (https://github.com/n00b69/woa-helper,
 * WOA Helper License 1.0, see LICENSE and NOTICE.md); rewritten without libsu so the
 * APK can be built offline with the plain Android SDK build tools.
 */
package com.woa.helper.q2q;

import android.content.Context;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.regex.Pattern;

final class RootShell {
    static final class Result {
        final int code;
        final String output;

        Result(int code, String output) {
            this.code = code;
            this.output = output;
        }
    }

    private static final Pattern ACTION = Pattern.compile("[a-z-]{2,16}");
    private static final Pattern ARG = Pattern.compile("[A-Za-z0-9][A-Za-z0-9._-]{0,127}|--reboot");

    private final File script;

    private RootShell(File script) {
        this.script = script;
    }

    /** Extracts the bundled back end and refuses to run it unless its SHA-256 matches the build pin. */
    static RootShell create(Context context) throws Exception {
        byte[] data;
        try (InputStream in = context.getAssets().open("q2q_dualboot.sh")) {
            data = readAll(in);
        }
        String sha = sha256(data);
        if (!sha.equals(BuildInfo.SCRIPT_SHA256)) {
            throw new SecurityException("q2q_dualboot.sh hash " + sha + " != pinned " + BuildInfo.SCRIPT_SHA256);
        }
        File out = new File(context.getFilesDir(), "q2q_dualboot.sh");
        if (out.exists() && !out.delete()) throw new SecurityException("cannot replace " + out);
        try (OutputStream os = new FileOutputStream(out, false)) {
            os.write(data);
        }
        if (!out.setReadable(false, false) || !out.setReadable(true, true) || !out.setWritable(false, false)) {
            throw new SecurityException("cannot set permissions on " + out);
        }
        if (!sha256(readAll(new java.io.FileInputStream(out))).equals(sha)) {
            throw new SecurityException("extracted script differs from asset");
        }
        return new RootShell(out);
    }

    /** Runs one action of the back end as root (mount-master namespace when the su supports it). */
    Result run(String action, String... args) {
        if (!ACTION.matcher(action).matches()) return new Result(-1, "invalid action");
        StringBuilder cmd = new StringBuilder("exec /system/bin/sh '").append(script.getAbsolutePath()).append("' ").append(action);
        for (String a : args) {
            if (!ARG.matcher(a).matches()) return new Result(-1, "invalid argument: " + a);
            cmd.append(" '").append(a).append('\'');
        }
        cmd.append('\n');
        Result r = exec(new String[]{"su", "--mount-master"}, cmd.toString());
        if (r.code == 127 || r.output.contains("unrecognized option") || r.output.contains("invalid option")) {
            r = exec(new String[]{"su"}, cmd.toString());
        }
        return r;
    }

    private static Result exec(String[] argv, String stdin) {
        try {
            Process p = new ProcessBuilder(argv).redirectErrorStream(true).start();
            try (OutputStream os = p.getOutputStream()) {
                os.write(stdin.getBytes(StandardCharsets.UTF_8));
            }
            String out;
            try (InputStream in = p.getInputStream()) {
                out = new String(readAll(in), StandardCharsets.UTF_8);
            }
            return new Result(p.waitFor(), out);
        } catch (Exception e) {
            return new Result(127, "su not available: " + e);
        }
    }

    static byte[] readAll(InputStream in) throws java.io.IOException {
        ByteArrayOutputStream bo = new ByteArrayOutputStream();
        byte[] buf = new byte[65536];
        int n;
        while ((n = in.read(buf)) > 0) bo.write(buf, 0, n);
        in.close();
        return bo.toByteArray();
    }

    static String sha256(byte[] data) throws Exception {
        byte[] d = MessageDigest.getInstance("SHA-256").digest(data);
        StringBuilder sb = new StringBuilder();
        for (byte b : d) sb.append(String.format("%02x", b & 0xff));
        return sb.toString();
    }
}
