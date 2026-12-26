package dev.wie.ps4recomp;

import java.io.*;
import java.util.concurrent.Executor;

/** One Activity owns a preview until confirmation, cancellation or destruction. */
final class SavePreview {
    private SaveArchive pending;
    private boolean closed;

    synchronized void offer(SaveArchive candidate) throws IOException {
        if (closed || pending != null) {
            candidate.discard();
            throw new IOException("Preview expired");
        }
        pending = candidate;
    }

    synchronized SaveArchive get() { return pending; }

    synchronized boolean take(SaveArchive candidate) {
        if (closed || candidate == null || pending != candidate) return false;
        pending = null;
        return true;
    }

    synchronized void close(Executor worker) {
        closed = true;
        SaveArchive stale = pending;
        pending = null;
        if (stale != null) worker.execute(() -> {
            try { stale.discard(); } catch (IOException ignored) { /* Reaped on next startup. */ }
        });
    }
}
