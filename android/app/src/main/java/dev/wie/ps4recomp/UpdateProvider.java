package dev.wie.ps4recomp;

import android.content.*;
import android.database.*;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.*;

/** Read-only, explicit URI grant for the one verified installer file. */
public final class UpdateProvider extends ContentProvider {
    static Uri uri(Context c, File file) {
        return new Uri.Builder().scheme("content").authority(c.getPackageName()+".updates")
                .appendPath(file.getName()).build();
    }

    private File resolve(Uri uri) throws FileNotFoundException {
        File file = InstallerArtifact.resolve(getContext().getCacheDir(), uri.getLastPathSegment());
        if (!uri(getContext(), file).equals(uri)) throw new FileNotFoundException();
        return file;
    }

    public boolean onCreate() { return true; }
    public String getType(Uri uri) { return "application/vnd.android.package-archive"; }
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(resolve(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }
    public Cursor query(Uri uri, String[] cols, String where, String[] args, String order) {
        File file;
        try { file = resolve(uri); } catch (FileNotFoundException unavailable) { return null; }
        if (cols == null) cols = new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor cursor = new MatrixCursor(cols);
        MatrixCursor.RowBuilder row = cursor.newRow();
        for (String col : cols) {
            if (OpenableColumns.SIZE.equals(col)) row.add(file.length());
            else row.add(OpenableColumns.DISPLAY_NAME.equals(col) ? "launcher.apk" : null);
        }
        return cursor;
    }
    public Uri insert(Uri u, ContentValues v) { throw new UnsupportedOperationException(); }
    public int delete(Uri u, String s, String[] a) { throw new UnsupportedOperationException(); }
    public int update(Uri u, ContentValues v, String s, String[] a) { throw new UnsupportedOperationException(); }
}
