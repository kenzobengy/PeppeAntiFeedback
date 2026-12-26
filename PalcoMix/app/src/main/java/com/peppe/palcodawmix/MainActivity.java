package com.peppe.palcodawmix;

import android.app.Activity;
import android.app.ActivityManager;
import android.content.*;
import android.media.*;
import android.net.Uri;
import android.os.*;
import android.provider.MediaStore;
import android.view.*;
import android.webkit.*;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.concurrent.*;
import java.util.zip.*;
import org.json.*;

public final class MainActivity extends Activity {
    private static final String REPO = "https://api.github.com/repos/kenzobengy/PeppeAntiFeedback/releases?per_page=60", TAG = "PalcoMix-V";
    private WebView web;
    private Player player;
    private final ExecutorService work = Executors.newSingleThreadExecutor();
    private final List<Uri> waiting = new ArrayList<>();
    private volatile boolean cancel, busy;
    private boolean ready;
    private File apk;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        web = new WebView(this);
        web.setBackgroundColor(0xff15171a);
        setContentView(web);
        web.setOnApplyWindowInsetsListener((v, in) -> {           // non finire sotto barre e fotocamera
            int l, t, r, bo;
            if (Build.VERSION.SDK_INT >= 30) { android.graphics.Insets i = in.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()); l = i.left; t = i.top; r = i.right; bo = i.bottom; }
            else { l = in.getSystemWindowInsetLeft(); t = in.getSystemWindowInsetTop(); r = in.getSystemWindowInsetRight(); bo = in.getSystemWindowInsetBottom(); }
            float d = getResources().getDisplayMetrics().density;
            js("UI.insets(" + l / d + "," + t / d + "," + r / d + "," + bo / d + ")");
            return in;
        });
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setTextZoom(100);
        web.setWebViewClient(new WebViewClient() { @Override public boolean shouldOverrideUrlLoading(WebView v, WebResourceRequest r) { return true; } });
        web.addJavascriptInterface(new Bridge(), "A");
        web.loadUrl("file:///android_asset/index.html");
        ((AudioManager) getSystemService(AUDIO_SERVICE)).registerAudioDeviceCallback(plugged, null);
        registerReceiver(noisy, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
        take(getIntent());
    }

    // ---------------------------------------------------------------- uscita audio: si sceglie fra quello che e collegato
    private static String kindOf(AudioDeviceInfo d) {
        switch (d.getType()) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: return "Altoparlante";
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: case AudioDeviceInfo.TYPE_WIRED_HEADSET: return "Cuffie con il filo";
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP: case 26: case 27: return "Bluetooth";
            case AudioDeviceInfo.TYPE_USB_DEVICE: case AudioDeviceInfo.TYPE_USB_ACCESSORY: case 22: return "USB";
            case AudioDeviceInfo.TYPE_HDMI: case AudioDeviceInfo.TYPE_HDMI_ARC: return "HDMI";
            case AudioDeviceInfo.TYPE_LINE_ANALOG: case AudioDeviceInfo.TYPE_DOCK: return "Uscita linea";
            default: return "";
        }
    }
    private static String keyOf(AudioDeviceInfo d) { return kindOf(d) + "|" + (d.getType() == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER || d.getType() == AudioDeviceInfo.TYPE_WIRED_HEADPHONES || d.getType() == AudioDeviceInfo.TYPE_WIRED_HEADSET ? "" : d.getProductName()); }
    private AudioDeviceInfo[] devices() { return ((AudioManager) getSystemService(AUDIO_SERVICE)).getDevices(AudioManager.GET_DEVICES_OUTPUTS); }
    private String outputs() {
        final String want = getPreferences(MODE_PRIVATE).getString("uscita", ""); final Player p = player; final AudioDeviceInfo now = p != null ? p.routed() : null; final JSONArray l = new JSONArray(); final Set<String> done = new HashSet<>();
        try {
            for (AudioDeviceInfo d : devices()) if (!kindOf(d).isEmpty() && done.add(keyOf(d))) l.put(new JSONObject().put("k", keyOf(d)).put("n", kindOf(d)).put("m", keyOf(d).substring(keyOf(d).indexOf('|') + 1)));
            return new JSONObject().put("scelta", want).put("adesso", now != null ? keyOf(now) : "").put("lista", l).toString();
        } catch (JSONException e) { return "{\"lista\":[]}"; }
    }
    private void route() { final String want = getPreferences(MODE_PRIVATE).getString("uscita", ""); AudioDeviceInfo to = null; if (!want.isEmpty()) for (AudioDeviceInfo d : devices()) if (keyOf(d).equals(want)) { to = d; break; } Player.route(to, player); }
    private final AudioDeviceCallback plugged = new AudioDeviceCallback() {
        @Override public void onAudioDevicesAdded(AudioDeviceInfo[] d) { route(); js("UI.outputs()"); }
        @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] d) { route(); js("UI.outputs()"); }
    };

    private final BroadcastReceiver noisy = new BroadcastReceiver() { @Override public void onReceive(Context c, Intent i) { pause(); } };
    private final AudioManager.OnAudioFocusChangeListener focus = g -> { if (g < 0) pause(); };
    private void pause() { Player p = player; if (p != null) p.stop(); }

    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); take(i); }
    @Override protected void onStop() { super.onStop(); if (!busy) pause(); js("UI.keep()"); }
    @Override protected void onDestroy() { cancel = true; ((AudioManager) getSystemService(AUDIO_SERVICE)).unregisterAudioDeviceCallback(plugged); unregisterReceiver(noisy); if (player != null) player.close(); player = null; web.destroy(); super.onDestroy(); }
    @Override public void onBackPressed() { js("UI.back()"); }

    @SuppressWarnings("deprecation") private void take(Intent i) {
        if (i == null) return;
        if (Intent.ACTION_VIEW.equals(i.getAction()) && i.getData() != null) waiting.add(i.getData());
        else if (Intent.ACTION_SEND.equals(i.getAction())) { Uri u = i.getParcelableExtra(Intent.EXTRA_STREAM); if (u != null) waiting.add(u); }
        else if (Intent.ACTION_SEND_MULTIPLE.equals(i.getAction())) { ArrayList<Uri> l = i.getParcelableArrayListExtra(Intent.EXTRA_STREAM); if (l != null) waiting.addAll(l); }
        setIntent(new Intent());
        if (ready) importWaiting();
    }

    @Override protected void onActivityResult(int req, int res, Intent d) {
        if (req == 5) { if (res == RESULT_OK && d != null && d.getData() != null) { final Uri u = d.getData(); final int t = audioTrack; work.execute(() -> takeAudio(u, t)); } return; }
        if (req >= 2 && req <= 4 && res == RESULT_OK && d != null) {
            final List<Uri> l = new ArrayList<>();
            if (d.getClipData() != null) for (int k = 0; k < d.getClipData().getItemCount(); k++) l.add(d.getClipData().getItemAt(k).getUri());
            else if (d.getData() != null) l.add(d.getData());
            final int kind = req - 2;
            work.execute(() -> { String first = "", bad = ""; for (Uri u : l) { String n = keepSound(u, kind); if (n.isEmpty()) bad = "1"; else if (first.isEmpty()) first = n; } js("UI.sound(" + kind + "," + q(first) + "," + q(bad) + ")"); });
            return;
        }
        if (req != 1 || res != RESULT_OK || d == null) return;
        if (d.getClipData() != null) for (int k = 0; k < d.getClipData().getItemCount(); k++) waiting.add(d.getClipData().getItemAt(k).getUri());
        else if (d.getData() != null) waiting.add(d.getData());
        importWaiting();
    }

    // ---------------------------------------------------------------- suoni NAM e casse, tenuti nell'app
    private File sounds(boolean ir) { return sounds(ir ? 1 : 0); }
    /** 0 suoni NAM, 1 casse, 2 file SF2 */
    private File sounds(int kind) { final String n = kind == 2 ? "Suoni SF2" : kind == 1 ? "Casse" : "Suoni NAM"; File d = getExternalFilesDir(n); if (d == null) d = new File(getFilesDir(), n); d.mkdirs(); return d; }
    private String keepSound(Uri u, int kind) {
        String n = "";
        try (android.database.Cursor c = getContentResolver().query(u, new String[] { android.provider.OpenableColumns.DISPLAY_NAME }, null, null, null)) { if (c != null && c.moveToFirst()) n = c.getString(0); } catch (Exception ignored) { }
        if (n == null || n.isEmpty()) n = String.valueOf(u.getLastPathSegment());
        n = new File(n).getName().replaceAll("[\\\\/:*?\"<>|;=\\n]", " ").trim();
        if (!n.toLowerCase(Locale.ROOT).endsWith(kind == 2 ? ".sf2" : kind == 1 ? ".wav" : ".nam")) return "";
        File to = new File(sounds(kind), n), t = new File(to.getPath() + ".tmp");
        try (InputStream i = getContentResolver().openInputStream(u); OutputStream o = new FileOutputStream(t)) { byte[] b = new byte[65536]; long all = 0; for (int k; (k = i.read(b)) > 0; ) { o.write(b, 0, k); if ((all += k) > (kind == 2 ? 2000L << 20 : 64L << 20)) throw new IOException(); } }
        catch (Exception e) { t.delete(); return ""; }
        return t.renameTo(to) ? n : "";
    }

    private void js(String s) { runOnUiThread(() -> { if (web != null) web.evaluateJavascript("window.UI&&" + s, null); }); }
    private static String q(String s) { return JSONObject.quote(s == null ? "" : s); }
    private void progress(String t, float f) { js("UI.progress(" + q(t) + "," + f + ")"); }
    private File songs() { File d = getExternalFilesDir("Brani"); if (d == null) d = new File(getFilesDir(), "Brani"); d.mkdirs(); return d; }
    private File song(String id) { return new File(songs(), id.replaceAll("[^A-Za-z0-9]", "")); }

    static String text(File f) { try (InputStream i = new FileInputStream(f)) { return new String(all(i), StandardCharsets.UTF_8); } catch (IOException e) { return ""; } }
    static byte[] all(InputStream i) throws IOException { ByteArrayOutputStream o = new ByteArrayOutputStream(); byte[] b = new byte[65536]; for (int n; (n = i.read(b)) > 0; ) o.write(b, 0, n); return o.toByteArray(); }
    static void write(File f, String s) throws IOException {
        File t = new File(f.getPath() + ".tmp");
        try (FileOutputStream o = new FileOutputStream(t)) { o.write(s.getBytes(StandardCharsets.UTF_8)); o.getFD().sync(); }
        if (!t.renameTo(f)) throw new IOException("rename");
    }
    static void wipe(File f) { File[] l = f.listFiles(); if (l != null) for (File x : l) wipe(x); f.delete(); }

    // ---------------------------------------------------------------- brani in arrivo
    private void importWaiting() {
        if (waiting.isEmpty()) return;
        final List<Uri> list = new ArrayList<>(waiting);
        waiting.clear();
        work.execute(() -> {
            busy = true; cancel = false;
            String last = "", err = "";
            for (int k = 0; k < list.size() && !cancel; k++) {
                String[] id = { "" };
                String snd = keepSound(list.get(k), 0);               // aperto un .nam invece di un brano: va fra i suoni
                String fnt = snd.isEmpty() ? keepSound(list.get(k), 2) : "";
                if (!fnt.isEmpty()) { js("UI.say(" + q("File SF2 aggiunto: " + fnt) + ")"); continue; }
                if (!snd.isEmpty()) { js("UI.say(" + q("Suono NAM aggiunto: " + snd) + ")"); continue; }
                try { importOne(list.get(k), list.size() > 1 ? " (" + (k + 1) + " di " + list.size() + ")" : "", id); last = id[0]; }
                catch (Exception e) { err = cancel ? "" : e instanceof ZipException || e.getMessage() == null ? "Il file non si apre: riscaricalo e riprova." : e.getMessage(); }
            }
            busy = false;
            js("UI.imported(" + q(last) + "," + q(err) + ")");
        });
    }

    private void importOne(Uri u, String more, String[] idOut) throws Exception {
        progress("Apro il file" + more + "...", 0);
        try (InputStream in = getContentResolver().openInputStream(u); ZipInputStream z = new ZipInputStream(new BufferedInputStream(in, 1 << 17))) {
            ZipEntry e = z.getNextEntry();
            if (e == null || !e.getName().equals("brano.json")) throw new Exception("Questo file non arriva da \"Esporta per Android\" di PalcoDaw.");
            JSONObject j = new JSONObject(new String(all(z), StandardCharsets.UTF_8));
            if (j.optInt("palco") < 1 || j.optInt("palco") > 3) throw new Exception("Questo brano è di una versione più nuova: aggiorna l'app.");
            final File dir = song(j.getString("id"));
            idOut[0] = j.getString("id");
            dir.mkdirs();
            Map<String, Boolean> mono = new HashMap<>();
            JSONArray tr = j.getJSONArray("tracce");
            int files = 0;
            for (int i = 0; i < tr.length(); i++) { JSONObject t = tr.getJSONObject(i); mono.put(t.getString("file"), t.optBoolean("mono")); files++; JSONArray m = t.getJSONArray("mandate"); for (int k = 0; k < m.length(); k++) if (m.getJSONObject(k).has("file")) files++; }
            JSONArray fx = j.getJSONArray("effetti");
            for (int i = 0; i < fx.length(); i++) if (!fx.getJSONObject(i).optString("comune").isEmpty()) files++;
            files = Math.max(1, (int) Math.ceil(files / (double) Math.max(1, j.optInt("parti", 1))));
            float head = (float) j.getDouble("guadagno");
            long sec = (long) (j.getLong("durata") / j.getDouble("frequenza"));
            if (dir.getUsableSpace() < 200L * 1000 * 1000) throw new Exception("Lo spazio sul dispositivo è quasi finito: libera un po' di memoria e riprova.");
            int done = 0;
            byte[] b = new byte[1 << 16];
            while ((e = z.getNextEntry()) != null) {
                final String n = e.getName();
                if (n.matches("t\\d+\\.note")) { try (OutputStream o = new FileOutputStream(new File(dir, n))) { for (int k; (k = z.read(b)) > 0; ) o.write(b, 0, k); } continue; }
                if (n.matches("s\\d+\\.sf2")) { takeFont(z, e, n, j, more); continue; }
                if (!n.matches("[a-z0-9_]+\\.flac")) continue;
                final File flac = new File(dir, n + ".in");
                final float p0 = done / (float) files, dp = 1f / files;
                long got = 0, size = Math.max(1, e.getSize());
                try {
                    try (OutputStream o = new BufferedOutputStream(new FileOutputStream(flac))) {
                        for (int k; (k = z.read(b)) > 0; ) { o.write(b, 0, k); got += k; if (cancel) throw new Exception("annullato"); if ((got & 0xfffff) < k) progress("Preparo le tracce" + more + "...", Math.min(0.99f, p0 + dp * 0.5f * got / size)); }
                    }
                    final boolean ok = Native.unpack(flac.getPath(), new File(dir, n).getPath(), Boolean.TRUE.equals(mono.get(n)), head, 2048, f -> { progress("Preparo le tracce" + more + "...", Math.min(0.99f, p0 + dp * (0.5f + 0.5f * f))); return !cancel; });
                    if (!ok) throw new Exception(dir.getUsableSpace() < 50L * 1000 * 1000 ? "Lo spazio sul dispositivo è finito: libera un po' di memoria e riprova." : "Una traccia non si legge: riscarica il file e riprova.");
                } finally { flac.delete(); }
                done++;
            }
            keepOwn(new File(dir, "brano.json"), j);
            write(new File(dir, "brano.json"), j.toString());
        } catch (Exception ex) { if (!idOut[0].isEmpty() && !new File(song(idOut[0]), "brano.json").exists()) wipe(song(idOut[0])); throw ex; }
    }

    /** lo stesso file aperto di nuovo: le tracce importate qui restano */
    private static void keepOwn(File f, JSONObject j) throws JSONException {
        if (!f.exists()) return;
        final JSONObject old; try { old = new JSONObject(text(f)); } catch (JSONException e) { return; }
        final JSONArray a = old.getJSONArray("tracce"), b = j.getJSONArray("tracce");
        for (int i = 0; i < a.length(); i++) if (a.getJSONObject(i).optInt("app") == 1) b.put(a.getJSONObject(i));
        if (old.optLong("durata") > j.getLong("durata")) j.put("durata", old.getLong("durata"));
    }

    // ---------------------------------------------------------------- audio importato: lo decodifica Android, qualunque formato conosca
    private int audioTrack = -1; private long audioAt;
    private String nameOf(Uri u) { try (android.database.Cursor c = getContentResolver().query(u, new String[] { android.provider.OpenableColumns.DISPLAY_NAME }, null, null, null)) { if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0); } catch (Exception ignored) { } final String l = u.getLastPathSegment(); return l == null ? "Audio" : new File(l).getName(); }
    private void takeAudio(Uri u, int t) {
        final Player p = player; if (p == null) return;
        busy = true; cancel = false; String err = ""; long len = 0; int k = 0; boolean mono = false; File out = null;
        final String name = nameOf(u).replaceFirst("\\.[A-Za-z0-9]{1,5}$", "");
        try {
            final JSONArray tr = p.song.getJSONArray("tracce");
            if (p.dir.getUsableSpace() < 200L << 20) throw new Exception("spazio");
            final File base = new File(p.dir, "arrivo"); final long[] r = decode(u, p, base);
            len = r[0]; mono = r[1] == 1;
            if (t >= 0) { final List<File> l = p.extras(t); k = l.isEmpty() ? 1 : Player.extraNum(l.get(l.size() - 1)) + 1; out = new File(p.original(t).getPath() + ".x" + k + (mono ? "m" : "s")); }
            else {
                int id = 0; for (int i = 0; i < tr.length(); i++) id = Math.max(id, tr.getJSONObject(i).getInt("id") + 1); id = Math.max(id, 1000);
                out = new File(p.dir, "n" + id + ".flac");
                tr.put(new JSONObject().put("id", id).put("nome", name).put("colore", "").put("tipo", "").put("file", out.getName()).put("mono", mono).put("volume", 0).put("pan", 0).put("mute", false).put("solo", false).put("stampati", "").put("mandate", new JSONArray()).put("app", 1).put("inizio", audioAt).put("lunga", len));
            }
            if (!base.renameTo(out) || !new File(base.getPath() + ".pk").renameTo(new File(out.getPath() + ".pk"))) throw new Exception("errore");
            if (t >= 0) p.extra(t, out); else write(new File(p.dir, "brano.json"), p.song.toString());
            android.util.Log.i("palcomix-audio", "t" + t + " x" + k + " " + len + " " + (mono ? "mono" : "stereo"));
        } catch (Exception e) { err = cancel ? "annullato" : "spazio".equals(e.getMessage()) ? "spazio" : "errore"; android.util.Log.i("palcomix-audio", "errore " + e); }
        busy = false;
        js("UI.gotAudio(" + t + "," + q(name) + "," + k + "," + len + "," + q(err) + ")");
    }
    /** lunghezza nel brano, e 1 se mono */
    private long[] decode(Uri u, Player p, File out) throws Exception {
        final MediaExtractor x = new MediaExtractor(); MediaCodec c = null; long j = 0;
        try {
            x.setDataSource(this, u, null); MediaFormat f = null;
            for (int i = 0; i < x.getTrackCount() && f == null; i++) if (x.getTrackFormat(i).getString(MediaFormat.KEY_MIME).startsWith("audio/")) { f = x.getTrackFormat(i); x.selectTrack(i); }
            if (f == null) throw new Exception("errore");
            final long total = f.containsKey(MediaFormat.KEY_DURATION) ? Math.max(1, f.getLong(MediaFormat.KEY_DURATION)) : 1;
            f.setInteger(MediaFormat.KEY_PCM_ENCODING, AudioFormat.ENCODING_PCM_FLOAT);
            c = MediaCodec.createDecoderByType(f.getString(MediaFormat.KEY_MIME)); c.configure(f, null, null, 0); c.start();
            final MediaCodec.BufferInfo b = new MediaCodec.BufferInfo(); boolean in = true, end = false, mono = false; int ch = f.getInteger(MediaFormat.KEY_CHANNEL_COUNT), rate = f.getInteger(MediaFormat.KEY_SAMPLE_RATE), enc = AudioFormat.ENCODING_PCM_16BIT; float[] v = new float[0]; long seen = 0;
            while (!end) {
                if (cancel || player != p) throw new Exception("annullato");
                if (in) { final int i = c.dequeueInputBuffer(5000); if (i >= 0) { final int n = x.readSampleData(c.getInputBuffer(i), 0); if (n < 0) { c.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); in = false; } else { c.queueInputBuffer(i, 0, n, x.getSampleTime(), 0); x.advance(); } } }
                final int o = c.dequeueOutputBuffer(b, 5000);
                if (o == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) { final MediaFormat g = c.getOutputFormat(); ch = g.getInteger(MediaFormat.KEY_CHANNEL_COUNT); rate = g.getInteger(MediaFormat.KEY_SAMPLE_RATE); enc = g.containsKey(MediaFormat.KEY_PCM_ENCODING) ? g.getInteger(MediaFormat.KEY_PCM_ENCODING) : AudioFormat.ENCODING_PCM_16BIT; continue; }
                if (o < 0) continue;
                if (b.size > 0) {
                    if (j == 0) { mono = ch == 1; j = Native.importNew(out.getPath(), mono, p.head(), rate, p.rate); }
                    final java.nio.ByteBuffer d = c.getOutputBuffer(o).order(java.nio.ByteOrder.nativeOrder()); d.position(b.offset); d.limit(b.offset + b.size);
                    final int each = enc == AudioFormat.ENCODING_PCM_FLOAT || enc == 22 ? 4 : enc == 21 ? 3 : 2, n = b.size / (each * ch); if (v.length < n * 2) v = new float[n * 2];
                    final int at = b.offset;
                    for (int i = 0; i < n; i++) for (int k = 0; k < 2; k++) { final int w = at + (i * ch + Math.min(k, ch - 1)) * each; v[2 * i + k] = enc == AudioFormat.ENCODING_PCM_FLOAT ? d.getFloat(w) : enc == 22 ? d.getInt(w) / 2147483648f : enc == 21 ? ((d.get(w) & 255) << 8 | (d.get(w + 1) & 255) << 16 | d.get(w + 2) << 24) / 2147483648f : d.getShort(w) / 32768f; }
                    if (!Native.importPut(j, v, n)) throw new Exception("spazio");
                    if (b.presentationTimeUs - seen > 2000000) { seen = b.presentationTimeUs; progress("Importo l'audio...", Math.min(0.99f, seen / (float) total)); }
                }
                end = (b.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0; c.releaseOutputBuffer(o, false);
            }
            final long len = j != 0 ? Native.importEnd(j, true) : 0; j = 0; if (len <= 0) throw new Exception("errore");
            return new long[] { len, mono ? 1 : 0 };
        } finally { if (j != 0) Native.importEnd(j, false); if (c != null) c.release(); x.release(); }
    }

    /** l'SF2 arrivato col brano va fra i suoni dell'app: se c'e gia lo stesso non si copia due volte */
    private void takeFont(ZipInputStream z, ZipEntry e, String n, JSONObject j, String more) throws Exception {
        final List<JSONObject> users = new ArrayList<>(); final JSONArray tr = j.getJSONArray("tracce"); String name = "";
        for (int i = 0; i < tr.length(); i++) { JSONObject m = tr.getJSONObject(i).optJSONObject("midi"); if (m != null && n.equals(m.optString("zip"))) { users.add(m); name = m.optString("sf2"); } }
        name = new File(name).getName().replaceAll("[\\\\/:*?\"<>|;=\\n]", " ").trim(); if (users.isEmpty() || !name.toLowerCase(Locale.ROOT).endsWith(".sf2")) return;
        final File t = new File(sounds(2), "arrivo.tmp"); final byte[] b = new byte[1 << 16]; long got = 0; final java.util.zip.CRC32 c = new java.util.zip.CRC32();
        try {
            try (OutputStream o = new FileOutputStream(t)) { for (int k; (k = z.read(b)) > 0; ) { o.write(b, 0, k); c.update(b, 0, k); got += k; if (cancel) throw new Exception("annullato"); if ((got & 0x3fffff) < k) progress("Copio lo strumento" + more + "...", Math.min(0.99f, got / (float) Math.max(got, e.getSize()))); } }
            File to = new File(sounds(2), name);
            for (int k = 2; to.exists() && !(to.length() == got && crc(to) == c.getValue()); k++) to = new File(sounds(2), name.substring(0, name.length() - 4) + " " + k + ".sf2");
            if (!to.exists() && !t.renameTo(to)) throw new Exception("Lo strumento SF2 non si copia: riprova.");
            for (JSONObject m : users) m.put("sf2", to.getName());
        } finally { t.delete(); }
    }
    private static long crc(File f) throws IOException { final java.util.zip.CRC32 c = new java.util.zip.CRC32(); final byte[] b = new byte[1 << 16]; try (InputStream i = new FileInputStream(f)) { for (int k; (k = i.read(b)) > 0; ) c.update(b, 0, k); } return c.getValue(); }

    private static List<String> needed(JSONObject j) throws JSONException {
        List<String> l = new ArrayList<>();
        JSONArray t = j.getJSONArray("tracce"), f = j.getJSONArray("effetti");
        for (int i = 0; i < t.length(); i++) { l.add(t.getJSONObject(i).getString("file")); JSONArray m = t.getJSONObject(i).getJSONArray("mandate"); for (int k = 0; k < m.length(); k++) if (m.getJSONObject(k).has("file")) l.add(m.getJSONObject(k).getString("file")); }
        for (int i = 0; i < f.length(); i++) { String c = f.getJSONObject(i).optString("comune"); if (!c.isEmpty()) l.add(c); }
        return l;
    }

    private void share(File f, String title) {
        Intent i = new Intent(Intent.ACTION_SEND).setType(new ShareFiles().getType(ShareFiles.uri(f))).putExtra(Intent.EXTRA_STREAM, ShareFiles.uri(f)).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        i.setClipData(ClipData.newRawUri("", ShareFiles.uri(f)));
        runOnUiThread(() -> { try { startActivity(Intent.createChooser(i, title)); } catch (ActivityNotFoundException ignored) { } });
    }

    private int version() { try { return (int) getPackageManager().getPackageInfo(getPackageName(), 0).versionCode; } catch (Exception e) { return 0; } }

    private void install() {
        if (apk == null) return;
        if (Build.VERSION.SDK_INT >= 26 && !getPackageManager().canRequestPackageInstalls()) {
            js("UI.allowInstall()");
            return;
        }
        Intent i = new Intent(Intent.ACTION_VIEW).setDataAndType(ShareFiles.uri(apk), "application/vnd.android.package-archive").addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
        runOnUiThread(() -> startActivity(i));
    }

    /** Quello che la pagina puo' chiedere all'app. */
    private final class Bridge {
        @JavascriptInterface public void ready() { runOnUiThread(() -> { ready = true; web.requestApplyInsets(); importWaiting(); }); }
        @JavascriptInterface public int version() { return MainActivity.this.version(); }
        @JavascriptInterface public void pick() {
            runOnUiThread(() -> { try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), 1); } catch (ActivityNotFoundException e) { js("UI.imported(''," + q("Non trovo l'app per scegliere i file.") + ")"); } });
        }
        @JavascriptInterface public void cancel() { cancel = true; }
        @JavascriptInterface public String songs() {
            JSONArray a = new JSONArray();
            File[] l = MainActivity.this.songs().listFiles();
            if (l != null) for (File d : l) try {
                JSONObject j = new JSONObject(text(new File(d, "brano.json"))), o = new JSONObject();
                long size = 0; int miss = 0;
                for (String n : needed(j)) { File f = new File(d, n); if (f.exists()) size += f.length(); else miss++; }
                File m = new File(d, "mix.json");
                a.put(o.put("id", j.getString("id")).put("titolo", j.getString("titolo")).put("progetto", j.optString("progetto")).put("sec", j.getLong("durata") / j.getDouble("frequenza")).put("byte", size).put("mancano", miss).put("data", Math.max(m.lastModified(), new File(d, "brano.json").lastModified())).put("toccato", m.exists()));
            } catch (Exception ignored) { }
            return a.toString();
        }
        @JavascriptInterface public String open(String id) {
            try {
                if (player != null) player.close();
                player = null;
                File d = song(id);
                player = new Player(d, new JSONObject(text(new File(d, "brano.json"))));
                return player.song.toString();
            } catch (Exception e) { return ""; }
        }
        @JavascriptInterface public void close() { if (player != null) player.close(); player = null; }
        @JavascriptInterface public String loadMix(String id) { return text(new File(song(id), "mix.json")); }
        @JavascriptInterface public void saveMix(String id, String s) { try { write(new File(song(id), "mix.json"), s); } catch (IOException ignored) { } }
        @JavascriptInterface public void delete(String id) { if (player != null && player.id.equals(id)) close(); wipe(song(id)); }
        @JavascriptInterface public String loadPref(String k) { return getSharedPreferences("app", 0).getString(k, ""); }
        @JavascriptInterface public void savePref(String k, String v) { getSharedPreferences("app", 0).edit().putString(k, v).apply(); }
        @JavascriptInterface public void set(String all) { Player p = player; if (p != null) for (String s : all.split(";")) { int k = s.indexOf('='); if (k > 0) p.set(s.substring(0, k), Float.parseFloat(s.substring(k + 1))); } }
        @JavascriptInterface public void play() {
            Player p = player;
            if (p == null) return;
            ((AudioManager) getSystemService(AUDIO_SERVICE)).requestAudioFocus(focus, AudioManager.STREAM_MUSIC, AudioManager.AUDIOFOCUS_GAIN);
            p.play();
        }
        @JavascriptInterface public void stop() { pause(); }
        @JavascriptInterface public void seek(double sec) { Player p = player; if (p != null) p.seek((long) (sec * p.rate)); }
        @JavascriptInterface public void loop(double a, double b) { Player p = player; if (p != null) p.loop((long) (a * p.rate), (long) (b * p.rate)); }
        @JavascriptInterface public String status() {
            Player p = player;
            if (p == null) return "";
            StringBuilder s = new StringBuilder().append(p.position() / p.rate).append(',').append(p.isPlaying() ? 1 : 0).append(',').append(p.cpu());
            for (float f : p.meters()) s.append(',').append(f);
            return s.toString();
        }
        @JavascriptInterface public String peaks(int cols) {
            Player p = player;
            if (p == null) return "";
            byte[] o = new byte[cols];
            try {
                JSONArray t = p.song.getJSONArray("tracce");
                for (int i = 0; i < t.length(); i++) {
                    byte[] k; try (InputStream in = new FileInputStream(new File(song(p.id), t.getJSONObject(i).getString("file") + ".pk"))) { k = all(in); }
                    for (int x = 0; x < k.length; x++) { int c = (int) ((long) x * cols / k.length); if ((k[x] & 255) > (o[c] & 255)) o[c] = k[x]; }
                }
            } catch (Exception ignored) { }
            return android.util.Base64.encodeToString(o, android.util.Base64.NO_WRAP);
        }
        /** onda di una traccia fra due campioni; clean = con sopra i tratti puliti */
        @JavascriptInterface public String wave(int t, double a, double b, int cols, boolean clean) {
            Player p = player;
            if (p == null) return "";
            try {
                if (a > Player.FAR / 2) { final long k = Math.round((a + (b - a) / 2) / Player.FAR); for (File f : p.extras(t)) if (Player.extraNum(f) == k) { final double d = k * (double) Player.FAR, a0 = Math.max(0, a - d); final int skip = (int) Math.min(cols, Math.round((a0 - (a - d)) / ((b - a) / cols))); final byte[] w = Native.wave(f.getPath(), Player.extraMono(f), p.head(), 2048, (long) a0, (long) (b - d), cols - skip), z = new byte[cols]; System.arraycopy(w, 0, z, skip, w.length); return android.util.Base64.encodeToString(z, android.util.Base64.NO_WRAP); } return ""; }
                final boolean m = p.mono(t);
                byte[] o = Native.wave(p.file(t).getPath(), m, p.head(), 2048, (long) a, (long) b, cols);
                if (clean) for (File f : p.parts(t)) {
                    final double per = (b - a) / cols; final long at = Player.at(f), len = f.length() / (m ? 3 : 6);
                    final int c0 = (int) Math.max(0, Math.ceil((at - a) / per)), c1 = (int) Math.min(cols, Math.floor((at + len - a) / per));
                    if (c1 <= c0) continue;
                    byte[] q = Native.wave(f.getPath(), m, p.head(), 2048, (long) (a + c0 * per) - at < 0 ? 0 : (long) (a + c0 * per) - at, (long) (a + c1 * per) - at, c1 - c0);
                    System.arraycopy(q, 0, o, c0, q.length);
                }
                return android.util.Base64.encodeToString(o, android.util.Base64.NO_WRAP);
            } catch (Exception e) { return ""; }
        }

        // ------------------------------------------------------------ Pulisci
        private long job; private int jobTrack = -1; private Player jobOf;                    // solo dal filo di lavoro
        private long job(Player p, int t) throws JSONException {
            if (job != 0 && jobTrack == t && jobOf == p) return job;
            if (job != 0) Native.cleanFree(job);
            final int n = p.count(); String[] f = new String[n]; boolean[] m = new boolean[n];
            for (int i = 0, k = 1; i < n; i++) { int at = i == t ? 0 : k++; f[at] = p.file(i).getPath(); m[at] = p.mono(i); }
            jobTrack = t; jobOf = p;
            return job = Native.cleanNew(f, m, p.head(), p.rate, p.length);
        }
        private float[] nums(String s) { if (s.isEmpty()) return new float[0]; String[] l = s.split(","); float[] v = new float[l.length]; for (int i = 0; i < l.length; i++) v[i] = Float.parseFloat(l[i]); return v; }
        /** quali tracce hanno gia una pulizia: "0,2" */
        @JavascriptInterface public String cleaned() { Player p = player; StringBuilder s = new StringBuilder(); if (p != null) for (int i = 0; i < p.count(); i++) if (!p.parts(i).isEmpty()) s.append(s.length() > 0 ? "," : "").append(i); return s.toString(); }
        /** ascolta le altre tracce e dice chi contiene cosa: "sporca,forte,..." nell'ordine delle altre tracce */
        @JavascriptInterface public void cleanGuess(int t) {
            final Player p = player; if (p == null) return;
            cancel = false;
            work.execute(() -> {
                String r = "";
                try { r = list(Native.cleanGuess(job(p, t), x -> { js("UI.cleanStep(" + x + ")"); return !cancel && player == p; })); } catch (Exception ignored) { }
                js("UI.cleanGuess(" + t + "," + q(r) + ")");
            });
        }
        /** prova di 15 secondi da 'at' (campioni della registrazione) */
        @JavascriptInterface public void cleanTry(int t, String set, double at, int len, float amount) {
            final Player p = player; if (p == null) return;
            cancel = false;
            work.execute(() -> {
                boolean ok = false;
                try {
                    final long j = job(p, t); final String f = new File(p.dir, "prova.pcm").getPath();
                    Native.cleanSet(j, nums(set));
                    ok = Native.cleanTry(j, (long) at, len, x -> !cancel && player == p) && Native.cleanHear(j, amount, f);
                    if (ok) p.trial(t, f, (long) at, true);
                } catch (Exception ignored) { }
                js("UI.cleanTried(" + t + "," + ok + ")");
            });
        }
        @JavascriptInterface public void cleanHear(int t, float amount, double at, boolean on) {
            final Player p = player; if (p == null) return;
            work.execute(() -> { try { final String f = new File(p.dir, "prova.pcm").getPath(); if (jobTrack == t && jobOf == p && Native.cleanHear(job, amount, f)) p.trial(t, f, (long) at, on); } catch (Exception ignored) { } });
        }
        @JavascriptInterface public void cleanOn(int t, boolean on) { Player p = player; if (p != null) try { p.trial(t, "", 0, on); } catch (JSONException ignored) { } }
        @JavascriptInterface public void cleanAll(int t, String set, double a, double b, float amount) {
            final Player p = player; if (p == null) return;
            cancel = false;
            work.execute(() -> {
                busy = true; String err = "";
                try {
                    final long from = (long) a, to = Math.min(p.length, (long) b); final boolean whole = from == 0 && to >= p.length, m = p.mono(t);
                    if (p.dir.getUsableSpace() < (to - from) * (m ? 3 : 6) + (100L << 20)) err = "spazio";
                    else {
                        final List<File> old = p.parts(t); final int n = old.isEmpty() ? 1 : Player.num(old.get(old.size() - 1)) + 1;
                        final File f = new File(p.file(t).getPath() + ".p" + n + "_" + from);
                        // quanta memoria chiede un filo: cresce con le tracce
                        final ActivityManager.MemoryInfo mi = new ActivityManager.MemoryInfo(); ((ActivityManager) getSystemService(ACTIVITY_SERVICE)).getMemoryInfo(mi);
                        final int threads = Math.max(1, Math.min(Math.min(4, Runtime.getRuntime().availableProcessors() / 2), (int) (mi.availMem * 0.6 / ((p.count() * 2 + 6) * 25e6))));
                        final long j = job(p, t), t0 = SystemClock.elapsedRealtime();
                        Native.cleanSet(j, nums(set));
                        err = Native.cleanAll(j, from, to, amount, f.getPath(), threads, x -> {
                            final double sec = (SystemClock.elapsedRealtime() - t0) / 1000.0; final int left = (int) Math.ceil(sec / Math.max(x, 0.001) * (1 - x) / 60);
                            progress("Pulisco la traccia..." + (sec > 8 && x > 0.01 ? (left > 1 ? " ancora " + left + " minuti circa" : " quasi un minuto") : ""), x); return !cancel && player == p; });
                        if (err.isEmpty()) {
                            android.util.Log.i("palcomix-pulisci", (to - from) / p.rate + " s in " + (SystemClock.elapsedRealtime() - t0) / 1000.0 + " s, fili " + threads);
                            if (whole) for (File o : old) { new File(o.getPath() + ".pk").delete(); o.delete(); }
                            p.loadParts(t);
                        }
                    }
                } catch (Exception e) { err = "errore"; }
                busy = false;
                js("UI.cleaned(" + t + "," + q(err) + ")");
            });
        }

        /** misura i livelli di tutte le tracce (una volta sola, poi restano su file) */
        @JavascriptInterface public void measureLevels() {
            final Player p = player;
            if (p == null) return;
            work.execute(() -> {
                busy = true; cancel = false; String err = "";
                try {
                    JSONArray t = p.song.getJSONArray("tracce");
                    for (int i = 0; i < t.length() && !cancel; i++) {
                        JSONObject j = t.getJSONObject(i);
                        File f = p.file(i), o = new File(f.getPath() + ".lv");
                        if (o.exists()) continue;
                        final int at = i, n = t.length();
                        byte[] b = Native.levels(f.getPath(), j.optBoolean("mono"), (float) p.song.getDouble("guadagno"), (int) Math.round(p.rate / 10), x -> { progress("Ascolto le tracce...", (at + x) / n); return !cancel; });
                        if (b.length == 0) continue;
                        File tmp = new File(o.getPath() + ".tmp");
                        try (OutputStream s = new FileOutputStream(tmp)) { s.write(b); }
                        tmp.renameTo(o);
                    }
                } catch (Exception e) { err = "1"; }
                busy = false;
                js("UI.levels(" + q(cancel ? "annullato" : err) + ")");
            });
        }
        @JavascriptInterface public String levels(int t) {
            Player p = player;
            try (InputStream in = new FileInputStream(new File(p.file(t).getPath() + ".lv"))) { return android.util.Base64.encodeToString(all(in), android.util.Base64.NO_WRAP); }
            catch (Exception e) { return ""; }
        }
        /** sceglie un file audio: t = traccia, -1 = una nuova */
        @JavascriptInterface public void pickAudio(int t, double at) { audioTrack = t; audioAt = (long) at; runOnUiThread(() -> { try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("audio/*"), 5); } catch (ActivityNotFoundException e) { js("UI.say(" + q("Non trovo l'app per scegliere i file.") + ")"); } }); }
        /** il brano si allunga per far posto all'audio importato */
        @JavascriptInterface public void grow(double len) { final Player p = player; if (p != null) try { p.song.put("durata", (long) len); write(new File(p.dir, "brano.json"), p.song.toString()); } catch (Exception ignored) { } }
        /** tagli: "inizio,da,a,volume,dissolvenza in entrata,in uscita;..." in campioni. "*" = traccia intera */
        @JavascriptInterface public void cuts(String who, String all) {
            Player p = player;
            if (p == null) return;
            String[] l = all.isEmpty() || all.equals("*") ? new String[0] : all.split(";");
            long[] s = new long[l.length * 5];
            float[] g = new float[l.length];
            for (int i = 0; i < l.length; i++) { String[] x = l[i].split(","); for (int k = 0; k < 3; k++) s[5 * i + k] = Long.parseLong(x[k]); g[i] = Float.parseFloat(x[3]); s[5 * i + 3] = Long.parseLong(x[4]); s[5 * i + 4] = Long.parseLong(x[5]); }
            p.cuts(who, all.equals("*"), s, g);
        }
        private String list(float[] v) { StringBuilder s = new StringBuilder(); for (float f : v) s.append(s.length() > 0 ? "," : "").append(f); return s.toString(); }
        @JavascriptInterface public String measure(int t) { Player p = player; return p != null ? list(p.measure(t)) : ""; }
        @JavascriptInterface public String hum(int t) { Player p = player; return p != null ? list(p.hum(t)) : ""; }

        @JavascriptInterface public String sounds(boolean ir) { JSONArray a = new JSONArray(); String[] l = MainActivity.this.sounds(ir).list(); if (l != null) { Arrays.sort(l, String.CASE_INSENSITIVE_ORDER); for (String n : l) if (!n.endsWith(".tmp")) a.put(n); } return a.toString(); }
        @JavascriptInterface public void deleteSound(boolean ir, String n) { new File(MainActivity.this.sounds(ir), new File(n).getName()).delete(); }
        @JavascriptInterface public void pickSound(boolean ir) {
            runOnUiThread(() -> { try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), ir ? 3 : 2); } catch (ActivityNotFoundException e) { js("UI.say(" + q("Non trovo l'app per scegliere i file.") + ")"); } });
        }
        @JavascriptInterface public void amp(String who, int at, String nam, String ir, boolean full) {
            final Player p = player;
            if (p == null) return;
            String a = nam.isEmpty() ? "" : new File(MainActivity.this.sounds(false), new File(nam).getName()).getPath(), c = ir.isEmpty() ? "" : new File(MainActivity.this.sounds(true), new File(ir).getName()).getPath();
            work.execute(() -> { if (player == p) js("UI.ampReady(" + q(who) + "," + at + "," + q(p.amp(who, at, a, c, full)) + ")"); });
        }

        // ------------------------------------------------------------ strumenti SF2
        @JavascriptInterface public String fonts() { JSONArray a = new JSONArray(); String[] l = MainActivity.this.sounds(2).list(); if (l != null) { Arrays.sort(l, String.CASE_INSENSITIVE_ORDER); for (String n : l) if (n.toLowerCase(Locale.ROOT).endsWith(".sf2")) a.put(n); } return a.toString(); }
        @JavascriptInterface public void deleteFont(String n) { new File(MainActivity.this.sounds(2), new File(n).getName()).delete(); }
        @JavascriptInterface public void pickFont() { runOnUiThread(() -> { try { startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*").putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), 4); } catch (ActivityNotFoundException e) { js("UI.say(" + q("Non trovo l'app per scegliere i file.") + ")"); } }); }
        /** i suoni dentro un SF2, in un altro filo: un file grande ci mette qualche secondo */
        @JavascriptInterface public void fontSounds(String n) { new Thread(() -> js("UI.fontSounds(" + q(n) + "," + q(Native.fontList(new File(MainActivity.this.sounds(2), new File(n).getName()).getPath())) + ")")).start(); }
        /** forza di tutte le note registrate; vuoto = questa traccia non si puo rifare */
        @JavascriptInterface public String velocities(int t) {
            Player p = player; if (p == null) return "";
            StringBuilder s = new StringBuilder();
            try (BufferedReader r = new BufferedReader(new FileReader(new File(p.dir, "t" + p.song.getJSONArray("tracce").getJSONObject(t).getInt("id") + ".note")))) {
                for (String l; (l = r.readLine()) != null; ) { String[] x = l.split(" "); if (x.length == 4 && (Integer.parseInt(x[1]) & 0xf0) == 0x90 && !x[3].equals("0")) s.append(s.length() > 0 ? "," : "").append(x[3]); }
            } catch (Exception e) { return ""; }
            return s.toString();
        }
        private final Map<Integer, Integer> turn = new java.util.concurrent.ConcurrentHashMap<>();
        /** rifa il suono di una traccia. same = e quello arrivato dal computer */
        @JavascriptInterface public void midi(int t, String set, boolean same) {
            final Player p = player; if (p == null) return;
            final int mine = turn.merge(t, 1, Integer::sum);
            work.execute(() -> {
                if (player != p || turn.get(t) != mine) return;
                String err = "";
                try {
                    if (same) p.sound(t, null);
                    else {
                        final JSONObject o = new JSONObject(set); final File f = new File(p.original(t).getPath() + ".m" + Long.toHexString((set.hashCode() & 0xffffffffL) * 31 + set.length()));
                        if (!f.exists() || !new File(f.getPath() + ".pk").exists()) {
                            if (p.dir.getUsableSpace() < p.length * 6 + (100L << 20)) err = "spazio";
                            else {
                                final long t0 = SystemClock.elapsedRealtime();
                                final float[] v = { (float) o.optDouble("banco"), (float) o.optDouble("suono"), (float) o.optDouble("volume"), (float) o.optDouble("attacco"), (float) o.optDouble("rilascio", 100), (float) o.optDouble("trasponi"), (float) o.optDouble("soglia", 1), (float) o.optDouble("doppi") };
                                err = Native.renderNotes(new File(MainActivity.this.sounds(2), new File(o.optString("sf2")).getName()).getPath(), v, new File(p.dir, "t" + p.song.getJSONArray("tracce").getJSONObject(t).getInt("id") + ".note").getPath(), p.rate, p.head(), p.length, f.getPath(), x -> { js("UI.midiStep(" + t + "," + x + ")"); return player == p && turn.get(t) == mine; });
                                android.util.Log.i("palcomix-sf2", "t" + t + " '" + err + "' " + p.length / p.rate + " s in " + (SystemClock.elapsedRealtime() - t0) / 1000.0 + " s");
                            }
                        }
                        if (err.isEmpty()) {
                            f.setLastModified(System.currentTimeMillis()); p.sound(t, f);
                            // si tengono gli ultimi tre suoni, per Annulla
                            final String n = p.original(t).getName() + ".m"; File[] l = p.dir.listFiles((d, x) -> x.startsWith(n) && !x.contains(".pk") && !x.contains(".lv") && !x.endsWith(".tmp"));
                            if (l != null) { Arrays.sort(l, (a, b) -> Long.compare(b.lastModified(), a.lastModified())); for (int i = 3; i < l.length; i++) { for (String x : new String[] { ".pk", ".lv", "" }) new File(l[i].getPath() + x).delete(); } }
                        }
                    }
                } catch (Exception e) { err = "errore"; }
                if (!err.equals("annullato")) js("UI.midiReady(" + t + "," + q(err) + ")");
            });
        }

        // ------------------------------------------------------------ uscita audio
        @JavascriptInterface public String outputs() { return MainActivity.this.outputs(); }
        @JavascriptInterface public void setOutput(String key) { getPreferences(MODE_PRIVATE).edit().putString("uscita", key).apply(); route(); }

        /** stems: "" = il mix; altrimenti le tracce da esportare una per una, "0,2,3": WAV, stessi inizio e fine */
        @JavascriptInterface public void export(String name, double a, double b, int kbps, boolean norm, String stems) {
            final Player p = player;
            if (p == null) return;
            work.execute(() -> {
                busy = true; cancel = false;
                String clean = name.replaceAll("[\\\\/:*?\"<>|\\n]", " ").trim(); if (clean.isEmpty()) clean = "Mix";
                String err = "", where = ""; File f = new File(ShareFiles.dir(MainActivity.this), clean + (kbps > 0 ? ".mp3" : ".wav"));
                if (stems.isEmpty()) {
                    err = p.bounce(f.getPath(), (long) (a * p.rate), (long) (b * p.rate), kbps, norm, -1, x -> { progress("Creo il mix...", x); return !cancel; });
                    if (err.isEmpty()) where = keep(f, kbps > 0 ? "audio/mpeg" : "audio/x-wav", "");
                } else {
                    final String[] l = stems.split(",");
                    for (int i = 0; i < l.length && err.isEmpty(); i++) {
                        final int t = Integer.parseInt(l[i]), at = i; String n = "";
                        try { n = p.song.getJSONArray("tracce").getJSONObject(t).getString("nome"); } catch (JSONException ignored) { }
                        final String label = n; f = new File(ShareFiles.dir(MainActivity.this), String.format(Locale.ROOT, "%s - %02d %s.wav", clean, i + 1, n.replaceAll("[\\\\/:*?\"<>|\\n]", " ").trim()));
                        err = p.bounce(f.getPath(), (long) (a * p.rate), (long) (b * p.rate), 0, false, t, x -> { progress("Traccia: " + label, (at + x) / l.length); return !cancel; });
                        if (err.isEmpty()) { where = keep(f, "audio/x-wav", clean); if (where.isEmpty()) err = "file"; }
                        f.delete();
                    }
                    f = new File(clean);
                }
                busy = false;
                js("UI.exported(" + q(err) + "," + q(f.getName()) + "," + q(where) + "," + !stems.isEmpty() + ")");
            });
        }
        /** copia nella cartella Musica del dispositivo, cosi' resta anche fuori dall'app */
        private String keep(File f, String mime, String folder) {
            try {
                if (Build.VERSION.SDK_INT >= 29) {
                    ContentValues v = new ContentValues();
                    v.put(MediaStore.MediaColumns.DISPLAY_NAME, f.getName());
                    v.put(MediaStore.MediaColumns.MIME_TYPE, mime);
                    v.put(MediaStore.MediaColumns.RELATIVE_PATH, "Music/PalcoDaw Mix" + (folder.isEmpty() ? "" : "/" + folder));
                    Uri u = getContentResolver().insert(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, v);
                    try (InputStream i = new FileInputStream(f); OutputStream o = getContentResolver().openOutputStream(u)) { byte[] b = new byte[65536]; for (int n; (n = i.read(b)) > 0; ) o.write(b, 0, n); }
                    return "Musica / PalcoDaw Mix" + (folder.isEmpty() ? "" : " / " + folder);
                }
            } catch (Exception ignored) { }
            return "";
        }
        @JavascriptInterface public void share(String file) { MainActivity.this.share(new File(ShareFiles.dir(MainActivity.this), new File(file).getName()), "Invia il mix"); }
        /** il mix torna in PalcoDaw: un pacchetto con le regolazioni e l'audio importato qui. used = file audio usati nel mix, "traccia:numero" */
        @JavascriptInterface public void sendToComputer(String id, String mix, String used) {
            final Player p = player; if (p == null || !p.id.equals(id)) return;
            work.execute(() -> {
                busy = true; cancel = false;
                try {
                    final JSONObject j = new JSONObject(text(new File(song(id), "brano.json"))), o = new JSONObject().put("palcomix", 2).put("id", id).put("titolo", j.getString("titolo")).put("progetto", j.optString("progetto")).put("inizio", j.getLong("inizio")).put("durata", j.getLong("durata")).put("brano", j).put("mix", new JSONObject(mix));
                    final File f = new File(ShareFiles.dir(MainActivity.this), j.getString("titolo").replaceAll("[\\\\/:*?\"<>|\\n]", " ").trim() + ".palcomix"), w = new File(p.dir, "invio.wav");
                    final JSONArray audio = new JSONArray(); final String[] l = used.isEmpty() ? new String[0] : used.split(",");
                    try (ZipOutputStream z = new ZipOutputStream(new BufferedOutputStream(new FileOutputStream(f)))) {
                        z.setLevel(1);
                        for (int i = 0; i < l.length; i++) {
                            final int t = Integer.parseInt(l[i].substring(0, l[i].indexOf(':'))), k = Integer.parseInt(l[i].substring(l[i].indexOf(':') + 1)); File in = k == 0 ? p.original(t) : null; boolean m = p.mono(t);
                            if (k > 0) for (File e : p.extras(t)) if (Player.extraNum(e) == k) { in = e; m = Player.extraMono(e); }
                            progress("Preparo il file...", i / (float) l.length);
                            if (in == null || cancel || !Native.toWav(in.getPath(), m, p.head(), p.rate, w.getPath())) throw new IOException();
                            final String n = "audio/" + t + "_" + k + ".wav"; audio.put(new JSONObject().put("traccia", t).put("numero", k).put("file", n));
                            z.putNextEntry(new ZipEntry(n)); final byte[] b = new byte[1 << 16]; try (InputStream s = new FileInputStream(w)) { for (int c; (c = s.read(b)) > 0; ) z.write(b, 0, c); } z.closeEntry();
                        }
                        z.putNextEntry(new ZipEntry("mix.json")); z.write(o.put("audio", audio).toString().getBytes(StandardCharsets.UTF_8)); z.closeEntry();
                    } finally { w.delete(); }
                    progress("", 1);
                    MainActivity.this.share(f, "Invia al computer");
                } catch (Exception e) { progress("", 1); if (!cancel) js("UI.say(" + q("Non riesco a preparare il file.") + ")"); }
                busy = false;
            });
        }

        // ------------------------------------------------------------ aggiornamenti
        @JavascriptInterface public void check(boolean loud) {
            new Thread(() -> {
                try {
                    HttpURLConnection c = (HttpURLConnection) new URL(REPO).openConnection();
                    c.setConnectTimeout(8000); c.setReadTimeout(8000);
                    c.setRequestProperty("Accept", "application/vnd.github+json");
                    JSONArray r = new JSONArray(new String(all(c.getInputStream()), StandardCharsets.UTF_8));
                    int best = 0; String url = "", notes = "";
                    for (int i = 0; i < r.length(); i++) {
                        JSONObject o = r.getJSONObject(i);
                        String t = o.optString("tag_name");
                        if (!t.matches(TAG + "\\d+")) continue;
                        int v = Integer.parseInt(t.substring(TAG.length()));
                        JSONArray as = o.getJSONArray("assets");
                        for (int k = 0; k < as.length(); k++) if (v > best && as.getJSONObject(k).getString("name").endsWith(".apk")) { best = v; url = as.getJSONObject(k).getString("browser_download_url"); notes = o.optString("body"); }
                    }
                    js("UI.update(" + (best > MainActivity.this.version() ? best : 0) + "," + q(url) + "," + q(notes) + "," + loud + ")");
                } catch (Exception e) { if (loud) js("UI.update(-1,'','',true)"); }
            }).start();
        }
        @JavascriptInterface public void update(String url, int v) {
            if (!url.startsWith("https://github.com/kenzobengy/PeppeAntiFeedback/releases/download/")) return;
            work.execute(() -> {
                cancel = false;
                File f = new File(ShareFiles.dir(MainActivity.this), "PalcoDawMix_V" + v + ".apk");
                try {
                    HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
                    c.setConnectTimeout(15000); c.setReadTimeout(30000);
                    long size = Math.max(1, c.getContentLengthLong()), got = 0;
                    try (InputStream i = c.getInputStream(); OutputStream o = new FileOutputStream(f)) { byte[] b = new byte[65536]; for (int n; (n = i.read(b)) > 0; ) { o.write(b, 0, n); got += n; progress("Scarico la V" + v + "...", got / (float) size); if (cancel) throw new IOException(); } }
                    if (size > 1 && got != size) throw new IOException();
                    apk = f;
                    progress("", 1);
                    install();
                } catch (Exception e) { f.delete(); progress("", 1); if (!cancel) js("UI.say(" + q("Aggiornamento non scaricato: controlla la connessione e riprova.") + ")"); }
            });
        }
        @JavascriptInterface public void openInstallSettings() { runOnUiThread(() -> { if (Build.VERSION.SDK_INT >= 26) startActivity(new Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName()))); }); }
        @JavascriptInterface public void installNow() { install(); }
        @JavascriptInterface public void exit() { runOnUiThread(() -> moveTaskToBack(true)); }
        @JavascriptInterface public void bars(boolean light) { runOnUiThread(() -> { getWindow().getDecorView().setSystemUiVisibility(light ? View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR : 0); }); }
    }
}
