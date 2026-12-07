// Microphone probe for the q2q Android ground truth (2026-12-07): records from one AudioSource into memory only
// (nothing is written anywhere) and prints the RMS/peak of every 250 ms block. Run as root through app_process:
//   CLASSPATH=/dev/q2qmic/rec.dex app_process /dev Rec <source> <seconds> [rate]
// source: 1 MIC, 5 CAMCORDER, 6 VOICE_RECOGNITION, 7 VOICE_COMMUNICATION, 9 UNPROCESSED
import android.media.AudioFormat;
import android.media.AudioRecord;

public class Rec {
    public static void main(String[] a) throws Exception {
        int src = a.length > 0 ? Integer.parseInt(a[0]) : 1;
        int secs = a.length > 1 ? Integer.parseInt(a[1]) : 10;
        int rate = a.length > 2 ? Integer.parseInt(a[2]) : 48000;
        int ch = AudioFormat.CHANNEL_IN_MONO, fmt = AudioFormat.ENCODING_PCM_16BIT;
        int min = AudioRecord.getMinBufferSize(rate, ch, fmt);
        AudioRecord r = new AudioRecord(src, rate, ch, fmt, Math.max(min, rate));
        System.out.println("REC init state=" + r.getState() + " src=" + src + " rate=" + rate + " min=" + min);
        if (r.getState() != AudioRecord.STATE_INITIALIZED) { System.out.println("REC FAIL init"); return; }
        r.startRecording();
        System.out.println("REC recording state=" + r.getRecordingState() + " t=" + System.currentTimeMillis());
        short[] b = new short[rate / 4];
        long end = System.currentTimeMillis() + secs * 1000L;
        int blk = 0;
        while (System.currentTimeMillis() < end) {
            int n = r.read(b, 0, b.length);
            if (n <= 0) { System.out.println("REC read " + n); Thread.sleep(50); continue; }
            double s = 0; int pk = 0, nz = 0;
            for (int i = 0; i < n; i++) { int v = b[i]; s += (double) v * v; if (Math.abs(v) > pk) pk = Math.abs(v); if (v != 0) nz++; }
            System.out.println(String.format("REC blk %d n %d rms %.1f peak %d nonzero %d", blk++, n, Math.sqrt(s / n), pk, nz));
        }
        r.stop(); r.release();
        System.out.println("REC done t=" + System.currentTimeMillis());
    }
}
