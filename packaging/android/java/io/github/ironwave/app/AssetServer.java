package io.github.ironwave.app;

import android.content.res.AssetManager;

import java.io.BufferedReader;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.URLDecoder;
import java.nio.charset.StandardCharsets;

/**
 * Tiny loopback-only HTTP server that serves the bundled web build from the APK's
 * assets/web/ directory. Serving over http://127.0.0.1 avoids the file:// restrictions
 * that would otherwise block WebAssembly, fetch() of index.data and localStorage.
 */
final class AssetServer {
    private static final String ASSET_ROOT = "web/";
    private final AssetManager assets;
    private ServerSocket serverSocket;
    private Thread thread;
    private volatile boolean running;
    private int port;

    AssetServer(AssetManager assets) {
        this.assets = assets;
    }

    synchronized void start() throws IOException {
        if (running) return;
        serverSocket = new ServerSocket(0, 16, InetAddress.getByName("127.0.0.1"));
        port = serverSocket.getLocalPort();
        running = true;
        thread = new Thread(new Runnable() {
            @Override
            public void run() {
                serveLoop();
            }
        }, "ironwave-assets");
        thread.setDaemon(true);
        thread.start();
    }

    synchronized void stop() {
        running = false;
        if (serverSocket != null) {
            try {
                serverSocket.close();
            } catch (IOException ignored) {
            }
            serverSocket = null;
        }
    }

    int getPort() {
        return port;
    }

    String getUrl() {
        return "http://127.0.0.1:" + port + "/index.html";
    }

    private void serveLoop() {
        while (running) {
            try {
                Socket client = serverSocket.accept();
                try {
                    handle(client);
                } catch (IOException ignored) {
                } finally {
                    try {
                        client.close();
                    } catch (IOException ignored) {
                    }
                }
            } catch (IOException e) {
                if (!running) return;
            }
        }
    }

    private void handle(Socket client) throws IOException {
        client.setSoTimeout(8000);
        BufferedReader reader = new BufferedReader(
                new InputStreamReader(client.getInputStream(), StandardCharsets.ISO_8859_1));
        String requestLine = reader.readLine();
        if (requestLine == null) return;
        // Consume headers.
        String header;
        while ((header = reader.readLine()) != null && header.length() > 0) {
            // no request bodies are needed for GET/HEAD
        }
        String[] parts = requestLine.split(" ");
        if (parts.length < 2) {
            sendText(client.getOutputStream(), 400, "Bad Request", "text/plain", "Bad request");
            return;
        }
        String method = parts[0];
        if (!"GET".equals(method) && !"HEAD".equals(method)) {
            sendText(client.getOutputStream(), 405, "Method Not Allowed", "text/plain", "Method not allowed");
            return;
        }
        String rawPath = parts[1];
        int q = rawPath.indexOf('?');
        if (q >= 0) rawPath = rawPath.substring(0, q);
        int hash = rawPath.indexOf('#');
        if (hash >= 0) rawPath = rawPath.substring(0, hash);
        String path;
        try {
            path = URLDecoder.decode(rawPath, "UTF-8");
        } catch (Exception e) {
            path = rawPath;
        }
        while (path.startsWith("/")) path = path.substring(1);
        if (path.isEmpty() || path.endsWith("/")) path += "index.html";
        if (path.equals("favicon.ico")) path = "icon.png";
        if (path.contains("..") || path.indexOf('\\') >= 0) {
            sendText(client.getOutputStream(), 403, "Forbidden", "text/plain", "Forbidden");
            return;
        }
        InputStream in = null;
        try {
            in = assets.open(ASSET_ROOT + path);
        } catch (IOException e) {
            sendText(client.getOutputStream(), 404, "Not Found", "text/plain", "Not found");
            return;
        }
        byte[] body;
        try {
            body = readAll(in);
        } finally {
            try {
                in.close();
            } catch (IOException ignored) {
            }
        }
        OutputStream out = client.getOutputStream();
        StringBuilder head = new StringBuilder();
        head.append("HTTP/1.1 200 OK\r\n");
        head.append("Content-Type: ").append(mimeFor(path)).append("\r\n");
        head.append("Content-Length: ").append(body.length).append("\r\n");
        head.append("Cache-Control: no-store\r\n");
        head.append("X-Content-Type-Options: nosniff\r\n");
        head.append("Connection: close\r\n\r\n");
        out.write(head.toString().getBytes(StandardCharsets.ISO_8859_1));
        if (!"HEAD".equals(method)) {
            out.write(body);
        }
        out.flush();
    }

    private static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream buffer = new ByteArrayOutputStream(65536);
        byte[] chunk = new byte[16384];
        int n;
        while ((n = in.read(chunk)) > 0) {
            buffer.write(chunk, 0, n);
        }
        return buffer.toByteArray();
    }

    private static void sendText(OutputStream out, int status, String reason, String mime, String text) throws IOException {
        byte[] body = text.getBytes(StandardCharsets.UTF_8);
        String head = "HTTP/1.1 " + status + " " + reason + "\r\n"
                + "Content-Type: " + mime + "\r\n"
                + "Content-Length: " + body.length + "\r\n"
                + "Cache-Control: no-store\r\n"
                + "Connection: close\r\n\r\n";
        out.write(head.getBytes(StandardCharsets.ISO_8859_1));
        out.write(body);
        out.flush();
    }

    private static String mimeFor(String path) {
        String lower = path.toLowerCase();
        if (lower.endsWith(".html") || lower.endsWith(".htm")) return "text/html; charset=utf-8";
        if (lower.endsWith(".js") || lower.endsWith(".mjs")) return "application/javascript; charset=utf-8";
        if (lower.endsWith(".wasm")) return "application/wasm";
        if (lower.endsWith(".css")) return "text/css; charset=utf-8";
        if (lower.endsWith(".json")) return "application/json; charset=utf-8";
        if (lower.endsWith(".png")) return "image/png";
        if (lower.endsWith(".jpg") || lower.endsWith(".jpeg")) return "image/jpeg";
        if (lower.endsWith(".svg")) return "image/svg+xml";
        if (lower.endsWith(".ico")) return "image/x-icon";
        if (lower.endsWith(".wav")) return "audio/wav";
        return "application/octet-stream";
    }
}
