package com.peppe.palcodawmix;

import android.app.Activity;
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
        registerReceiver(noisy, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
        take(getIntent());
    }

    private final BroadcastReceiver noisy = new BroadcastReceiver() { @Override public void onReceive(Context c, Intent i) { pause(); } };
    private final AudioManager.OnAudioFocusChangeListener focus = g -> { if (g < 0) pause(); };
    private void pause() { Player p = player; if (p != null) p.stop(); }

    @Override protected void onNewIntent(Intent i) { super.onNewIntent(i); take(i); }
    @Override protected void onStop() { super.onStop(); if (!busy) pause(); js("UI.keep()"); }
    @Override protected void onDestroy() { cancel = true; unregisterReceiver(noisy); if (player != null) player.close(); player = null; web.destroy(); super.onDestroy(); }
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
        if ((req == 2 || req == 3) && res == RESULT_OK && d != null) {
            final List<Uri> l = new ArrayList<>();
            if (d.getClipData() != null) for (int k = 0; k < d.getClipData().getItemCount(); k++) l.add(d.getClipData().getItemAt(k).getUri());
            else if (d.getData() != null) l.add(d.getData());
            final boolean ir = req == 3;
            work.execute(() -> { String first = "", bad = ""; for (Uri u : l) { String n = keepSound(u, ir); if (n.isEmpty()) bad = "1"; else if (first.isEmpty()) first = n; } js("UI.sound(" + ir + "," + q(first) + "," + q(bad) + ")"); });
            return;
        }
        if (req != 1 || res != RESULT_OK || d == null) return;
        if (d.getClipData() != null) for (int k = 0; k < d.getClipData().getItemCount(); k++) waiting.add(d.getClipData().getItemAt(k).getUri());
        else if (d.getData() != null) waiting.add(d.getData());
        importWaiting();
    }

    // ---------------------------------------------------------------- suoni NAM e casse, tenuti nell'app
    private File sounds(boolean ir) { File d = getExternalFilesDir(ir ? "Casse" : "Suoni NAM"); if (d == null) d = new File(getFilesDir(), ir ? "Casse" : "Suoni NAM"); d.mkdirs(); return d; }
    private String keepSound(Uri u, boolean ir) {
        String n = "";
        try (android.database.Cursor c = getContentResolver().query(u, new String[] { android.provider.OpenableColumns.DISPLAY_NAME }, null, null, null)) { if (c != null && c.moveToFirst()) n = c.getString(0); } catch (Exception ignored) { }
        if (n == null || n.isEmpty()) n = String.valueOf(u.getLastPathSegment());
        n = new File(n).getName().replaceAll("[\\\\/:*?\"<>|;=\\n]", " ").trim();
        if (!n.toLowerCase(Locale.ROOT).endsWith(ir ? ".wav" : ".nam")) return "";
        File to = new File(sounds(ir), n), t = new File(to.getPath() + ".tmp");
        try (InputStream i = getContentResolver().openInputStream(u); OutputStream o = new FileOutputStream(t)) { byte[] b = new byte[65536]; long all = 0; for (int k; (k = i.read(b)) > 0; ) { o.write(b, 0, k); if ((all += k) > 64L << 20) throw new IOException(); } }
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
                String snd = keepSound(list.get(k), false);           // aperto un .nam invece di un brano: va fra i suoni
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
            if (j.optInt("palco") < 1 || j.optInt("palco") > 2) throw new Exception("Questo brano è di una versione più nuova: aggiorna l'app.");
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
            write(new File(dir, "brano.json"), j.toString());
        } catch (Exception ex) { if (!idOut[0].isEmpty() && !new File(song(idOut[0]), "brano.json").exists()) wipe(song(idOut[0])); throw ex; }
    }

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
        /** onda di una traccia fra due campioni */
        @JavascriptInterface public String wave(int t, double a, double b, int cols) {
            Player p = player;
            if (p == null) return "";
            try {
                JSONObject j = p.song.getJSONArray("tracce").getJSONObject(t);
                return android.util.Base64.encodeToString(Native.wave(new File(song(p.id), j.getString("file")).getPath(), j.optBoolean("mono"), (float) p.song.getDouble("guadagno"), 2048, (long) a, (long) b, cols), android.util.Base64.NO_WRAP);
            } catch (JSONException e) { return ""; }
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
                        File f = new File(song(p.id), j.getString("file")), o = new File(f.getPath() + ".lv");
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
            try (InputStream in = new FileInputStream(new File(song(p.id), p.song.getJSONArray("tracce").getJSONObject(t).getString("file") + ".lv"))) { return android.util.Base64.encodeToString(all(in), android.util.Base64.NO_WRAP); }
            catch (Exception e) { return ""; }
        }
        /** tagli: "inizio,da,a,volume;..." in campioni. "*" = traccia intera */
        @JavascriptInterface public void cuts(String who, String all) {
            Player p = player;
            if (p == null) return;
            String[] l = all.isEmpty() || all.equals("*") ? new String[0] : all.split(";");
            long[] s = new long[l.length * 3];
            float[] g = new float[l.length];
            for (int i = 0; i < l.length; i++) { String[] x = l[i].split(","); for (int k = 0; k < 3; k++) s[3 * i + k] = Long.parseLong(x[k]); g[i] = Float.parseFloat(x[3]); }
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

        @JavascriptInterface public void export(String name, double a, double b, int kbps, boolean norm) {
            final Player p = player;
            if (p == null) return;
            work.execute(() -> {
                busy = true; cancel = false;
                String clean = name.replaceAll("[\\\\/:*?\"<>|\\n]", " ").trim();
                File f = new File(ShareFiles.dir(MainActivity.this), (clean.isEmpty() ? "Mix" : clean) + (kbps > 0 ? ".mp3" : ".wav"));
                String err = p.bounce(f.getPath(), (long) (a * p.rate), (long) (b * p.rate), kbps, norm, x -> { progress("Creo il mix...", x); return !cancel; });
                String where = "";
                if (err.isEmpty()) where = keep(f, kbps > 0 ? "audio/mpeg" : "audio/x-wav");
                busy = false;
                js("UI.exported(" + q(err) + "," + q(f.getName()) + "," + q(where) + ")");
            });
        }
        /** copia nella cartella Musica del dispositivo, cosi' resta anche fuori dall'app */
        private String keep(File f, String mime) {
            try {
                if (Build.VERSION.SDK_INT >= 29) {
                    ContentValues v = new ContentValues();
                    v.put(MediaStore.MediaColumns.DISPLAY_NAME, f.getName());
                    v.put(MediaStore.MediaColumns.MIME_TYPE, mime);
                    v.put(MediaStore.MediaColumns.RELATIVE_PATH, "Music/PalcoDaw Mix");
                    Uri u = getContentResolver().insert(MediaStore.Audio.Media.EXTERNAL_CONTENT_URI, v);
                    try (InputStream i = new FileInputStream(f); OutputStream o = getContentResolver().openOutputStream(u)) { byte[] b = new byte[65536]; for (int n; (n = i.read(b)) > 0; ) o.write(b, 0, n); }
                    return "Musica / PalcoDaw Mix";
                }
            } catch (Exception ignored) { }
            return "";
        }
        @JavascriptInterface public void share(String file) { MainActivity.this.share(new File(ShareFiles.dir(MainActivity.this), new File(file).getName()), "Invia il mix"); }
        @JavascriptInterface public void sendToComputer(String id, String mix) {
            try {
                JSONObject j = new JSONObject(text(new File(song(id), "brano.json")));
                JSONObject o = new JSONObject().put("palcomix", 1).put("id", id).put("titolo", j.getString("titolo")).put("progetto", j.optString("progetto")).put("inizio", j.getLong("inizio")).put("durata", j.getLong("durata")).put("brano", j).put("mix", new JSONObject(mix));
                File f = new File(ShareFiles.dir(MainActivity.this), j.getString("titolo").replaceAll("[\\\\/:*?\"<>|\\n]", " ").trim() + ".palcomix");
                write(f, o.toString());
                MainActivity.this.share(f, "Invia al computer");
            } catch (Exception e) { js("UI.say(" + q("Non riesco a preparare il file.") + ")"); }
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
