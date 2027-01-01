package io.github.kh1port;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.channels.FileChannel;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** The first screen: the player's disc image, a few options, and Play.  An image copied to the app's own folder as
 *  game.iso (Android/data/io.github.kh1port/files) is found without choosing it. */
public class LauncherActivity extends Activity {
    static final String RUNNING = "running";           // there while the game runs: left behind, it ended badly
    private static final int PICK = 1;
    private SharedPreferences prefs;
    private TextView iso;
    private Button pick, play;

    @Override protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences("launcher", MODE_PRIVATE);
        Immersive.hideBars(getWindow());

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER_HORIZONTAL);
        page.setPadding(px(32), px(20), px(32), px(20));
        page.addView(text("Kingdom Hearts Final Mix", 26, 0xfff3d27a));
        page.addView(text(getString(R.string.intro), 14, 0xffc3cbe2), room(6));
        iso = text("", 15, Color.WHITE);
        page.addView(iso, room(14));
        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER);
        pick = button(0xff2c437f, new Runnable() { @Override public void run() { choose(); } });
        play = button(0xff2f8f5b, new Runnable() { @Override public void run() { play(); } });
        play.setText(R.string.play);
        row.addView(pick);
        LinearLayout.LayoutParams gap = new LinearLayout.LayoutParams(-2, -2);
        gap.leftMargin = px(14);
        row.addView(play, gap);
        page.addView(row, room(10));

        LinearLayout scale = new LinearLayout(this);
        scale.setGravity(Gravity.CENTER_VERTICAL);
        scale.addView(text(getString(R.string.scale), 15, Color.WHITE));
        RadioGroup g = new RadioGroup(this);
        g.setOrientation(RadioGroup.HORIZONTAL);
        for (int i = 1; i <= 4; i++) {
            RadioButton r = new RadioButton(this);
            r.setId(i);
            r.setText(i + "x");
            r.setTextColor(Color.WHITE);
            g.addView(r);
        }
        g.check(prefs.getInt("scale", 2));
        g.setOnCheckedChangeListener(new RadioGroup.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(RadioGroup group, int id) { prefs.edit().putInt("scale", id).apply(); } });
        scale.addView(g);
        page.addView(scale, room(12));
        page.addView(check("wide", true, R.string.wide));
        page.addView(check("swapox", false, R.string.swapox));
        page.addView(check("skipscenes", true, R.string.skip));
        page.addView(check("touch", true, R.string.touch));

        ScrollView s = new ScrollView(this);
        s.setFillViewport(true);
        s.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, new int[]{0xff0c1533, 0xff1d3266}));
        s.addView(page);
        setContentView(s);
    }

    @Override protected void onResume() {
        super.onResume();
        Immersive.hideBars(getWindow());
        show();
        File run = new File(GameActivity.folder(this), RUNNING);
        if (run.exists()) { run.delete(); badEnd(); }
    }

    // ---- the parts
    private int px(float dp) { return Math.round(dp * getResources().getDisplayMetrics().density); }
    private LinearLayout.LayoutParams room(int top) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(-2, -2);
        p.topMargin = px(top);
        return p;
    }
    private TextView text(String s, float size, int color) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(size);
        t.setTextColor(color);
        t.setGravity(Gravity.CENTER);
        return t;
    }
    private Button button(int color, final Runnable r) {
        Button v = new Button(this);
        v.setAllCaps(false);
        v.setTextSize(17);
        v.setTextColor(Color.WHITE);
        v.setBackgroundTintList(android.content.res.ColorStateList.valueOf(color));
        v.setOnClickListener(new View.OnClickListener() { @Override public void onClick(View x) { r.run(); } });
        return v;
    }
    private CheckBox check(final String key, boolean def, int label) {
        CheckBox c = new CheckBox(this);
        c.setText(label);
        c.setTextSize(15);
        c.setTextColor(Color.WHITE);
        c.setChecked(prefs.getBoolean(key, def));
        c.setOnCheckedChangeListener(new CompoundButton.OnCheckedChangeListener() {
            @Override public void onCheckedChanged(CompoundButton x, boolean on) { prefs.edit().putBoolean(key, on).apply(); } });
        return c;
    }

    // ---- the disc image
    private Uri image() {
        String u = prefs.getString("iso", null);
        if (u != null) return Uri.parse(u);
        File own = new File(GameActivity.folder(this), "game.iso");
        return own.canRead() ? Uri.fromFile(own) : null;
    }
    private void show() {
        Uri u = image();
        iso.setText(u == null ? getString(R.string.none) : prefs.getString("iso", null) == null ? "game.iso" : prefs.getString("name", "ISO"));
        pick.setText(u == null ? R.string.pick : R.string.pick_again);
        play.setEnabled(u != null);
        play.setAlpha(u != null ? 1f : 0.4f);
    }
    private void choose() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        try { startActivityForResult(i, PICK); } catch (RuntimeException e) { say(String.valueOf(e.getMessage())); }
    }
    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (code != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri u = data.getData();
        if (!disc(u)) { say(getString(R.string.not_disc)); return; }
        try { getContentResolver().takePersistableUriPermission(u, Intent.FLAG_GRANT_READ_URI_PERMISSION); }
        catch (SecurityException ignored) { }                                            // good until the app closes
        String name = "ISO";
        try (Cursor c = getContentResolver().query(u, new String[]{OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (c != null && c.moveToFirst() && c.getString(0) != null) name = c.getString(0);
        } catch (RuntimeException ignored) { }
        prefs.edit().putString("iso", u.toString()).putString("name", name).apply();
        show();
    }
    /** a file the game can read at any place (not a stream), with a disc's first descriptor in it */
    private boolean disc(Uri u) {
        try (ParcelFileDescriptor f = getContentResolver().openFileDescriptor(u, "r")) {
            FileChannel ch = new FileInputStream(f.getFileDescriptor()).getChannel();
            for (int[] k : new int[][]{{2048, 0}, {2352, 24}, {2352, 16}}) {
                ByteBuffer b = ByteBuffer.allocate(6);
                if (ch.read(b, 16L * k[0] + k[1]) == 6 && new String(b.array(), 1, 5, StandardCharsets.US_ASCII).equals("CD001")) return true;
            }
        } catch (Exception e) { android.util.Log.w("kh1", "the disc image", e); }
        return false;
    }

    private void play() {
        Uri u = image();
        if (u == null) return;
        if (!disc(u)) { say(getString(R.string.gone)); return; }
        List<String> o = new ArrayList<>();
        o.add("--scale=" + prefs.getInt("scale", 2));
        o.add("--wide=" + (prefs.getBoolean("wide", true) ? 1 : 0));
        o.add("--swapox=" + (prefs.getBoolean("swapox", false) ? 1 : 0));
        o.add("--skipscenes=" + (prefs.getBoolean("skipscenes", true) ? 1 : 0));
        try { new File(GameActivity.folder(this), RUNNING).createNewFile(); } catch (IOException ignored) { }
        startActivity(new Intent(this, GameActivity.class).putExtra(GameActivity.ISO, u.toString())
                .putExtra(GameActivity.OPTIONS, o.toArray(new String[0])).putExtra(GameActivity.TOUCH, prefs.getBoolean("touch", true)));
    }

    // ---- messages
    private void say(String s) { new AlertDialog.Builder(this).setMessage(s).setPositiveButton(android.R.string.ok, null).show(); }
    private String tail(String name, int max) {
        try (RandomAccessFile f = new RandomAccessFile(new File(GameActivity.folder(this), name), "r")) {
            int n = (int) Math.min(max, f.length());
            byte[] d = new byte[n];
            f.seek(f.length() - n);
            f.readFully(d);
            return new String(d, StandardCharsets.UTF_8);
        } catch (IOException e) { return ""; }
    }
    private void badEnd() {
        final String log = tail("output.txt", 30000);
        new AlertDialog.Builder(this).setTitle(R.string.ended).setMessage(tail("output.txt", 1500)).setPositiveButton(android.R.string.ok, null)
                .setNeutralButton(R.string.share, new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) {
                        startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, log), null));
                    } }).show();
    }
}
