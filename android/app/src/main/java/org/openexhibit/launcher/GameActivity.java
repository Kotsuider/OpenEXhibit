package org.openexhibit.launcher;

import android.os.Bundle;
import android.app.AlertDialog;
import android.view.WindowManager;
import org.libsdl.app.SDLActivity;
import java.nio.ByteBuffer;
import java.nio.charset.Charset;
import java.nio.charset.CodingErrorAction;

public final class GameActivity extends SDLActivity {
    private static int options;
    @Override protected String[] getLibraries() { return new String[]{"SDL2", "SDL2_ttf", "SDL2_mixer", "main"}; }
    @Override protected String[] getArguments() {
        return new String[]{"--game", getIntent().getStringExtra("game"), "--user-data", getIntent().getStringExtra("saves")};
    }
    @Override protected void onCreate(Bundle state) {
        options = getIntent().getIntExtra("graphics", 0);
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }
    public static int graphicsOptions() { return options; }
    public static byte[] convertEncoding(byte[] bytes, String from, String to) {
        try {
            // REPORT preserves strict original-save validation; no replacement characters.
            var decoder = Charset.forName(from.equals("CP932") ? "windows-31j" : from).newDecoder()
                .onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT);
            var encoder = Charset.forName(to.equals("CP932") ? "windows-31j" : to).newEncoder()
                .onMalformedInput(CodingErrorAction.REPORT).onUnmappableCharacter(CodingErrorAction.REPORT);
            var output = encoder.encode(decoder.decode(ByteBuffer.wrap(bytes)));
            byte[] result = new byte[output.remaining()]; output.get(result); return result;
        } catch (Exception ex) { return null; }
    }
    @Override public void onBackPressed() {
        new AlertDialog.Builder(this).setTitle("Вернуться в библиотеку?")
            .setMessage("Сохраните игру перед выходом. Несохранённый прогресс будет потерян.")
            .setNegativeButton("Продолжить", null).setPositiveButton("Выйти", (dialog, which) -> finish()).show();
    }
    @Override protected void onDestroy() {
        super.onDestroy();
        // SDL and the singleton VM live only in :engine. Each launch starts cleanly.
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }
}
