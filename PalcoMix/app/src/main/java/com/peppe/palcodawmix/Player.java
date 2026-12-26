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
    final File dir;
    private long h;
    private Thread thread;
    private volatile boolean playing;
    private volatile float cpu;

    Player(File dir, JSONObject j) throws Exception {
        this.dir = dir;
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
            loadParts(i);
            for (File f : extras(i)) extra(i, f);
        }
    }

    // ------------------------------------------------ audio importato su una traccia: "t0.flac.x<numero><m o s>", si legge da numero x 4 miliardi
    static final long FAR = 4000000000L;
    static int extraNum(File f) { String n = f.getName(); return Integer.parseInt(n.substring(n.lastIndexOf(".x") + 2, n.length() - 1)); }
    static boolean extraMono(File f) { return f.getName().endsWith("m"); }
    java.util.List<File> extras(int t) {
        java.util.List<File> l = new java.util.ArrayList<>();
        try { String n = original(t).getName(); File[] a = dir.listFiles((d, x) -> x.startsWith(n) && x.substring(n.length()).matches("\\.x\\d+[ms]")); if (a != null) java.util.Collections.addAll(l, a); } catch (JSONException ignored) { }
        l.sort((x, y) -> extraNum(x) - extraNum(y));
        return l;
    }
    synchronized void extra(int t, File f) { if (h != 0) Native.extra(h, t, extraNum(f), f.getPath(), extraMono(f)); }

    // ------------------------------------------------ Pulisci: tratti puliti accanto alla registrazione, "t0.flac.p<numero>_<inizio>"
    private final java.util.Map<Integer, File> made = new java.util.concurrent.ConcurrentHashMap<>();      // strumenti MIDI rifatti qui
    File original(int t) throws JSONException { return new File(dir, song.getJSONArray("tracce").getJSONObject(t).getString("file")); }
    /** f = null: torna il suono arrivato dal computer */
    synchronized void sound(int t, File f) throws JSONException { if (f == null) made.remove(t); else made.put(t, f); if (h != 0) Native.setPcm(h, t, file(t).getPath(), mono(t)); }
    File file(int t) throws JSONException { final File m = made.get(t); if (m != null) return m; return new File(dir, song.getJSONArray("tracce").getJSONObject(t).getString("file")); }
    boolean mono(int t) throws JSONException { return song.getJSONArray("tracce").getJSONObject(t).optBoolean("mono"); }
    int count() { return song.optJSONArray("tracce").length(); }
    float head() { return (float) song.optDouble("guadagno", 1); }
    static int num(File f) { String n = f.getName(); n = n.substring(n.lastIndexOf(".p") + 2); return Integer.parseInt(n.substring(0, n.indexOf('_'))); }
    static long at(File f) { String n = f.getName(); return Long.parseLong(n.substring(n.lastIndexOf('_') + 1)); }
    java.util.List<File> parts(int t) {
        java.util.List<File> l = new java.util.ArrayList<>();
        try { String n = file(t).getName(); File[] a = dir.listFiles((d, x) -> x.startsWith(n) && x.substring(n.length()).matches("\\.p\\d+_\\d+")); if (a != null) java.util.Collections.addAll(l, a); } catch (JSONException ignored) { }
        l.sort((x, y) -> num(x) - num(y));
        return l;
    }
    void loadParts(int t) throws JSONException {
        java.util.List<File> l = parts(t);
        String[] f = new String[l.size()]; long[] at = new long[f.length];
        for (int i = 0; i < f.length; i++) { f[i] = l.get(i).getPath(); at[i] = at(l.get(i)); }
        final boolean m = mono(t);
        synchronized (this) { if (h != 0) Native.parts(h, t, f, at, m); }
    }
    synchronized void trial(int t, String f, long at, boolean on) throws JSONException { if (h != 0) Native.trial(h, t, f, at, mono(t), on); }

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
    String bounce(String out, long a, long b, int kbps, boolean norm, int stem, Native.Step cb) { stop(); return Native.bounce(h, out, rate, a, b, kbps, norm, stem, cb); }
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

    // uscita scelta: null = decide Android
    private static volatile AudioDeviceInfo want; private volatile AudioTrack live;
    static void route(AudioDeviceInfo d, Player p) { want = d; AudioTrack t = p != null ? p.live : null; if (t != null) try { t.setPreferredDevice(d); } catch (IllegalStateException ignored) { } }
    AudioDeviceInfo routed() { AudioTrack t = live; try { return t != null ? t.getRoutedDevice() : null; } catch (IllegalStateException e) { return null; } }

    private void run() {
        android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_AUDIO);
        final int n = 1024, sr = (int) rate;
        AudioFormat f = new AudioFormat.Builder().setSampleRate(sr).setEncoding(AudioFormat.ENCODING_PCM_FLOAT).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build();
        int min = AudioTrack.getMinBufferSize(sr, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_FLOAT);
        AudioTrack out = new AudioTrack.Builder().setAudioFormat(f)
                .setAudioAttributes(new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
                .setBufferSizeInBytes(Math.max(min * 2, sr / 6 * 8)).build();        // circa 170 ms: per mixare il ritardo non conta, i vuoti si
        float[] b = new float[n * 2];
        out.setPreferredDevice(want);
        live = out;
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
        live = null;
        out.pause();
        out.flush();
        out.release();
    }

    void close() { stop(); synchronized (this) { if (h != 0) Native.destroy(h); h = 0; } }
}
