package com.peppe.palcodawmix;

import android.media.*;
import java.io.File;
import org.json.*;

/** Un brano aperto: il motore del mix e il filo che lo fa suonare. */
final class Player {
    final String id;
    final double rate;
    final long length;
    final JSONObject song;
    private long h;
    private Thread thread;
    private volatile boolean playing;
    private volatile float cpu;

    Player(File dir, JSONObject j) throws Exception {
        song = j;
        id = j.getString("id");
        rate = j.getDouble("frequenza");
        length = j.getLong("durata");
        h = Native.create(rate, length, (float) j.getDouble("guadagno"));
        JSONArray fx = j.getJSONArray("effetti"), tr = j.getJSONArray("tracce");
        for (int i = 0; i < fx.length(); i++) {
            Native.addFx(h);
            String c = fx.getJSONObject(i).optString("comune");
            if (!c.isEmpty()) need(Native.setCommon(h, i, new File(dir, c).getPath()));
        }
        for (int i = 0; i < tr.length(); i++) {
            JSONObject t = tr.getJSONObject(i);
            need(Native.addTrack(h, new File(dir, t.getString("file")).getPath(), t.optBoolean("mono")) == i);
            JSONArray m = t.getJSONArray("mandate");
            for (int k = 0; k < m.length(); k++) {
                JSONObject s = m.getJSONObject(k);
                for (int f = 0; f < fx.length(); f++)
                    if (fx.getJSONObject(f).getInt("id") == s.getInt("fx"))
                        need(Native.addWet(h, i, f, s.has("file") ? new File(dir, s.getString("file")).getPath() : "", s.optBoolean("pre")));
            }
        }
    }

    private void need(boolean ok) throws Exception { if (!ok) { close(); throw new Exception("file mancante"); } }

    synchronized void set(String k, float v) { if (h != 0) Native.set(h, k, v); }
    synchronized void seek(long p) { if (h != 0) Native.seek(h, p); }
    synchronized void cuts(String who, boolean whole, long[] sab, float[] g) { if (h != 0) Native.cuts(h, who, whole, sab, g); }
    synchronized void loop(long a, long b) { if (h != 0) Native.loop(h, a, b); }
    synchronized float[] meters() { return h != 0 ? Native.meters(h) : new float[0]; }
    synchronized long position() { return h != 0 ? Native.position(h) : 0; }
    float[] measure(int t) { return h != 0 ? Native.measure(h, t) : new float[0]; }
    float[] hum(int t) { return h != 0 ? Native.hum(h, t) : new float[0]; }
    /** suono e cassa si preparano fuori dal motore: la musica non si ferma */
    String amp(String who, int at, String nam, String ir, boolean full) { long r = Native.makeAmp(nam, ir, full, rate); String n = Native.ampNote(r); android.util.Log.i("palcomix-ampli", who + " " + at + " " + n); synchronized (this) { Native.giveAmp(h, r, who, at); } return n; }
    String bounce(String out, long a, long b, int kbps, boolean norm, Native.Step cb) { stop(); return Native.bounce(h, out, rate, a, b, kbps, norm, cb); }
    boolean isPlaying() { return playing; }
    float cpu() { return playing ? cpu : 0; }

    synchronized void play() {
        if (playing || h == 0) return;
        if (Native.position(h) >= length) Native.seek(h, 0);
        playing = true;
        thread = new Thread(this::run, "audio");
        thread.start();
    }

    void stop() {
        Thread t = thread;
        playing = false;
        if (t != null && t != Thread.currentThread()) try { t.join(2000); } catch (InterruptedException ignored) { }
        thread = null;
    }

    private void run() {
        android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_AUDIO);
        final int n = 1024, sr = (int) rate;
        AudioFormat f = new AudioFormat.Builder().setSampleRate(sr).setEncoding(AudioFormat.ENCODING_PCM_FLOAT).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build();
        int min = AudioTrack.getMinBufferSize(sr, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_FLOAT);
        AudioTrack out = new AudioTrack.Builder().setAudioFormat(f)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setBufferSizeInBytes(Math.max(min * 2, sr / 6 * 8)).build();        // circa 170 ms: per mixare il ritardo non conta, i vuoti si
        float[] b = new float[n * 2];
        out.play();
        double load = 0;
        while (playing) {
            long t = System.nanoTime();
            Native.render(h, b, n);
            load = load * 0.95 + 0.05 * (System.nanoTime() - t) * 1e-9 * rate / n;
            cpu = (float) load;
            if (out.write(b, 0, b.length, AudioTrack.WRITE_BLOCKING) < 0) break;
            if (Native.finished(h)) break;
        }
        playing = false;
        out.pause();
        out.flush();
        out.release();
    }

    void close() { stop(); synchronized (this) { if (h != 0) Native.destroy(h); h = 0; } }
}
