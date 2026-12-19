package dev.wie.ps4recomp;

import android.content.*;
import android.database.*;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.*;

/** Read-only, explicit URI grant for the one verified installer file. */
public final class UpdateProvider extends ContentProvider {
    static File apk(Context c) { return new File(c.getCacheDir(), "launcher-update.apk"); }
    static Uri uri(Context c) { return Uri.parse("content://" + c.getPackageName() + ".updates/launcher.apk"); }
    public boolean onCreate() { return true; }
    public String getType(Uri uri) { return "application/vnd.android.package-archive"; }
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode) || !uri(getContext()).equals(uri)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(apk(getContext()), ParcelFileDescriptor.MODE_READ_ONLY);
    }
    public Cursor query(Uri uri, String[] cols, String where, String[] args, String order) {
        if (!uri(getContext()).equals(uri)) return null;
        if (cols == null) cols = new String[]{OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE};
        MatrixCursor cursor = new MatrixCursor(cols);
        MatrixCursor.RowBuilder row = cursor.newRow();
        for (String col : cols) {
            if (OpenableColumns.SIZE.equals(col)) row.add(apk(getContext()).length());
            else row.add(OpenableColumns.DISPLAY_NAME.equals(col) ? "launcher.apk" : null);
        }
        return cursor;
    }
    public Uri insert(Uri u, ContentValues v) { throw new UnsupportedOperationException(); }
    public int delete(Uri u, String s, String[] a) { throw new UnsupportedOperationException(); }
    public int update(Uri u, ContentValues v, String s, String[] a) { throw new UnsupportedOperationException(); }
}
