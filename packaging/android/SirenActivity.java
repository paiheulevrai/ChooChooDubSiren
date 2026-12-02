package org.libsdl.app;

import android.content.Intent;
import android.content.ActivityNotFoundException;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Locale;

public class SirenActivity extends SDLActivity {
    private static final int REQUEST_AUDIO = 7341;
    private static final long MAX_IMPORT_BYTES = 256L * 1024L * 1024L;

    private static native void nativeAudioFileSelected(String path);
    private static native void nativeAudioFileError(String message);

    public void openAudioPicker() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("audio/*");
        intent.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {
            "audio/wav", "audio/x-wav", "audio/mpeg", "audio/flac", "audio/x-flac"
        });
        runOnUiThread(() -> {
            try {
                startActivityForResult(intent, REQUEST_AUDIO);
            } catch (ActivityNotFoundException error) {
                nativeAudioFileError("ANDROID PICKER FAILED");
            }
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST_AUDIO) return;
        if (resultCode != RESULT_OK || data == null || data.getData() == null) {
            nativeAudioFileError("AUDIO SELECTION CANCELLED");
            return;
        }

        Uri uri = data.getData();
        String displayName = getDisplayName(uri);
        String lowerName = displayName.toLowerCase(Locale.ROOT);
        String extension = lowerName.endsWith(".wav") ? ".wav" :
                lowerName.endsWith(".mp3") ? ".mp3" :
                lowerName.endsWith(".flac") ? ".flac" : "";
        if (extension.isEmpty()) {
            nativeAudioFileError("SELECT A WAV, MP3 OR FLAC FILE");
            return;
        }

        String safeName = displayName.replaceAll("[^A-Za-z0-9._-]", "_");
        if (safeName.length() > 100) safeName = safeName.substring(safeName.length() - 100);
        if (!safeName.toLowerCase(Locale.ROOT).endsWith(extension)) safeName += extension;
        File destination = new File(getCacheDir(), safeName);
        try (InputStream input = getContentResolver().openInputStream(uri);
             FileOutputStream output = new FileOutputStream(destination)) {
            if (input == null) throw new IOException("No input stream");
            byte[] buffer = new byte[16384];
            long total = 0;
            int count;
            while ((count = input.read(buffer)) != -1) {
                total += count;
                if (total > MAX_IMPORT_BYTES) throw new IOException("Audio file is too large");
                output.write(buffer, 0, count);
            }
            nativeAudioFileSelected(destination.getAbsolutePath());
        } catch (IOException | SecurityException error) {
            destination.delete();
            nativeAudioFileError("CANNOT IMPORT AUDIO FILE");
        }
    }

    private String getDisplayName(Uri uri) {
        try (Cursor cursor = getContentResolver().query(uri, null, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                int column = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (column >= 0) {
                    String name = cursor.getString(column);
                    if (name != null && !name.isEmpty()) return name;
                }
            }
        } catch (SecurityException | IllegalArgumentException error) {
            Log.w("DubSiren", "Could not read the selected audio filename", error);
        }
        String mimeType = getContentResolver().getType(uri);
        if (mimeType != null && mimeType.equalsIgnoreCase("audio/mpeg")) return "track.mp3";
        if (mimeType != null && mimeType.toLowerCase(Locale.ROOT).contains("flac")) return "track.flac";
        if (mimeType != null && mimeType.toLowerCase(Locale.ROOT).contains("wav")) return "track.wav";
        return "track";
    }
}
