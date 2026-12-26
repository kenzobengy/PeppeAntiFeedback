package com.peppe.palcodawmix;

final class Native {
    static { System.loadLibrary("palcomix"); }
    interface Step { boolean step(float f); }
    static native long create(double rate, long len, float head);
    static native void destroy(long h);
    static native int addTrack(long h, String path, boolean mono);
    static native int addFx(long h);
    static native boolean setCommon(long h, int fx, String path);
    static native boolean addWet(long h, int track, int fx, String path, boolean pre);
    static native void set(long h, String key, float v);
    static native void seek(long h, long pos);
    static native void loop(long h, long a, long b);
    static native long position(long h);
    static native boolean finished(long h);
    static native void render(long h, float[] out, int n);
    static native float[] meters(long h);
    static native float[] measure(long h, int track);
    static native float[] hum(long h, int track);
    static native long makeAmp(String nam, String ir, boolean full, double rate);
    static native String ampNote(long ready);
    static native void giveAmp(long h, long ready, String who, int at);
    static native void cuts(long h, String who, boolean whole, long[] sab, float[] gain);
    static native byte[] wave(String path, boolean mono, float head, int perPeak, long a, long b, int cols);
    static native byte[] levels(String path, boolean mono, float head, int frame, Step cb);
    static native boolean unpack(String in, String out, boolean mono, float head, int perPeak, Step cb);
    static native String bounce(long h, String out, double rate, long a, long b, int kbps, boolean norm, int stem, Step cb);

    // audio importato
    static native void extra(long h, int track, int k, String file, boolean mono);
    static native long importNew(String out, boolean mono, float head, double from, double to);
    static native boolean importPut(long j, float[] stereo, int frames);
    static native long importEnd(long j, boolean keep);
    static native boolean toWav(String in, boolean mono, float head, double rate, String out);

    // Pulisci
    static native long cleanNew(String[] paths, boolean[] mono, float head, double rate, long len);
    static native void cleanFree(long j);
    static native float[] cleanGuess(long j, Step cb);
    static native void cleanSet(long j, float[] useDirtyLoud);
    static native boolean cleanTry(long j, long at, int len, Step cb);
    static native boolean cleanHear(long j, float amount, String out);
    static native String cleanAll(long j, long a, long b, float amount, String out, int threads, Step cb);
    static native void parts(long h, int track, String[] files, long[] at, boolean mono);
    static native void trial(long h, int track, String file, long at, boolean mono, boolean on);

    // strumenti SF2
    static native void setPcm(long h, int track, String file, boolean mono);
    static native String fontList(String file);
    static native String renderNotes(String sf2, float[] set, String notes, double rate, float head, long length, String out, Step cb);
}
