// Disc.java -- ISO2 (docs/PORT_ISO.md, port/app/android_calls.cpp): for the first start only: a picked document's name and its deletion, and one download
// from an address the player has typed. No address is in this program.
package org.pbport.game;

import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;

import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.SocketTimeoutException;
import java.net.URL;
import java.net.UnknownHostException;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;

import javax.net.ssl.SSLException;

public final class Disc {
    // ---- the picked document
    static String name(Context c, String uri) {
        try (Cursor q = c.getContentResolver().query(Uri.parse(uri), new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            return q != null && q.moveToFirst() && !q.isNull(0) ? q.getString(0) : "";
        } catch (RuntimeException e) {
            return "";
        }
    }

    static boolean canDelete(Context c, String uri) {
        Uri u = Uri.parse(uri);
        if (!DocumentsContract.isDocumentUri(c, u)) return false;
        try (Cursor q = c.getContentResolver().query(u, new String[] {DocumentsContract.Document.COLUMN_FLAGS}, null, null, null)) {
            return q != null && q.moveToFirst() && (q.getInt(0) & DocumentsContract.Document.FLAG_SUPPORTS_DELETE) != 0;
        } catch (RuntimeException e) {
            return false;
        }
    }

    static boolean delete(Context c, String uri) {
        try {
            return DocumentsContract.deleteDocument(c.getContentResolver(), Uri.parse(uri));
        } catch (FileNotFoundException | RuntimeException e) {
            return false;
        }
    }

    // ---- the download: a thread reads, the program takes the pieces
    private static final int PIECE = 64 << 10;
    private static final byte[] END = new byte[0];
    private final ArrayBlockingQueue<byte[]> pieces = new ArrayBlockingQueue<>(16);
    private volatile HttpURLConnection connection;
    private volatile boolean closed, headed, over;
    private volatile String reason = "";
    private volatile int status;

    static Disc open(String url, long from, String same) {
        Disc d = new Disc();
        Thread t = new Thread(() -> d.run(url, from, same), "disc download");
        t.setDaemon(true);
        t.start();
        return d;
    }

    private void run(String url, long from, String same) {
        try {
            URL u = new URL(url);
            for (int i = 0; ; i++) {
                HttpURLConnection h = (HttpURLConnection) u.openConnection();
                connection = h;
                if (closed) return;
                h.setConnectTimeout(15000);
                h.setReadTimeout(30000);
                h.setInstanceFollowRedirects(false);   // (Android would not follow from http to https; from https to http nobody may)
                h.setUseCaches(false);
                h.setRequestProperty("User-Agent", "pb_game");
                h.setRequestProperty("Accept-Encoding", "identity");
                if (from > 0) {
                    h.setRequestProperty("Range", "bytes=" + from + "-");
                    h.setRequestProperty("If-Range", same);
                }
                status = h.getResponseCode();
                String to = h.getHeaderField("Location");
                if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308) && to != null) {
                    URL next = new URL(u, to);
                    boolean secure = next.getProtocol().equals("https");
                    h.disconnect();
                    if (i >= 10) throw new IOException("the server sends the program round in circles");
                    if (!secure && !(next.getProtocol().equals("http") && u.getProtocol().equals("http"))) throw new IOException("the server sends the program to a URL that is not safe");
                    u = next;
                    continue;
                }
                break;
            }
            HttpURLConnection h = connection;
            headed = true;
            synchronized (this) { notifyAll(); }
            InputStream in = status >= 400 ? h.getErrorStream() : h.getInputStream();
            byte[] b = new byte[PIECE];
            for (int n; !closed && in != null && (n = in.read(b)) >= 0; ) {
                if (n > 0) put(java.util.Arrays.copyOf(b, n));
            }
            put(END);
        } catch (IOException | RuntimeException e) {
            if (e instanceof UnknownHostException) reason = "no server with this name was found, or there is no connection to the internet";
            else if (e instanceof SocketTimeoutException) reason = "the server took too long to answer";
            else if (e instanceof SSLException) reason = "the server could not prove who it is (its certificate is not valid)";
            else if (e instanceof java.net.ConnectException) reason = "the server does not answer";
            else if (e.getClass() == IOException.class && e.getMessage() != null && e.getMessage().startsWith("the server ")) reason = e.getMessage();
            else reason = "the connection was lost";
            over = true;
            synchronized (this) { notifyAll(); }
        }
    }

    private void put(byte[] b) {
        try {
            while (!closed && !pieces.offer(b, 100, TimeUnit.MILLISECONDS)) { }
        } catch (InterruptedException e) {
            closed = true;
        }
    }

    // 0: not yet, 1: the head of the answer is there, -1: it failed
    synchronized int ready(int ms) throws InterruptedException {
        if (!headed && !over) wait(ms);
        return headed ? 1 : over ? -1 : 0;
    }

    String head(String name) {
        if (name.equals("status")) return Integer.toString(status);
        String s = connection.getHeaderField(name);
        return s == null ? "" : s;
    }

    private byte[] rest;
    private int at;

    int read(byte[] to, int ms) throws InterruptedException {
        if (rest == null) {
            boolean last = over;                       // (looked at before: what it had read by then is in the queue)
            rest = pieces.poll(ms, TimeUnit.MILLISECONDS);
            at = 0;
            if (rest == null) return last ? -2 : 0;
        }
        if (rest == END) return -1;
        int n = Math.min(to.length, rest.length - at);
        System.arraycopy(rest, at, to, 0, n);
        at += n;
        if (at == rest.length) rest = null;
        return n;
    }

    String why() { return reason; }

    void close() {
        closed = true;
        HttpURLConnection h = connection;
        if (h != null) new Thread(h::disconnect, "disc close").start();   // (it may wait for the other thread)
    }
}
