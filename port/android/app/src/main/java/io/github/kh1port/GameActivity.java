package io.github.kh1port;

import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.pm.ActivityInfo;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

import org.libsdl.app.SDLActivity;

import java.io.File;
import java.util.ArrayList;
import java.util.List;

/** The game: SDL2's activity in a process of its own (":game").  The disc image is opened here and given to the game as an
 *  open file (host/pc/wasm/host.c "/kh1fd/N"); SDL reads the controllers; TouchPad's buttons and sticks go to nativeTouch. */
public class GameActivity extends SDLActivity {
    static final String ISO = "iso", OPTIONS = "options", TOUCH = "touch";

    static native void nativeTouch(int buttons, int rx, int ry, int lx, int ly);

    private TouchPad touch;
    private AlertDialog quit;
    private final Handler ui = new Handler(Looper.getMainLooper());

    @Override protected String[] getArguments() {
        List<String> a = new ArrayList<>();
        String[] o = getIntent().getStringArrayExtra(OPTIONS);
        if (o != null) for (String s : o) a.add(s);
        try {
            ParcelFileDescriptor f = getContentResolver().openFileDescriptor(Uri.parse(getIntent().getStringExtra(ISO)), "r");
            a.add("/kh1fd/" + f.detachFd());
        } catch (Exception e) { Log.e("kh1", "the disc image", e); a.add("/kh1fd/-1"); }
        return a.toArray(new String[0]);
    }

    static File folder(android.content.Context c) {
        File d = c.getExternalFilesDir(null);
        return d != null ? d : c.getFilesDir();
    }

    @Override protected void onCreate(Bundle b) {
        try { android.system.Os.setenv("KH1_DIR", folder(this).getAbsolutePath(), true); }
        catch (Exception e) { Log.e("kh1", "setenv", e); }
        super.onCreate(b);
        Immersive.hideBars(getWindow());
        if (getIntent().getBooleanExtra(TOUCH, true)) {
            touch = new TouchPad(this);
            touch.setListener(new TouchPad.Listener() {
                @Override public void changed(int bits, int rx, int ry, int lx, int ly) {
                    try { nativeTouch(bits, rx, ry, lx, ly); } catch (UnsatisfiedLinkError ignored) { }   // not loaded yet
                }
            });
            if (controller()) touch.setVisibility(View.GONE);
            addContentView(touch, new ViewGroup.LayoutParams(-1, -1));
        }
    }

    private static boolean controller() {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d != null && !d.isVirtual() && (d.getSources() & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                    && d.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0]) return true;
        }
        return false;
    }
    private void showTouch(boolean on) {
        if (touch == null || (touch.getVisibility() == View.VISIBLE) == on) return;
        touch.releaseAll();
        touch.setVisibility(on ? View.VISIBLE : View.GONE);
    }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        if (KeyEvent.isGamepadButton(e.getKeyCode())) showTouch(false);
        else if (e.getKeyCode() == KeyEvent.KEYCODE_BACK && (e.getSource() & InputDevice.SOURCE_GAMEPAD) != InputDevice.SOURCE_GAMEPAD) {
            if (e.getAction() == KeyEvent.ACTION_UP && !e.isCanceled()) askQuit();
            return true;
        }
        return super.dispatchKeyEvent(e);
    }
    @Override public boolean dispatchTouchEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) showTouch(true);
        return super.dispatchTouchEvent(e);
    }
    @Override protected void onPause() {
        if (touch != null) touch.releaseAll();
        super.onPause();
    }
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }
    @Override public void onWindowFocusChanged(boolean f) {
        super.onWindowFocusChanged(f);
        if (f) Immersive.hideBars(getWindow());
    }

    @Override public void onBackPressed() { askQuit(); }
    private void askQuit() {
        if (isFinishing() || quit != null) return;
        quit = new AlertDialog.Builder(this).setTitle(R.string.quit).setMessage(R.string.quit2)
                .setPositiveButton(R.string.yes, new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) { gameEnded(0); } })
                .setNegativeButton(R.string.no, null)
                .setOnDismissListener(new DialogInterface.OnDismissListener() {
                    @Override public void onDismiss(DialogInterface d) { quit = null; } }).show();
    }
    /** the game ended (app_main.c, on a thread of its own) or the player leaves it */
    void gameEnded(final int code) {
        ui.post(new Runnable() { @Override public void run() {
            new File(folder(GameActivity.this), LauncherActivity.RUNNING).delete();      // it ended as it should
            finish();
            ui.postDelayed(new Runnable() { @Override public void run() { android.os.Process.killProcess(android.os.Process.myPid()); } }, 300);
        } });
    }
}
